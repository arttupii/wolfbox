/* acc_watch — find out what reboots the cam when ACC comes on, and optionally
 * block it. ARM/Linux, no strace needed.
 *
 * SEIZEs cardv (or a given pid), follows fork/vfork/clone/exec down to the
 * sh -> reboot grandchild that `system("sleep 1 && reboot &")` spawns, and logs
 * every execve and every reboot(2) syscall (ARM __NR_reboot = 88). With --block
 * it cancels ONLY the RESTART (reboot(RB_AUTOBOOT), the ACC-ON reset) and leaves
 * the ACC-OFF shutdown (reboot(RB_POWER_OFF)) alone — so power-down on ACC-off
 * still works. If the ACC-on reset then goes away it's firmware (patchable); if the
 * device still resets, it's a hardware reset on the ACC rising edge.
 *
 *   acc_watch               # trace cardv, log only
 *   acc_watch --block       # trace cardv, log AND block reboot
 *   acc_watch --block 1234  # trace pid 1234
 *
 * Build: zig cc -target arm-linux-gnueabihf.2.30 -O2 acc_watch.c -o acc_watch
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/syscall.h>
#include <sys/types.h>

/* ptrace requests / options / events (define locally; ARM/Linux) */
#define PT_CONT          7
#define PT_GETREGS       12
#define PT_SET_SYSCALL   23
#define PT_SYSCALL       24
#define PT_SETOPTIONS    0x4200
#define PT_GETEVENTMSG   0x4201
#define PT_SEIZE         0x4206
#define PT_INTERRUPT     0x4207
#define O_TRACESYSGOOD   0x00000001
#define O_TRACEFORK      0x00000002
#define O_TRACEVFORK     0x00000004
#define O_TRACECLONE     0x00000008
#define O_TRACEEXEC      0x00000010
#define EV_FORK  1
#define EV_VFORK 2
#define EV_CLONE 3
#define EV_EXEC  4
#ifndef __WALL
#define __WALL 0x40000000
#endif

#define NR_execve    11
#define NR_reboot    88          /* ARM EABI */
/* reboot(2) cmd values (r2) */
#define RB_AUTOBOOT  0x01234567  /* restart  <- the ACC-ON reset we want to stop */
#define RB_HALT      0xcdef0123
#define RB_POWER_OFF 0x4321fedc  /* power off <- the ACC-OFF shutdown, keep it */
static const char *rbname(unsigned long c){
    return c==RB_AUTOBOOT?"RESTART":c==RB_POWER_OFF?"POWER_OFF":c==RB_HALT?"HALT":"other";
}

static long pt(int req, pid_t pid, void *addr, void *data) {
    return syscall(SYS_ptrace, req, pid, addr, data);
}

/* ARM: struct user_regs { unsigned long uregs[18]; }  r0..r15,cpsr,orig_r0 */
struct armregs { unsigned long u[18]; };

/* crude pid->in-syscall map */
#define MAXP 256
static int pids[MAXP], insys[MAXP], np;
static int slot(int pid){ for(int i=0;i<np;i++) if(pids[i]==pid) return i;
    if(np<MAXP){ pids[np]=pid; insys[np]=0; return np++; } return 0; }
static void drop(int pid){ for(int i=0;i<np;i++) if(pids[i]==pid){ pids[i]=pids[--np]; insys[i]=insys[np]; return; } }

static int block = 0;

static pid_t find_cardv(void) {
    DIR *d = opendir("/proc"); if(!d) return 0;
    struct dirent *e; char p[64], buf[64]; pid_t r = 0;
    while((e=readdir(d))){
        if(e->d_name[0]<'0'||e->d_name[0]>'9') continue;
        snprintf(p,sizeof p,"/proc/%s/comm",e->d_name);
        int fd=open(p,O_RDONLY); if(fd<0) continue;
        int n=read(fd,buf,sizeof buf-1); close(fd);
        if(n>0){ buf[n]=0; if(n&&buf[n-1]=='\n') buf[n-1]=0;
            if(!strcmp(buf,"cardv")){ r=atoi(e->d_name); break; } }
    }
    closedir(d); return r;
}

static void read_str(pid_t pid, unsigned long addr, char *out, int max) {
    char p[64]; snprintf(p,sizeof p,"/proc/%d/mem",pid);
    int fd=open(p,O_RDONLY); out[0]=0;
    if(fd<0) return;
    int n=pread(fd,out,max-1,(off_t)addr);
    close(fd);
    if(n<0) n=0; out[n]=0;
    for(int i=0;i<n;i++) if(out[i]==0){ return; }   /* stop at NUL */
    out[n]=0;
}

int main(int argc, char **argv) {
    pid_t pid = 0;
    for(int i=1;i<argc;i++){
        if(!strcmp(argv[i],"--block")) block=1;
        else pid=atoi(argv[i]);
    }
    if(!pid) pid=find_cardv();
    if(!pid){ fprintf(stderr,"acc_watch: cardv not found (give a pid)\n"); return 1; }
    fprintf(stderr,"acc_watch: tracing pid %d%s. Start the car (ACC on) and watch.\n",
            pid, block?" [BLOCK reboot]":"");

    if(pt(PT_SEIZE,pid,0,(void*)(long)(O_TRACESYSGOOD|O_TRACEFORK|O_TRACEVFORK|O_TRACECLONE|O_TRACEEXEC))<0){
        fprintf(stderr,"acc_watch: SEIZE %d failed: %m (need root / ptrace)\n",pid); return 1;
    }
    pt(PT_INTERRUPT,pid,0,0);

    int status; pid_t w;
    while((w=waitpid(-1,&status,__WALL))>0){
        if(WIFEXITED(status)||WIFSIGNALED(status)){ drop(w); if(w==pid) break; continue; }
        if(!WIFSTOPPED(status)){ pt(PT_SYSCALL,w,0,0); continue; }
        int sig=WSTOPSIG(status), event=status>>16;
        if(sig==SIGTRAP && event){                       /* fork/clone/exec event */
            if(event==EV_FORK||event==EV_VFORK||event==EV_CLONE){
                unsigned long child=0; pt(PT_GETEVENTMSG,w,0,&child);
                fprintf(stderr,"  [%d] spawned child %lu\n",w,child);
            } else if(event==EV_EXEC){
                char c[64]; snprintf(c,sizeof c,"/proc/%d/comm",w);
                int fd=open(c,O_RDONLY),n=0; char b[64]; if(fd>=0){n=read(fd,b,63);close(fd);} if(n>0){b[n]=0; fprintf(stderr,"  [%d] exec -> %s",w,b);}
            }
            pt(PT_SYSCALL,w,0,0); continue;
        }
        if(sig==(SIGTRAP|0x80)){                          /* syscall-stop */
            struct armregs r; int s=slot(w);
            if(pt(PT_GETREGS,w,0,&r)==0){
                long nr=r.u[7];
                if(!insys[s]){                            /* ENTRY */
                    insys[s]=1;
                    if(nr==NR_execve){ char f[128]; read_str(w,r.u[0],f,sizeof f);
                        fprintf(stderr,"  [%d] execve(\"%s\")\n",w,f); }
                    else if(nr==NR_reboot){
                        unsigned long cmd=r.u[2];
                        int kill_it = block && cmd==RB_AUTOBOOT;   /* only the ACC-ON restart */
                        fprintf(stderr,">>> [%d] reboot(2) cmd=%#lx (%s)%s\n",
                                w,cmd,rbname(cmd),
                                kill_it?" -- BLOCKING":(block?" -- allowed (not a restart)":""));
                        if(kill_it) pt(PT_SET_SYSCALL,w,0,(void*)-1L);  /* cancel the restart */
                    }
                } else insys[s]=0;                        /* EXIT */
            }
            pt(PT_SYSCALL,w,0,0); continue;
        }
        /* real signal to the tracee: forward it (but swallow nothing fatal early) */
        pt(PT_SYSCALL,w,0,(void*)(long)sig);
    }
    fprintf(stderr,"acc_watch: done.\n");
    return 0;
}

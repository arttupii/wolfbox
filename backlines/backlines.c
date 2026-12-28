/* backlines — our own reverse guide lines, drawn as an overlay, calibrated from
 * the console. Runs ALONGSIDE the stock app; set Camera.Menu.BacklineStatus=0 so
 * the stock lines are off and only ours show.
 *
 *   backlines                      # daemon: draw lines while reversing
 *   backlines show                 # print current calibration
 *   backlines full up 3            # move the FULL-view lines up 3 px
 *   backlines zoom down 2          # move the ZOOM-view lines down 2 px
 *   backlines full width 110       # set FULL-view width to 110%
 *   backlines mode auto|full|zoom  # view select (auto = read Camera.Menu.RzoomEnable)
 *
 * Two calibrated sets (full / zoom) are picked by which reverse view is active.
 * The daemon reloads the config file whenever it changes, so you calibrate from a
 * second telnet session and watch the mirror update live.
 *
 * Build: backlines/build.sh  (Zig, glibc armhf). Deploy to /tmp, run as root.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "fb.h"
#include "canvas.h"
#include "gpio.h"
#include "config.h"

#define CFG_DIR  "/customer/wolfbox"
#define CFG_FILE CFG_DIR "/backlines.conf"

typedef struct { int yoff, width; } set_t;        /* width = percent */
typedef struct { set_t full, zoom; char mode[8]; } cfg_t;

static void cfg_default(cfg_t *c) {
    c->full.yoff = 0; c->full.width = 100;
    c->zoom.yoff = 0; c->zoom.width = 100;
    snprintf(c->mode, sizeof c->mode, "auto");
}
static void cfg_load(cfg_t *c) {
    cfg_default(c);
    FILE *f = fopen(CFG_FILE, "r"); if (!f) return;
    char line[96];
    while (fgets(line, sizeof line, f)) {
        char k[48]; int v;
        if (sscanf(line, "mode=%7s", c->mode) == 1) continue;
        if (sscanf(line, "%47[^=]=%d", k, &v) == 2) {
            if      (!strcmp(k,"full.yoff"))  c->full.yoff = v;
            else if (!strcmp(k,"full.width")) c->full.width = v;
            else if (!strcmp(k,"zoom.yoff"))  c->zoom.yoff = v;
            else if (!strcmp(k,"zoom.width")) c->zoom.width = v;
        }
    }
    fclose(f);
}
static void cfg_save(const cfg_t *c) {
    mkdir(CFG_DIR, 0755);
    char tmp[] = CFG_FILE ".tmp";
    FILE *f = fopen(tmp, "w"); if (!f) { fprintf(stderr,"backlines: cannot write %s\n",tmp); return; }
    fprintf(f, "# wolfbox reverse guide lines\nmode=%s\n", c->mode);
    fprintf(f, "full.yoff=%d\nfull.width=%d\n", c->full.yoff, c->full.width);
    fprintf(f, "zoom.yoff=%d\nzoom.width=%d\n", c->zoom.yoff, c->zoom.width);
    fclose(f);
    rename(tmp, CFG_FILE);
}
static long cfg_mtime(void) {
    struct stat st; return stat(CFG_FILE, &st) == 0 ? (long)st.st_mtime : 0;
}

/* --- geometry: 2 side lines + 3 distance bars, in screen coords --- */
static void draw_set(canvas_t *c, const set_t *s) {
    int SW = c->sw, SH = c->sh;
    int cx = SW / 2, th = 4;
    double wf = s->width / 100.0;
    int yo = s->yoff;
    int by = (int)(SH * 0.95) + yo;               /* bottom (near) */
    int ty = (int)(SH * 0.45) + yo;               /* top (far)     */
    int bw = (int)(SW * 0.30 * wf);               /* half-width near */
    int tw = (int)(SW * 0.12 * wf);               /* half-width far  */
    /* side lines */
    cv_line(c, cx - bw, by, cx - tw, ty, th, CLR_WHITE);
    cv_line(c, cx + bw, by, cx + tw, ty, th, CLR_WHITE);
    /* 3 distance bars: near=red, mid=yellow, far=green */
    uint32_t col[3] = { ARGB(255,255,40,40), ARGB(255,255,210,0), ARGB(255,0,220,70) };
    for (int i = 0; i < 3; i++) {
        double t = i / 2.0;                       /* 0=near .. 1=far */
        int y = (int)(by + (ty - by) * t);
        int hw = (int)(bw + (tw - bw) * t);
        cv_line(c, cx - hw, y, cx + hw, y, th, col[i]);
    }
}

/* ---------------- CLI ---------------- */
static int cli(int argc, char **argv) {
    cfg_t c; cfg_load(&c);
    const char *cmd = argv[1];
    if (!strcmp(cmd, "show")) {
        printf("mode=%s\nfull: yoff=%d width=%d%%\nzoom: yoff=%d width=%d%%\n",
               c.mode, c.full.yoff, c.full.width, c.zoom.yoff, c.zoom.width);
        return 0;
    }
    if (!strcmp(cmd, "mode") && argc >= 3) {
        if (strcmp(argv[2],"auto")&&strcmp(argv[2],"full")&&strcmp(argv[2],"zoom")) {
            fprintf(stderr,"mode must be auto|full|zoom\n"); return 1; }
        snprintf(c.mode, sizeof c.mode, "%s", argv[2]); cfg_save(&c);
        printf("mode=%s\n", c.mode); return 0;
    }
    if ((!strcmp(cmd,"full")||!strcmp(cmd,"zoom")) && argc >= 4) {
        set_t *s = cmd[0]=='f' ? &c.full : &c.zoom;
        int n = atoi(argv[3]);
        if      (!strcmp(argv[2],"up"))    s->yoff -= n;
        else if (!strcmp(argv[2],"down"))  s->yoff += n;
        else if (!strcmp(argv[2],"width")) s->width = n;
        else if (!strcmp(argv[2],"yoff"))  s->yoff = n;
        else { fprintf(stderr,"use: %s up|down|yoff|width <n>\n",cmd); return 1; }
        cfg_save(&c);
        printf("%s: yoff=%d width=%d%%\n", cmd, s->yoff, s->width);
        return 0;
    }
    fprintf(stderr,
        "usage: backlines [show | mode auto|full|zoom | full|zoom up|down|yoff|width <n>]\n"
        "       backlines           (no args) run the overlay daemon\n");
    return 1;
}

/* pick which set to draw: forced, or auto via Camera.Menu.RzoomEnable */
static const set_t *pick(const cfg_t *c, int *is_zoom) {
    int zoom;
    if      (!strcmp(c->mode,"zoom")) zoom = 1;
    else if (!strcmp(c->mode,"full")) zoom = 0;
    else    zoom = config_get_int("RzoomEnable", 0) ? 1 : 0;   /* auto */
    *is_zoom = zoom;
    return zoom ? &c->zoom : &c->full;
}

int main(int argc, char **argv) {
    if (argc > 1) return cli(argc, argv);

    fb_t fb; canvas_t cv;
    if (fb_open(&fb, NULL) != 0) { fprintf(stderr,"backlines: /dev/fb0 open failed\n"); return 1; }
    cv_init(&cv, &fb);
    int g = gpio_open_input(GPIO_CARBACK);
    if (g < 0) fprintf(stderr,"backlines: GPIO%d open failed (no reverse detect)\n", GPIO_CARBACK);

    cfg_t c; cfg_load(&c);
    long mt = cfg_mtime();
    int drawing = 0, last_zoom = -1;
    fprintf(stderr,"backlines: overlay running. reverse=GPIO%d, cfg=%s\n", GPIO_CARBACK, CFG_FILE);

    for (;;) {
        long m = cfg_mtime();
        if (m != mt) { mt = m; cfg_load(&c); last_zoom = -1; }   /* live reload */

        int rev = (g >= 0) && (gpio_read(g) == 0);               /* active-low */
        if (rev) {
            int zoom; const set_t *s = pick(&c, &zoom);
            fb_clear(&fb, CLR_TRANSPARENT);
            draw_set(&cv, s);
            fb_flush(&fb);
            if (zoom != last_zoom) {
                fprintf(stderr,"backlines: drawing %s set\n", zoom?"zoom":"full");
                last_zoom = zoom;
            }
            drawing = 1;
        } else if (drawing) {
            fb_clear(&fb, CLR_TRANSPARENT);                      /* remove ours once */
            fb_flush(&fb);
            drawing = 0; last_zoom = -1;
        }
        usleep(66000);                                          /* ~15 fps */
    }
}

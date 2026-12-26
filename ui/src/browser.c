#define _GNU_SOURCE
#include "browser.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

#define SCAN_ROOT "/mnt/mmc"
#define MAX_DEPTH 5

typedef struct { char path[BR_PATH]; char label[20]; long mt; int locked; } clip_t;
static clip_t g[BR_MAX];
static int gn = 0;

static int is_video(const char *name) {
    const char *d = strrchr(name, '.'); if (!d) return 0;
    return !strcasecmp(d, ".mp4") || !strcasecmp(d, ".ts")  ||
           !strcasecmp(d, ".mov") || !strcasecmp(d, ".avi");
}
static int looks_locked(const char *path) {
    return strcasestr(path, "/RO") || strcasestr(path, "EMR") ||
           strcasestr(path, "EVENT") || strcasestr(path, "LOCK");
}

static void walk(const char *dir, int depth) {
    if (depth > MAX_DEPTH || gn >= BR_MAX) return;
    DIR *d = opendir(dir); if (!d) return;
    struct dirent *e;
    char p[BR_PATH];
    while ((e = readdir(d)) && gn < BR_MAX) {
        if (e->d_name[0] == '.' && (!e->d_name[1] || e->d_name[1]=='.')) continue;
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p) continue;
        struct stat st;
        if (lstat(p, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { walk(p, depth+1); continue; }
        if (!S_ISREG(st.st_mode) || !is_video(e->d_name)) continue;
        if (st.st_size < 1024) continue;                 /* skip stubs */
        clip_t *c = &g[gn++];
        snprintf(c->path, sizeof c->path, "%s", p);
        c->mt = (long)st.st_mtime;
        c->locked = looks_locked(p) ? 1 : 0;
        struct tm tm; time_t t = st.st_mtime; localtime_r(&t, &tm);
        strftime(c->label, sizeof c->label, "%m-%d %H:%M:%S", &tm);
    }
    closedir(d);
}

static int cmp_newest(const void *a, const void *b) {
    long d = ((const clip_t*)b)->mt - ((const clip_t*)a)->mt;
    return d < 0 ? -1 : d > 0 ? 1 : 0;
}

void browser_scan(void) {
    gn = 0;
    walk(SCAN_ROOT, 0);
    qsort(g, gn, sizeof g[0], cmp_newest);
    fprintf(stderr, "browser: %d clips under %s\n", gn, SCAN_ROOT);
}
int  browser_count(void)          { return gn; }
const char *browser_label(int i)  { return (i>=0 && i<gn) ? g[i].label : ""; }
const char *browser_path(int i)   { return (i>=0 && i<gn) ? g[i].path  : ""; }
int  browser_locked(int i)        { return (i>=0 && i<gn) ? g[i].locked : 0; }

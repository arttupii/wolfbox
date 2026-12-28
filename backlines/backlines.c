/* backlines — our own reverse guide lines, drawn as an overlay, calibrated from
 * the console. Runs ALONGSIDE the stock app.
 *
 * View gate: Camera.Menu.BacklineStatus is the stock ZOOM/FULL flag (ON=zoom,
 * OFF=full) — NOT a line on/off switch. In the ZOOM reverse view the stock line
 * is hidden by dragging it off-screen in the stock calibration UI, and we draw
 * our own. In the FULL view the stock lines can't be hidden, so in auto mode we
 * draw NOTHING there (our zoom geometry would be wrong anyway).
 *
 *   backlines                      # daemon: draw lines while reversing
 *   backlines show                 # print current calibration
 *   backlines full up 3            # move the FULL-view lines up 3 px
 *   backlines zoom down 2          # move the ZOOM-view lines down 2 px
 *   backlines full width 110       # set FULL-view width to 110%
 *   backlines mode auto|full|zoom  # view select (auto = read Camera.Menu.BacklineStatus:
 *                                  #   ON=zoom -> draw zoom set, OFF=full -> draw nothing)
 *
 * Two calibrated sets (full / zoom) are picked by which reverse view is active.
 * The daemon reloads the config file whenever it changes, so you calibrate from a
 * second telnet session and watch the mirror update live.
 *
 * Zoom tracking: the zoom vertical position is live in Camera.Menu.BackCaroffset
 * (it changes as you pan the zoom view). With zoom.track=1 the lines follow it:
 * effective yoff = zoom.yoff + (BackCaroffset - zoom.ref) * zoom.gain / 1000. So
 * the lines stay glued to the ground as you move the zoom — the stock lines never
 * did this (that was the original bug). Calibrate ref with `zoom setref` and the
 * slope with `zoom gain <signed milli-px/unit>`.
 *
 * Build: backlines/build.sh  (Zig, glibc armhf). Deploy to /tmp, run as root.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <sys/stat.h>
#include "fb.h"
#include "canvas.h"
#include "gpio.h"
#include "config.h"

#define CFG_DIR  "/customer/wolfbox"
#define CFG_FILE CFG_DIR "/backlines.conf"

/* width = percent. track/ref/gain apply to the zoom set: when track=1 the lines
 * follow the zoom vertical position, read live from Camera.Menu.BackCaroffset.
 * effective yoff = yoff + (BackCaroffset - ref) * gain / 1000   (gain is signed
 * milli-pixels per offset unit; ref is the BackCaroffset you calibrated yoff at). */
typedef struct { int yoff, width, track, ref, gain; } set_t;
typedef struct { set_t full, zoom; char mode[8]; int poll_ms; } cfg_t;

static int g_poll_ms = 50;    /* BackCaroffset read interval, ms (set from cfg) */

static void cfg_default(cfg_t *c) {
    c->full.yoff = 0; c->full.width = 100; c->full.track = 0; c->full.ref = 0; c->full.gain = 0;
    c->zoom.yoff = 0; c->zoom.width = 100; c->zoom.track = 1; c->zoom.ref = 0; c->zoom.gain = 1000;
    c->poll_ms = 100;   /* BackCaroffset updates upstream (stock app) at its own pace; 10 Hz is plenty */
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
            else if (!strcmp(k,"zoom.track")) c->zoom.track = v;
            else if (!strcmp(k,"zoom.ref"))   c->zoom.ref = v;
            else if (!strcmp(k,"zoom.gain"))  c->zoom.gain = v;
            else if (!strcmp(k,"poll_ms"))    c->poll_ms = v;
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
    fprintf(f, "zoom.track=%d\nzoom.ref=%d\nzoom.gain=%d\n",
            c->zoom.track, c->zoom.ref, c->zoom.gain);
    fprintf(f, "poll_ms=%d\n", c->poll_ms);
    fclose(f);
    rename(tmp, CFG_FILE);
}
static long cfg_mtime(void) {
    struct stat st; return stat(CFG_FILE, &st) == 0 ? (long)st.st_mtime : 0;
}

/* live zoom vertical offset from nvconf, cached (poll ~5 Hz — popen is costly) */
static int cur_backcaroffset(int fallback) {
    static int cached = 0, have = 0;
    static long next_ms = 0;
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    long now = ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    if (!have || now >= next_ms) {
        cached = config_get_int("BackCaroffset", fallback);
        have = 1; next_ms = now + (g_poll_ms > 0 ? g_poll_ms : 50);
    }
    return cached;
}

/* apply zoom tracking: shift yoff by the live BackCaroffset so the lines follow
 * the zoom vertical position. track=0 -> unchanged copy. */
static set_t effective(const set_t *s) {
    set_t e = *s;
    if (s->track) {
        int bco = cur_backcaroffset(s->ref);
        e.yoff = s->yoff + (bco - s->ref) * s->gain / 1000;
    }
    return e;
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
        int bco = config_get_int("BackCaroffset", c.zoom.ref);
        set_t e = effective(&c.zoom);
        printf("mode=%s\nfull: yoff=%d width=%d%%\n"
               "zoom: yoff=%d width=%d%% track=%d ref=%d gain=%d\n"
               "live: BackCaroffset=%d -> effective zoom yoff=%d\n",
               c.mode, c.full.yoff, c.full.width,
               c.zoom.yoff, c.zoom.width, c.zoom.track, c.zoom.ref, c.zoom.gain,
               bco, e.yoff);
        return 0;
    }
    if (!strcmp(cmd, "pollms") && argc >= 2) {
        c.poll_ms = argc >= 3 ? atoi(argv[2]) : c.poll_ms;
        if (c.poll_ms < 10) c.poll_ms = 10;            /* floor: don't hammer nvconf */
        cfg_save(&c);
        printf("poll_ms=%d (BackCaroffset read every %d ms)\n", c.poll_ms, c.poll_ms);
        return 0;
    }
    if (!strcmp(cmd, "zoom") && argc >= 3 && !strcmp(argv[2], "setref")) {
        c.zoom.ref = config_get_int("BackCaroffset", 0);
        cfg_save(&c);
        printf("zoom.ref=%d (anchored to current BackCaroffset)\n", c.zoom.ref);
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
        else if (!strcmp(argv[2],"gain"))  s->gain = n;            /* milli-px per offset unit, signed */
        else if (!strcmp(argv[2],"track")) s->track = (!strcmp(argv[3],"on")||!strcmp(argv[3],"1"));
        else { fprintf(stderr,"use: %s up|down|yoff|width|gain <n> | track on|off | (zoom) setref\n",cmd); return 1; }
        cfg_save(&c);
        printf("%s: yoff=%d width=%d%% track=%d ref=%d gain=%d\n",
               cmd, s->yoff, s->width, s->track, s->ref, s->gain);
        return 0;
    }
    fprintf(stderr,
        "usage: backlines [show | test | mode auto|full|zoom |\n"
        "                  full|zoom up|down|yoff|width|gain <n> | full|zoom track on|off |\n"
        "                  zoom setref]\n"
        "       backlines           (no args) run the overlay daemon\n"
        "       backlines test      draw zoom set continuously (bench, Ctrl-C to stop)\n"
        "       backlines poll      print live BackCaroffset + effective yoff (Ctrl-C to stop)\n"
        "       backlines pollms <n>  BackCaroffset read interval in ms (default 100, min 10)\n"
        "  zoom tracking: lines follow Camera.Menu.BackCaroffset (the zoom vertical\n"
        "  position). calibrate: position zoom, 'zoom setref', then 'zoom yoff <n>' to\n"
        "  align; pan and tune 'zoom gain <n>' (signed milli-px/unit) until they track.\n");
    return 1;
}

/* pick which set to draw, or NULL for "draw nothing".
 *   mode zoom : always draw the zoom set (calibration/testing)
 *   mode full : always draw the full set (debug only)
 *   mode auto : read Camera.Menu.BacklineStatus (ON=zoom view) — draw the zoom
 *               set in zoom, and NOTHING in full (stock full lines can't be
 *               hidden, and our zoom geometry wouldn't fit full). */
static const set_t *pick(const cfg_t *c, int *is_zoom) {
    if (!strcmp(c->mode,"zoom")) { *is_zoom = 1; return &c->zoom; }
    if (!strcmp(c->mode,"full")) { *is_zoom = 0; return &c->full; }
    int zoom = config_get_onoff("BacklineStatus", 0);          /* auto */
    *is_zoom = zoom;
    return zoom ? &c->zoom : NULL;                             /* full -> nothing */
}

static volatile sig_atomic_t g_stop = 0;
static void on_sig(int s){ (void)s; g_stop = 1; }

/* Draw/erase into EVERY buffer of the virtual fb, so whichever page euiapp pans
 * to shows our lines. We do NOT pan or clear the whole screen each frame: euiapp
 * owns the compositor/pan, and a per-frame full clear is what made it flicker.
 * The full clear happens only on a state change (start / stop / zoom / reload). */
static void draw_all(fb_t *fb, canvas_t *cv, const set_t *s) {
    uint32_t nb = fb_nbuf(fb);
    for (uint32_t b = 0; b < nb; b++) { fb->draw_ybase = b * fb->h; draw_set(cv, s); }
    fb->draw_ybase = 0;
}
/* Erase only the band our lines can occupy (lower-centre), in screen coords so
 * the fb rotation is handled, in EVERY page. Avoids wiping euiapp's whole UI. */
static void clear_lines(fb_t *fb, canvas_t *cv) {
    int SW = cv->sw, SH = cv->sh;
    int x = (int)(SW * 0.06), w = (int)(SW * 0.88);
    int y = (int)(SH * 0.30), h = SH - y;
    uint32_t nb = fb_nbuf(fb);
    for (uint32_t b = 0; b < nb; b++) { fb->draw_ybase = b * fb->h; cv_rect(cv, x, y, w, h, CLR_TRANSPARENT); }
    fb->draw_ybase = 0;
}

/* bench test: draw the ZOOM set continuously, ignoring GPIO/BacklineStatus, so
 * the overlay can be seen and calibrated without engaging reverse. Redraws every
 * 66 ms so it survives euiapp repainting fb0. Ctrl-C clears and exits. */
static int run_test(void) {
    fb_t fb; canvas_t cv;
    if (fb_open(&fb, NULL) != 0) { fprintf(stderr,"backlines: /dev/fb0 open failed\n"); return 1; }
    cv_init(&cv, &fb);
    signal(SIGINT, on_sig); signal(SIGTERM, on_sig);
    long mt = cfg_mtime(); cfg_t c; cfg_load(&c);
    fprintf(stderr,"backlines: TEST mode (nbuf=%u) — drawing zoom set, Ctrl-C to stop\n",
            fb_nbuf(&fb));
    clear_lines(&fb, &cv);                                  /* start clean */
    while (!g_stop) {
        long m = cfg_mtime();
        if (m != mt) { mt = m; cfg_load(&c); clear_lines(&fb, &cv); }   /* erase old geometry once */
        g_poll_ms = c.poll_ms > 0 ? c.poll_ms : 50;
        static int prev_yoff = -999999;
        set_t e = effective(&c.zoom);                /* follow live BackCaroffset */
        if (e.yoff != prev_yoff) { clear_lines(&fb, &cv); prev_yoff = e.yoff; }  /* erase when it moved */
        draw_all(&fb, &cv, &e);                       /* redraw on top */
        usleep(20000);                               /* ~50 fps */
    }
    clear_lines(&fb, &cv);
    fprintf(stderr,"backlines: test stopped, cleared\n");
    return 0;
}

/* print the live zoom offset until Ctrl-C — a readout for calibrating gain */
static int run_poll(void) {
    signal(SIGINT, on_sig); signal(SIGTERM, on_sig);
    fprintf(stderr,"backlines: poll — Ctrl-C to stop\n");
    while (!g_stop) {
        cfg_t c; cfg_load(&c);
        int ms = c.poll_ms > 0 ? c.poll_ms : 50;
        int bco = config_get_int("BackCaroffset", c.zoom.ref);
        int eff = c.zoom.track ? c.zoom.yoff + (bco - c.zoom.ref) * c.zoom.gain / 1000
                               : c.zoom.yoff;
        printf("BackCaroffset=%-6d  ref=%-6d gain=%-6d  effective zoom yoff=%-6d   \r",
               bco, c.zoom.ref, c.zoom.gain, eff);
        fflush(stdout);
        usleep(ms * 1000);
    }
    printf("\n");
    return 0;
}

int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1],"test")) return run_test();
    if (argc > 1 && !strcmp(argv[1],"poll")) return run_poll();
    if (argc > 1) return cli(argc, argv);

    fb_t fb; canvas_t cv;
    if (fb_open(&fb, NULL) != 0) { fprintf(stderr,"backlines: /dev/fb0 open failed\n"); return 1; }
    cv_init(&cv, &fb);
    int g = gpio_open_input(GPIO_CARBACK);
    if (g < 0) fprintf(stderr,"backlines: GPIO%d open failed (no reverse detect)\n", GPIO_CARBACK);

    cfg_t c; cfg_load(&c);
    long mt = cfg_mtime();
    int drawing = 0, last_zoom = -1, last_yoff = -999999;
    fprintf(stderr,"backlines: overlay running (nbuf=%u). reverse=GPIO%d, cfg=%s\n",
            fb_nbuf(&fb), GPIO_CARBACK, CFG_FILE);

    for (;;) {
        long m = cfg_mtime();
        if (m != mt) { mt = m; cfg_load(&c); if (drawing) clear_lines(&fb, &cv); last_zoom = -1; }
        g_poll_ms = c.poll_ms > 0 ? c.poll_ms : 50;

        int rev = (g >= 0) && (gpio_read(g) == 0);               /* active-low */
        int zoom = 0; const set_t *s = rev ? pick(&c, &zoom) : NULL;
        if (s) {
            set_t e = effective(s);                              /* follow live BackCaroffset */
            if (!drawing || zoom != last_zoom || e.yoff != last_yoff) {  /* erase when state/pos changes */
                clear_lines(&fb, &cv);
                if (zoom != last_zoom)
                    fprintf(stderr,"backlines: drawing %s set\n", zoom?"zoom":"full");
                last_zoom = zoom; last_yoff = e.yoff;
            }
            draw_all(&fb, &cv, &e);                              /* redraw on top, no clear */
            drawing = 1;
        } else if (drawing) {
            clear_lines(&fb, &cv);                                      /* reverse ended / full view */
            drawing = 0; last_zoom = -1;
        }
        usleep(20000);                                          /* ~50 fps */
    }
}

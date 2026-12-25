/* main.c — Milestone 2: touch. Reads /dev/input/event0 (GT911) and draws a dot
 * where you touch, over the live video. The first touch events are logged raw to
 * stderr so we can calibrate axis range/orientation vs the 480x1920 (rotated) fb.
 * Keeps the backlight on. Ctrl-C exits.
 */
#include "fb.h"
#include "bl.h"
#include "input.h"
#include <stdio.h>
#include <signal.h>
#include <unistd.h>

static volatile int g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

static void dot(fb_t *fb, int x, int y, uint32_t c) {
    fb_fill_rect(fb, x - 7, y - 7, 14, 14, c);
}

int main(void) {
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGHUP, on_sig);   /* telnet session closed (Ctrl-C in RunAndWatch) */

    fb_t fb;
    if (fb_open(&fb, "/dev/fb0") != 0) return 1;
    bl_init();
    int tfd = touch_open(NULL);

    fb_clear(&fb, CLR_TRANSPARENT);
    fb_fill_rect(&fb, 0, 0, fb.w, 60, CLR_RED);   /* banner = our build */
    fb_flush(&fb);

    fprintf(stderr, "own-ui M2 (touch) running (%ux%u). Touch the screen.\n", fb.w, fb.h);

    touch_t t = { -1, -1, 0 };
    while (g_run) {
        bl_keepalive();
        if (tfd >= 0 && touch_poll(tfd, &t) && t.down && t.x >= 0 && t.y >= 0) {
            /* raw coords for now (mapping calibrated once we see the ranges) */
            dot(&fb, t.x, t.y, CLR_GREEN);
            fb_flush(&fb);
        }
        usleep(16000);   /* ~60 Hz */
    }

    fb_clear(&fb, CLR_TRANSPARENT); fb_flush(&fb);
    touch_close(tfd);
    fb_close(&fb);
    fprintf(stderr, "own-ui M2 exit.\n");
    return 0;
}

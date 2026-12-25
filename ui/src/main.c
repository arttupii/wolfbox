/* main.c — Milestone 1 diagnostic for the custom WOLFBOX G850 Pro UI.
 *
 * We draw to /dev/fb0. Nothing was visible yet, so this build first proves the
 * layer is actually presented by filling the whole screen OPAQUE:
 *   1) solid RED   (3 s)  — if the mirror turns red, the fb layer displays.
 *   2) solid GREEN (3 s)
 *   3) transparent + a banner/crosshair/guide-lines over the live video, then loop.
 * Each step calls fb_flush() (FBIOPAN_DISPLAY) in case the fb is double-buffered.
 * Ctrl-C exits (clears the layer).
 */
#include "fb.h"
#include "bl.h"
#include <stdio.h>
#include <signal.h>
#include <unistd.h>

static volatile int g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

int main(void) {
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    fb_t fb;
    if (fb_open(&fb, "/dev/fb0") != 0) return 1;
    bl_init();   /* keep the backlight on (cardv would otherwise time it out) */

    fprintf(stderr, "step 1: whole screen RED\n");
    fb_clear(&fb, CLR_RED);   fb_flush(&fb);   sleep(3);

    fprintf(stderr, "step 2: whole screen GREEN\n");
    fb_clear(&fb, CLR_GREEN); fb_flush(&fb);   sleep(3);

    fprintf(stderr, "step 3: transparent + overlay\n");
    fb_clear(&fb, CLR_TRANSPARENT);
    fb_fill_rect(&fb, 0, 0, fb.w, 80, CLR_RED);           /* banner */
    int cx = fb.w / 2, cy = fb.h / 2;
    fb_hline(&fb, cx - 50, cx + 50, cy, 4, CLR_WHITE);    /* crosshair */
    fb_fill_rect(&fb, cx - 2, cy - 50, 4, 100, CLR_WHITE);
    int bottom = fb.h - 1;
    fb_line(&fb, cx - 140, bottom - 40, cx - 50, bottom - 400, 4, CLR_GREEN);
    fb_line(&fb, cx + 140, bottom - 40, cx + 50, bottom - 400, 4, CLR_GREEN);
    fb_flush(&fb);

    fprintf(stderr, "own-ui M1 running (%ux%u). Ctrl-C to exit.\n", fb.w, fb.h);
    while (g_run) { bl_keepalive(); usleep(500000); }   /* keep screen on, ~2 Hz */

    fb_clear(&fb, CLR_TRANSPARENT); fb_flush(&fb);
    fb_close(&fb);
    fprintf(stderr, "own-ui M1 exit.\n");
    return 0;
}

/* main.c — Milestone 1 for the custom WOLFBOX G850 Pro UI.
 *
 * Goal: prove the dev loop. Draw our own pixels onto the UI framebuffer layer
 * (/dev/fb0) so they appear on the mirror, composited over cardv's live video.
 * No vendor SDK, only Linux syscalls. Hot-swap in place of stock euiapp with
 * tools/UploadAndTry.sh; reboot restores stock (we run from /tmp).
 *
 * This is a skeleton to build on, not a finished UI:
 *   - clears the UI layer to transparent (video shows through)
 *   - draws a small opaque banner + a crosshair so you can confirm it's OURS
 *   - draws two example "guide lines" to anchor the M4 backline work
 * Press Ctrl-C (or kill) to exit cleanly (leaves the layer transparent).
 */
#include "fb.h"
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

    /* transparent background so the live video remains visible underneath */
    fb_clear(&fb, CLR_TRANSPARENT);

    /* opaque banner near the top so it's obviously our build */
    fb_fill_rect(&fb, 0, 0, fb.w, 60, CLR_RED);

    /* centre crosshair */
    int cx = fb.w / 2, cy = fb.h / 2;
    fb_hline(&fb, cx - 40, cx + 40, cy, 3, CLR_WHITE);
    fb_fill_rect(&fb, cx - 1, cy - 40, 3, 80, CLR_WHITE);

    /* two example guide lines (placeholder for the real backline in M4).
     * These are drawn at FIXED positions here — M4 computes them from the
     * live view transform (crop-Y + scale) so they track all 3 view states. */
    int bottom = fb.h - 1;
    fb_line(&fb, cx - 120, bottom - 40, cx - 40, bottom - 360, 3, CLR_GREEN);
    fb_line(&fb, cx + 120, bottom - 40, cx + 40, bottom - 360, 3, CLR_GREEN);

    fprintf(stderr, "own-ui M1 running (%ux%u). Ctrl-C to exit.\n", fb.w, fb.h);

    while (g_run) sleep(1);

    fb_clear(&fb, CLR_TRANSPARENT);   /* don't leave our graphics on screen */
    fb_close(&fb);
    fprintf(stderr, "own-ui M1 exit.\n");
    return 0;
}

/* main.c — Milestone 2.5: touch + cardv view switching (probe).
 * Touch draws a dot (M2). Each new press also sends the next cardv view-switch
 * code over the SysV queue and logs it, so we can map codes -> views
 * (front / rear / both / reverse). Keeps the backlight on. Ctrl-C exits.
 */
#include "fb.h"
#include "bl.h"
#include "input.h"
#include "cardv.h"
#include <stdio.h>
#include <signal.h>
#include <unistd.h>

static volatile int g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

static void dot(fb_t *fb, int x, int y, uint32_t c) {
    fb_fill_rect(fb, x - 7, y - 7, 14, 14, c);
}

/* view-selection codes to probe (front/rear/both), one per tap */
static const int probe[] = {
    CARDV_VIEW_1, CARDV_VIEW_2, CARDV_VIEW_3, CARDV_VIEW_1F, CARDV_VIEW_22, CARDV_REAR_FULL
};
#define NPROBE ((int)(sizeof(probe)/sizeof(probe[0])))

int main(void) {
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);
    signal(SIGHUP, on_sig);

    fb_t fb;
    if (fb_open(&fb, "/dev/fb0") != 0) return 1;
    bl_init();
    int tfd = touch_open(NULL);
    cardv_open();

    fb_clear(&fb, CLR_TRANSPARENT);
    fb_fill_rect(&fb, 0, 0, fb.w, 60, CLR_RED);   /* banner = our build */
    fb_flush(&fb);

    fprintf(stderr, "own-ui M2.5 running (%ux%u). Tap = draw dot + send next view code.\n",
            fb.w, fb.h);

    touch_t t = { -1, -1, 0 };
    int prev_down = 0, pidx = 0;
    while (g_run) {
        bl_keepalive();
        if (tfd >= 0 && touch_poll(tfd, &t)) {
            if (t.down && t.x >= 0 && t.y >= 0) {
                int fx, fy;
                touch_to_fb(&t, fb.w, fb.h, &fx, &fy);
                dot(&fb, fx, fy, CLR_GREEN);
                fb_flush(&fb);
                if (!prev_down) {                 /* press edge -> probe a code */
                    int code = probe[pidx % NPROBE];
                    cardv_send(code, NULL, 0);
                    fprintf(stderr, ">> sent cardv code=%#x  (%d/%d)\n",
                            code, (pidx % NPROBE) + 1, NPROBE);
                    pidx++;
                }
                prev_down = 1;
            } else {
                prev_down = 0;
            }
        }
        usleep(16000);
    }

    fb_clear(&fb, CLR_TRANSPARENT); fb_flush(&fb);
    touch_close(tfd);
    fb_close(&fb);
    fprintf(stderr, "own-ui exit.\n");
    return 0;
}

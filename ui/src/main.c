/* main.c — view switching: three on-screen buttons (front / both / rear) that
 * send the mapped cardv view codes over the SysV queue. Touch (M2) + backlight.
 *
 * View codes (mapped on device):
 *   0xa02 = front, 0xa01 = both side-by-side, 0xa1f = rear full, 0xa03 = rear zoom.
 *
 * Buttons sit along one short edge of the fb (480x1920 portrait); physically that
 * is a row across the landscape screen. Ctrl-C exits.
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

typedef struct { int x, y, w, h, code; uint32_t col; const char *name; } btn_t;

static btn_t btns[] = {
    { 400,   20, 75, 600, CARDV_VIEW_2,    CLR_BLUE,  "front" },  /* 0xa02 */
    { 400,  660, 75, 600, CARDV_VIEW_1,    CLR_GREEN, "both"  },  /* 0xa01 */
    { 400, 1300, 75, 600, CARDV_VIEW_1F,   CLR_RED,   "rear"  },  /* 0xa1f */
};
#define NBTN ((int)(sizeof(btns)/sizeof(btns[0])))

static void draw_btn(fb_t *fb, const btn_t *b, int active) {
    fb_fill_rect(fb, b->x, b->y, b->w, b->h, b->col);
    if (active) {               /* white border highlight */
        int t = 6;
        fb_fill_rect(fb, b->x, b->y, b->w, t, CLR_WHITE);
        fb_fill_rect(fb, b->x, b->y + b->h - t, b->w, t, CLR_WHITE);
        fb_fill_rect(fb, b->x, b->y, t, b->h, CLR_WHITE);
        fb_fill_rect(fb, b->x + b->w - t, b->y, t, b->h, CLR_WHITE);
    }
}

static void draw_all(fb_t *fb, int active) {
    fb_clear(fb, CLR_TRANSPARENT);
    for (int i = 0; i < NBTN; i++) draw_btn(fb, &btns[i], i == active);
    fb_flush(fb);
}

int main(void) {
    signal(SIGINT, on_sig); signal(SIGTERM, on_sig); signal(SIGHUP, on_sig);

    fb_t fb;
    if (fb_open(&fb, "/dev/fb0") != 0) return 1;
    bl_init();
    int tfd = touch_open(NULL);
    cardv_open();

    int active = -1;
    draw_all(&fb, active);
    fprintf(stderr, "own-ui view-switch running (%ux%u). Tap front/both/rear.\n", fb.w, fb.h);

    touch_t t = { -1, -1, 0 };
    int prev_down = 0;
    while (g_run) {
        bl_keepalive();
        if (tfd >= 0 && touch_poll(tfd, &t)) {
            if (t.down && t.x >= 0 && t.y >= 0) {
                int fx, fy; touch_to_fb(&t, fb.w, fb.h, &fx, &fy);
                if (!prev_down) {                         /* press edge */
                    for (int i = 0; i < NBTN; i++) {
                        btn_t *b = &btns[i];
                        if (fx >= b->x && fx < b->x + b->w && fy >= b->y && fy < b->y + b->h) {
                            cardv_send(b->code, NULL, 0);
                            active = i;
                            draw_all(&fb, active);
                            fprintf(stderr, ">> view: %s (code=%#x)\n", b->name, b->code);
                            break;
                        }
                    }
                }
                prev_down = 1;
            } else {
                prev_down = 0;
            }
        }
        usleep(16000);
    }

    fb_clear(&fb, CLR_TRANSPARENT); fb_flush(&fb);
    touch_close(tfd); fb_close(&fb);
    fprintf(stderr, "own-ui exit.\n");
    return 0;
}

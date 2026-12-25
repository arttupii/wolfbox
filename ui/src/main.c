/* main.c — view switching + rear-zoom vertical pan.
 *
 * Buttons along one short fb edge: front / both / rear-zoom (0xa02 / 0xa01 / 0xa03).
 *
 * Vertical pan replicates eview_stream_media::onMouseMove -> app_pip_tpmoveY:
 *   dy = curY - lastY;  if (|dy| <= 5) ignore;  send 0xa1e "%d" = dy (RELATIVE
 *   pixel delta); lastY = curY only when a delta is sent. cardv keeps the
 *   absolute crop position and applies the delta.
 *
 * Ctrl-C exits.
 */
#include "fb.h"
#include "bl.h"
#include "input.h"
#include "cardv.h"
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

static volatile int g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

typedef struct { int x, y, w, h, code; uint32_t col; const char *name; } btn_t;

enum { B_FRONT, B_BOTH, B_REARZOOM, NBTN };
static btn_t btns[NBTN] = {
    { 400,   20, 75, 600, CARDV_VIEW_2, CLR_BLUE,  "front"     }, /* 0xa02 */
    { 400,  660, 75, 600, CARDV_VIEW_1, CLR_GREEN, "both"      }, /* 0xa01 */
    { 400, 1300, 75, 600, CARDV_VIEW_3, CLR_RED,   "rear-zoom" }, /* 0xa03 */
};

/* pan tuning — matches the firmware's onMouseMove */
#define PAN_DEADZONE 5     /* ignore |dy| <= 5 px, like the original */
#define PAN_DIR      (-1)  /* firmware sends raw dy; flip here if direction feels wrong */

static void draw_btn(fb_t *fb, const btn_t *b, int active) {
    fb_fill_rect(fb, b->x, b->y, b->w, b->h, b->col);
    if (active) {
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

static int in_btn(const btn_t *b, int fx, int fy) {
    return fx >= b->x && fx < b->x + b->w && fy >= b->y && fy < b->y + b->h;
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
    fprintf(stderr, "own-ui: tap front/both/rear-zoom; in rear-zoom drag up/down to pan.\n");

    touch_t t = { -1, -1, 0 };
    int prev_down = 0, dragging = 0, last_fx = 0;

    while (g_run) {
        bl_keepalive();
        if (tfd >= 0 && touch_poll(tfd, &t)) {
            if (t.down && t.x >= 0 && t.y >= 0) {
                int fx, fy; touch_to_fb(&t, fb.w, fb.h, &fx, &fy);
                if (!prev_down) {                              /* press edge */
                    int onbtn = -1;
                    for (int i = 0; i < NBTN; i++)
                        if (in_btn(&btns[i], fx, fy)) { onbtn = i; break; }
                    if (onbtn >= 0) {
                        cardv_send(btns[onbtn].code, NULL, 0);
                        active = onbtn; dragging = 0;
                        draw_all(&fb, active);
                        fprintf(stderr, ">> view: %s (code=%#x)\n",
                                btns[onbtn].name, btns[onbtn].code);
                    } else if (active == B_REARZOOM) {         /* begin pan */
                        dragging = 1; last_fx = fx;
                    }
                } else if (dragging) {                         /* pan move */
                    int dy = fx - last_fx;                     /* physical vertical */
                    if (dy > PAN_DEADZONE || dy < -PAN_DEADZONE) {
                        last_fx = fx;                          /* update only on send */
                        int d = dy * PAN_DIR;
                        char buf[16];
                        int n = snprintf(buf, sizeof buf, "%d", d);
                        cardv_send(CARDV_PAN_Y, buf, n);
                        fprintf(stderr, ">> pan dy=%d (0xa1e)\n", d);
                    }
                }
                prev_down = 1;
            } else {
                prev_down = 0; dragging = 0;
            }
        }
        usleep(16000);
    }

    fb_clear(&fb, CLR_TRANSPARENT); fb_flush(&fb);
    touch_close(tfd); fb_close(&fb);
    fprintf(stderr, "own-ui exit.\n");
    return 0;
}

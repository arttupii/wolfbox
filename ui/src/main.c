/* main.c — view switching + rear-zoom vertical pan.
 *
 * Buttons along one short fb edge: front / both / rear-zoom.
 *   0xa02 front, 0xa01 both, 0xa03 rear-zoom.
 * When rear-zoom is active, dragging a finger vertically (physical up/down =
 * fb x-axis) sends cardv 0xa1e with an ASCII decimal Y, replicating
 * app_pip_tpmoveY's zoom path. Direction/scale are first-cut; we tune on device.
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

/* vertical-pan tuning (discrete steps; mapping found on device) */
#define PAN_PX_PER_STEP 22    /* finger travel (fb_x) per ±1 step        */
#define PAN_MIN         -6
#define PAN_MAX         48
#define PAN_START       0     /* start at 0 so both directions are reachable */
#define PAN_DIR         (+1)  /* flip to -1 if drag direction feels wrong */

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

/* pan indicator: a white tick near the opposite edge, fb_x = f(vy) */
static void draw_pan(fb_t *fb, int vy, int show) {
    fb_fill_rect(fb, 0, 0, 40, fb->h, CLR_TRANSPARENT);   /* clear strip */
    if (!show) return;
    int px = 4 + (long)(vy - PAN_MIN) * (fb->w / 2 - 8) / (PAN_MAX - PAN_MIN);
    if (px < 0) px = 0;
    fb_fill_rect(fb, px, 20, 10, fb->h - 40, CLR_WHITE);
}

static void draw_all(fb_t *fb, int active, int vy) {
    fb_clear(fb, CLR_TRANSPARENT);
    for (int i = 0; i < NBTN; i++) draw_btn(fb, &btns[i], i == active);
    draw_pan(fb, vy, active == B_REARZOOM);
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

    int active = -1, vy = PAN_START;
    draw_all(&fb, active, vy);
    fprintf(stderr, "own-ui: tap front/both/rear-zoom; in rear-zoom drag up/down to pan.\n");

    touch_t t = { -1, -1, 0 };
    int prev_down = 0, dragging = 0, last_fx = 0, acc = 0;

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
                        draw_all(&fb, active, vy);
                        fprintf(stderr, ">> view: %s (code=%#x)\n",
                                btns[onbtn].name, btns[onbtn].code);
                    } else if (active == B_REARZOOM) {         /* start pan drag */
                        dragging = 1; last_fx = fx; acc = 0;
                    }
                } else if (dragging) {                         /* pan drag move */
                    acc += (fx - last_fx); last_fx = fx;
                    while (acc >= PAN_PX_PER_STEP || acc <= -PAN_PX_PER_STEP) {
                        int dir = acc > 0 ? 1 : -1;
                        acc -= dir * PAN_PX_PER_STEP;
                        int nv = vy + dir * PAN_DIR;
                        if (nv < PAN_MIN) nv = PAN_MIN;
                        if (nv > PAN_MAX) nv = PAN_MAX;
                        if (nv == vy) continue;                /* clamped: stop */
                        vy = nv;
                        char buf[16];
                        int n = snprintf(buf, sizeof buf, "%d", vy);
                        cardv_send(CARDV_PAN_Y, buf, n);
                        draw_pan(&fb, vy, 1); fb_flush(&fb);
                        fprintf(stderr, ">> pan y=%d (0xa1e)\n", vy);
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

/* main.c — own dash-cam UI: view switching, rear-zoom vertical pan, record /
 * photo / lock controls, and automatic reverse detection — all over cardv IPC.
 *
 * fb is 480x1920 portrait = a landscape screen. Buttons sit on two rows along
 * one short edge; live video shows through the transparent area (fb_x < 300).
 *
 *   View row  (fb_x 400..475): front 0xa02 | both 0xa01 | rear-full 0xa1f | rear-zoom 0xa03
 *   Action row(fb_x 305..380): REC 0x301/0x302 | photo 0x401 | lock 0x601
 *
 * Vertical pan (rear-zoom selected, OR while reversing) mirrors
 * eview_stream_media::onMouseMove -> app_pip_tpmoveY: send 0xa1e "%d" = relative
 * pixel delta, 5px deadzone. cardv keeps the absolute crop and applies the delta.
 *
 * Reverse: GPIO47 is the reverse-light line (active-low); cardv switches the
 * camera itself. We read the same node (debounced) only to enable pan and to
 * reflect the state. During reverse the user can still tap rear-full / rear-zoom
 * to choose full vs zoomed, and drag to adjust Y in zoom.
 *
 * Ctrl-C exits.
 */
#include "fb.h"
#include "bl.h"
#include "input.h"
#include "cardv.h"
#include "gpio.h"
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

static volatile int g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

#define CLR_CYAN   ARGB(255,0,200,200)
#define CLR_YELLOW ARGB(255,255,215,0)
#define CLR_GREY   ARGB(255,110,110,110)
#define CLR_PURPLE ARGB(255,170,80,220)

enum btn_kind { K_VIEW, K_ACTION, K_TOGGLE };

typedef struct {
    int x, y, w, h;
    int code, code_off;      /* code_off: K_TOGGLE off-code */
    uint32_t col, col_on;    /* col_on: K_TOGGLE on-colour */
    enum btn_kind kind;
    int zoom;                /* K_VIEW: 1 if this view supports vertical pan */
    int state;               /* K_TOGGLE runtime on/off */
    const char *name;
} btn_t;

enum { B_FRONT, B_BOTH, B_RFULL, B_RZOOM, B_REC, B_PHOTO, B_LOCK, NBTN };

static btn_t btns[NBTN] = {
    /* view row (fb_x 400..475) — zoom=1 everywhere for now to probe which
     * views cardv actually pans via 0xa1e (front uses Foffset; may be rear-only) */
    { 400,   20, 75, 440, CARDV_VIEW_2,  0, CLR_BLUE,   0,       K_VIEW,   1, 0, "front"     },
    { 400,  490, 75, 440, CARDV_VIEW_1,  0, CLR_GREEN,  0,       K_VIEW,   1, 0, "both"      },
    { 400,  960, 75, 440, CARDV_VIEW_1F, 0, CLR_PURPLE, 0,       K_VIEW,   1, 0, "rear-full" },
    { 400, 1430, 75, 440, CARDV_VIEW_3,  0, CLR_RED,    0,       K_VIEW,   1, 0, "rear-zoom" },
    /* action row (fb_x 305..380) */
    { 305,   20, 75, 600, CARDV_REC_ON, CARDV_REC_OFF, CLR_GREY, CLR_RED, K_TOGGLE, 0, 0, "REC"   },
    { 305,  660, 75, 600, CARDV_CAPTURE, 0, CLR_CYAN,   0,       K_ACTION, 0, 0, "photo" },
    { 305, 1300, 75, 600, CARDV_LOCK,    0, CLR_YELLOW, 0,       K_ACTION, 0, 0, "lock"  },
};

#define PAN_DEADZONE 5
#define PAN_DIR      (-1)
#define REV_DEBOUNCE 3        /* consistent gpio reads before a state change */

static uint32_t btn_colour(const btn_t *b) {
    if (b->kind == K_TOGGLE) return b->state ? b->col_on : b->col;
    return b->col;
}

static void draw_btn(fb_t *fb, const btn_t *b, int active_view, int reversing) {
    int hl = (b->kind == K_VIEW && b == &btns[active_view]);
    fb_fill_rect(fb, b->x, b->y, b->w, b->h, btn_colour(b));
    if (hl) {
        int t = 6;
        fb_fill_rect(fb, b->x, b->y, b->w, t, CLR_WHITE);
        fb_fill_rect(fb, b->x, b->y + b->h - t, b->w, t, CLR_WHITE);
        fb_fill_rect(fb, b->x, b->y, t, b->h, CLR_WHITE);
        fb_fill_rect(fb, b->x + b->w - t, b->y, t, b->h, CLR_WHITE);
    }
    (void)reversing;
}

/* small REVERSE banner strip near the edge while reversing */
static void draw_rev(fb_t *fb, int reversing) {
    fb_fill_rect(fb, 300, 0, 4, fb->h, reversing ? CLR_YELLOW : CLR_TRANSPARENT);
}

static void draw_all(fb_t *fb, int active_view, int reversing) {
    fb_clear(fb, CLR_TRANSPARENT);
    for (int i = 0; i < NBTN; i++) draw_btn(fb, &btns[i], active_view, reversing);
    draw_rev(fb, reversing);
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
    int gfd = gpio_open_input(GPIO_CARBACK);   /* reverse-light line, active-low */

    int active_view = B_FRONT, reversing = 0, rev_cnt = 0;
    draw_all(&fb, active_view, reversing);
    fprintf(stderr, "own-ui ready: front/both/rear-full/rear-zoom + REC/photo/lock; "
                    "drag to pan in rear-zoom or while reversing.\n");

    touch_t t = { -1, -1, 0 };
    int prev_down = 0, dragging = 0, last_fx = 0;

    while (g_run) {
        bl_keepalive();

        /* debounced reverse detection (does NOT hijack the selected view) */
        int raw = gpio_read(gfd);
        if (raw >= 0) {
            int want = (raw == 0);             /* active-low: 0 => reversing */
            if (want != reversing) {
                if (++rev_cnt >= REV_DEBOUNCE) {
                    reversing = want; rev_cnt = 0;
                    draw_all(&fb, active_view, reversing);
                    fprintf(stderr, ">> reverse %s\n", reversing ? "ENGAGED" : "released");
                }
            } else rev_cnt = 0;
        }

        if (tfd >= 0 && touch_poll(tfd, &t)) {
            if (t.down && t.x >= 0 && t.y >= 0) {
                int fx, fy; touch_to_fb(&t, fb.w, fb.h, &fx, &fy);
                if (!prev_down) {                              /* press edge */
                    int hit = -1;
                    for (int i = 0; i < NBTN; i++)
                        if (in_btn(&btns[i], fx, fy)) { hit = i; break; }
                    if (hit >= 0) {
                        btn_t *b = &btns[hit];
                        dragging = 0;
                        if (b->kind == K_TOGGLE) {
                            b->state = !b->state;
                            cardv_send(b->state ? b->code : b->code_off, NULL, 0);
                            fprintf(stderr, ">> %s %s (code=%#x)\n", b->name,
                                    b->state ? "ON" : "OFF",
                                    b->state ? b->code : b->code_off);
                        } else {
                            cardv_send(b->code, NULL, 0);
                            if (b->kind == K_VIEW) active_view = hit;
                            fprintf(stderr, ">> %s (code=%#x)\n", b->name, b->code);
                        }
                        draw_all(&fb, active_view, reversing);
                    } else if (btns[active_view].zoom || reversing) {   /* begin pan */
                        dragging = 1; last_fx = fx;
                    }
                } else if (dragging) {                         /* pan move */
                    int dy = fx - last_fx;
                    if (dy > PAN_DEADZONE || dy < -PAN_DEADZONE) {
                        last_fx = fx;
                        int d = dy * PAN_DIR;
                        char buf[16];
                        int n = snprintf(buf, sizeof buf, "%d", d);
                        cardv_send(CARDV_PAN_Y, buf, n);
                        fprintf(stderr, ">> pan dy=%d (0xa1e) view=%s rev=%d\n",
                                d, btns[active_view].name, reversing);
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
    gpio_close(gfd); touch_close(tfd); fb_close(&fb);
    fprintf(stderr, "own-ui exit.\n");
    return 0;
}

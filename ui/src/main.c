/* main.c — own dash-cam UI: view switching, rear-zoom vertical pan, and
 * record / photo / lock / reverse controls, all driving cardv over SysV IPC.
 *
 * Two button rows along the short fb edge (fb is 480x1920 portrait = landscape
 * screen). Live video shows through the transparent area beneath fb_x < 300.
 *
 *   View row  (fb_x 400..475): front 0xa02 | both 0xa01 | rear-zoom 0xa03
 *   Action row(fb_x 305..380): reverse 0xa04 | REC 0x301/0x302 | photo 0x401 | lock 0x601
 *
 * Vertical pan (rear-zoom or reverse active) mirrors eview_stream_media::
 * onMouseMove -> app_pip_tpmoveY: send 0xa1e "%d" = relative pixel delta,
 * 5px deadzone, reference updated only on send.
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

/* extra colours */
#define CLR_ORANGE ARGB(255,255,150,0)
#define CLR_CYAN   ARGB(255,0,200,200)
#define CLR_YELLOW ARGB(255,255,215,0)
#define CLR_GREY   ARGB(255,110,110,110)

enum btn_kind { K_VIEW, K_ACTION, K_TOGGLE };

typedef struct {
    int x, y, w, h;
    int code, code_off;      /* code_off used by K_TOGGLE when turning off */
    uint32_t col, col_on;    /* col_on used by K_TOGGLE when state=1 */
    enum btn_kind kind;
    int zoom;                /* K_VIEW: 1 if this view allows vertical pan */
    int state;              /* K_TOGGLE runtime on/off */
    const char *name;
} btn_t;

enum { B_FRONT, B_BOTH, B_REARZOOM, B_REVERSE, B_REC, B_PHOTO, B_LOCK, NBTN };

static btn_t btns[NBTN] = {
    /* view row (fb_x 400..475) */
    { 400,   20, 75, 600, CARDV_VIEW_2, 0, CLR_BLUE,  0, K_VIEW,   0, 0, "front"     },
    { 400,  660, 75, 600, CARDV_VIEW_1, 0, CLR_GREEN, 0, K_VIEW,   0, 0, "both"      },
    { 400, 1300, 75, 600, CARDV_VIEW_3, 0, CLR_RED,   0, K_VIEW,   1, 0, "rear-zoom" },
    /* action row (fb_x 305..380) */
    { 305,   20, 75, 440, CARDV_REVERSE, 0, CLR_ORANGE, 0, K_VIEW,  1, 0, "reverse" },
    { 305,  490, 75, 440, CARDV_REC_ON, CARDV_REC_OFF, CLR_GREY, CLR_RED, K_TOGGLE, 0, 0, "REC" },
    { 305,  960, 75, 440, CARDV_CAPTURE, 0, CLR_CYAN,  0, K_ACTION, 0, 0, "photo" },
    { 305, 1430, 75, 440, CARDV_LOCK,   0, CLR_YELLOW, 0, K_ACTION, 0, 0, "lock"  },
};

#define PAN_DEADZONE 5
#define PAN_DIR      (-1)

static uint32_t btn_colour(const btn_t *b) {
    if (b->kind == K_TOGGLE) return b->state ? b->col_on : b->col;
    return b->col;
}

static void draw_btn(fb_t *fb, const btn_t *b, int active_view) {
    int hl = (b->kind == K_VIEW && b == &btns[active_view]);
    fb_fill_rect(fb, b->x, b->y, b->w, b->h, btn_colour(b));
    if (hl) {
        int t = 6;
        fb_fill_rect(fb, b->x, b->y, b->w, t, CLR_WHITE);
        fb_fill_rect(fb, b->x, b->y + b->h - t, b->w, t, CLR_WHITE);
        fb_fill_rect(fb, b->x, b->y, t, b->h, CLR_WHITE);
        fb_fill_rect(fb, b->x + b->w - t, b->y, t, b->h, CLR_WHITE);
    }
}

static void draw_all(fb_t *fb, int active_view) {
    fb_clear(fb, CLR_TRANSPARENT);
    for (int i = 0; i < NBTN; i++) draw_btn(fb, &btns[i], active_view);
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

    int active_view = B_FRONT;
    draw_all(&fb, active_view);
    fprintf(stderr, "own-ui ready: view row + reverse/REC/photo/lock; drag to pan in zoom.\n");

    touch_t t = { -1, -1, 0 };
    int prev_down = 0, dragging = 0, last_fx = 0;
    int rev_prev = 1, saved_view = B_FRONT;    /* auto-reverse edge state */

    while (g_run) {
        bl_keepalive();

        /* auto reverse: GPIO47 low = reversing. cardv already switches the
         * camera; we just mirror the state so pan works and the UI reflects it. */
        int rev = gpio_read(gfd);
        if (rev == 0 && rev_prev != 0) {               /* engaged */
            saved_view = active_view;
            active_view = B_REVERSE;
            draw_all(&fb, active_view);
            fprintf(stderr, ">> reverse ENGAGED (gpio%d low)\n", GPIO_CARBACK);
        } else if (rev == 1 && rev_prev == 0) {        /* released */
            active_view = saved_view;
            draw_all(&fb, active_view);
            fprintf(stderr, ">> reverse released\n");
        }
        if (rev >= 0) rev_prev = rev;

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
                        draw_all(&fb, active_view);
                    } else if (btns[active_view].zoom) {       /* begin pan */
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
    gpio_close(gfd); touch_close(tfd); fb_close(&fb);
    fprintf(stderr, "own-ui exit.\n");
    return 0;
}

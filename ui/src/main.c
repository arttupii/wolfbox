/* main.c — WOLFBOX G850 Pro own UI.
 *
 * Landscape screen drawn via canvas (screen->rotated-fb). A bottom icon toolbar
 * (record / view / snapshot / lock / mic / brightness / settings) over the live
 * video, a top record+reverse indicator, camera-view cycling, and vertical pan.
 *
 * Pan, reproducing eview_stream_media::onMouseMove -> app_pip_tpmoveY:
 *   - rear-zoom selected, or reversing: continuous 0xa1e "%d" delta (carback/zoom).
 *   - front / both / rear-full: the non-zoom %3 path -> 0xa1c / 0xa1d (3 presets).
 *     (Front's crop is Camera.Menu.Foffset; probing whether these move it live.)
 *
 * Reverse auto-detected on GPIO47 (active-low), same node cardv polls.
 * Ctrl-C exits.
 */
#include "fb.h"
#include "canvas.h"
#include "icons.h"
#include "bl.h"
#include "input.h"
#include "cardv.h"
#include "gpio.h"
#include "config.h"
#include "store.h"
#include <stdio.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>

static volatile int g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

#define CLR_BAR    ARGB(255,22,22,28)
#define CLR_ORANGE ARGB(255,255,150,0)
#define CLR_DIM    ARGB(255,210,210,215)
#define CLR_PURPLE ARGB(255,170,90,230)
#define CLR_YELLOW ARGB(255,255,215,0)

/* camera views cycled by the view button */
typedef struct { int code, cont; uint32_t dot; const char *name; } view_t;
static view_t views[] = {
    { CARDV_VIEW_2,  0, CLR_BLUE,   "front"     }, /* 0xa02 */
    { CARDV_VIEW_1,  0, CLR_GREEN,  "both"      }, /* 0xa01 */
    { CARDV_VIEW_1F, 0, CLR_PURPLE, "rear-full" }, /* 0xa1f */
    { CARDV_VIEW_3,  1, CLR_RED,    "rear-zoom" }, /* 0xa03, continuous pan */
};
#define NVIEW ((int)(sizeof(views)/sizeof(views[0])))
enum { B_FRONT, B_BOTH, B_RFULL, B_RZOOM };   /* view indices */

/* toolbar buttons */
enum { T_REC, T_VIEW, T_SNAP, T_LOCK, T_MIC, T_BRIGHT, T_SET, NT };
static const int t_icon[NT] = { IC_RECORD, IC_VIEW, IC_SNAP, IC_LOCK, IC_MIC, IC_BRIGHT, IC_SETTINGS };

#define PAN_DEADZONE 5
#define PAN_DIR      (-1)
#define REV_DEBOUNCE 3

static int SW, SH, TB_TOP, CELLW;

static int cell_cx(int i) { return CELLW / 2 + i * CELLW; }

static void draw_ui(canvas_t *c, int view, int rec_on, int mic_on,
                    int pressed, int reversing) {
    fb_clear(c->fb, CLR_TRANSPARENT);

    /* bottom toolbar bar */
    cv_rect(c, 0, TB_TOP, SW, SH - TB_TOP, CLR_BAR);

    int cy = TB_TOP + (SH - TB_TOP) / 2, s = 28;
    for (int i = 0; i < NT; i++) {
        uint32_t col = CLR_DIM;
        int active = (i == T_REC && rec_on);
        if (i == T_REC && rec_on) col = CLR_RED;
        if (i == T_MIC && !mic_on) col = ARGB(255,120,120,120);
        icon_draw(c, t_icon[i], cell_cx(i), cy, s, col, active);
        if (i == pressed)                         /* orange highlight underline */
            cv_rect(c, cell_cx(i) - s, SH - 6, 2 * s, 6, CLR_ORANGE);
    }
    /* current-view colour dot above the view icon */
    cv_disc(c, cell_cx(T_VIEW), TB_TOP - 14, 7, views[view].dot);

    /* top-left record indicator */
    if (rec_on) cv_disc(c, 40, 34, 12, CLR_RED);
    /* top-right reverse indicator */
    if (reversing) icon_draw(c, IC_REAR, SW - 48, 40, 26, CLR_YELLOW, 0);

    fb_flush(c->fb);
}

int main(void) {
    signal(SIGINT, on_sig); signal(SIGTERM, on_sig); signal(SIGHUP, on_sig);

    fb_t fb;
    if (fb_open(&fb, "/dev/fb0") != 0) return 1;
    canvas_t c; cv_init(&c, &fb);
    SW = c.sw; SH = c.sh; TB_TOP = SH - 92; CELLW = SW / NT;

    bl_init();
    int tfd = touch_open(NULL);
    cardv_open();
    int gfd = gpio_open_input(GPIO_CARBACK);

    store_load();                                    /* our own settings file */
    int pressed = -1;
    int view   = store_get_int("view", 0);           /* restore selections */
    int rec_on = store_get_int("recording", 0);
    int mic_on = store_get_int("mic", 1);
    if (view < 0 || view >= NVIEW) view = 0;
    int reversing = 0, rev_cnt = 0;

    bl_set_pct(store_get_int("brightness", 100));    /* restore brightness */
    config_set_int("SoundRecord", mic_on);           /* make cardv match our mic state */
    cardv_send(views[view].code, NULL, 0);
    cardv_send(rec_on ? CARDV_REC_ON : CARDV_REC_OFF, NULL, 0);
    draw_ui(&c, view, rec_on, mic_on, pressed, reversing);
    fprintf(stderr, "own-ui: toolbar ready (%dx%d), view=%s rec=%d mic=%d\n",
            SW, SH, views[view].name, rec_on, mic_on);

    touch_t t = { -1, -1, 0 };
    int prev_down = 0, dragging = 0, last_fx = 0;

    while (g_run) {
        bl_keepalive();

        int raw = gpio_read(gfd);                 /* debounced reverse */
        if (raw >= 0) {
            int want = (raw == 0);
            if (want != reversing) {
                if (++rev_cnt >= REV_DEBOUNCE) {
                    reversing = want; rev_cnt = 0;
                    draw_ui(&c, view, rec_on, mic_on, pressed, reversing);
                    fprintf(stderr, ">> reverse %s\n", reversing ? "ENGAGED" : "released");
                }
            } else rev_cnt = 0;
        }

        if (tfd >= 0 && touch_poll(tfd, &t)) {
            if (t.down && t.x >= 0 && t.y >= 0) {
                int fx, fy; touch_to_fb(&t, fb.w, fb.h, &fx, &fy);
                int sx, sy; cv_inv(&c, fx, fy, &sx, &sy);
                if (!prev_down) {                          /* press edge */
                    if (sy >= TB_TOP) {                    /* toolbar */
                        int i = sx / CELLW; if (i >= NT) i = NT - 1; if (i < 0) i = 0;
                        dragging = 0; pressed = i;
                        switch (i) {
                        case T_REC:
                            rec_on = !rec_on;
                            cardv_send(rec_on ? CARDV_REC_ON : CARDV_REC_OFF, NULL, 0);
                            store_set_int("recording", rec_on);
                            fprintf(stderr, ">> REC %s\n", rec_on ? "ON" : "OFF"); break;
                        case T_VIEW:
                            view = (view + 1) % NVIEW;
                            cardv_send(views[view].code, NULL, 0);
                            store_set_int("view", view);
                            fprintf(stderr, ">> view: %s (%#x)\n", views[view].name, views[view].code); break;
                        case T_SNAP:
                            cardv_send(CARDV_CAPTURE, NULL, 0);
                            fprintf(stderr, ">> snapshot (0x401)\n"); break;
                        case T_LOCK:
                            cardv_send(CARDV_LOCK, NULL, 0);
                            fprintf(stderr, ">> lock (0x601)\n"); break;
                        case T_MIC:
                            mic_on = !mic_on;
                            store_set_int("mic", mic_on);        /* our file = source of truth */
                            config_set_int("SoundRecord", mic_on);/* + make cardv record audio */
                            fprintf(stderr, ">> mic %s\n", mic_on ? "ON" : "OFF"); break;
                        case T_BRIGHT: {
                            int p = bl_cycle();
                            if (p >= 0) store_set_int("brightness", p);
                            fprintf(stderr, ">> brightness %d%%\n", p); break; }
                        case T_SET:
                            fprintf(stderr, ">> settings (todo)\n"); break;
                        }
                        draw_ui(&c, view, rec_on, mic_on, pressed, reversing);
                    } else {                               /* video area -> pan */
                        dragging = 1; last_fx = fx;
                    }
                } else if (dragging) {                     /* vertical drag */
                    int dy = fx - last_fx;
                    if (dy > PAN_DEADZONE || dy < -PAN_DEADZONE) {
                        last_fx = fx;
                        int d = dy * PAN_DIR;
                        char buf[16]; int n = snprintf(buf, sizeof buf, "%d", d);
                        if (views[view].cont || reversing) {   /* rear-zoom pan */
                            cardv_send(CARDV_PAN_Y, buf, n);   /* 0xa1e: signed delta */
                            fprintf(stderr, ">> pan dy=%d (0xa1e) %s\n", d, views[view].name);
                        } else if (view == B_FRONT) {          /* front vertical */
                            /* direction is the CODE (0xa1c up / 0xa1d down); cardv
                             * wants the MAGNITUDE as the ascii payload, not a signed
                             * delta (stock sends the same value for both codes). */
                            int mag = d < 0 ? -d : d;
                            int code = (d >= 0) ? CARDV_FY_UP : CARDV_FY_DN;
                            char mb[16]; int mn = snprintf(mb, sizeof mb, "%d", mag);
                            cardv_send(code, mb, mn);
                            fprintf(stderr, ">> front-Y %s mag=%d (%#x)\n",
                                    d >= 0 ? "up" : "down", mag, code);
                        }
                        /* both / rear-full: no vertical adjust */
                    }
                }
                prev_down = 1;
            } else { prev_down = 0; dragging = 0; }
        }
        usleep(16000);
    }

    fb_clear(&fb, CLR_TRANSPARENT); fb_flush(&fb);
    gpio_close(gfd); touch_close(tfd); fb_close(&fb);
    fprintf(stderr, "own-ui exit.\n");
    return 0;
}

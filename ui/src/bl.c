#include "bl.h"
#include <stdio.h>
#include <stdlib.h>

#define P_EN   "/sys/class/pwm/pwmchip0/pwm3/enable"
#define P_DUTY "/sys/class/pwm/pwmchip0/pwm3/duty_cycle"
#define P_PER  "/sys/class/pwm/pwmchip0/pwm3/period"

/* NOTE: this panel's backlight PWM is INVERTED — a low duty_cycle is bright,
 * a duty near the period is dark. So brightness% = (period - duty)/period. */

static long g_duty = 0;    /* the duty we want asserted (our chosen brightness) */
static long g_period = 0;
static int  g_have = 0;

static long rdl(const char *p) {
    FILE *f = fopen(p, "r");
    if (!f) return -1;
    long v = -1;
    if (fscanf(f, "%ld", &v) != 1) v = -1;
    fclose(f);
    return v;
}
static void wrl(const char *p, long v) {
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "%ld", v);
    fclose(f);
}

/* brightness percent (0..100) for a raw duty, given the period (inverted) */
static int duty_to_pct(long duty) {
    if (g_period <= 0) return -1;
    long b = g_period - duty;
    if (b < 0) b = 0;
    return (int)(b * 100 / g_period);
}
#define BL_MIN_PCT 30   /* never dim below this — must stay clearly visible */

static long pct_to_duty(int pct) {
    if (pct < BL_MIN_PCT) pct = BL_MIN_PCT;   /* floor: never blank the screen */
    if (pct > 100) pct = 100;
    return g_period * (100 - pct) / 100;
}

void bl_init(void) {
    long en = rdl(P_EN);
    if (en < 0) { fprintf(stderr, "backlight: PWM node not found (%s)\n", P_EN); return; }
    g_have = 1;
    long d = rdl(P_DUTY), per = rdl(P_PER);
    g_period = per > 0 ? per : 50000;
    if (d >= 0)       g_duty = d;              /* keep current (stock) brightness */
    else              g_duty = pct_to_duty(90);/* fallback: bright */
    fprintf(stderr, "backlight: pwm3 enable=%ld duty=%ld period=%ld -> %d%% (inverted)\n",
            en, d, per, duty_to_pct(g_duty));
}

void bl_keepalive(void) {
    if (!g_have) return;
    /* idle timer may blank by disabling the channel or driving duty to the
     * dark end; re-assert our desired state either way. */
    if (rdl(P_EN) == 0)      wrl(P_EN, 1);
    if (rdl(P_DUTY) != g_duty) wrl(P_DUTY, g_duty);
}

/* brightness levels (ping-pong across these on the one button) */
static const int BL_LVL[] = { 100, 75, 50, 30 };   /* all clearly visible */
enum { BL_N = (int)(sizeof(BL_LVL) / sizeof(BL_LVL[0])) };
static int bl_i = 0, bl_dir = 1;

/* step brightness up and down through visible levels (ping-pong on one button);
 * returns the new percent. Levels stay >= BL_MIN_PCT so the screen never blanks. */
int bl_cycle(void) {
    if (!g_have || g_period <= 0) return -1;
    bl_i += bl_dir;
    if (bl_i >= BL_N - 1) { bl_i = BL_N - 1; bl_dir = -1; }   /* bounce at dimmest */
    else if (bl_i <= 0)   { bl_i = 0;        bl_dir =  1; }   /* bounce at brightest */
    g_duty = pct_to_duty(BL_LVL[bl_i]);
    wrl(P_DUTY, g_duty);
    wrl(P_EN, 1);
    return BL_LVL[bl_i];
}

/* set a specific brightness % (e.g. restore a saved level); snaps the ping-pong
 * index to the nearest level so the next press continues sensibly. */
int bl_set_pct(int pct) {
    if (!g_have || g_period <= 0) return -1;
    int best = 0, bd = 1000;
    for (int k = 0; k < BL_N; k++) {
        int d = BL_LVL[k] > pct ? BL_LVL[k] - pct : pct - BL_LVL[k];
        if (d < bd) { bd = d; best = k; }
    }
    bl_i = best; bl_dir = (bl_i >= BL_N - 1) ? -1 : 1;
    g_duty = pct_to_duty(BL_LVL[bl_i]);
    wrl(P_DUTY, g_duty);
    wrl(P_EN, 1);
    return BL_LVL[bl_i];
}

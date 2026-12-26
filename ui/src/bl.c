#include "bl.h"
#include <stdio.h>

#define P_EN   "/sys/class/pwm/pwmchip0/pwm3/enable"
#define P_DUTY "/sys/class/pwm/pwmchip0/pwm3/duty_cycle"
#define P_PER  "/sys/class/pwm/pwmchip0/pwm3/period"

/* Backlight PWM behaviour on this panel (measured on-device):
 *   duty = 0            -> OFF   (driver treats 0 as "no output")
 *   duty = period       -> dark / off (dark end)
 *   duty small-positive  -> BRIGHTEST, brightness falls as duty rises
 * So the lit range is strictly between the two extremes. We drive only known-lit
 * duty fractions and NEVER 0 or period, so brightness can't blank the screen. */

/* duty as % of period. Lower = brighter. All within the confirmed lit band. */
static const int DUTYP[] = { 5, 25, 50, 70 };    /* -> ~95/75/50/30% brightness */
enum { BL_N = (int)(sizeof(DUTYP) / sizeof(DUTYP[0])) };

static long g_period = 0;
static long g_duty = 0;    /* duty we want asserted */
static int  g_have = 0;
static int  bl_i = 0, bl_dir = 1;

static long rdl(const char *p) {
    FILE *f = fopen(p, "r");
    if (!f) return -1;
    long v = -1; if (fscanf(f, "%ld", &v) != 1) v = -1; fclose(f); return v;
}
static void wrl(const char *p, long v) {
    FILE *f = fopen(p, "w");
    if (!f) return; fprintf(f, "%ld", v); fclose(f);
}

static long duty_for(int idx) {              /* clamp to a safe non-zero band */
    long d = g_period * DUTYP[idx] / 100;
    if (d < 1) d = 1;                        /* never 0 -> never OFF */
    if (d > g_period - 1) d = g_period - 1;  /* never full period -> never dark */
    return d;
}
static int brightness_pct(int idx) { return 100 - DUTYP[idx]; }

void bl_init(void) {
    long en = rdl(P_EN);
    if (en < 0) { fprintf(stderr, "backlight: PWM node not found (%s)\n", P_EN); return; }
    g_have = 1;
    long d = rdl(P_DUTY), per = rdl(P_PER);
    g_period = per > 0 ? per : 50000;
    g_duty = (d > 0) ? d : duty_for(0);      /* keep stock brightness for now */
    fprintf(stderr, "backlight: pwm3 enable=%ld duty=%ld period=%ld (lit band, 0=off)\n",
            en, d, per);
}

void bl_keepalive(void) {
    if (!g_have) return;
    if (rdl(P_EN) == 0)        wrl(P_EN, 1);
    if (rdl(P_DUTY) != g_duty) wrl(P_DUTY, g_duty);
}

static int apply(int idx) {
    bl_i = idx;
    g_duty = duty_for(idx);
    wrl(P_DUTY, g_duty);
    wrl(P_EN, 1);
    return brightness_pct(idx);
}

/* step brightness up and down (ping-pong on the one button). */
int bl_cycle(void) {
    if (!g_have || g_period <= 0) return -1;
    bl_i += bl_dir;
    if (bl_i >= BL_N - 1) { bl_i = BL_N - 1; bl_dir = -1; }   /* bounce at dimmest */
    else if (bl_i <= 0)   { bl_i = 0;        bl_dir =  1; }   /* bounce at brightest */
    return apply(bl_i);
}

/* set a specific brightness % (restore saved); snaps to the nearest level. */
int bl_set_pct(int pct) {
    if (!g_have || g_period <= 0) return -1;
    int best = 0, bd = 1000;
    for (int k = 0; k < BL_N; k++) {
        int b = brightness_pct(k);
        int d = b > pct ? b - pct : pct - b;
        if (d < bd) { bd = d; best = k; }
    }
    bl_dir = (best >= BL_N - 1) ? -1 : 1;
    return apply(best);
}

#include "bl.h"
#include <stdio.h>

#define P_EN   "/sys/class/pwm/pwmchip0/pwm3/enable"
#define P_DUTY "/sys/class/pwm/pwmchip0/pwm3/duty_cycle"
#define P_PER  "/sys/class/pwm/pwmchip0/pwm3/period"

static long g_duty = 0;   /* good brightness, snapshotted while screen is on */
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

void bl_init(void) {
    long en = rdl(P_EN);
    if (en < 0) { fprintf(stderr, "backlight: PWM node not found (%s)\n", P_EN); return; }
    g_have = 1;
    long d = rdl(P_DUTY), per = rdl(P_PER);
    g_period = per > 0 ? per : 50000;
    if (d > 0)        g_duty = d;          /* keep current brightness */
    else if (per > 0) g_duty = per * 4 / 5;/* fallback: 80% */
    fprintf(stderr, "backlight: pwm3 enable=%ld duty=%ld period=%ld -> keep duty=%ld\n",
            en, d, per, g_duty);
}

void bl_keepalive(void) {
    if (!g_have) return;
    if (g_duty > 0 && rdl(P_DUTY) == 0) wrl(P_DUTY, g_duty);
    if (rdl(P_EN) == 0)                 wrl(P_EN, 1);
}

/* cycle brightness through a few levels; returns the new percent (0..100) */
int bl_cycle(void) {
    if (!g_have || g_period <= 0) return -1;
    static const int pct[] = { 100, 75, 50, 25 };
    static int i = 0;
    i = (i + 1) % (int)(sizeof(pct) / sizeof(pct[0]));
    g_duty = g_period * pct[i] / 100;
    wrl(P_DUTY, g_duty);
    wrl(P_EN, 1);
    return pct[i];
}

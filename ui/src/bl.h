/* bl.h — keep the LCD backlight on.
 *
 * The panel backlight is a PWM (/sys/class/pwm/pwmchip0/pwm3). cardv runs an
 * idle timer (LcdSaveTime) and turns it off; stock euiapp reset that on activity.
 * Our UI re-asserts the PWM so the screen stays on. Call bl_keepalive() in the
 * main loop. If the PWM node isn't found, these no-op.
 */
#ifndef BL_H
#define BL_H
void bl_init(void);        /* snapshot the current (on) brightness */
void bl_keepalive(void);   /* re-enable the backlight if it was turned off */
int  bl_cycle(void);       /* step brightness through preset levels; returns % or -1 */
int  bl_set_pct(int pct);  /* set a specific brightness % (restore saved); returns % or -1 */
#endif

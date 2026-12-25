/* input.h — touch input from /dev/input/event0 (GT911, evdev). */
#ifndef INPUT_H
#define INPUT_H

typedef struct { int x, y, down; } touch_t;

int  touch_open(const char *path);          /* NULL -> auto-detect; fd or -1 */
int  touch_poll(int fd, touch_t *t);        /* non-blocking; 1 if a SYN committed */
void touch_close(int fd);

/* map a raw touch point to fb pixels. The panel is landscape but the fb is
 * 480x1920 portrait, so this rotates 90°: fb_x from touch Y, fb_y from touch X,
 * scaled by the axis ranges read via EVIOCGABS. */
void touch_to_fb(const touch_t *t, int fbw, int fbh, int *fx, int *fy);

#endif

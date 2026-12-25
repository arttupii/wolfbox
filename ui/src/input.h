/* input.h — touch input from /dev/input/event0 (GT911, evdev). */
#ifndef INPUT_H
#define INPUT_H

typedef struct { int x, y, down; } touch_t;

int  touch_open(const char *path);          /* NULL -> /dev/input/event0; fd or -1 */
int  touch_poll(int fd, touch_t *t);        /* non-blocking; 1 if a SYN committed */
void touch_close(int fd);

#endif

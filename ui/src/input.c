#include "input.h"
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/ioctl.h>
#include <linux/input.h>

int touch_open(const char *path) {
    int fd = open(path ? path : "/dev/input/event0", O_RDONLY | O_NONBLOCK);
    if (fd < 0) { perror("open touch"); return -1; }
    char name[64] = "?";
    ioctl(fd, EVIOCGNAME(sizeof name), name);
    fprintf(stderr, "touch: %s = \"%s\"\n", path ? path : "/dev/input/event0", name);
    return fd;
}

void touch_close(int fd) { if (fd >= 0) close(fd); }

/* Accumulate ABS/BTN events, commit the point on SYN_REPORT.
 * Handles both single-touch (ABS_X/Y + BTN_TOUCH) and type-B MT
 * (ABS_MT_POSITION_X/Y + ABS_MT_TRACKING_ID). Logs the first events raw so we
 * can calibrate axis ranges/orientation. */
int touch_poll(int fd, touch_t *t) {
    static int cx = -1, cy = -1, cdown = 0;
    static int dbg = 0;
    struct input_event ev;
    int updated = 0;

    while (read(fd, &ev, sizeof ev) == (int)sizeof ev) {
        if (dbg < 80 && ev.type != EV_SYN) {
            fprintf(stderr, "ev type=%u code=%u val=%d\n", ev.type, ev.code, ev.value);
            dbg++;
        }
        if (ev.type == EV_ABS) {
            switch (ev.code) {
                case ABS_X: case ABS_MT_POSITION_X: cx = ev.value; break;
                case ABS_Y: case ABS_MT_POSITION_Y: cy = ev.value; break;
                case ABS_MT_TRACKING_ID: cdown = (ev.value >= 0); break;
            }
        } else if (ev.type == EV_KEY && ev.code == BTN_TOUCH) {
            cdown = ev.value;
        } else if (ev.type == EV_SYN && ev.code == SYN_REPORT) {
            t->x = cx; t->y = cy; t->down = cdown; updated = 1;
        }
    }
    return updated;
}

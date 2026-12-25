#include "input.h"
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/ioctl.h>
#include <linux/input.h>

/* raw touch axis ranges (defaults until EVIOCGABS overrides) */
static int tx_min = 0, tx_max = 1920, ty_min = 0, ty_max = 480;

static void read_ranges(int fd) {
    struct input_absinfo ai;
    if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ai) == 0 && ai.maximum > ai.minimum) {
        tx_min = ai.minimum; tx_max = ai.maximum;
    } else if (ioctl(fd, EVIOCGABS(ABS_X), &ai) == 0 && ai.maximum > ai.minimum) {
        tx_min = ai.minimum; tx_max = ai.maximum;
    }
    if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ai) == 0 && ai.maximum > ai.minimum) {
        ty_min = ai.minimum; ty_max = ai.maximum;
    } else if (ioctl(fd, EVIOCGABS(ABS_Y), &ai) == 0 && ai.maximum > ai.minimum) {
        ty_min = ai.minimum; ty_max = ai.maximum;
    }
    fprintf(stderr, "touch range: X[%d..%d] Y[%d..%d]\n", tx_min, tx_max, ty_min, ty_max);
}

static int open_named(const char *p) {
    int fd = open(p, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return -1;
    char name[128] = "";
    ioctl(fd, EVIOCGNAME(sizeof name), name);
    fprintf(stderr, "touch: %s = \"%s\"\n", p, name);
    read_ranges(fd);
    return fd;
}

/* 90° rotation: fb_x from touch Y, fb_y from touch X */
void touch_to_fb(const touch_t *t, int fbw, int fbh, int *fx, int *fy) {
    long cx = (long)(t->y - ty_min) * (fbw - 1) / (ty_max - ty_min);
    long cy = (long)(t->x - tx_min) * (fbh - 1) / (tx_max - tx_min);
    cx = (fbw - 1) - cx;   /* Y axis is mirrored on this panel */
    if (cx < 0) cx = 0;
    if (cx >= fbw) cx = fbw - 1;
    if (cy < 0) cy = 0;
    if (cy >= fbh) cy = fbh - 1;
    *fx = (int)cx;
    *fy = (int)cy;
}

int touch_open(const char *path) {
    if (path) return open_named(path);
    /* auto-detect the touchscreen (its event node isn't fixed; here it's event2) */
    for (int i = 0; i < 20; i++) {
        char p[32]; snprintf(p, sizeof p, "/dev/input/event%d", i);
        int fd = open(p, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        char name[128] = "";
        ioctl(fd, EVIOCGNAME(sizeof name), name);
        if (strstr(name, "Touch") || strstr(name, "touch") || strstr(name, "Goodix")) {
            fprintf(stderr, "touch: %s = \"%s\"\n", p, name);
            read_ranges(fd);
            return fd;
        }
        close(fd);
    }
    fprintf(stderr, "touch: no touchscreen found, trying /dev/input/event2\n");
    return open_named("/dev/input/event2");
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

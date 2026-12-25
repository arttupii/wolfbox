#include "gpio.h"
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>

static void write_str(const char *path, const char *s) {
    int fd = open(path, O_WRONLY);
    if (fd < 0) return;
    (void)!write(fd, s, strlen(s));
    close(fd);
}

int gpio_open_input(int gpio) {
    char path[64];
    snprintf(path, sizeof path, "/sys/class/gpio/gpio%d/value", gpio);

    int fd = open(path, O_RDONLY);
    if (fd < 0) {                         /* not exported yet — export it */
        char num[8];
        snprintf(num, sizeof num, "%d", gpio);
        write_str("/sys/class/gpio/export", num);
        char dirp[64];
        snprintf(dirp, sizeof dirp, "/sys/class/gpio/gpio%d/direction", gpio);
        write_str(dirp, "in");
        fd = open(path, O_RDONLY);
    }
    if (fd < 0) fprintf(stderr, "gpio%d: cannot open value (%s)\n", gpio, path);
    return fd;
}

int gpio_read(int fd) {
    if (fd < 0) return -1;
    char c = 0;
    if (pread(fd, &c, 1, 0) != 1) return -1;
    return c == '0' ? 0 : 1;
}

void gpio_close(int fd) {
    if (fd >= 0) close(fd);
}

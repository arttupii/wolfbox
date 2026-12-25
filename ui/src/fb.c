#include "fb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>

int fb_open(fb_t *fb, const char *path) {
    memset(fb, 0, sizeof(*fb));
    fb->fd = open(path ? path : "/dev/fb0", O_RDWR);
    if (fb->fd < 0) { perror("open /dev/fb0"); return -1; }

    struct fb_var_screeninfo vi;
    struct fb_fix_screeninfo fi;
    if (ioctl(fb->fd, FBIOGET_VSCREENINFO, &vi) < 0) { perror("VSCREENINFO"); return -1; }
    if (ioctl(fb->fd, FBIOGET_FSCREENINFO, &fi) < 0) { perror("FSCREENINFO"); return -1; }

    fb->w          = vi.xres;
    fb->h          = vi.yres;
    fb->stride_px  = fi.line_length / 2;           /* ARGB1555 = 2 bytes/px */
    fb->size_bytes = fi.line_length * vi.yres;

    if (vi.bits_per_pixel != 16)
        fprintf(stderr, "warning: bpp=%u (expected 16/ARGB1555)\n", vi.bits_per_pixel);

    fb->mem = mmap(NULL, fb->size_bytes, PROT_READ | PROT_WRITE,
                   MAP_SHARED, fb->fd, 0);
    if (fb->mem == MAP_FAILED) { perror("mmap"); fb->mem = NULL; return -1; }

    fprintf(stderr, "fb: %ux%u stride=%upx bpp=%u\n",
            fb->w, fb->h, fb->stride_px, vi.bits_per_pixel);
    return 0;
}

void fb_close(fb_t *fb) {
    if (fb->mem) munmap(fb->mem, fb->size_bytes);
    if (fb->fd >= 0) close(fb->fd);
    fb->mem = NULL; fb->fd = -1;
}

void fb_clear(fb_t *fb, uint16_t color) {
    if (!fb->mem) return;
    uint32_t n = fb->stride_px * fb->h;
    for (uint32_t i = 0; i < n; i++) fb->mem[i] = color;
}

void fb_put(fb_t *fb, int x, int y, uint16_t color) {
    if (!fb->mem || x < 0 || y < 0 || (uint32_t)x >= fb->w || (uint32_t)y >= fb->h) return;
    fb->mem[(uint32_t)y * fb->stride_px + (uint32_t)x] = color;
}

void fb_fill_rect(fb_t *fb, int x, int y, int w, int h, uint16_t color) {
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            fb_put(fb, xx, yy, color);
}

void fb_hline(fb_t *fb, int x0, int x1, int y, int thick, uint16_t color) {
    if (x1 < x0) { int t = x0; x0 = x1; x1 = t; }
    for (int t = 0; t < thick; t++)
        for (int x = x0; x <= x1; x++) fb_put(fb, x, y + t, color);
}

/* simple Bresenham with square thickness */
void fb_line(fb_t *fb, int x0, int y0, int x1, int y1, int thick, uint16_t color) {
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    for (;;) {
        fb_fill_rect(fb, x0, y0, thick, thick, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

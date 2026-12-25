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

    fb->w            = vi.xres;
    fb->h            = vi.yres;
    fb->h_virtual    = vi.yres_virtual ? vi.yres_virtual : vi.yres;
    fb->bypp         = (vi.bits_per_pixel + 7) / 8;
    fb->stride_bytes = fi.line_length;
    fb->size_bytes   = fi.line_length * fb->h_virtual;   /* map all buffers */
    fb->r = (fb_field_t){ vi.red.offset,    vi.red.length    };
    fb->g = (fb_field_t){ vi.green.offset,  vi.green.length  };
    fb->b = (fb_field_t){ vi.blue.offset,   vi.blue.length   };
    fb->a = (fb_field_t){ vi.transp.offset, vi.transp.length };

    fb->mem = mmap(NULL, fb->size_bytes, PROT_READ | PROT_WRITE,
                   MAP_SHARED, fb->fd, 0);
    if (fb->mem == MAP_FAILED) { perror("mmap"); fb->mem = NULL; return -1; }

    fprintf(stderr,
        "fb: %ux%u (virt %u) bpp=%u stride=%uB  R@%u/%u G@%u/%u B@%u/%u A@%u/%u  yoff=%u\n",
        fb->w, fb->h, fb->h_virtual, vi.bits_per_pixel, fb->stride_bytes,
        fb->r.off, fb->r.len, fb->g.off, fb->g.len,
        fb->b.off, fb->b.len, fb->a.off, fb->a.len, vi.yoffset);
    if (fb->a.len == 0)
        fprintf(stderr, "note: no alpha channel -> per-pixel transparency may not work\n");
    return 0;
}

void fb_close(fb_t *fb) {
    if (fb->mem) munmap(fb->mem, fb->size_bytes);
    if (fb->fd >= 0) close(fb->fd);
    fb->mem = NULL; fb->fd = -1;
}

/* present buffer 0: pan to yoffset 0 (needed on double-buffered fbdev) */
void fb_flush(fb_t *fb) {
    struct fb_var_screeninfo vi;
    if (ioctl(fb->fd, FBIOGET_VSCREENINFO, &vi) < 0) return;
    vi.xoffset = 0; vi.yoffset = 0;
    ioctl(fb->fd, FBIOPAN_DISPLAY, &vi);
#ifdef FBIO_WAITFORVSYNC
    { uint32_t z = 0; ioctl(fb->fd, FBIO_WAITFORVSYNC, &z); }
#endif
}

/* pack ARGB8888 -> native pixel using the fb's bitfields */
static inline uint32_t pack(const fb_t *fb, uint32_t argb) {
    uint32_t a = (argb >> 24) & 0xff, r = (argb >> 16) & 0xff,
             g = (argb >> 8)  & 0xff, b =  argb        & 0xff;
    uint32_t v = 0;
    if (fb->r.len) v |= (r >> (8 - fb->r.len)) << fb->r.off;
    if (fb->g.len) v |= (g >> (8 - fb->g.len)) << fb->g.off;
    if (fb->b.len) v |= (b >> (8 - fb->b.len)) << fb->b.off;
    if (fb->a.len) v |= (a >> (8 - fb->a.len)) << fb->a.off;
    return v;
}

void fb_put(fb_t *fb, int x, int y, uint32_t argb) {
    if (!fb->mem || x < 0 || y < 0 || (uint32_t)x >= fb->w || (uint32_t)y >= fb->h) return;
    uint8_t *p = fb->mem + (uint32_t)y * fb->stride_bytes + (uint32_t)x * fb->bypp;
    uint32_t v = pack(fb, argb);
    if (fb->bypp == 4)      *(uint32_t *)p = v;
    else if (fb->bypp == 2) *(uint16_t *)p = (uint16_t)v;
    else                    for (uint32_t i = 0; i < fb->bypp; i++) p[i] = (v >> (8*i)) & 0xff;
}

void fb_clear(fb_t *fb, uint32_t argb) {
    for (uint32_t y = 0; y < fb->h; y++)
        for (uint32_t x = 0; x < fb->w; x++)
            fb_put(fb, (int)x, (int)y, argb);
}

void fb_fill_rect(fb_t *fb, int x, int y, int w, int h, uint32_t argb) {
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++)
            fb_put(fb, xx, yy, argb);
}

void fb_hline(fb_t *fb, int x0, int x1, int y, int thick, uint32_t argb) {
    if (x1 < x0) { int t = x0; x0 = x1; x1 = t; }
    for (int t = 0; t < thick; t++)
        for (int x = x0; x <= x1; x++) fb_put(fb, x, y + t, argb);
}

void fb_line(fb_t *fb, int x0, int y0, int x1, int y1, int thick, uint32_t argb) {
    int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;
    for (;;) {
        fb_fill_rect(fb, x0, y0, thick, thick, argb);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

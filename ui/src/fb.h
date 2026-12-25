/* fb.h — minimal /dev/fb0 framebuffer access for the WOLFBOX G850 Pro UI layer.
 *
 * The device's UI layer is a standard Linux framebuffer (see fbdev.ini):
 *   480 x 1920, ARGB1555 (16-bit), hardware-composited over cardv's video layers.
 * We draw our own pixels here; alpha bit 0 = transparent (video shows through),
 * alpha bit 1 = opaque. No vendor SDK needed for the UI itself.
 */
#ifndef FB_H
#define FB_H
#include <stdint.h>

typedef struct {
    int       fd;
    uint16_t *mem;        /* mmap'd, ARGB1555 pixels */
    uint32_t  w, h;       /* visible resolution (from ioctl) */
    uint32_t  stride_px;  /* line length in pixels */
    uint32_t  size_bytes;
} fb_t;

/* ARGB1555 helpers (A=bit15, R=10..14, G=5..9, B=0..4) */
static inline uint16_t rgb1555(int opaque, int r, int g, int b) {
    return (uint16_t)((opaque ? 0x8000 : 0) |
                      ((r & 0x1f) << 10) | ((g & 0x1f) << 5) | (b & 0x1f));
}
#define CLR_TRANSPARENT 0x0000
#define CLR_WHITE       rgb1555(1,31,31,31)
#define CLR_RED         rgb1555(1,31,0,0)
#define CLR_GREEN       rgb1555(1,0,31,0)

int  fb_open(fb_t *fb, const char *path);   /* path NULL -> "/dev/fb0" */
void fb_close(fb_t *fb);
void fb_clear(fb_t *fb, uint16_t color);
void fb_put(fb_t *fb, int x, int y, uint16_t color);
void fb_fill_rect(fb_t *fb, int x, int y, int w, int h, uint16_t color);
void fb_hline(fb_t *fb, int x0, int x1, int y, int thick, uint16_t color);
void fb_line(fb_t *fb, int x0, int y0, int x1, int y1, int thick, uint16_t color);

#endif

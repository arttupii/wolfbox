/* fb.h — /dev/fb0 access for the WOLFBOX G850 Pro UI layer.
 *
 * The real device framebuffer reports 32 bpp (not the ARGB1555 fbdev.ini claims),
 * so we detect bpp + the RGBA bitfields at runtime and pack colours accordingly.
 * Colours are passed as ARGB8888 (0xAARRGGBB) and converted to the native format.
 * Alpha 0 = transparent (video shows through), 0xFF = opaque.
 */
#ifndef FB_H
#define FB_H
#include <stdint.h>

typedef struct { uint32_t off, len; } fb_field_t;

typedef struct {
    int       fd;
    uint8_t  *mem;
    uint32_t  w, h;            /* visible resolution */
    uint32_t  h_virtual;       /* virtual rows (>h => multi-buffer) */
    uint32_t  bypp;            /* bytes per pixel (2 or 4) */
    uint32_t  stride_bytes;    /* bytes per row */
    uint32_t  size_bytes;      /* mapped size (whole virtual area) */
    uint32_t  draw_ybase;      /* rows added to y when addressing memory (buffer select) */
    fb_field_t r, g, b, a;     /* native channel offsets/lengths */
} fb_t;

/* number of stacked buffers in the virtual area (1 = single-buffered) */
static inline uint32_t fb_nbuf(const fb_t *fb) {
    uint32_t n = fb->h ? fb->h_virtual / fb->h : 1;
    return n < 1 ? 1 : n;
}

/* ARGB8888 colour literals */
#define ARGB(A,R,G,B) ((uint32_t)(((uint32_t)(A)<<24)|((uint32_t)(R)<<16)|((uint32_t)(G)<<8)|(uint32_t)(B)))
#define CLR_TRANSPARENT ARGB(0,0,0,0)
#define CLR_WHITE       ARGB(255,255,255,255)
#define CLR_RED         ARGB(255,255,0,0)
#define CLR_GREEN       ARGB(255,0,255,0)
#define CLR_BLUE        ARGB(255,0,0,255)

int  fb_open(fb_t *fb, const char *path);   /* path NULL -> "/dev/fb0" */
void fb_close(fb_t *fb);
void fb_flush(fb_t *fb);                     /* present buffer 0 (FBIOPAN_DISPLAY) */
void fb_clear(fb_t *fb, uint32_t argb);
void fb_put(fb_t *fb, int x, int y, uint32_t argb);
void fb_fill_rect(fb_t *fb, int x, int y, int w, int h, uint32_t argb);
void fb_hline(fb_t *fb, int x0, int x1, int y, int thick, uint32_t argb);
void fb_line(fb_t *fb, int x0, int y0, int x1, int y1, int thick, uint32_t argb);
void fb_disc(fb_t *fb, int cx, int cy, int r, uint32_t argb);
void fb_ring(fb_t *fb, int cx, int cy, int r, int thick, uint32_t argb);
void fb_fill_tri(fb_t *fb, int x0, int y0, int x1, int y1, int x2, int y2, uint32_t argb);

#endif

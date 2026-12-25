/* canvas.h — draw in landscape SCREEN coordinates; maps to the portrait,
 * 90°-rotated framebuffer so icons/text appear upright.
 *
 * Screen space: sx = 0..SW-1 horizontal (along the mirror's width),
 *               sy = 0..SH-1 vertical (top..bottom). SW = fb->h, SH = fb->w.
 *
 * Transform (validated against the touch mapping): fx = (fbw-1) - sy, fy = sx.
 * Set UI_FLIP at build time to rotate the whole UI 180° if it lands upside down.
 */
#ifndef CANVAS_H
#define CANVAS_H
#include "fb.h"

#ifndef UI_FLIP
#define UI_FLIP 0
#endif

typedef struct { fb_t *fb; int sw, sh; } canvas_t;

void cv_init(canvas_t *c, fb_t *fb);
void cv_pt(const canvas_t *c, int sx, int sy, int *fx, int *fy);   /* screen->fb */
void cv_inv(const canvas_t *c, int fx, int fy, int *sx, int *sy);  /* fb->screen */

void cv_rect(const canvas_t *c, int sx, int sy, int sw, int sh, uint32_t col);
void cv_line(const canvas_t *c, int x0, int y0, int x1, int y1, int th, uint32_t col);
void cv_disc(const canvas_t *c, int cx, int cy, int r, uint32_t col);
void cv_ring(const canvas_t *c, int cx, int cy, int r, int th, uint32_t col);
void cv_tri(const canvas_t *c, int x0, int y0, int x1, int y1, int x2, int y2, uint32_t col);

#endif

#include "canvas.h"

void cv_init(canvas_t *c, fb_t *fb) { c->fb = fb; c->sw = fb->h; c->sh = fb->w; }

void cv_pt(const canvas_t *c, int sx, int sy, int *fx, int *fy) {
#if UI_FLIP
    *fx = sy;
    *fy = (int)c->fb->h - 1 - sx;
#else
    *fx = (int)c->fb->w - 1 - sy;
    *fy = sx;
#endif
}

void cv_inv(const canvas_t *c, int fx, int fy, int *sx, int *sy) {
#if UI_FLIP
    *sx = (int)c->fb->h - 1 - fy;
    *sy = fx;
#else
    *sx = fy;
    *sy = (int)c->fb->w - 1 - fx;
#endif
}

void cv_rect(const canvas_t *c, int sx, int sy, int sw, int sh, uint32_t col) {
    int ax, ay, bx, by;
    cv_pt(c, sx, sy, &ax, &ay);
    cv_pt(c, sx + sw - 1, sy + sh - 1, &bx, &by);
    int x = ax < bx ? ax : bx, y = ay < by ? ay : by;
    int w = (ax > bx ? ax - bx : bx - ax) + 1;
    int h = (ay > by ? ay - by : by - ay) + 1;
    fb_fill_rect(c->fb, x, y, w, h, col);
}

void cv_line(const canvas_t *c, int x0, int y0, int x1, int y1, int th, uint32_t col) {
    int fx0, fy0, fx1, fy1;
    cv_pt(c, x0, y0, &fx0, &fy0);
    cv_pt(c, x1, y1, &fx1, &fy1);
    fb_line(c->fb, fx0, fy0, fx1, fy1, th, col);
}

void cv_disc(const canvas_t *c, int cx, int cy, int r, uint32_t col) {
    int fx, fy; cv_pt(c, cx, cy, &fx, &fy);
    fb_disc(c->fb, fx, fy, r, col);
}

void cv_ring(const canvas_t *c, int cx, int cy, int r, int th, uint32_t col) {
    int fx, fy; cv_pt(c, cx, cy, &fx, &fy);
    fb_ring(c->fb, fx, fy, r, th, col);
}

void cv_tri(const canvas_t *c, int x0, int y0, int x1, int y1, int x2, int y2, uint32_t col) {
    int ax, ay, bx, by, dx, dy;
    cv_pt(c, x0, y0, &ax, &ay);
    cv_pt(c, x1, y1, &bx, &by);
    cv_pt(c, x2, y2, &dx, &dy);
    fb_fill_tri(c->fb, ax, ay, bx, by, dx, dy, col);
}

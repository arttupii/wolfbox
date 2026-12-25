#include "icons.h"
#include <math.h>

/* outline rectangle from 4 lines */
static void box(const canvas_t *c, int x, int y, int w, int h, int th, uint32_t col) {
    cv_line(c, x,     y,     x + w, y,     th, col);
    cv_line(c, x,     y + h, x + w, y + h, th, col);
    cv_line(c, x,     y,     x,     y + h, th, col);
    cv_line(c, x + w, y,     x + w, y + h, th, col);
}

void icon_draw(const canvas_t *c, int icon, int cx, int cy, int s,
               uint32_t col, int active) {
    int t = 3;
    switch (icon) {
    case IC_RECORD:
        if (active) cv_rect(c, cx - s/2, cy - s/2, s, s, col);
        else        cv_disc(c, cx, cy, (s*3)/5, col);
        break;

    case IC_VIEW: {                       /* two opposing arrows */
        int y1 = cy - s/3, y2 = cy + s/3;
        cv_line(c, cx - s, y1, cx + s, y1, t, col);            /* top -> right */
        cv_line(c, cx + s, y1, cx + s - s/2, y1 - s/3, t, col);
        cv_line(c, cx + s, y1, cx + s - s/2, y1 + s/3, t, col);
        cv_line(c, cx - s, y2, cx + s, y2, t, col);            /* bottom -> left */
        cv_line(c, cx - s, y2, cx - s + s/2, y2 - s/3, t, col);
        cv_line(c, cx - s, y2, cx - s + s/2, y2 + s/3, t, col);
        break; }

    case IC_SNAP:                         /* camera body + lens + bump */
        cv_line(c, cx - s/3, cy - s*3/5, cx + s/5, cy - s*3/5, t, col); /* top bump */
        box(c, cx - s, cy - s/2, 2*s, s, t, col);
        cv_ring(c, cx, cy, s/3, t, col);
        break;

    case IC_LOCK:                         /* shackle ring + body */
        cv_ring(c, cx, cy - s/4, s/2, t, col);
        cv_rect(c, cx - s*3/5, cy - s/5, s*6/5, s*4/5, col);   /* body (covers ring bottom) */
        break;

    case IC_PLAY:                         /* triangle in a ring */
        cv_ring(c, cx, cy, s, t, col);
        cv_tri(c, cx - s/3, cy - s/2, cx - s/3, cy + s/2, cx + s/2, cy, col);
        break;

    case IC_MIC:                          /* capsule + stand */
        cv_disc(c, cx, cy - s/3, s/3, col);
        cv_rect(c, cx - s/3, cy - s/3, s*2/3, s*2/3, col);
        cv_disc(c, cx, cy + s/3, s/3, col);
        cv_ring(c, cx, cy + s/6, s/2, t, col);                 /* cradle */
        cv_line(c, cx, cy + s/2, cx, cy + s, t, col);          /* stand */
        cv_line(c, cx - s/3, cy + s, cx + s/3, cy + s, t, col);/* base */
        break;

    case IC_BRIGHT: {                     /* sun */
        cv_ring(c, cx, cy, s/3, t, col);
        for (int a = 0; a < 8; a++) {
            double ang = a * 3.14159265 / 4.0;
            int x0 = cx + (int)(cos(ang) * s*0.55), y0 = cy + (int)(sin(ang) * s*0.55);
            int x1 = cx + (int)(cos(ang) * s*0.95), y1 = cy + (int)(sin(ang) * s*0.95);
            cv_line(c, x0, y0, x1, y1, t, col);
        }
        break; }

    case IC_SETTINGS: {                   /* gear: ring + teeth + hub */
        cv_ring(c, cx, cy, s*3/5, t, col);
        for (int a = 0; a < 8; a++) {
            double ang = a * 3.14159265 / 4.0;
            int x0 = cx + (int)(cos(ang) * s*0.6), y0 = cy + (int)(sin(ang) * s*0.6);
            int x1 = cx + (int)(cos(ang) * s*0.95), y1 = cy + (int)(sin(ang) * s*0.95);
            cv_line(c, x0, y0, x1, y1, t + 1, col);
        }
        cv_disc(c, cx, cy, s/5, col);
        break; }

    case IC_REAR:                         /* rear cam: car outline + down arrow */
        box(c, cx - s*3/5, cy - s*3/5, s*6/5, s*4/5, t, col);
        cv_line(c, cx, cy - s/5, cx, cy + s/2, t, col);
        cv_line(c, cx, cy + s/2, cx - s/4, cy + s/5, t, col);
        cv_line(c, cx, cy + s/2, cx + s/4, cy + s/5, t, col);
        break;
    }
}

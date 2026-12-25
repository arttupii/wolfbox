/* icons.h — simple vector icons drawn in screen space via the canvas. */
#ifndef ICONS_H
#define ICONS_H
#include "canvas.h"

enum icon {
    IC_RECORD,   /* red dot (or square when active) */
    IC_VIEW,     /* camera view switch (two arrows) */
    IC_SNAP,     /* camera / snapshot */
    IC_LOCK,     /* padlock */
    IC_PLAY,     /* playback triangle in a ring */
    IC_MIC,      /* microphone */
    IC_BRIGHT,   /* sun / brightness */
    IC_SETTINGS, /* gear */
    IC_REAR,     /* rear / reverse (car + arrow) */
};

/* draw icon centred at (cx,cy), half-extent s, in colour col.
 * `active` toggles the record dot into a stop square. */
void icon_draw(const canvas_t *c, int icon, int cx, int cy, int s,
               uint32_t col, int active);

#endif

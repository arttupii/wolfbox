/* seg.h — tiny 7-segment text, drawn with canvas rects (no font needed).
 * Supports 0-9, ':', '-', ' '. Used to show recording timestamps in the browser. */
#ifndef SEG_H
#define SEG_H
#include "canvas.h"

/* draw `s` at screen (x,y) top-left, each glyph `h` tall; returns the x after it */
int seg_text(const canvas_t *c, int x, int y, int h, const char *s, uint32_t col);
int seg_width(int h, const char *s);   /* pixel width the string would take */

#endif

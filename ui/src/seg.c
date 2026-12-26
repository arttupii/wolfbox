#include "seg.h"

/* segment masks: bit0=a(top) 1=b(tr) 2=c(br) 3=d(bottom) 4=e(bl) 5=f(tl) 6=g(mid) */
static const unsigned char DIG[10] = {
    /*0*/0x3f,/*1*/0x06,/*2*/0x5b,/*3*/0x4f,/*4*/0x66,
    /*5*/0x6d,/*6*/0x7d,/*7*/0x07,/*8*/0x7f,/*9*/0x6f
};

#define GW(h) ((h)*3/5)      /* glyph width */
#define GAP(h) ((h)/6)       /* space between glyphs */

static void seg_digit(const canvas_t *c, int x, int y, int h, int mask, uint32_t col) {
    int w = GW(h), t = h/8; if (t < 2) t = 2;
    int midy = y + (h - t)/2;
    if (mask & 0x01) cv_rect(c, x+t,       y,          w-2*t, t, col);        /* a */
    if (mask & 0x02) cv_rect(c, x+w-t,     y+t,        t,     (h/2)-t, col);  /* b */
    if (mask & 0x04) cv_rect(c, x+w-t,     midy+t,     t,     (h/2)-t, col);  /* c */
    if (mask & 0x08) cv_rect(c, x+t,       y+h-t,      w-2*t, t, col);        /* d */
    if (mask & 0x10) cv_rect(c, x,         midy+t,     t,     (h/2)-t, col);  /* e */
    if (mask & 0x20) cv_rect(c, x,         y+t,        t,     (h/2)-t, col);  /* f */
    if (mask & 0x40) cv_rect(c, x+t,       midy,       w-2*t, t, col);        /* g */
}

int seg_width(int h, const char *s) {
    int w = GW(h), x = 0;
    for (; *s; s++) {
        if (*s == ':')      x += w/3 + GAP(h);
        else if (*s == ' ') x += w/2 + GAP(h);
        else                x += w + GAP(h);
    }
    return x;
}

int seg_text(const canvas_t *c, int x, int y, int h, const char *s, uint32_t col) {
    int w = GW(h), t = h/8; if (t < 2) t = 2;
    for (; *s; s++) {
        if (*s >= '0' && *s <= '9') { seg_digit(c, x, y, h, DIG[*s-'0'], col); x += w + GAP(h); }
        else if (*s == '-')         { cv_rect(c, x+t, y+(h-t)/2, w-2*t, t, col); x += w + GAP(h); }
        else if (*s == ':')         { cv_rect(c, x, y+h/3, t, t, col); cv_rect(c, x, y+2*h/3, t, t, col); x += w/3 + GAP(h); }
        else                        { x += w/2 + GAP(h); }   /* space / unknown */
    }
    return x;
}

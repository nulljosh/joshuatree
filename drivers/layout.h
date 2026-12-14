#ifndef LAYOUT_H
#define LAYOUT_H
/* 25.2.0, toward 26: CSS layout over dom.c's tree and css.c's styles, into a flat list of things to draw. Block boxes
   (width, max-width, auto margins, padding, borders, min-height and height, margins that collapse between siblings and
   through a parent with no border or padding), line boxes (words measured by the caller's font, white-space normal, pre,
   nowrap and pre-wrap, left, centre, right and justify, line-height normal, a number or a length, text-indent), anonymous
   blocks where blocks and inline content mix, list markers (disc, circle, square, decimal), inline-blocks and images at
   their shrink-to-fit or given size, form controls at a browser's default size, and tables (auto column widths from each
   cell's min- and max-content, colspan, border-spacing, vertical-align). Floats are laid out in flow at their
   shrink-to-fit width; absolute and fixed boxes and flex are part two. Integer only, lengths in 1/64 px (CSS_FX).
   tools/checks/layout-host-check.sh. */
#include "css.h"

enum { LAY_RECT, LAY_TEXT, LAY_IMAGE, LAY_DISC, LAY_CIRCLE, LAY_SQUARE, LAY_FIELD, LAY_BOX };   /* LAY_BOX: a block or atomic box's border box, not drawn */
struct lay_item {
    unsigned char kind; unsigned char lift;   /* 26.20.0: in a float: drawn over the backgrounds and lines of the blocks it stands beside, under their words */
    int x, y, w, h;                   /* the box; for text, y is the line's top and base the baseline */
    int base;
    int lead, trail;                  /* text: the collapsible space before and after the word that is in its own text node;
                                         a field: lead 1 when its label is a placeholder, trail 1 for a select */
    unsigned color;
    int node;                         /* the DOM node it came from (the text node for text) */
    const char *text; unsigned n;     /* a word, or a control's label */
    const struct css_style *st;
};
struct lay_font {
    void *u;
    int (*width)(void *u, const struct css_style *st, const char *s, unsigned n);              /* 1/64 px */
    void (*metrics)(void *u, const struct css_style *st, int *ascent, int *descent, int *gap); /* 1/64 px, each rounded to a whole px */
    int (*image)(void *u, int node, int *w, int *h);   /* an <img>'s natural size in 1/64 px, 0 when unknown (may be 0) */
};
struct lay {
    struct lay_item *it; unsigned count, cap;
    int height;                       /* the page's height, 1/64 px */
    unsigned dropped;                 /* items that did not fit in cap */
};

/* Lays d out in a viewport width px wide. Returns 1, or 0 when there is no root style. */
int layout(const struct dom *d, const struct css_style *st, int width_px, const struct lay_font *f, struct lay *out);
#endif

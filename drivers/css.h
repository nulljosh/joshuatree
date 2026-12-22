#ifndef CSS_H
#define CSS_H
/* 25.1.0, toward 26: CSS for dom.c's tree. css_cascade parses a built-in browser stylesheet and the page's own sheets,
   matches every rule's selectors against every element, and leaves each element a computed style: the cascade (origin,
   !important, specificity, order, then the style attribute), inheritance, and em, rem, %, pt and vw resolved against the
   right font size or viewport. Selectors: type, *, .class, #id, [attr], [attr=v], ~= ^= $= *= |=, :first-child,
   :last-child, :nth-child(an+b, odd, even), :link, :root, :not(one simple selector), and the four combinators. A selector
   with any other pseudo-class or a pseudo-element (:hover, ::before) never matches, as a page at rest. @media is evaluated
   against the viewport (screen, all, min-width, max-width, and, not, commas); @supports, @font-face, @keyframes and @import
   are skipped. 26.20.0: custom properties and var(), calc(), min(), max() and clamp(), flexbox, clear and opacity: 0.
   Integer only: a length is in 1/64 px (CSS_FX), a colour is 0xAARRGGBB. tools/checks/dom-css-host-check.sh. */
#include "dom.h"

#define CSS_FX 64
enum { CSS_PX, CSS_PCT, CSS_AUTO, CSS_NONE };   /* a length's unit after the cascade: px are resolved, % waits for layout */
struct css_len { int v; unsigned char unit; signed int px : 24; };   /* px: added to a percentage, calc(100% - 20px), 1/64 px */

enum { CSS_D_NONE, CSS_D_BLOCK, CSS_D_INLINE, CSS_D_INLINE_BLOCK, CSS_D_LIST_ITEM, CSS_D_TABLE, CSS_D_TABLE_ROW, CSS_D_TABLE_CELL,
       CSS_D_TABLE_GROUP, CSS_D_FLEX };
enum { CSS_LEFT, CSS_CENTER, CSS_RIGHT, CSS_JUSTIFY };
enum { CSS_WS_NORMAL, CSS_WS_PRE, CSS_WS_NOWRAP, CSS_WS_PRE_WRAP };
enum { CSS_LIST_NONE, CSS_LIST_DISC, CSS_LIST_CIRCLE, CSS_LIST_SQUARE, CSS_LIST_DECIMAL };
enum { CSS_F_START, CSS_F_END, CSS_F_CENTER, CSS_F_BETWEEN, CSS_F_AROUND, CSS_F_EVENLY, CSS_F_STRETCH, CSS_F_BASELINE, CSS_F_AUTO };   /* justify-content, align-items, align-self */
enum { CSS_SANS, CSS_SERIF, CSS_MONO };
enum { CSS_STATIC, CSS_RELATIVE, CSS_ABSOLUTE, CSS_FIXED, CSS_STICKY };
enum { CSS_TOP, CSS_RIGHT_SIDE, CSS_BOTTOM, CSS_LEFT_SIDE };   /* the order of margin[], padding[] and border_*[] */

struct css_style {
    unsigned char display, align, white_space, list, family, position, floated, visible, italic, underline, strike, border_style[4];
    unsigned char collapse, valign;        /* border-collapse: collapse; vertical-align: 0 baseline, 1 top, 2 middle, 3 bottom */
    unsigned char border_box;              /* box-sizing: border-box */
    int spacing;                           /* border-spacing, 1/64 px */
    unsigned char clearfix;   /* 26.20.0: an ::after with clear: the box holds its floats */
    unsigned char flexbox, fdir, wrap, justify, items, self;   /* 26.20.0: display: flex or inline-flex; fdir 0 row, 1 row-reverse, 2 column, 3 column-reverse */
    unsigned char clip, clear, faint, masked;   /* overflow is not visible; clear: 1 left, 2 right, 3 both; opacity: 0; a mask cuts its background to a shape */
    unsigned char gcols, grows, gauto, gflow, gitems, gself;   /* 26.26.0: display: grid is flexbox 2. Its column, row and automatic tracks (css_grid's numbers, 0 none), flow 1 column, justify-items and justify-self */
    struct css_place { signed char from, to, span; } gcol, grow_;   /* grid-column and grid-row: lines (0 automatic, below 0 from the end) and how many tracks */
    unsigned char round_pct; unsigned short round[4];   /* border-radius, clockwise from the top left: 1/64 px, or 1/64 % where round_pct has the corner's bit */
    unsigned char fit; signed char fit_x, fit_y;   /* 28.1.0: object-fit (0 fill, 1 cover, 2 contain) and object-position, in percent from the middle */
    int aspect;                            /* aspect-ratio: width over height in 1/4096, 0 none */
    int grow, shrink, order, gap[2], vars; /* grow and shrink in 1/64; gap: rows, columns; vars: the custom properties in force (css.c) */
    struct css_len basis, min_width;
    unsigned short place;                  /* top, right, bottom, left, z-index and translate(): css_where's number, 0 none (30.29.0) */
    unsigned short weight;                 /* 100 to 900; 700 is bold */
    unsigned color, background;            /* background 0 is transparent */
    int font_size, line_height;            /* 1/64 px; line_height 0 is "normal", below 0 a factor of the font size in 1/4096 */
    int border_w[4]; unsigned border_c[4];
    struct css_len margin[4], padding[4], width, height, max_width, min_height, text_indent;
};

/* 26.26.0: a grid-template-columns or -rows list. Each entry is one track, rep times over (0: auto-fill, 255: auto-fit). */
enum { CSS_G_PX, CSS_G_PCT, CSS_G_FR, CSS_G_AUTO };
#define CSS_TRACKS 12
struct css_grid { unsigned n; struct css_track { unsigned char rep, lo, hi; int min, max; } t[CSS_TRACKS]; };
/* 30.29.0: where a positioned box goes. In a table, as few elements have one and a style is kept for every element. */
struct css_where { struct css_len side[4], tx, ty; int z; unsigned char gone; };   /* gone: clipped or scaled away to nothing, as text for screen readers is */
const struct css_where *css_where(unsigned n);   /* number n of the page last cascaded, or 0 */
const struct css_grid *css_grid(unsigned n);   /* number n of the page last cascaded, or 0 */

/* Parses the sheets (sheet[i][0..len[i]), after the built-in one) and gives every element of d a style in out[0..max)
   (d->n[k].style is its index; a text node keeps -1 and uses its parent's). scratch holds the parsed rules. vw and vh are
   the viewport in px. Returns the number of styles written; 0 when max or scratch ran out before the root. */
unsigned css_cascade(struct dom *d, const char *const *sheet, const unsigned *len, unsigned nsheet, struct css_style *out, unsigned max,
                     unsigned vw, unsigned vh, void *scratch, unsigned scratch_size);
/* A colour value ("#0062cc", "rgb(0 98 204)", "teal"), for the check and for attributes like bgcolor: 1 and *c, or 0. */
int css_color(const char *s, unsigned n, unsigned *c);
/* The style a text node or element draws with. */
const struct css_style *css_of(const struct dom *d, const struct css_style *styles, int k);
#endif

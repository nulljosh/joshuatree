/* layout.c (25.2.0): CSS block and inline layout. See layout.h for what it covers. Boxes are laid out in one recursive
   pass over the tree, straight into the item list: a box's background and border items are reserved before its children
   and filled in once its height is known, so the list is already in painting order. Inline content is gathered into
   atoms (words, spaces, element edges, atomic boxes, breaks), broken into lines greedily at the last break opportunity,
   and each line is placed on a baseline that fits every atom and the container's strut. An atomic box (an inline-block,
   an image, a control) is laid out at the origin when it is gathered and its items moved when its line is placed. */
#include "layout.h"

#define FX CSS_FX
#define ATOMS 4096
#define DEPTH 96

enum { A_WORD, A_EDGE, A_BOX, A_BR };
struct atom {
    unsigned char kind, space;      /* space: a collapsible space comes before it, and a line may break there */
    unsigned char own;              /* 1: that space is in this atom's own text node */
    int spnode;                     /* the text node that space is in */
    int w, sw;                      /* the atom's width; sw the space's */
    int up, down;                   /* a box: its height above and below the baseline */
    int node, bgk;                  /* bgk: the inline element whose background is behind it, or -1 */
    const char *t; unsigned n;
    const struct css_style *st;
    unsigned ia, ib;                /* a box: its items */
};
static struct atom atoms[ATOMS];
static unsigned atop;               /* atoms in use: a box's own lines gather above its parent's */

struct L { const struct dom *d; const struct css_style *st; const struct lay_font *f; struct lay *o; int depth;
           int flexd, nf, fb, open; };   /* nested second passes of a flex line; floats recorded, and the first of this formatting context */
static struct ovr { int k; struct css_style s; } ov[DEPTH * 2 + 1]; static int nov;   /* styles changed for one layout: a cell with its collapsed borders halved, a flex item with its final size */
static int ov_push(int k, const struct css_style *st) { if (nov >= DEPTH * 2) return 0; ov[nov].k = k; ov[nov].s = *st; nov++; return 1; }
#define FLOATS 1024
static struct flt { int side, x0, x1, top, bot; } flts[FLOATS];   /* margin boxes */
struct res { int top, bottom, mb, base, base_set, slot, nslot; };
struct fl { int end, pend, first, first_set, base, base_set; };

static const struct css_style *S(const struct L *l, int k) { for (int i = nov - 1; i >= 0; i--) if (ov[i].k == k) return &ov[i].s; return css_of(l->d, l->st, k); }
static int coll(int a, int b) { if (a >= 0 && b >= 0) return a > b ? a : b; if (a < 0 && b < 0) return a < b ? a : b; return a + b; }
static int len(struct css_len v, int base) { return v.unit == CSS_PX ? v.v : v.unit == CSS_PCT ? (int)((long)v.v * base / (100 * FX)) + v.px : 0; }
static int sized(struct css_len v) { return v.unit == CSS_PX || v.unit == CSS_PCT; }
static int is_tag(const struct L *l, int k, const char *t) { const char *a = l->d->n[k].tag; while (*t && *a == *t) a++, t++; return !*t && !*a; }
static int skipped(const struct css_style *s) { return !s || s->display == CSS_D_NONE || s->position == CSS_ABSOLUTE || s->position == CSS_FIXED; }
static int blocky(const struct css_style *s) {
    return s->display == CSS_D_BLOCK || s->display == CSS_D_LIST_ITEM || s->display == CSS_D_TABLE || s->display == CSS_D_FLEX
        || s->display == CSS_D_TABLE_ROW || s->display == CSS_D_TABLE_CELL || s->display == CSS_D_TABLE_GROUP || (s->floated && s->display != CSS_D_INLINE);
}
static int replaced(const struct L *l, int k) { return is_tag(l, k, "img") || is_tag(l, k, "input") || is_tag(l, k, "select") || is_tag(l, k, "textarea") || is_tag(l, k, "video") || is_tag(l, k, "iframe") || is_tag(l, k, "canvas") || is_tag(l, k, "svg"); }

static int emit(struct L *l, int kind, int x, int y, int w, int h, unsigned color, int node, const struct css_style *st) {
    struct lay *o = l->o;
    if (o->count >= o->cap) { o->dropped++; return -1; }
    struct lay_item *it = &o->it[o->count];
    if (st >= &ov[0].s && st <= &ov[DEPTH * 2].s) st = css_of(l->d, l->st, node);   /* the page's own: an override is gone by the time it is drawn */
    if (st && !st->visible && kind != LAY_TEXT && kind != LAY_BOX) { color = 0; if (kind != LAY_RECT) kind = LAY_BOX; }   /* it keeps its place and is not drawn */
    it->kind = (unsigned char)kind; it->lift = 0; it->x = x; it->y = y; it->w = w; it->h = h; it->base = 0; it->color = color; it->node = node; it->text = 0; it->n = 0; it->st = st; it->lead = it->trail = 0;
    return (int)o->count++;
}
static void shift(struct L *l, unsigned a, unsigned b, int dx, int dy) { for (unsigned i = a; i < b && i < l->o->count; i++) { l->o->it[i].x += dx; l->o->it[i].y += dy; l->o->it[i].base += dy; } }

static void metrics(const struct L *l, const struct css_style *s, int *a, int *d) { int g; l->f->metrics(l->f->u, s, a, d, &g); }
static int line_h(const struct L *l, const struct css_style *s) {   /* the used line-height */
    if (s->line_height > 0) return s->line_height;
    if (s->line_height < 0) return (int)((long)-s->line_height * s->font_size / 4096);
    int a, d, g; l->f->metrics(l->f->u, s, &a, &d, &g); return a + d + g;
}
static int width(const struct L *l, const struct css_style *s, const char *t, unsigned n) { return n ? l->f->width(l->f->u, s, t, n) : 0; }
static int half_up(int lh, int a, int d) {   /* the ascent plus the half-leading, floored to a whole px as Blink does */
    int h = lh - (a + d); h = h >= 0 ? h / 2 : -((-h + 1) / 2);
    return a + (h >= 0 ? h / FX * FX : -((-h + FX - 1) / FX * FX));
}
static int ws(char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }

/* ---- boxes' own sizes ---- */
struct edges { int ml, mr, mt, mb, bl, br, bt, bb, pl, pr, pt, pb; };
static void edges_of(const struct css_style *s, int cw, struct edges *e) {
    e->ml = len(s->margin[3], cw); e->mr = len(s->margin[1], cw); e->mt = len(s->margin[0], cw); e->mb = len(s->margin[2], cw);
    e->bl = s->border_w[3]; e->br = s->border_w[1]; e->bt = s->border_w[0]; e->bb = s->border_w[2];
    e->pl = len(s->padding[3], cw); e->pr = len(s->padding[1], cw); e->pt = len(s->padding[0], cw); e->pb = len(s->padding[2], cw);
}
static int control(const struct L *l, int k, const struct css_style *s, int *w, int *h, const char **label, unsigned *ln);
static int picture(const struct L *l, int k) { return is_tag(l, k, "img") || (is_tag(l, k, "canvas") && dom_attr(l->d, k, "data-jt-canvas", 0, 0)); }   /* 26.23.0: a <canvas> a script drew on is sized and drawn as an image is */
/* 29.0.0: the height a percentage inside k's box is of, or -1 where it is not set: the block k is in, cw wide, by its own height or its aspect-ratio. */
static int box_height(const struct L *l, int k, int cw) {
    int p = l->d->n[k].parent; const struct css_style *s = 0;
    while (p > 0 && (s = S(l, p)) && s->display == CSS_D_INLINE) p = l->d->n[p].parent;   /* a <picture> round it */
    if (p <= 0 || !s) return -1;
    int frame = s->border_box ? s->border_w[0] + s->border_w[2] + len(s->padding[0], cw) + len(s->padding[2], cw) : 0, side = s->border_box ? s->border_w[1] + s->border_w[3] + len(s->padding[1], cw) + len(s->padding[3], cw) : 0, h = -1;
    if (s->height.unit == CSS_PX) h = s->height.v - frame;
    else if (s->height.unit == CSS_AUTO && s->aspect) h = (int)((long)(cw + side) * 4096 / s->aspect) - frame;
    return h > 0 ? h : -1;
}
static int image_size(const struct L *l, int k, const struct css_style *s, int cw, int *w, int *h) {
    int nw = 0, nh = 0; l->f->image(l->f->u, k, &nw, &nh);
    int sw = s->width.unit == CSS_AUTO ? -1 : len(s->width, cw), sh = s->height.unit == CSS_PX ? s->height.v : -1;
    if (s->height.unit == CSS_PCT && cw > 0) { int bh = box_height(l, k, cw); if (bh > 0) sh = len(s->height, bh); }
    if (sw >= 0 && sh >= 0) { *w = sw; *h = sh; }
    else if (sw >= 0) { *w = sw; *h = nw ? (int)((long)sw * nh / nw) : 0; }
    else if (sh >= 0) { *h = sh; *w = nh ? (int)((long)sh * nw / nh) : 0; }
    else { *w = nw; *h = nh; }
    if (s->max_width.unit != CSS_NONE && s->max_width.unit != CSS_AUTO) { int m = len(s->max_width, cw); if (*w > m) { if (*w) *h = (int)((long)*h * m / *w); *w = m; } }
    return 1;
}

struct intr { int line, minw, maxw, fl; };   /* fl: the floats side by side so far */
static void intr_end(struct intr *r) { int t = r->line + r->fl; if (t > r->maxw) r->maxw = t; r->line = r->fl = 0; }
static void intr_text(const struct L *l, const struct css_style *s, const char *t, unsigned n, struct intr *r) {
    int pre = s->white_space == CSS_WS_PRE || s->white_space == CSS_WS_PRE_WRAP, nowrap = s->white_space == CSS_WS_NOWRAP || s->white_space == CSS_WS_PRE;
    int sp = width(l, s, " ", 1); unsigned i = 0;
    while (i < n) {
        if (pre && t[i] == '\n') { if (r->line > r->maxw) r->maxw = r->line; r->line = 0; i++; continue; }
        if (ws(t[i])) { if (r->line) r->line += sp; while (i < n && ws(t[i]) && !(pre && t[i] == '\n')) i++; continue; }
        unsigned a = i; while (i < n && !ws(t[i])) i++;
        int w = width(l, s, t + a, i - a);
        r->line += w;
        if (nowrap) { if (r->line > r->minw) r->minw = r->line; } else if (w > r->minw) r->minw = w;
    }
}
static void intrinsic(const struct L *l, int k, int *minw, int *maxw, int depth);
static void intr_walk(const struct L *l, int k, struct intr *r, int depth) {
    for (int c = l->d->n[k].child; c >= 0; c = l->d->n[c].next) {
        if (l->d->n[c].type == DOM_TEXT) { intr_text(l, S(l, c), l->d->n[c].text, l->d->n[c].tlen, r); continue; }
        const struct css_style *s = S(l, c);
        if (skipped(s)) continue;
        if (is_tag(l, c, "br")) { if (r->line > r->maxw) r->maxw = r->line; r->line = 0; continue; }
        if (blocky(s) || s->floated || s->display == CSS_D_INLINE_BLOCK || replaced(l, c)) {
            int mn, mx; intrinsic(l, c, &mn, &mx, depth + 1);
            if (s->floated) { if (s->clear) intr_end(r); r->fl += mx; }   /* a floated menu is as wide as its items together */
            else if (blocky(s)) { intr_end(r); if (mx > r->maxw) r->maxw = mx; }
            else r->line += mx;
            if (mn > r->minw) r->minw = mn;
            continue;
        }
        struct edges e; edges_of(s, 0, &e);
        r->line += e.ml + e.bl + e.pl;
        intr_walk(l, c, r, depth + 1);
        r->line += e.mr + e.br + e.pr;
    }
}
static int text_run(const struct L *l, int c, int *to) {   /* text nodes from c on: 1 when they hold a word, *to the node after them */
    int any = 0;
    for (; c >= 0 && l->d->n[c].type == DOM_TEXT; c = l->d->n[c].next) for (unsigned i = 0; i < l->d->n[c].tlen; i++) if (!ws(l->d->n[c].text[i])) any = 1;
    *to = c; return any;
}
struct gt { int base, lim, fr, size, at; unsigned char lo, hi; };   /* lo and hi: the content sets the least, and the most */
#define GTS 2048
#define GRID_ROWS 1024
static struct gt gts[GTS]; static unsigned gtop;
static unsigned long long gocc[GRID_ROWS];   /* a bit a cell, while items are placed (nothing nested runs then) */
static int grid_tracks(const struct css_grid *g, int w, int gap, int items, struct gt *t, int cap) {   /* the template spelled out: how many tracks */
    int n = 0; if (!g) return 0;
    for (unsigned e = 0; e < g->n; e++) {
        const struct css_track *k = &g->t[e]; int rep = k->rep;
        int lo = k->lo == CSS_G_PX ? k->min : k->lo == CSS_G_PCT && w >= 0 ? (int)((long)k->min * w / (100 * FX)) : -1;
        int hi = k->hi == CSS_G_PX ? k->max : k->hi == CSS_G_PCT && w >= 0 ? (int)((long)k->max * w / (100 * FX)) : -1;
        if (rep == 0 || rep == 255) {
            int one = lo > 0 ? lo : hi > 0 ? hi : 0; rep = one > 0 && w >= 0 ? (w + gap) / (one + gap > 0 ? one + gap : 1) : 1;
            if (rep < 1) rep = 1;
            if (k->rep == 255 && items > 0 && rep > items) rep = items;
        }
        for (; rep-- > 0 && n < cap; n++) {
            struct gt *o = &t[n]; o->fr = k->hi == CSS_G_FR ? k->max : 0; o->lo = lo < 0; o->hi = hi < 0 && k->hi != CSS_G_FR;
            o->base = lo < 0 ? 0 : lo; o->lim = hi < 0 ? o->base : hi < o->base ? o->base : hi; o->size = o->at = 0;
        }
    }
    return n;
}
static void flex_intr(const struct L *l, int k, const struct css_style *s, struct intr *o, int depth) {   /* a row's items add up, a column's do not */
    int n = 0, sum = 0, mins = 0, widest = 0, most = 0;
    for (int c = l->d->n[k].child; c >= 0; ) {
        int mn = 0, mx = 0;
        if (l->d->n[c].type == DOM_TEXT) {
            int to; if (!text_run(l, c, &to)) { c = to; continue; }
            struct intr r = { 0 }; for (; c != to; c = l->d->n[c].next) intr_text(l, S(l, c), l->d->n[c].text, l->d->n[c].tlen, &r);
            mn = r.minw; mx = r.line > r.maxw ? r.line : r.maxw;
        } else {
            int here = c; c = l->d->n[c].next;
            if (l->d->n[here].type != DOM_ELEM || skipped(S(l, here))) continue;
            intrinsic(l, here, &mn, &mx, depth + 1);
        }
        n++; sum += mx; mins += mn; if (mn > widest) widest = mn; if (mx > most) most = mx;
    }
    if (s->flexbox == 2) {   /* 26.26.0: the tracks it is given, each as wide as the widest thing in it */
        static struct gt t[64]; int nt = grid_tracks(css_grid(s->gcols), -1, s->gap[1], n, t, 64); if (!nt) { nt = 1; t[0].lo = t[0].hi = 1; t[0].base = t[0].lim = t[0].fr = 0; }
        o->minw = o->maxw = (nt - 1) * s->gap[1];
        for (int i = 0; i < nt; i++) { o->minw += t[i].lo ? widest : t[i].base; o->maxw += t[i].hi || t[i].fr ? most : t[i].lim; }
        return;
    }
    int gaps = n > 1 ? (n - 1) * s->gap[1] : 0;
    if (s->fdir >= 2) { o->minw = widest; o->maxw = most; } else { o->minw = s->wrap ? widest : mins + gaps; o->maxw = sum + gaps; }
}
static void intrinsic(const struct L *l, int k, int *minw, int *maxw, int depth) {   /* min- and max-content of k's margin box */
    const struct css_style *s = S(l, k); struct edges e; edges_of(s, 0, &e);
    int out = e.ml + e.mr + e.bl + e.br + e.pl + e.pr;
    if (s->border_box && s->width.unit == CSS_PX) out = e.ml + e.mr;
    if (s->width.unit == CSS_PX) { *minw = *maxw = s->width.v + out; return; }
    if (replaced(l, k)) {
        int w, h; const char *lb; unsigned ln;
        if (picture(l, k)) image_size(l, k, s, 0, &w, &h); else control(l, k, s, &w, &h, &lb, &ln);
        *minw = *maxw = w + out; return;
    }
    struct intr r = { 0 };
    if (depth < DEPTH) { if (s->flexbox) flex_intr(l, k, s, &r, depth); else intr_walk(l, k, &r, depth); }
    intr_end(&r);
    int bb = s->border_box ? e.bl + e.br + e.pl + e.pr : 0;
    if (s->max_width.unit == CSS_PX && r.maxw > s->max_width.v - bb) { r.maxw = s->max_width.v - bb; if (r.maxw < 0) r.maxw = 0; if (r.minw > r.maxw) r.minw = r.maxw; }
    if (s->min_width.unit == CSS_PX) { if (r.minw < s->min_width.v - bb) r.minw = s->min_width.v - bb; if (r.maxw < r.minw) r.maxw = r.minw; }
    *minw = r.minw + out; *maxw = r.maxw + out;
}

/* ---- form controls, at a browser's default size ---- */
static int is_type(const char *t, unsigned n, const char *w) { unsigned i = 0; for (; i < n && w[i]; i++) if ((t[i] | 32) != w[i]) return 0; return i == n && !w[i]; }
static int control(const struct L *l, int k, const struct css_style *s, int *w, int *h, const char **label, unsigned *ln) {
    const char *t; unsigned tn; int a, d; metrics(l, s, &a, &d);
    int lh = line_h(l, s);
    *label = 0; *ln = 0; *h = lh;
    if (is_tag(l, k, "input")) {
        if (!dom_attr(l->d, k, "type", &t, &tn)) { t = "text"; tn = 4; }
        if (is_type(t, tn, "checkbox") || is_type(t, tn, "radio")) { *w = *h = 13 * FX; return 2; }   /* 2: its baseline is its border box's bottom */
        int reset = is_type(t, tn, "reset");
        if (is_type(t, tn, "submit") || is_type(t, tn, "button") || reset) {
            if (!dom_attr(l->d, k, "value", label, ln)) { *label = reset ? "Reset" : "Submit"; *ln = is_type(t, tn, "button") ? 0 : reset ? 5 : 6; }
            *w = width(l, s, *label, *ln); return 1;
        }
        *w = (int)((long)s->font_size * 11325 / 1000);
        dom_attr(l->d, k, "value", label, ln);
        if (!*ln && dom_attr(l->d, k, "placeholder", label, ln) && *ln) return 3;   /* 3: the label is a placeholder */
        return 1;   /* size=20: Chrome gives 151 px at 13.33 px in Tree Sans (20 average characters plus its widest less its average) */
    }
    if (is_tag(l, k, "textarea")) {
        *w = 20 * width(l, s, "0", 1); *h = 2 * lh;
        int c = l->d->n[k].child; if (c >= 0) { *label = l->d->n[c].text; *ln = l->d->n[c].tlen; }
        return 1;
    }
    if (is_tag(l, k, "select")) {
        int best = 0, any = 0;
        for (int c = l->d->n[k].child; c >= 0; c = l->d->n[c].next) {
            if (l->d->n[c].type != DOM_ELEM || !is_tag(l, c, "option")) continue;
            int x = l->d->n[c].child, txt = x >= 0 && l->d->n[x].type == DOM_TEXT;
            if (txt) { int ww = width(l, s, l->d->n[x].text, l->d->n[x].tlen); if (ww > best) best = ww; }
            /* 26.9.1: the first option, or the last one marked selected, even with no text: Chrome shows an empty first
               option empty, and web.c's clicks count from it. It skipped textless ones and drew the next. */
            if (!any || dom_attr(l->d, c, "selected", 0, 0)) { *label = txt ? l->d->n[x].text : ""; *ln = txt ? l->d->n[x].tlen : 0; }
            any = 1;
        }
        *w = best + (int)((long)s->font_size * 1200 / 1000); *h = lh + 2 * FX; return 1;   /* the arrow's room, as Chrome leaves it */
    }
    *w = 300 * FX; *h = 150 * FX;   /* video, iframe, canvas, svg: the default replaced size */
    if (is_tag(l, k, "svg")) { *w = 300 * FX; *h = 150 * FX; }
    return 1;
}

/* ---- inline formatting ---- */
static struct res block(struct L *l, int k, int x, int y, int cw, int pend);
static struct atom *atom(void) {
    if (atop >= ATOMS) return 0;
    struct atom *a = &atoms[atop++];
    a->kind = A_WORD; a->space = 0; a->own = 0; a->spnode = -1; a->w = a->sw = a->up = a->down = 0; a->node = -1; a->bgk = -1; a->t = 0; a->n = 0; a->st = 0; a->ia = a->ib = 0;
    return a;
}
struct gather { int space, any, node, sw; unsigned a0; };   /* a0: the run's first atom */   /* a collapsible space is waiting (in node, sw wide); anything visible was gathered */
static void gather_text(struct L *l, int node, int bgk, struct gather *g) {
    const struct css_style *s = S(l, node); const char *t = l->d->n[node].text; unsigned n = l->d->n[node].tlen;
    int pre = s->white_space == CSS_WS_PRE || s->white_space == CSS_WS_PRE_WRAP;
    int sw = width(l, s, " ", 1); unsigned i = 0;
    while (i < n) {
        if (pre && t[i] == '\n') { struct atom *a = atom(); if (!a) return; a->kind = A_BR; a->st = s; a->node = node; i++; g->space = 0; continue; }
        if (ws(t[i]) && !pre) { if (!g->space) { g->node = node; g->sw = sw; } g->space = 1; while (i < n && ws(t[i])) i++; continue; }
        unsigned a0 = i;
        if (pre) while (i < n && t[i] != '\n' && !(s->white_space == CSS_WS_PRE_WRAP && i > a0 && ws(t[i - 1]) && !ws(t[i]))) i++;
        else while (i < n && !ws(t[i])) i++;
        struct atom *a = atom(); if (!a) return;
        a->t = t + a0; a->n = i - a0; a->st = s; a->node = node; a->bgk = bgk; a->w = width(l, s, a->t, a->n); a->sw = sw;
        a->space = (unsigned char)(g->space && g->any); a->own = g->node == node; a->spnode = g->node; if (a->space) a->sw = g->sw;   /* a space is as wide as the text it is in */
        g->space = 0; g->any = 1;
        if (s->white_space == CSS_WS_PRE_WRAP && a0 > 0 && ws(t[a0 - 1])) a->space = 2;   /* a break opportunity with no width */
    }
}
static int replaced_box(struct L *l, int k, const struct css_style *s, int cw, int *pw, int *ph) {   /* a picture or a control at the origin: its margin box's size, and its height above the baseline */
    struct edges e; edges_of(s, cw, &e); unsigned ia = l->o->count; int w, h, up;
    const char *lb = 0; unsigned ln = 0;
    int kind = 1, placeholder = 0;
    if (picture(l, k)) image_size(l, k, s, cw, &w, &h);
    else {
        kind = control(l, k, s, &w, &h, &lb, &ln);
        if (kind == 3) { placeholder = 1; kind = 1; }
        if (s->width.unit == CSS_PX || s->width.unit == CSS_PCT) w = len(s->width, cw);   /* a control takes its CSS size */
        if (s->height.unit == CSS_PX) { h = s->height.v; if (s->border_box) h -= e.bt + e.bb + e.pt + e.pb; }
    }
    if (s->border_box && (s->width.unit == CSS_PX || s->width.unit == CSS_PCT)) w -= e.bl + e.br + e.pl + e.pr;
    int bx = e.ml, by = e.mt, bw = e.bl + e.pl + w + e.pr + e.br, bh = e.bt + e.pt + h + e.pb + e.bb;
    if (picture(l, k)) emit(l, LAY_IMAGE, bx + e.bl + e.pl, by + e.bt + e.pt, w, h, 0, k, s);
    else {
        int f = emit(l, LAY_FIELD, bx, by, bw, bh, s->background, k, s);
        if (f >= 0) { l->o->it[f].text = lb; l->o->it[f].n = ln; l->o->it[f].lead = placeholder; l->o->it[f].trail = is_tag(l, k, "select"); int a, d; metrics(l, s, &a, &d); l->o->it[f].base = by + e.bt + e.pt + (h - (a + d)) / 2 + a; }
    }
    emit(l, LAY_BOX, bx, by, bw, bh, 0, k, s);
    w = bw + e.ml + e.mr; h = bh + e.mt + e.mb; up = kind == 2 ? h - e.mb : h;   /* an image sits on the baseline by its margin box, a checkbox by its border box */
    if (!picture(l, k) && kind == 1 && ia < l->o->count) up = l->o->it[ia].base;   /* a field or button: on its text's baseline, empty or not */
    *pw = w; *ph = h; return up;
}
static void gather_box(struct L *l, int k, const struct css_style *s, int cw, struct gather *g) {
    struct edges e; edges_of(s, cw, &e);
    unsigned ia = l->o->count; int w, h, up;
    if (replaced(l, k)) { up = replaced_box(l, k, s, cw, &w, &h);
    } else {   /* an inline-block: shrink to fit, then laid out as a block at the origin */
        int mn, mx; intrinsic(l, k, &mn, &mx, l->depth);
        int avail = cw, fit = mx < avail ? mx : avail; if (fit < mn) fit = mn;
        int fb = l->fb; l->fb = l->nf;   /* laid out at the origin and moved later: the page's floats are not beside it there */
        struct res r = block(l, k, 0, 0, s->width.unit == CSS_AUTO ? fit : cw, 0);
        l->nf = l->fb; l->fb = fb;
        int right = 0; for (unsigned i = ia; i < l->o->count; i++) if (l->o->it[i].x + l->o->it[i].w > right) right = l->o->it[i].x + l->o->it[i].w;
        w = s->width.unit == CSS_AUTO ? fit : right + e.mr;
        h = r.bottom + r.mb; if (h < 0) h = 0;
        up = r.base_set ? r.base : h;
    }
    struct atom *a = atom(); if (!a) return;
    a->kind = A_BOX; a->w = w; a->up = up; a->down = h - up; a->node = k; a->st = s; a->ia = ia; a->ib = l->o->count;
    a->space = (unsigned char)(g->space && g->any); a->spnode = g->node; a->sw = g->space ? g->sw : width(l, s, " ", 1); g->space = 0; g->any = 1;
}
static void gather(struct L *l, int k, int from, int to, int bgk, int cw, struct gather *g) {   /* k's children from..to (exclusive, -1 for the end) */
    for (int c = from; c >= 0 && c != to; c = l->d->n[c].next) {
        if (l->d->n[c].type == DOM_TEXT) { gather_text(l, c, bgk, g); continue; }
        const struct css_style *s = S(l, c);
        if (skipped(s) || s->floated) continue;   /* a float is already in its place (floats_in) */
        if (is_tag(l, c, "br")) { struct atom *a = atom(); if (a) { a->kind = A_BR; a->st = s; a->node = c; } g->space = 0; continue; }
        if (s->display == CSS_D_INLINE_BLOCK || replaced(l, c) || blocky(s)) {
            if (blocky(s)) {   /* on a line of its own: the line before it ends, if anything is on it */
                unsigned j = atop; while (j > g->a0 && atoms[j - 1].kind == A_EDGE && !atoms[j - 1].w) j--;
                if (j > g->a0 && atoms[j - 1].kind != A_BR) { struct atom *a = atom(); if (a) { a->kind = A_BR; a->st = s; } }
            }
            gather_box(l, c, s, cw, g);
            if (blocky(s)) { struct atom *a = atom(); if (a) { a->kind = A_BR; a->st = s; } g->space = 0; }
            continue;
        }
        struct edges e; edges_of(s, cw, &e);
        int own = s->background || e.bl || e.br || e.bt || e.bb ? c : bgk;
        struct atom *a = atom(); if (!a) return;
        a->kind = A_EDGE; a->w = e.ml + e.bl + e.pl; a->st = s; a->node = c; a->bgk = own; a->space = (unsigned char)(g->space && g->any && 0);
        if (l->d->n[c].child >= 0) gather(l, c, l->d->n[c].child, -1, own, cw, g);
        a = atom(); if (!a) return;
        a->kind = A_EDGE; a->w = e.mr + e.br + e.pr; a->st = s; a->node = c; a->bgk = own;
    }
}

/* places atoms[a..b) as one line at y; returns its height. last: the paragraph's last line (no justify). */
static int place_line(struct L *l, const struct css_style *cs, unsigned a, unsigned b, int x, int y, int w, int indent, int last, int *base) {
    int sa, sd; metrics(l, cs, &sa, &sd);
    int lh = line_h(l, cs);
    int up = half_up(lh, sa, sd), down = lh - up;   /* the strut */
    int used = indent, spaces = 0;
    for (unsigned i = a; i < b; i++) {
        struct atom *t = &atoms[i];
        if (t->kind == A_BR) continue;
        if (t->space == 1 && i > a) { used += t->sw; spaces++; }
        used += t->w;
        if (t->kind == A_WORD) {
            int aa, dd; metrics(l, t->st, &aa, &dd);
            int th = line_h(l, t->st), u = half_up(th, aa, dd);
            if (u > up) up = u;
            if (th - u > down) down = th - u;
        } else if (t->kind == A_BOX && t->st->valign != 1 && t->st->valign != 3) {
            int u = t->up, dn = t->down;
            if (t->st->valign == 2) { int mid = (sa - sd) / 2; u = mid + (t->up + t->down) / 2; dn = t->up + t->down - u; }
            if (u > up) up = u;
            if (dn > down) down = dn;
        }
    }
    for (unsigned i = a; i < b; i++)   /* top and bottom boxes hang from the line's edges once the rest is known */
        if (atoms[i].kind == A_BOX && (atoms[i].st->valign == 1 || atoms[i].st->valign == 3)) { int hh = atoms[i].up + atoms[i].down; if (hh > up + down) down = hh - up; }
    int extra = w - used, dx = indent, gap = 0;
    if (cs->align == CSS_CENTER && extra > 0) dx += extra / 2;
    else if (cs->align == CSS_RIGHT && extra > 0) dx += extra;
    else if (cs->align == CSS_JUSTIFY && !last && spaces && extra > 0) gap = extra / spaces;
    int bl = y + up, cx = x + dx;
    *base = bl;
    /* backgrounds of inline elements first, one rect per run of atoms with the same owner */
    int run_owner = -1, run_x = 0, run_end = 0;
    for (unsigned i = a; i <= b; i++) {
        int owner = i < b && atoms[i].kind != A_BR ? atoms[i].bgk : -1;
        int ax = cx;
        if (i < b && atoms[i].space == 1 && i > a) ax += atoms[i].sw + gap;
        if (owner != run_owner) {
            if (run_owner >= 0) {
                const struct css_style *os = S(l, run_owner); struct edges e; edges_of(os, w, &e);
                int oa, od; metrics(l, os, &oa, &od);
                if (os->background) emit(l, LAY_RECT, run_x, bl - oa - e.pt - e.bt, run_end - run_x, oa + od + e.pt + e.pb + e.bt + e.bb, os->background, run_owner, os);
                if (e.bb) emit(l, LAY_RECT, run_x, bl + od + e.pb, run_end - run_x, e.bb, os->border_c[2], run_owner, os);
                if (e.bt) emit(l, LAY_RECT, run_x, bl - oa - e.pt - e.bt, run_end - run_x, e.bt, os->border_c[0], run_owner, os);
            }
            run_owner = owner; run_x = atoms[i < b ? i : b - 1].kind == A_EDGE ? cx : ax;
        }
        if (i < b && atoms[i].kind != A_BR) { cx = ax + atoms[i].w; run_end = atoms[i].kind == A_EDGE ? cx : cx; }
    }
    cx = x + dx;
    for (unsigned i = a; i < b; i++) {
        struct atom *t = &atoms[i];
        if (t->kind == A_BR) continue;
        if (t->space == 1 && i > a) cx += t->sw + gap;
        if (t->kind == A_WORD) {
            int k = emit(l, LAY_TEXT, cx, y, t->w, up + down, t->st->color, t->node, t->st);
            if (k >= 0) {
                struct lay_item *it = &l->o->it[k];
                it->text = t->t; it->n = t->n; it->base = bl;
                /* the collapsible spaces beside it that are in its own text node, as a browser measures a text node's line */
                if (t->space == 1 && t->own && i > a) it->lead = t->sw + gap;
                unsigned j = i + 1; while (j < atop && atoms[j].kind == A_EDGE) j++;
                if (j < b && atoms[j].space == 1 && atoms[j].spnode == t->node) it->trail = atoms[j].sw + gap;   /* not a space that hangs at the line's end */
            }
        } else if (t->kind == A_BOX) {
            int u = t->up; if (t->st->valign == 2) { int mid = (sa - sd) / 2; u = mid + (t->up + t->down) / 2; }
            int top = bl - u;
            if (t->st->valign == 1) top = y; else if (t->st->valign == 3) top = y + up + down - (t->up + t->down);
            shift(l, t->ia, t->ib, cx, top);
        }
        cx += t->w;
    }
    return up + down;
}
static int keeps(const struct atom *t) { return t->st && (t->st->white_space == CSS_WS_NOWRAP || t->st->white_space == CSS_WS_PRE); }
static int beside(const struct L *l, int y, int *x, int *w) {   /* narrows [x, x + w) to what the floats leave at y; the bottom of the first to end, or y when none is there */
    int x0 = *x, x1 = *x + *w, next = y;
    for (int i = l->fb; i < l->nf; i++) {
        const struct flt *f = &flts[i]; if (y < f->top || y >= f->bot) continue;
        if (f->side == 1) { if (f->x1 > x0) x0 = f->x1; } else if (f->x0 < x1) x1 = f->x0;
        if (next == y || f->bot < next) next = f->bot;
    }
    *x = x0; *w = x1 - x0; return next;
}
/* the inline content of k's children from..to as line boxes at (x, y), w wide; returns the height */
static int inline_run(struct L *l, int k, int from, int to, int x, int y, int w, int *first_base, int *last_base, int first_line) {
    unsigned save = atop, a0 = atop;
    struct gather g = { .node = -1, .a0 = a0 };
    gather(l, k, from, to, -1, w, &g);
    const struct css_style *cs = S(l, k);
    int nowrap = cs->white_space == CSS_WS_NOWRAP || cs->white_space == CSS_WS_PRE;
    int h = 0, lines = 0; unsigned i = a0;
    while (i < atop) {
        int lx = x, lw = w, word = 0; for (unsigned q = i; q < atop && !word && atoms[q].kind != A_BR; q++) word = atoms[q].w;
        for (int nx; l->nf > l->fb && (nx = beside(l, y + h, &lx, &lw)) > y + h && lw < word; lx = x, lw = w) h = nx - y;   /* no room for a word: below the float */
        unsigned start = i, brk = 0; int xw = lines == 0 && first_line ? len(cs->text_indent, w) : 0, indent = xw, forced = 0;
        while (i < atop) {
            struct atom *t = &atoms[i];
            if (t->kind == A_BR) { i++; forced = 1; break; }
            int add = (t->space == 1 && i > start ? t->sw : 0) + t->w;
            int can = i > start && (t->space || t->kind == A_BOX || atoms[i - 1].kind == A_BOX) && !(keeps(t) && keeps(&atoms[i - 1]));   /* never inside nowrap text, but before it */
            if (can) brk = i;
            if (xw + add > lw && i > start && !nowrap) {
                if (brk > start) { i = brk; break; }
            }
            xw += add; i++;
        }
        unsigned end = i; while (end > start && atoms[end - 1].kind == A_BR) end--;
        int only_edges = 1; for (unsigned q = start; q < end; q++) if (atoms[q].kind == A_WORD || atoms[q].kind == A_BOX) { only_edges = 0; break; }
        if (only_edges && !forced) continue;
        if (only_edges && forced && end == start && lines == 0 && i >= atop) { /* a lone <br> still makes a line */ }
        int base;
        int lh = place_line(l, cs, start, end, lx, y + h, lw, indent, i >= atop || forced, &base);
        if (!lines && first_base) *first_base = base;
        if (last_base) *last_base = base;
        h += lh; lines++;
    }
    atop = save;
    return h;
}

/* ---- block formatting ---- */
static int has_inline_content(struct L *l, int k, int from, int to) {
    for (int c = from; c >= 0 && c != to; c = l->d->n[c].next) {
        if (l->d->n[c].type == DOM_TEXT) { const char *t = l->d->n[c].text; for (unsigned i = 0; i < l->d->n[c].tlen; i++) if (!ws(t[i])) return 1;
            if (S(l, c)->white_space == CSS_WS_PRE && l->d->n[c].tlen) return 1; continue; }
        const struct css_style *s = S(l, c);
        if (skipped(s) || s->floated) continue;
        if (is_tag(l, c, "br") || replaced(l, c) || s->display == CSS_D_INLINE_BLOCK) return 1;
        if (has_inline_content(l, c, l->d->n[c].child, -1)) return 1;
        struct edges e; edges_of(s, 0, &e); if (e.pl || e.pr || e.bl || e.br) return 1;
    }
    (void)k; return 0;
}
static int box_at(const struct L *l, unsigned a, unsigned b, int k) { for (unsigned i = b; i > a; i--) if (l->o->it[i - 1].kind == LAY_BOX && l->o->it[i - 1].node == k) return (int)i - 1; return -1; }
static void place_float(struct L *l, int c, int x, int y, int w) {   /* 26.20.0: laid out, then moved to the first place at or below y with room for it */
    const struct css_style *s = S(l, c); struct edges e; edges_of(s, w, &e);
    unsigned ia = l->o->count; int fw, fh, left = 0, top = 0;
    if (replaced(l, c)) replaced_box(l, c, s, w, &fw, &fh);
    else {
        struct res r = block(l, c, x, y, w, 0); int b = box_at(l, ia, l->o->count, c);
        if (b < 0) return;
        left = l->o->it[b].x - e.ml; top = y; fw = l->o->it[b].w + e.ml + e.mr; fh = r.bottom + r.mb - y;
    }
    if (l->nf > l->fb && flts[l->nf - 1].top > y) y = flts[l->nf - 1].top;
    int fx, fr;
    for (;;) { fx = x; fr = w; int nx = beside(l, y, &fx, &fr); if (nx <= y || fr >= fw) break; y = nx; }
    if (s->floated == 2) fx += fr - fw;
    shift(l, ia, l->o->count, fx - left, y - top);
    for (unsigned i = ia; i < l->o->count; i++) l->o->it[i].lift = 1;
    if (l->nf >= FLOATS) { int n = l->fb; for (int i = l->fb; i < l->nf; i++) if (flts[i].bot > y) flts[n++] = flts[i]; l->nf = n; }   /* those that ended above can touch nothing more */
    if (l->nf < FLOATS && fh > 0) { struct flt *f = &flts[l->nf++]; f->side = s->floated; f->x0 = fx; f->x1 = fx + fw; f->top = y; f->bot = y + fh; }
}
static void floats_in(struct L *l, int from, int to, int x, int y, int w, int depth) {   /* the floats among inline content, at its first line */
    for (int c = from; c >= 0 && c != to; c = l->d->n[c].next) {
        if (l->d->n[c].type != DOM_ELEM) continue;
        const struct css_style *s = S(l, c); if (skipped(s)) continue;
        if (s->floated) place_float(l, c, x, y, w);
        else if (!blocky(s) && s->display != CSS_D_INLINE_BLOCK && !replaced(l, c) && depth < DEPTH) floats_in(l, l->d->n[c].child, -1, x, y, w, depth + 1);
    }
}
static int lead(const struct L *l, int c, int w, int depth) {   /* the top margin that the next box in the flow from c on brings, with its first child's when they collapse */
    for (; c >= 0; c = l->d->n[c].next) {
        if (l->d->n[c].type == DOM_TEXT) { for (unsigned i = 0; i < l->d->n[c].tlen; i++) if (!ws(l->d->n[c].text[i])) return 0; continue; }
        if (l->d->n[c].type != DOM_ELEM) continue;
        const struct css_style *s = S(l, c); if (skipped(s) || s->floated) continue;
        if (!blocky(s)) return 0;
        struct edges e; edges_of(s, w, &e);
        return e.bt || e.pt || s->clip || s->flexbox || s->display == CSS_D_TABLE || depth > 8 ? e.mt : coll(e.mt, lead(l, l->d->n[c].child, w, depth + 1));
    }
    return 0;
}
static struct fl flow(struct L *l, int k, int x, int y, int w, int pend) {
    struct fl f = { y, pend, 0, 0, 0, 0 }; int open = l->open; l->open = 0;   /* open: this box's top margin still collapses with what comes first in it */
    int c = l->d->n[k].child;
    while (c >= 0) {
        const struct css_style *s = l->d->n[c].type == DOM_ELEM ? S(l, c) : 0;
        if (s && skipped(s)) { c = l->d->n[c].next; continue; }
        if (s && blocky(s) && !s->floated) {
            struct edges e; edges_of(s, w, &e);
            int bx = x, bw = w, at = f.end + coll(f.pend, e.mt), pushed = 0;
            if (s->clear && l->nf > l->fb) {
                int low = at; for (int i = l->fb; i < l->nf; i++) if (s->clear & flts[i].side && flts[i].bot > low) low = flts[i].bot;
                if (low > at) { f.end = low - e.mt; f.pend = 0; at = low; }
            }
            if (l->nf > l->fb && (s->clip || s->flexbox || s->display == CSS_D_TABLE || replaced(l, c))) {   /* a box with its own lines stands beside a float, or below it */
                int mn, mx; intrinsic(l, c, &mn, &mx, l->depth);
                if (replaced(l, c)) { for (int nx; (nx = beside(l, at, &bx, &bw)) > at && bw < mn; bx = x, bw = w) { at = nx; f.end = nx - e.mt; f.pend = 0; } }
                else {   /* its sizes and margins are the container's; only its border box must clear the floats, its margins may lie under them */
                    int set = sized(s->width), need = set ? len(s->width, w) + (s->border_box ? 0 : e.bl + e.br + e.pl + e.pr) : mn - e.ml - e.mr, al = s->margin[3].unit == CSS_AUTO, ar = s->margin[1].unit == CSS_AUTO, lo, hi;
                    for (;;) {
                        bx = x; bw = w; int nx = beside(l, at, &bx, &bw);
                        lo = x + e.ml > bx ? x + e.ml : bx; hi = x + w - e.mr < bx + bw ? x + w - e.mr : bx + bw; if (set && hi < bx + bw) hi = bx + bw;
                        if (nx <= at || hi - lo >= need) break;
                        at = nx; f.end = nx - e.mt; f.pend = 0;
                    }
                    if ((bx != x || bw != w) && ov_push(c, s)) {
                        struct css_style *o = &ov[nov - 1].s;
                        if (set) { o->width.v = len(s->width, w); o->width.unit = CSS_PX; }
                        if (sized(s->max_width)) { o->max_width.v = len(s->max_width, w); o->max_width.unit = CSS_PX; }
                        if (sized(s->min_width)) { o->min_width.v = len(s->min_width, w); o->min_width.unit = CSS_PX; }
                        for (int j = 0; j < 4; j++) {
                            if (s->margin[j].unit == CSS_PCT) { o->margin[j].v = len(s->margin[j], w); o->margin[j].unit = CSS_PX; }
                            if (s->padding[j].unit == CSS_PCT) { o->padding[j].v = len(s->padding[j], w); o->padding[j].unit = CSS_PX; }
                        }
                        bx = lo - (al ? 0 : e.ml); bw = hi - bx + (ar ? 0 : e.mr); pushed = 1;
                    } else { bx = x; bw = w; }
                }
            }
            if (replaced(l, c)) {   /* display: block on a picture or a control */
                unsigned ia = l->o->count; int rw, rh; replaced_box(l, c, s, bw, &rw, &rh);
                int al = s->margin[3].unit == CSS_AUTO, ar = s->margin[1].unit == CSS_AUTO, rest = bw - rw > 0 ? bw - rw : 0;
                shift(l, ia, l->o->count, bx + (al ? ar ? rest / 2 : rest : 0), at - e.mt);
                if (!f.first_set) { f.first = at; f.first_set = 1; }
                f.end = at - e.mt + rh - e.mb; f.pend = e.mb;
                c = l->d->n[c].next; continue;
            }
            struct res r = block(l, c, bx, f.end, bw, f.pend); nov -= pushed;
            if (r.top != r.bottom || r.base_set) { if (!f.first_set) { f.first = r.top; f.first_set = 1; } }
            if (r.base_set && !f.base_set) { f.base = r.base; f.base_set = 1; }
            f.end = r.bottom; f.pend = r.mb;
            c = l->d->n[c].next; continue;
        }
        int to = c; while (to >= 0) { const struct css_style *t = l->d->n[to].type == DOM_ELEM ? S(l, to) : 0; if (t && !skipped(t) && blocky(t) && !t->floated) break; to = l->d->n[to].next; }
        floats_in(l, c, to, x, f.end + (open && !f.first_set && !has_inline_content(l, k, c, to) ? coll(f.pend, lead(l, to, w, 0)) : f.pend), w, 0);
        if (has_inline_content(l, k, c, to)) {
            f.end += f.pend; f.pend = 0;
            if (!f.first_set) { f.first = f.end; f.first_set = 1; }
            int fb = 0, lb = 0;
            int h = inline_run(l, k, c, to, x, f.end, w, &fb, &lb, !f.base_set && f.end == f.first);
            if (h && !f.base_set) { f.base = fb; f.base_set = 1; }
            f.end += h;
        }
        c = to;
    }
    return f;
}
static void fill(struct L *l, const struct css_style *s, int slot, int x, int y, int w, int h);

/* ---- flexbox (26.20.0) ----
   One line, or several with flex-wrap; grow, shrink, basis, order, gap, auto margins, justify-content, align-items and
   align-self. ponytail: a column's items take their own heights (grow only spreads them), and align-content is start. */
struct fi { int node, to, ml, mr, mt, mb, base, min, max, w, grow, shrink, al, ar, order, h, up, slot; unsigned ia, ib; unsigned char frozen, mark; short gc, gr, cs, rs; };   /* widths are border boxes; h is the margin box's */
#define FLEX_ITEMS 1024
static struct fi fis[FLEX_ITEMS]; static unsigned ftop;
static void flex_lay(struct L *l, int k, struct fi *t, int cw, int x, int y, int minh) {   /* item t with its border box at x and its margin box's top at y */
    t->ia = l->o->count; t->slot = -1;
    if (t->to != -2) { int fb = 0, lb = 0; t->h = inline_run(l, k, t->node, t->to, x, y, t->w, &fb, &lb, 0); t->up = fb - y; t->ib = l->o->count; return; }
    int c = t->node; struct edges e; const struct css_style *cs = S(l, c); edges_of(cs, cw, &e);
    int fw = e.bl + e.br + e.pl + e.pr, fh = e.bt + e.bb + e.pt + e.pb;
    if (!ov_push(c, cs)) { t->h = t->up = 0; t->ib = t->ia; return; }
    struct css_style *o = &ov[nov - 1].s;
    o->width.unit = CSS_PX; o->width.px = 0; o->width.v = t->w - (cs->border_box ? 0 : fw); if (o->width.v < 0) o->width.v = 0;
    o->margin[1].unit = o->margin[3].unit = CSS_PX; o->margin[1].v = o->margin[3].v = 0;
    o->floated = 0; o->max_width.unit = CSS_NONE; o->min_width.unit = CSS_AUTO;
    if (minh >= 0) { o->min_height.unit = CSS_PX; o->min_height.v = minh - (cs->border_box ? 0 : fh); }
    if (o->display != CSS_D_TABLE && o->display != CSS_D_LIST_ITEM) o->display = CSS_D_INLINE_BLOCK;
    if (replaced(l, c)) { int rw, rh; t->up = replaced_box(l, c, o, cw, &rw, &rh); t->h = rh; shift(l, t->ia, l->o->count, x, y); }
    else { struct res r = block(l, c, x, y, cw, 0); t->h = r.bottom + r.mb - y; t->up = r.base_set ? r.base - y : t->h; t->slot = r.slot; }
    nov--; t->ib = l->o->count;
}
static void fi_turn(unsigned i, unsigned j) { for (; i + 1 < j; i++) { j--; struct fi t = fis[i]; fis[i] = fis[j]; fis[j] = t; } }
static int fi_take(struct L *l, int *cp, int w, int col, struct fi *out) {   /* the child at *cp as an item, *cp moved past it; 0: it makes none */
    int c = *cp; struct fi t = { 0 }; t.node = c; t.to = -2; t.max = 1 << 28; t.shrink = FX;
    if (l->d->n[c].type == DOM_TEXT) {
        int to; if (!text_run(l, c, &to)) { *cp = to; return 0; }
        struct intr r = { 0 }; for (; c != to; c = l->d->n[c].next) intr_text(l, S(l, c), l->d->n[c].text, l->d->n[c].tlen, &r);
        t.to = to; t.min = r.minw; t.base = r.line > r.maxw ? r.line : r.maxw;
    } else {
        c = l->d->n[c].next;
        *cp = c; if (l->d->n[t.node].type != DOM_ELEM) return 0;
        const struct css_style *cs = S(l, t.node); if (skipped(cs)) return 0;
        struct edges e, z; edges_of(cs, w, &e); edges_of(cs, 0, &z);
        int fr = e.bl + e.br + e.pl + e.pr, add = cs->border_box ? 0 : fr, mn, mx;
        t.ml = e.ml; t.mr = e.mr; t.mt = e.mt; t.mb = e.mb; t.grow = cs->grow; t.shrink = cs->shrink; t.order = cs->order;
        t.al = cs->margin[3].unit == CSS_AUTO; t.ar = cs->margin[1].unit == CSS_AUTO;
        int given = sized(cs->width) ? len(cs->width, w) + add : -1;
        int pushed = given >= 0 && !replaced(l, t.node) && ov_push(t.node, cs); if (pushed) ov[nov - 1].s.width.unit = CSS_AUTO;
        intrinsic(l, t.node, &mn, &mx, l->depth); if (pushed) nov--;
        mn -= z.ml + z.mr; mx -= z.ml + z.mr;
        t.base = !col && sized(cs->basis) ? len(cs->basis, w) + add : given >= 0 ? given : mx;
        if (t.base < fr) t.base = fr;
        if (sized(cs->max_width)) { t.max = len(cs->max_width, w) + add; if (mn > t.max) mn = t.max; }
        t.min = sized(cs->min_width) ? len(cs->min_width, w) + add : cs->clip ? fr : given >= 0 && given < mn ? given : mn;
    }
    *cp = c; *out = t; return 1;
}
static __attribute__((noinline)) struct fl flexbox(struct L *l, int k, int x, int y, int w, int hh, int minh) {   /* hh: the content height the style sets, or -1 */
    const struct css_style *s = S(l, k);
    int col = s->fdir >= 2, rev = s->fdir & 1, wrap = s->wrap && !col, just = s->justify, items = s->items, gm = s->gap[col ? 0 : 1], gc = s->gap[0];
    struct fl f = { y, 0, y, 1, 0, 0 };
    unsigned a0 = ftop;
    for (int c = l->d->n[k].child; c >= 0; ) {
        if (ftop >= FLEX_ITEMS) { ftop = a0; return flow(l, k, x, y, w, 0); }   /* more items than fit: one under another */
        struct fi t; if (!fi_take(l, &c, w, col, &t)) continue;
        unsigned j = ftop++; while (j > a0 && fis[j - 1].order > t.order) { fis[j] = fis[j - 1]; j--; }
        fis[j] = t;
    }
    unsigned n = ftop;
    if (rev && col) fi_turn(a0, n);
    if (rev && just <= CSS_F_END) just = CSS_F_END - just;
    if (n == a0) return f;
    int yy = y;
    if (col) {
        for (unsigned i = a0; i < n; i++) {
            struct fi *t = &fis[i]; const struct css_style *cs = t->to == -2 ? S(l, t->node) : 0;
            int al = cs && cs->self != CSS_F_AUTO ? cs->self : items, av = w - t->ml - t->mr;
            t->w = cs && sized(cs->width) ? t->base : al == CSS_F_STRETCH && !t->al && !t->ar && !(cs && replaced(l, t->node)) ? av : t->base < av ? t->base : av > t->min ? av : t->min;
            if (t->w > t->max) t->w = t->max;
            if (t->w < t->min) t->w = t->min;
            int rest = av - t->w, dx = t->al || t->ar ? rest > 0 ? t->al ? t->ar ? rest / 2 : rest : 0 : 0 : al == CSS_F_CENTER ? rest / 2 : al == CSS_F_END ? rest : 0;
            if (i > a0) yy += gm;
            flex_lay(l, k, t, w, x + t->ml + dx, yy, -1); yy += t->h;
        }
        int rest = (hh >= 0 ? hh : minh) - (yy - y); long sum = 0; for (unsigned i = a0; i < n; i++) sum += fis[i].grow;
        if (rest > 0) {
            int cnt = (int)(n - a0); long d = just == CSS_F_CENTER ? rest / 2 : just == CSS_F_END ? rest : just == CSS_F_AROUND ? rest / cnt / 2 : just == CSS_F_EVENLY ? rest / (cnt + 1) : 0;
            int step = just == CSS_F_BETWEEN && cnt > 1 ? rest / (cnt - 1) : just == CSS_F_AROUND ? rest / cnt : just == CSS_F_EVENLY ? rest / (cnt + 1) : 0;
            if (sum) d = 0;
            int autos = 0; for (unsigned i = a0; i < n && !sum; i++) if (fis[i].to == -2) autos += (S(l, fis[i].node)->margin[0].unit == CSS_AUTO) + (S(l, fis[i].node)->margin[2].unit == CSS_AUTO);
            if (autos) { d = 0; step = 0; }   /* 26.26.0: margin-top: auto takes what is left, before justify-content does */
            for (unsigned i = a0; i < n; i++) {
                const struct css_style *cs = autos && fis[i].to == -2 ? S(l, fis[i].node) : 0; if (cs && cs->margin[0].unit == CSS_AUTO) d += rest / autos;
                shift(l, fis[i].ia, fis[i].ib, 0, (int)d); fis[i].up += (int)d; d += sum ? (long)rest * fis[i].grow / sum : step;
                if (cs && cs->margin[2].unit == CSS_AUTO) d += rest / autos;
            }
            yy += rest;
        }
        f.base = y + fis[a0].up; f.base_set = 1;
    } else for (unsigned a = a0; a < n; ) {
        unsigned b = a; long use = 0;
        for (; b < n; b++) {
            struct fi *t = &fis[b]; t->w = t->base > t->max ? t->max : t->base; if (t->w < t->min) t->w = t->min;
            long add = t->w + t->ml + t->mr + (b > a ? gm : 0); if (wrap && b > a && use + add > w) break; use += add;
        }
        if (rev) fi_turn(a, b);   /* each line is turned round, not the list: the first items stay on the first line */
        int cnt = (int)(b - a); long avail = w - (long)(cnt - 1) * gm; for (unsigned i = a; i < b; i++) avail -= fis[i].ml + fis[i].mr;
        int grow = use < w, open = 0;
        for (unsigned i = a; i < b; i++) { struct fi *t = &fis[i]; t->frozen = !(grow ? t->grow : t->shrink) || (grow ? t->base > t->w : t->base < t->w); open += !t->frozen; }
        while (open) {   /* the specification's loop: share, clamp, freeze what was clamped the way the total went */
            long room = avail, sum = 0, viol = 0;
            for (unsigned i = a; i < b; i++) { struct fi *t = &fis[i]; room -= t->frozen ? t->w : t->base; if (!t->frozen) sum += grow ? t->grow : (long)t->shrink * t->base / FX; }
            if (!sum || (grow ? room < 0 : room > 0)) room = 0;
            if (grow && sum < FX) room = room * sum / FX;
            for (unsigned i = a; i < b; i++) { struct fi *t = &fis[i]; if (t->frozen) continue;
                long v = t->base + (sum ? room * (grow ? t->grow : (long)t->shrink * t->base / FX) / sum : 0), u = v > t->max ? t->max : v; if (u < t->min) u = t->min;
                t->mark = u > v ? 1 : u < v ? 2 : 0; viol += u - v; t->w = (int)u; }
            for (unsigned i = a; i < b; i++) { struct fi *t = &fis[i]; if (!t->frozen && (!viol || t->mark == (viol > 0 ? 1 : 2))) { t->frozen = 1; open--; } }
        }
        long rest = avail; int autos = 0; for (unsigned i = a; i < b; i++) { rest -= fis[i].w; autos += fis[i].al + fis[i].ar; }
        int per = autos && rest > 0 ? (int)(rest / autos) : 0; if (autos && rest > 0) rest = 0;
        int jd = rest < 0 && just >= CSS_F_BETWEEN ? CSS_F_START : just;
        int lead = jd == CSS_F_CENTER ? (int)(rest / 2) : jd == CSS_F_END ? (int)rest : jd == CSS_F_AROUND ? (int)(rest / cnt / 2) : jd == CSS_F_EVENLY ? (int)(rest / (cnt + 1)) : 0;
        int step = jd == CSS_F_BETWEEN && cnt > 1 ? (int)(rest / (cnt - 1)) : jd == CSS_F_AROUND ? (int)(rest / cnt) : jd == CSS_F_EVENLY ? (int)(rest / (cnt + 1)) : 0;
        int lineh = 0; unsigned mark = l->o->count;
        for (int pass = 0; pass < 2; pass++) {
            int xx = x + lead, again = 0, above = 0, below = 0, tall = lineh;
            for (unsigned i = a; i < b; i++) {
                struct fi *t = &fis[i]; const struct css_style *cs = t->to == -2 ? S(l, t->node) : 0;
                int al = cs && cs->self != CSS_F_AUTO ? cs->self : items, grows = cs && al == CSS_F_STRETCH && cs->flexbox && cs->height.unit == CSS_AUTO;
                xx += t->ml + (t->al ? per : 0);
                flex_lay(l, k, t, w, xx, yy, pass && grows ? tall - t->mt - t->mb : -1);
                xx += t->w + t->mr + (t->ar ? per : 0) + gm + step;
                if (al == CSS_F_BASELINE) { if (t->up > above) above = t->up; if (t->h - t->up > below) below = t->h - t->up; }
                else if (t->h > lineh) lineh = t->h;
                again |= grows;
            }
            if (above + below > lineh) lineh = above + below;
            if (!wrap) { if (hh >= 0) lineh = hh; else if (lineh < minh) lineh = minh; }
            if (!pass) {   /* a stretched item that is a flexbox itself centres its own items in the line's height */
                int need = 0; if (again) for (unsigned i = a; i < b; i++) need |= fis[i].h < lineh;
                if (need && l->flexd < 2) { l->flexd++; l->o->count = mark; continue; }
            } else l->flexd--;
            for (unsigned i = a; i < b; i++) {
                struct fi *t = &fis[i]; const struct css_style *cs = t->to == -2 ? S(l, t->node) : 0;
                int al = cs && cs->self != CSS_F_AUTO ? cs->self : items, room = lineh - t->h;
                int mt = cs && cs->margin[0].unit == CSS_AUTO, mb = cs && cs->margin[2].unit == CSS_AUTO;
                int dy = mt || mb ? room > 0 ? mt ? mb ? room / 2 : room : 0 : 0 : al == CSS_F_CENTER ? room / 2 : al == CSS_F_END ? room : al == CSS_F_BASELINE ? above - t->up : 0;
                if (dy) { shift(l, t->ia, t->ib, 0, dy); t->up += dy; }
                else if (al == CSS_F_STRETCH && cs && room > 0 && !mt && !mb && cs->height.unit == CSS_AUTO && !replaced(l, t->node)) {
                    int q = box_at(l, t->ia, t->ib, t->node);
                    if (q >= 0) { struct lay_item *it = &l->o->it[q]; it->h = lineh - t->mt - t->mb; fill(l, cs, t->slot, it->x, it->y, it->w, it->h); }
                }
            }
            break;
        }
        if (a == a0) { f.base = y + fis[rev ? b - 1 : a].up; f.base_set = 1; }
        yy += lineh; a = b; if (a < n) yy += gc;
    }
    ftop = a0; f.end = yy; return f;
}
/* ---- grid (26.26.0) ----
   Columns from grid-template-columns (px, %, fr, auto, minmax(), repeat() with auto-fill and auto-fit), rows as tall as what is
   in them or as grid-template-rows says, gaps, grid-column and grid-row by line number and span, both automatic flows,
   justify-items, align-items and their -self. ponytail: named lines and areas place nothing (the item flows), tracks an item
   pushes past the template's last column are cut to it, and dense packing is not done. */
static void grid_span(struct gt *t, int a, int n, int gap, int need, int most) {   /* an item over several tracks: what it lacks goes to those its content may widen */
    int have = (n - 1) * gap, lim = have, can = 0, fr = 0; for (int i = a; i < a + n; i++) { have += t[i].base; lim += t[i].lim; fr |= t[i].fr; }
    if (fr) { for (int i = a; i < a + n; i++) can += t[i].fr && t[i].lo; if (can && need > have) for (int i = a; i < a + n; i++) if (t[i].fr && t[i].lo) t[i].base += (need - have) / can; return; }   /* over an fr track, only that one gives */
    for (int i = a; i < a + n; i++) can += t[i].lo;
    if (!can) return;
    int more = need > have ? (need - have) / can : 0, up = most > lim ? (most - lim) / can : 0;
    for (int i = a; i < a + n; i++) if (t[i].lo) { t[i].base += more; t[i].lim += up; if (t[i].lim < t[i].base) t[i].lim = t[i].base; }
}
static void grid_size(struct gt *t, int n, int room, int stretch) {   /* room: what the tracks share, gaps taken out; below 0 nothing to share */
    long used = 0, frs = 0; int open = 0;
    for (int i = 0; i < n; i++) { t[i].size = t[i].base; if (t[i].fr) frs += t[i].fr; else { used += t[i].base; open += t[i].lim > t[i].base; } }
    long rest = room - used; for (int i = 0; i < n; i++) if (t[i].fr) rest -= t[i].base;
    while (open && rest > 0) {   /* the content-sized ones up to their most, evenly */
        long each = rest / open; if (!each) break;
        open = 0;
        for (int i = 0; i < n; i++) if (!t[i].fr && t[i].size < t[i].lim) { long add = t[i].lim - t[i].size; if (add > each) add = each; t[i].size += (int)add; rest -= add; open += t[i].size < t[i].lim; }
    }
    if (frs && room >= 0) {   /* then the fr: one whose least is more than its share keeps its least */
        long left = room; for (int i = 0; i < n; i++) { if (!t[i].fr) left -= t[i].size; t[i].at = 0; }
        for (int again = 1; again; ) {
            again = 0; long per = frs < FX ? FX : frs;
            for (int i = 0; i < n && frs; i++) if (t[i].fr && !t[i].at && (left > 0 ? left * t[i].fr / per : 0) < t[i].base) { t[i].at = 1; t[i].size = t[i].base; left -= t[i].base; frs -= t[i].fr; again = 1; break; }
            long sum = 0, was = 0; if (!again) for (int i = 0; i < n; i++) if (t[i].fr && !t[i].at) { sum += t[i].fr; long to = left > 0 ? left * sum / per : 0; t[i].size = (int)(to - was); was = to; }   /* the last 1/64ths go to the later ones, as in Chrome */
        }
    } else if (stretch && rest > 0) {
        int autos = 0; for (int i = 0; i < n; i++) autos += t[i].hi && !t[i].fr;
        if (autos) for (int i = 0; i < n; i++) if (t[i].hi && !t[i].fr) t[i].size += (int)(rest / autos);
    }
}
static int grid_line(const struct css_place *p, int n, int *span) {   /* its first track, or -1 to flow; n: the template's tracks */
    int a = p->from, b = p->to, s = p->span < 1 ? 1 : p->span;
    if (a < 0) { a = n + 2 + a; if (a < 1) a = 1; }
    if (b < 0) { b = n + 2 + b; if (b < 1) b = 1; }
    if (a && b) { if (b < a) { int t = a; a = b; b = t; } s = b > a ? b - a : 1; } else if (b) a = b > s ? b - s : 1;
    *span = s; return a ? a - 1 : -1;
}
static int grid_free(int a, int b, unsigned long long bits, int bs) { for (int i = 0; i < bs && b + i < GRID_ROWS; i++) if (gocc[b + i] & bits << a) return 0; return 1; }
static int grid_place(struct L *l, unsigned a0, unsigned n, int na, int nb, int down) {   /* a: along the flow, na tracks; b: across it, as many as it takes. Returns how many it took */
    for (int i = 0; i < GRID_ROWS; i++) gocc[i] = 0;
    int ca = 0, cb = 0, most = nb;
    for (int pass = 0; pass < 2; pass++) for (unsigned i = a0; i < n; i++) {   /* those with both lines first */
        struct fi *t = &fis[i]; static const struct css_place none = { 0, 0, 1 };
        const struct css_style *cs = t->to == -2 ? S(l, t->node) : 0; int as, bs;
        int a = grid_line(cs ? down ? &cs->grow_ : &cs->gcol : &none, na, &as), b = grid_line(cs ? down ? &cs->gcol : &cs->grow_ : &none, nb, &bs);
        if ((a >= 0 && b >= 0) != !pass) continue;
        if (as > na) as = na;
        if (a + as > na) a = na - as;
        if (bs > 64) bs = 64;
        unsigned long long bits = as >= 64 ? ~0ull : (1ull << as) - 1;
        if (a >= 0 && b < 0) { b = a < ca ? cb + 1 : cb; while (b < GRID_ROWS - bs && !grid_free(a, b, bits, bs)) b++; ca = a; cb = b; }
        else if (b >= 0 && a < 0) { for (a = 0; a + as < na && !grid_free(a, b, bits, bs); ) a++; }
        else if (a < 0) {
            for (a = ca, b = cb; b < GRID_ROWS - bs; a++) { if (a + as > na) { a = -1; b++; continue; } if (grid_free(a, b, bits, bs)) break; }
            if (a < 0) a = 0;
            ca = a + as; cb = b;
        }
        if (b > GRID_ROWS - bs) b = GRID_ROWS - bs;
        for (int q = 0; q < bs; q++) gocc[b + q] |= bits << a;
        if (b + bs > most) most = b + bs;
        if (down) { t->gc = (short)b; t->gr = (short)a; t->cs = (short)bs; t->rs = (short)as; } else { t->gc = (short)a; t->gr = (short)b; t->cs = (short)as; t->rs = (short)bs; }
    }
    return most;
}
static __attribute__((noinline)) struct fl grid(struct L *l, int k, int x, int y, int w, int hh, int minh) {
    const struct css_style *s = S(l, k); struct fl f = { y, 0, y, 1, 0, 0 };
    unsigned a0 = ftop, g0 = gtop; int gx = s->gap[1], gy = s->gap[0], down = s->gflow;
    for (int c = l->d->n[k].child; c >= 0; ) {
        if (ftop >= FLEX_ITEMS) { ftop = a0; return flow(l, k, x, y, w, 0); }
        struct fi t; if (!fi_take(l, &c, w, 0, &t)) continue;
        unsigned j = ftop++; while (j > a0 && fis[j - 1].order > t.order) { fis[j] = fis[j - 1]; j--; }
        fis[j] = t;
    }
    unsigned n = ftop; if (n == a0) return f;
    int room = (int)(GTS - gtop); if (room < 64 + 8) { ftop = a0; return flow(l, k, x, y, w, 0); }
    struct gt *ct = &gts[gtop]; int tc = grid_tracks(css_grid(s->gcols), w, gx, (int)(n - a0), ct, 64), nc = tc ? tc : 1;
    static struct gt spell[64]; int tr = grid_tracks(css_grid(s->grows), hh, gy, (int)(n - a0), spell, 64), nr;
    struct gt each = { 0, 0, 0, 0, 0, 1, 1 }, one; if (grid_tracks(css_grid(s->gauto), w, 0, 0, &one, 1)) each = one;
    if (down) { nr = tr ? tr : 1; nc = grid_place(l, a0, n, nr, nc, 1); } else nr = grid_place(l, a0, n, nc, tr, 0);
    if (nc + nr > room) { ftop = a0; return flow(l, k, x, y, w, 0); }
    static const struct gt byrow = { 0, 0, 0, 0, 0, 1, 1 };
    for (int i = tc; i < nc; i++) ct[i] = down ? each : byrow;
    struct gt *rt = ct + nc; for (int i = 0; i < nr; i++) rt[i] = i < tr ? spell[i] : down ? byrow : each;
    gtop += (unsigned)(nc + nr);
    /* the columns */
    for (int pass = 0; pass < 2; pass++) for (unsigned i = a0; i < n; i++) {
        struct fi *t = &fis[i]; int out = t->ml + t->mr, mn = t->min + out, mx = (t->base > t->max ? t->max : t->base > t->min ? t->base : t->min) + out;
        if (!pass && t->cs == 1) { struct gt *q = &ct[t->gc]; if (q->lo && mn > q->base) q->base = mn; if (q->hi && mx > q->lim) q->lim = mx; if (q->lim < q->base) q->lim = q->base; }
        if (pass && t->cs > 1) grid_span(&ct[t->gc], 0, t->cs, gx, mn, mx);
    }
    grid_size(ct, nc, w - (nc - 1) * gx, s->justify == CSS_F_START);
    long used = (long)(nc - 1) * gx; for (int i = 0; i < nc; i++) used += ct[i].size;
    int rest = w > used ? (int)(w - used) : 0, just = s->justify;
    int at = just == CSS_F_CENTER ? rest / 2 : just == CSS_F_END ? rest : just == CSS_F_AROUND ? rest / nc / 2 : just == CSS_F_EVENLY ? rest / (nc + 1) : 0;
    int step = just == CSS_F_BETWEEN && nc > 1 ? rest / (nc - 1) : just == CSS_F_AROUND ? rest / nc : just == CSS_F_EVENLY ? rest / (nc + 1) : 0;
    for (int i = 0; i < nc; i++) { ct[i].at = at; at += ct[i].size + gx + step; }
    /* the items, each in its columns; then the rows, as tall as they need; a stretched box that lays out its own line or grid once more at its full height */
    unsigned mark = l->o->count;
    for (int pass = 0; pass < 2; pass++) {
        for (unsigned i = a0; i < n; i++) {
            struct fi *t = &fis[i]; const struct css_style *cs = t->to == -2 ? S(l, t->node) : 0; int last = t->gc + t->cs - 1, area = ct[last].at + ct[last].size - ct[t->gc].at;
            int ji = cs && cs->gself != CSS_F_AUTO ? cs->gself : s->gitems, al = cs && cs->self != CSS_F_AUTO ? cs->self : s->items, mn = t->min, mx = t->max;
            if (cs) { struct edges e; edges_of(cs, area, &e); t->ml = e.ml; t->mr = e.mr; t->mt = e.mt; t->mb = e.mb;
                int add = cs->border_box ? 0 : e.bl + e.br + e.pl + e.pr;
                if (sized(cs->width)) t->base = len(cs->width, area) + add;
                if (sized(cs->max_width)) mx = len(cs->max_width, area) + add;
                if (sized(cs->min_width)) mn = len(cs->min_width, area) + add; else if (mn > mx) mn = mx; }
            int av = area - t->ml - t->mr, own = cs && (sized(cs->width) || replaced(l, t->node));
            t->w = own ? t->base : ji == CSS_F_STRETCH && !t->al && !t->ar ? av : t->base < av ? t->base : av;
            if (t->w > mx) t->w = mx;
            if (t->w < mn && (own || sized(cs ? cs->min_width : (struct css_len){ 0, CSS_AUTO, 0 }))) t->w = mn;
            if (t->w < 0) t->w = 0;
            int over = av - t->w, dx = t->al || t->ar ? over > 0 ? t->al ? t->ar ? over / 2 : over : 0 : 0 : ji == CSS_F_CENTER ? over / 2 : ji == CSS_F_END ? over : 0;
            int tall = 0; if (pass) { int q = t->gr + t->rs - 1; tall = rt[q].at + rt[q].size - rt[t->gr].at - t->mt - t->mb; }
            t->frozen = cs && al == CSS_F_STRETCH && cs->flexbox && cs->height.unit == CSS_AUTO;
            flex_lay(l, k, t, area, x + ct[t->gc].at + t->ml + dx, y, pass && t->frozen ? tall : -1);
        }
        for (int i = 0; i < nr; i++) { rt[i].base = i < tr && !rt[i].lo ? rt[i].base : 0; }
        for (int q = 0; q < 2; q++) for (unsigned i = a0; i < n; i++) {
            struct fi *t = &fis[i]; struct gt *r = &rt[t->gr];
            if (!q && t->rs == 1) { if (r->lo && t->h > r->base) r->base = t->h; if ((r->hi || r->lo) && r->base > r->lim) r->lim = r->base; }
            if (q && t->rs > 1) grid_span(r, 0, t->rs, gy, t->h, t->h);
        }
        int all = hh >= 0 ? hh : minh > 0 ? minh : -1; long need = (long)(nr - 1) * gy;
        if (hh < 0) { long per = 0; for (int i = 0; i < nr; i++) if (rt[i].fr) { long p = (long)rt[i].base * FX / rt[i].fr; if (p > per) per = p; } for (int i = 0; i < nr; i++) if (rt[i].fr) rt[i].base = (int)(per * rt[i].fr / FX); }   /* with no height to share, the fr rows keep their proportions */
        for (int i = 0; i < nr; i++) { if (rt[i].lim < rt[i].base || rt[i].lo) rt[i].lim = rt[i].base; need += rt[i].lim; }
        grid_size(rt, nr, all > need ? all - (nr - 1) * gy : (int)(need - (long)(nr - 1) * gy), 1);
        int ry = 0, again = 0; for (int i = 0; i < nr; i++) { rt[i].at = ry; ry += rt[i].size + gy; }
        f.end = y + ry - gy;
        for (unsigned i = a0; i < n; i++) { int q = fis[i].gr + fis[i].rs - 1; again |= fis[i].frozen && fis[i].h < rt[q].at + rt[q].size - rt[fis[i].gr].at; }
        if (!pass && again && l->flexd < 2) { l->flexd++; l->o->count = mark; continue; }
        if (pass) l->flexd--;
        break;
    }
    for (unsigned i = a0; i < n; i++) {
        struct fi *t = &fis[i]; const struct css_style *cs = t->to == -2 ? S(l, t->node) : 0; int q = t->gr + t->rs - 1, area = rt[q].at + rt[q].size - rt[t->gr].at, over = area - t->h;
        int al = cs && cs->self != CSS_F_AUTO ? cs->self : s->items, mt = cs && cs->margin[0].unit == CSS_AUTO, mb = cs && cs->margin[2].unit == CSS_AUTO;
        int dy = rt[t->gr].at + (mt || mb ? over > 0 ? mt ? mb ? over / 2 : over : 0 : 0 : al == CSS_F_CENTER ? over / 2 : al == CSS_F_END ? over : 0);
        shift(l, t->ia, t->ib, 0, dy); t->up += dy;
        if (al == CSS_F_STRETCH && cs && over > 0 && !mt && !mb && cs->height.unit == CSS_AUTO && !cs->aspect && !replaced(l, t->node)) {
            int b = box_at(l, t->ia, t->ib, t->node);
            if (b >= 0) { struct lay_item *it = &l->o->it[b]; it->h = area - t->mt - t->mb; fill(l, cs, t->slot, it->x, it->y, it->w, it->h); }
        }
    }
    f.base = y + fis[a0].up - 0; f.base_set = 1; if (f.base < y) f.base = y;
    ftop = a0; gtop = g0; return f;
}
static struct res table(struct L *l, int k, int x, int y, int cw, int pend);
static void hold(const struct L *l, const struct css_style *s, struct fl *f, int top) {   /* 26.20.0: an ::after that clears: the box ends below its floats */
    if (!s->clearfix) return;
    int low = f->end; for (int i = l->fb; i < l->nf; i++) if (flts[i].bot > low) low = flts[i].bot;
    if (low > f->end) { f->end = low; f->pend = 0; if (!f->first_set) { f->first = top; f->first_set = 1; } }
}
static int rounded(const struct css_style *s) {   /* 26.26.0: 1: round corners; 2: and one even border round them */
    if (!(s->round[0] | s->round[1] | s->round[2] | s->round[3])) return 0;
    int w = s->border_w[0], even = w > 0 && s->border_style[0] < 7; for (int j = 1; j < 4; j++) even &= s->border_w[j] == w && s->border_c[j] == s->border_c[0] && s->border_style[j] == s->border_style[0];
    return 1 + even;
}
static int reserve(struct L *l, const struct css_style *s, int k, int *n) {   /* background and four borders, filled in later */
    int first = -1; *n = 0;
    int rd = rounded(s);
    if (s->background) { first = emit(l, LAY_RECT, 0, 0, 0, 0, s->background, k, s); if (first >= 0) { (*n)++; l->o->it[first].trail = rd > 0; } }
    if (rd == 2) { int i = emit(l, LAY_RECT, 0, 0, 0, 0, s->border_c[0], k, s); if (i >= 0) { if (first < 0) first = i; (*n)++; l->o->it[i].trail = 1; l->o->it[i].lead = s->border_w[0]; } return first; }   /* one ring, not four lines */
    for (int j = 0; j < 4; j++) if (s->border_w[j]) { int i = emit(l, LAY_RECT, 0, 0, 0, 0, s->border_c[j], k, s); if (i >= 0) { if (first < 0) first = i; (*n)++; } }
    return first;
}
static void fill(struct L *l, const struct css_style *s, int slot, int x, int y, int w, int h) {
    if (slot < 0) return;
    unsigned i = (unsigned)slot;
    if (s->background) { struct lay_item *it = &l->o->it[i++]; it->x = x; it->y = y; it->w = w; it->h = h; }
    if (rounded(s) == 2) { if (i < l->o->count) { struct lay_item *it = &l->o->it[i]; it->x = x; it->y = y; it->w = w; it->h = h; } return; }
    int bt = s->border_w[0], br = s->border_w[1], bb = s->border_w[2], bl = s->border_w[3];
    if (s->border_style[0] >= 7) bt = bt > FX ? FX : bt;   /* inset and outset: the theme's 1 px frame, as Chrome draws a button */
    if (s->border_style[1] >= 7) br = br > FX ? FX : br;
    if (s->border_style[2] >= 7) bb = bb > FX ? FX : bb;
    if (s->border_style[3] >= 7) bl = bl > FX ? FX : bl;
    if (bt && i < l->o->count) { struct lay_item *it = &l->o->it[i++]; it->x = x; it->y = y; it->w = w; it->h = bt; }
    if (br && i < l->o->count) { struct lay_item *it = &l->o->it[i++]; it->x = x + w - br; it->y = y; it->w = br; it->h = h; }
    if (bb && i < l->o->count) { struct lay_item *it = &l->o->it[i++]; it->x = x; it->y = y + h - bb; it->w = w; it->h = bb; }
    if (bl && i < l->o->count) { struct lay_item *it = &l->o->it[i++]; it->x = x; it->y = y; it->w = bl; it->h = h; }
}
static struct res block(struct L *l, int k, int x, int y, int cw, int pend) {
    const struct css_style *s = S(l, k);
    struct res r = { y, y, pend, 0, 0, -1, 0 };
    if (l->depth >= DEPTH) return r;
    if (s->display == CSS_D_TABLE) return table(l, k, x, y, cw, pend);
    l->depth++;
    struct edges e; edges_of(s, cw, &e);
    int frame = e.bl + e.br + e.pl + e.pr, w;
    int auto_l = s->margin[3].unit == CSS_AUTO, auto_r = s->margin[1].unit == CSS_AUTO;
    if (sized(s->width) && s->display != CSS_D_TABLE_CELL) { w = len(s->width, cw); if (s->border_box) w -= frame; }   /* a cell is as wide as its columns */
    else if (s->floated) { int mn, mx; intrinsic(l, k, &mn, &mx, l->depth); int av = cw - e.ml - e.mr; w = mx - e.ml - e.mr - frame; if (mx > av) w = (mn > av ? mn : av) - e.ml - e.mr - frame; auto_l = auto_r = 0; }
    else { w = cw - e.ml - e.mr - frame; if (!(s->max_width.unit == CSS_PX || s->max_width.unit == CSS_PCT) || w <= len(s->max_width, cw) - (s->border_box ? frame : 0)) auto_l = auto_r = 0; }
    if (s->max_width.unit == CSS_PX || s->max_width.unit == CSS_PCT) { int m = len(s->max_width, cw); if (s->border_box) m -= frame; if (w > m) w = m; }
    if (sized(s->min_width)) { int m = len(s->min_width, cw) - (s->border_box ? frame : 0); if (w < m) w = m; }
    if (w < 0) w = 0;
    int rest = cw - w - frame - e.ml - e.mr;
    if (auto_l && auto_r) { e.ml = e.mr = rest / 2; e.ml += 0; }
    else if (auto_l) e.ml = rest + 0;
    if (s->floated == 2) e.ml = cw - w - frame - e.mr;
    int bx = x + e.ml, cx = bx + e.bl + e.pl;
    r.slot = reserve(l, s, k, &r.nslot);
    unsigned content = l->o->count;
    int p2 = coll(pend, e.mt), top, cy;
    struct fl f;
    int fixed_h = s->height.unit == CSS_PX, min_h = s->min_height.unit == CSS_PX ? s->min_height.v : 0;
    if (s->aspect && s->height.unit == CSS_AUTO) { long h = (long)(w + (s->border_box ? frame : 0)) * 4096 / s->aspect; if (h > min_h && h < 1 << 28) min_h = (int)h; }   /* 26.26.0: aspect-ratio, from its width; taller when what is in it is */
    /* a new formatting context keeps its children's margins in: the root, floats, inline-blocks, cells, flex containers */
    int bfc = l->d->n[k].parent == 0 || s->floated || s->display == CSS_D_INLINE_BLOCK || s->display == CSS_D_TABLE_CELL || s->flexbox || s->clip || (nov && ov[nov - 1].k == k);
    int vf = e.bt + e.bb + e.pt + e.pb, was = l->fb; if (bfc) l->fb = l->nf;
    if (e.bt || e.pt || bfc) { top = y + p2; cy = top + e.bt + e.pt; 
        int hh = fixed_h ? s->height.v - (s->border_box ? vf : 0) : -1, mh = min_h - (s->border_box ? vf : 0); if (fixed_h && hh < 0) hh = 0;
        f = s->flexbox == 2 ? grid(l, k, cx, cy, w, hh, mh > 0 ? mh : 0) : s->flexbox ? flexbox(l, k, cx, cy, w, hh, mh > 0 ? mh : 0) : flow(l, k, cx, cy, w, 0);
        hold(l, s, &f, cy);
        if (bfc) {   /* it holds its floats */
            int low = f.end + f.pend; for (int i = l->fb; i < l->nf; i++) if (flts[i].bot > low) low = flts[i].bot;
            if (low > f.end + f.pend) { f.end = low; f.pend = 0; }
            l->nf = l->fb; l->fb = was;
        }
        if (s->clip && hh == 0) l->o->count = content;   /* a closed menu: no height, and nothing spills */
    }
    else {
        l->open = 1; f = flow(l, k, cx, y, w, p2); hold(l, s, &f, y + p2);
        top = f.first_set ? f.first : fixed_h || min_h ? y + p2 : y;   /* an empty box with a height still keeps its margin */
        cy = top;
        if (!f.first_set && !fixed_h && !min_h && !e.bb && !e.pb) {   /* empty: its margins collapse through it */
            r.top = r.bottom = y; r.mb = coll(f.pend, e.mb);
            fill(l, s, r.slot, bx, y, w + frame, 0);
            emit(l, LAY_BOX, bx, y, w + frame, 0, 0, k, s);
            l->depth--; return r;
        }
    }
    int ch;
    int closed = e.bb || e.pb || fixed_h || min_h || bfc;
    if (closed) ch = f.end + f.pend - cy; else ch = f.end - cy;
    if (fixed_h) { ch = s->height.v; if (s->border_box) ch -= e.bt + e.bb + e.pt + e.pb; if (ch < 0) ch = 0; }
    if (min_h) { int m = min_h; if (s->border_box) m -= e.bt + e.bb + e.pt + e.pb; if (ch < m) ch = m; }
    r.top = top;
    r.bottom = cy + ch + e.pb + e.bb;
    r.mb = closed ? e.mb : coll(f.pend, e.mb);

    r.base = f.base; r.base_set = f.base_set;
    int box_top = (e.bt || e.pt || bfc) ? top : cy;
    fill(l, s, r.slot, bx, box_top, w + frame, r.bottom - box_top);
    emit(l, LAY_BOX, bx, box_top, w + frame, r.bottom - box_top, 0, k, s);
    if (s->display == CSS_D_LIST_ITEM && s->list != CSS_LIST_NONE && f.base_set) {   /* the marker, outside, on the first line */
        int a, d; metrics(l, s, &a, &d);
        if (s->list == CSS_LIST_DECIMAL) {
            static char num[16]; unsigned at = 0, cnt = 0;   /* its number among the list's items */
            int p = l->d->n[k].parent;
            for (int c = p >= 0 ? l->d->n[p].child : k; c >= 0; c = l->d->n[c].next) { if (l->d->n[c].type == DOM_ELEM && S(l, c)->display == CSS_D_LIST_ITEM) cnt++; if (c == k) break; }
            const char *st; unsigned sn; int start = 1;
            if (p >= 0 && dom_attr(l->d, p, "start", &st, &sn)) { start = 0; for (unsigned i = 0; i < sn && st[i] >= '0' && st[i] <= '9'; i++) start = start * 10 + st[i] - '0'; }
            unsigned v = cnt - 1 + (unsigned)start; char tmp[12]; unsigned tn = 0; do { tmp[tn++] = (char)('0' + v % 10); v /= 10; } while (v && tn < 11);
            static char marks[64][14]; static unsigned mi; char *m = marks[mi++ % 64]; (void)num; (void)at;
            unsigned mn = 0; while (tn) m[mn++] = tmp[--tn]; m[mn++] = '.'; m[mn++] = ' ';
            int mw = width(l, s, m, mn);
            int it = emit(l, LAY_TEXT, cx - mw, f.base - a, mw, a + d, s->color, k, s);
            if (it >= 0) { l->o->it[it].text = m; l->o->it[it].n = mn - 1; l->o->it[it].base = f.base; }
        } else {
            /* Blink's symbol marker (ListMarker::RelativeSymbolMarkerRect): a bullet (ascent * 2/3 + 1) / 2 px wide, 1 px into a
               marker box that ends 7 px before the content, its top 3/2 of a third of the ascent below the line's ascent */
            int asc = a / FX, bw = (asc * 2 / 3 + 1) / 2;
            int kind = s->list == CSS_LIST_CIRCLE ? LAY_CIRCLE : s->list == CSS_LIST_SQUARE ? LAY_SQUARE : LAY_DISC;
            emit(l, kind, cx - (bw + 7) * FX + FX, f.base - a + 3 * (asc - asc * 2 / 3) / 2 * FX, bw * FX, bw * FX, s->color, k, s);
        }
    }
    if (s->position == CSS_RELATIVE) (void)content;
    l->depth--;
    return r;
}

/* ---- tables ---- */
#define COLS 64
static int span_of(const struct L *l, int k) {
    const char *v; unsigned n; int c = 0;
    if (!dom_attr(l->d, k, "colspan", &v, &n)) return 1;
    for (unsigned i = 0; i < n && v[i] >= '0' && v[i] <= '9'; i++) c = c * 10 + v[i] - '0';
    return c < 1 ? 1 : c > COLS ? COLS : c;
}
/* the next row of table k after r (-1: the first), through its row groups; *group is the group r is in, or -1 */
static int next_row(const struct L *l, int k, int *group, int r) {
    int c = r >= 0 ? l->d->n[r].next : l->d->n[k].child;
    for (;;) {
        for (; c >= 0; c = l->d->n[c].next) {
            if (l->d->n[c].type != DOM_ELEM) continue;
            const struct css_style *s = S(l, c);
            if (skipped(s)) continue;
            if (s->display == CSS_D_TABLE_ROW) return c;
            if (s->display == CSS_D_TABLE_GROUP && *group < 0) {
                for (int q = l->d->n[c].child; q >= 0; q = l->d->n[q].next)
                    if (l->d->n[q].type == DOM_ELEM && !skipped(S(l, q)) && S(l, q)->display == CSS_D_TABLE_ROW) { *group = c; return q; }
            }
        }
        if (*group < 0) return -1;
        c = l->d->n[*group].next; *group = -1;
    }
}
static void cell_style(struct L *l, int c, int collapse) {   /* halve a cell's borders in the collapsing model */
    if (!collapse || !ov_push(c, S(l, c))) { if (nov < DEPTH * 2) ov[nov].k = -2; nov++; return; }
    for (int j = 0; j < 4; j++) ov[nov - 1].s.border_w[j] /= 2;
}
static void cell_done(void) { nov--; }
static int first_cell(const struct L *l, int k) {
    int g = -1, row = next_row(l, k, &g, -1);
    if (row < 0) return -1;
    for (int c = l->d->n[row].child; c >= 0; c = l->d->n[c].next) if (l->d->n[c].type == DOM_ELEM && S(l, c)->display == CSS_D_TABLE_CELL) return c;
    return -1;
}
static __attribute__((noinline)) struct res table(struct L *l, int k, int x, int y, int cw, int pend) {
    const struct css_style *s = S(l, k);
    struct res r = { y, y, pend, 0, 0, -1, 0 };
    l->depth++;
    struct edges e; edges_of(s, cw, &e);
    if (s->collapse) {   /* the table's edge is half of the wider of its own border and its cells' */
        int fc = first_cell(l, k);
        int own[4] = { e.bt, e.br, e.bb, e.bl };
        for (int j = 0; j < 4; j++) { int cb = fc >= 0 ? S(l, fc)->border_w[j] : 0; own[j] = (own[j] > cb ? own[j] : cb) / 2; }
        e.bt = own[0]; e.br = own[1]; e.bb = own[2]; e.bl = own[3];
    }
    int sp = s->collapse ? 0 : s->spacing, frame = e.bl + e.br + e.pl + e.pr;
    int cmin[COLS] = { 0 }, cmax[COLS] = { 0 }, ncol = 0;
    int g = -1;
    for (int row = next_row(l, k, &g, -1); row >= 0; row = next_row(l, k, &g, row)) {
        int col = 0;
        for (int c = l->d->n[row].child; c >= 0 && col < COLS; c = l->d->n[c].next) {
            if (l->d->n[c].type != DOM_ELEM || S(l, c)->display != CSS_D_TABLE_CELL) continue;
            int span = span_of(l, c), mn, mx;
            cell_style(l, c, s->collapse); intrinsic(l, c, &mn, &mx, l->depth); cell_done();
            if (span == 1) { if (mn > cmin[col]) cmin[col] = mn; if (mx > cmax[col]) cmax[col] = mx; }
            else { for (int j = 0; j < span && col + j < COLS; j++) { if (mn / span > cmin[col + j]) cmin[col + j] = mn / span; if (mx / span > cmax[col + j]) cmax[col + j] = mx / span; } }
            col += span;
        }
        if (col > ncol) ncol = col > COLS ? COLS : col;
    }
    long smin = 0, smax = 0; for (int j = 0; j < ncol; j++) { if (cmax[j] < cmin[j]) cmax[j] = cmin[j]; smin += cmin[j]; smax += cmax[j]; }
    int gaps = sp * (ncol + 1), avail = cw - e.ml - e.mr - frame, tw;
    if (s->width.unit != CSS_AUTO && s->width.unit != CSS_NONE) { tw = len(s->width, cw); if (s->border_box) tw -= frame; }
    else tw = smax + gaps < avail ? (int)smax + gaps : avail;
    if (tw < smin + gaps) tw = (int)smin + gaps;
    int colw[COLS], inner = tw - gaps;
    for (int j = 0; j < ncol; j++) {
        if (inner >= smax) colw[j] = smax ? cmax[j] + (int)((long)(inner - smax) * cmax[j] / smax) : inner / ncol;
        else if (smax > smin) colw[j] = cmin[j] + (int)((long)(cmax[j] - cmin[j]) * (inner - smin) / (smax - smin));
        else colw[j] = cmin[j];
    }
    int auto_l = s->margin[3].unit == CSS_AUTO, auto_r = s->margin[1].unit == CSS_AUTO;
    if (auto_l && auto_r) e.ml = e.mr = (cw - tw - frame) / 2; else if (auto_l) e.ml = cw - tw - frame - e.mr;
    if (s->align == CSS_CENTER && 0) e.ml = (cw - tw - frame) / 2;
    int top = y + coll(pend, e.mt), bx = x + e.ml, cx = bx + e.bl + e.pl, cy = top + e.bt + e.pt;
    r.slot = reserve(l, s, k, &r.nslot);
    int yy = cy + sp;
    g = -1;
    for (int row = next_row(l, k, &g, -1); row >= 0; row = next_row(l, k, &g, row)) {
        const struct css_style *rs = S(l, row);
        int rn = 0; int rslot = reserve(l, rs, row, &rn);
        int cells[COLS], cslot[COLS], cnslot[COLS], ch[COLS], cx0[COLS], cwid[COLS]; unsigned ia[COLS], ib[COLS]; int nc = 0, col = 0, rowh = 0;
        int xx = cx + sp;
        for (int c = l->d->n[row].child; c >= 0 && col < ncol; c = l->d->n[c].next) {
            if (l->d->n[c].type != DOM_ELEM || S(l, c)->display != CSS_D_TABLE_CELL) continue;
            int span = span_of(l, c), w = 0;
            for (int j = 0; j < span && col + j < ncol; j++) w += colw[col + j] + (j ? sp : 0);
            ia[nc] = l->o->count;
            cell_style(l, c, s->collapse);
            struct res cr = block(l, c, xx, yy, w, 0);
            cell_done();
            ib[nc] = l->o->count; cells[nc] = c; cslot[nc] = cr.slot; cnslot[nc] = cr.nslot; ch[nc] = cr.bottom - cr.top; cx0[nc] = xx; cwid[nc] = w;
            if (S(l, c)->height.unit == CSS_PX && S(l, c)->height.v > ch[nc]) ch[nc] = S(l, c)->height.v;
            if (ch[nc] > rowh) rowh = ch[nc];
            nc++; xx += w + sp; col += span;
        }
        if (rs->height.unit == CSS_PX && rs->height.v > rowh) rowh = rs->height.v;
        for (int i = 0; i < nc; i++) {
            cell_style(l, cells[i], s->collapse);
            const struct css_style *cs = S(l, cells[i]);
            int dy = cs->valign == 2 ? (rowh - ch[i]) / 2 : cs->valign == 3 ? rowh - ch[i] : 0;
            unsigned from = ia[i] + (unsigned)(cslot[i] >= 0 ? cnslot[i] : 0);
            if (dy) shift(l, from, ib[i], 0, dy);
            fill(l, cs, cslot[i], cx0[i], yy, cwid[i], rowh);
            if (s->collapse && cslot[i] >= 0) {   /* a collapsed border is one line centred on the grid line, not two halves */
                unsigned q = (unsigned)cslot[i] + (cs->background ? 1 : 0);
                for (int j = 0; j < 4 && q < l->o->count; j++) {
                    int hw = cs->border_w[j]; if (!hw) continue;
                    struct lay_item *it = &l->o->it[q++];
                    if (j == 0) { it->y -= hw; it->h = 2 * hw; } else if (j == 1) it->w = 2 * hw;
                    else if (j == 2) it->h = 2 * hw; else { it->x -= hw; it->w = 2 * hw; }
                }
            }
            if (ib[i] > ia[i] && l->o->it[ib[i] - 1].kind == LAY_BOX && l->o->it[ib[i] - 1].node == cells[i]) { l->o->it[ib[i] - 1].y = yy; l->o->it[ib[i] - 1].h = rowh; }
            cell_done();
        }
        fill(l, rs, rslot, cx + sp, yy, tw - 2 * sp, rowh);
        yy += rowh + sp;
    }
    int ch = yy - cy;
    if (s->height.unit == CSS_PX && s->height.v > ch) ch = s->height.v;
    r.top = top; r.bottom = cy + ch + e.pb + e.bb; r.mb = e.mb;
    fill(l, s, r.slot, bx, top, tw + frame, r.bottom - top);
    emit(l, LAY_BOX, bx, top, tw + frame, r.bottom - top, 0, k, s);
    l->depth--;
    return r;
}

int layout(const struct dom *d, const struct css_style *st, int width_px, const struct lay_font *f, struct lay *out) {
    if (!d->count || d->n[0].style < 0) return 0;
    static struct L L; L.d = d; L.st = st; L.f = f; L.o = out; L.depth = 0; L.flexd = L.nf = L.fb = L.open = 0; nov = 0; ftop = gtop = 0;
    out->count = 0; out->dropped = 0; atop = 0;
    unsigned canvas = 0; int cv = emit(&L, LAY_RECT, 0, 0, width_px * FX, 0, 0xFFFFFFFFu, 0, &st[d->n[0].style]);
    struct fl fl = flow(&L, 0, 0, 0, width_px * FX, 0);
    out->height = fl.end + fl.pend;
    if (cv >= 0) {   /* the canvas: <html>'s background, or <body>'s when <html> has none, as browsers propagate it */
        unsigned bg = 0;
        for (int c = d->n[0].child; c >= 0; c = d->n[c].next) if (d->n[c].type == DOM_ELEM && d->n[c].style >= 0) { bg = st[d->n[c].style].background; break; }
        if (!bg && d->body > 0 && d->n[d->body].style >= 0) bg = st[d->n[d->body].style].background;
        if (bg) out->it[canvas].color = bg;
        out->it[canvas].h = out->height;
    }
    return 1;
}

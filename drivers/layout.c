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
           int ovr_k; struct css_style ovr; };   /* a table cell's style with its collapsed borders halved */
struct res { int top, bottom, mb, base, base_set, slot, nslot; };
struct fl { int end, pend, first, first_set, base, base_set; };

static const struct css_style *S(const struct L *l, int k) { return k == l->ovr_k && k >= 0 ? &l->ovr : css_of(l->d, l->st, k); }
static int coll(int a, int b) { if (a >= 0 && b >= 0) return a > b ? a : b; if (a < 0 && b < 0) return a < b ? a : b; return a + b; }
static int len(struct css_len v, int base) { return v.unit == CSS_PX ? v.v : v.unit == CSS_PCT ? (int)((long)v.v * base / (100 * FX)) : 0; }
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
    it->kind = (unsigned char)kind; it->x = x; it->y = y; it->w = w; it->h = h; it->base = 0; it->color = color; it->node = node; it->text = 0; it->n = 0; it->st = st; it->lead = it->trail = 0;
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
static int image_size(const struct L *l, int k, const struct css_style *s, int cw, int *w, int *h) {
    int nw = 0, nh = 0; l->f->image(l->f->u, k, &nw, &nh);
    int sw = s->width.unit == CSS_AUTO ? -1 : len(s->width, cw), sh = s->height.unit == CSS_PX ? s->height.v : -1;
    if (sw >= 0 && sh >= 0) { *w = sw; *h = sh; }
    else if (sw >= 0) { *w = sw; *h = nw ? (int)((long)sw * nh / nw) : 0; }
    else if (sh >= 0) { *h = sh; *w = nh ? (int)((long)sh * nw / nh) : 0; }
    else { *w = nw; *h = nh; }
    if (s->max_width.unit != CSS_NONE && s->max_width.unit != CSS_AUTO) { int m = len(s->max_width, cw); if (*w > m) { if (*w) *h = (int)((long)*h * m / *w); *w = m; } }
    return 1;
}

struct intr { int line, minw, maxw; };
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
        if (blocky(s) || s->display == CSS_D_INLINE_BLOCK || replaced(l, c)) {
            int mn, mx; intrinsic(l, c, &mn, &mx, depth + 1);
            if (blocky(s)) { if (r->line > r->maxw) r->maxw = r->line; r->line = 0; if (mx > r->maxw) r->maxw = mx; }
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
static void intrinsic(const struct L *l, int k, int *minw, int *maxw, int depth) {   /* min- and max-content of k's margin box */
    const struct css_style *s = S(l, k); struct edges e; edges_of(s, 0, &e);
    int out = e.ml + e.mr + e.bl + e.br + e.pl + e.pr;
    if (s->border_box && s->width.unit == CSS_PX) out = e.ml + e.mr;
    if (s->width.unit == CSS_PX) { *minw = *maxw = s->width.v + out; return; }
    if (replaced(l, k)) {
        int w, h; const char *lb; unsigned ln;
        if (is_tag(l, k, "img")) image_size(l, k, s, 0, &w, &h); else control(l, k, s, &w, &h, &lb, &ln);
        *minw = *maxw = w + out; return;
    }
    struct intr r = { 0, 0, 0 };
    if (depth < DEPTH) intr_walk(l, k, &r, depth);
    if (r.line > r.maxw) r.maxw = r.line;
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
struct gather { int space, any, node, sw; };   /* a collapsible space is waiting (in node, sw wide); anything visible was gathered */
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
static void gather_box(struct L *l, int k, const struct css_style *s, int cw, struct gather *g) {
    struct edges e; edges_of(s, cw, &e);
    unsigned ia = l->o->count; int w, h, up;
    if (replaced(l, k)) {
        const char *lb = 0; unsigned ln = 0;
        int kind = 1, placeholder = 0;
        if (is_tag(l, k, "img")) image_size(l, k, s, cw, &w, &h);
        else {
            kind = control(l, k, s, &w, &h, &lb, &ln);
            if (kind == 3) { placeholder = 1; kind = 1; }
            if (s->width.unit == CSS_PX || s->width.unit == CSS_PCT) w = len(s->width, cw);   /* a control takes its CSS size */
            if (s->height.unit == CSS_PX) { h = s->height.v; if (s->border_box) h -= e.bt + e.bb + e.pt + e.pb; }
        }
        if (s->border_box && (s->width.unit == CSS_PX || s->width.unit == CSS_PCT)) w -= e.bl + e.br + e.pl + e.pr;
        int bx = e.ml, by = e.mt, bw = e.bl + e.pl + w + e.pr + e.br, bh = e.bt + e.pt + h + e.pb + e.bb;
        if (is_tag(l, k, "img")) emit(l, LAY_IMAGE, bx + e.bl + e.pl, by + e.bt + e.pt, w, h, 0, k, s);
        else {
            int f = emit(l, LAY_FIELD, bx, by, bw, bh, s->background, k, s);
            if (f >= 0) { l->o->it[f].text = lb; l->o->it[f].n = ln; l->o->it[f].lead = placeholder; l->o->it[f].trail = is_tag(l, k, "select"); int a, d; metrics(l, s, &a, &d); l->o->it[f].base = by + e.bt + e.pt + (h - (a + d)) / 2 + a; }
        }
        emit(l, LAY_BOX, bx, by, bw, bh, 0, k, s);
        w = bw + e.ml + e.mr; h = bh + e.mt + e.mb; up = kind == 2 ? h - e.mb : h;   /* an image sits on the baseline by its margin box, a checkbox by its border box */
        if (!is_tag(l, k, "img") && kind == 1 && ia < l->o->count) up = l->o->it[ia].base;   /* a field or button: on its text's baseline, empty or not */
    } else {   /* an inline-block: shrink to fit, then laid out as a block at the origin */
        int mn, mx; intrinsic(l, k, &mn, &mx, l->depth);
        int avail = cw, fit = mx < avail ? mx : avail; if (fit < mn) fit = mn;
        struct res r = block(l, k, 0, 0, s->width.unit == CSS_AUTO ? fit : cw, 0);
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
        if (skipped(s)) continue;
        if (is_tag(l, c, "br")) { struct atom *a = atom(); if (a) { a->kind = A_BR; a->st = s; a->node = c; } g->space = 0; continue; }
        if (s->display == CSS_D_INLINE_BLOCK || replaced(l, c) || blocky(s)) {
            if (blocky(s)) { struct atom *a = atom(); if (a) { a->kind = A_BR; a->st = s; } }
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
/* the inline content of k's children from..to as line boxes at (x, y), w wide; returns the height */
static int inline_run(struct L *l, int k, int from, int to, int x, int y, int w, int *first_base, int *last_base, int first_line) {
    unsigned save = atop, a0 = atop;
    struct gather g = { 0, 0, -1 };
    gather(l, k, from, to, -1, w, &g);
    const struct css_style *cs = S(l, k);
    int nowrap = cs->white_space == CSS_WS_NOWRAP || cs->white_space == CSS_WS_PRE;
    int h = 0, lines = 0; unsigned i = a0;
    while (i < atop) {
        unsigned start = i, brk = 0; int xw = lines == 0 && first_line ? len(cs->text_indent, w) : 0, indent = xw, forced = 0;
        while (i < atop) {
            struct atom *t = &atoms[i];
            if (t->kind == A_BR) { i++; forced = 1; break; }
            int add = (t->space == 1 && i > start ? t->sw : 0) + t->w;
            int can = i > start && (t->space || t->kind == A_BOX || (i > start && atoms[i - 1].kind == A_BOX));
            if (can) brk = i;
            if (xw + add > w && i > start && !nowrap && !(t->st && (t->st->white_space == CSS_WS_NOWRAP || t->st->white_space == CSS_WS_PRE))) {
                if (brk > start) { i = brk; break; }
            }
            xw += add; i++;
        }
        unsigned end = i; while (end > start && atoms[end - 1].kind == A_BR) end--;
        int only_edges = 1; for (unsigned q = start; q < end; q++) if (atoms[q].kind == A_WORD || atoms[q].kind == A_BOX) { only_edges = 0; break; }
        if (only_edges && !forced) continue;
        if (only_edges && forced && end == start && lines == 0 && i >= atop) { /* a lone <br> still makes a line */ }
        int base;
        int lh = place_line(l, cs, start, end, x, y + h, w, indent, i >= atop || forced, &base);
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
        if (skipped(s)) continue;
        if (is_tag(l, c, "br") || replaced(l, c) || s->display == CSS_D_INLINE_BLOCK) return 1;
        if (has_inline_content(l, c, l->d->n[c].child, -1)) return 1;
        struct edges e; edges_of(s, 0, &e); if (e.pl || e.pr || e.bl || e.br) return 1;
    }
    (void)k; return 0;
}
static struct fl flow(struct L *l, int k, int x, int y, int w, int pend) {
    struct fl f = { y, pend, 0, 0, 0, 0 };
    int c = l->d->n[k].child;
    while (c >= 0) {
        const struct css_style *s = l->d->n[c].type == DOM_ELEM ? S(l, c) : 0;
        if (s && skipped(s)) { c = l->d->n[c].next; continue; }
        if (s && blocky(s)) {
            struct res r = block(l, c, x, f.end, w, f.pend);
            if (r.top != r.bottom || r.base_set) { if (!f.first_set) { f.first = r.top; f.first_set = 1; } }
            if (r.base_set && !f.base_set) { f.base = r.base; f.base_set = 1; }
            f.end = r.bottom; f.pend = r.mb;
            c = l->d->n[c].next; continue;
        }
        int to = c; while (to >= 0) { const struct css_style *t = l->d->n[to].type == DOM_ELEM ? S(l, to) : 0; if (t && !skipped(t) && blocky(t)) break; to = l->d->n[to].next; }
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
static struct res table(struct L *l, int k, int x, int y, int cw, int pend);
static int reserve(struct L *l, const struct css_style *s, int k, int *n) {   /* background and four borders, filled in later */
    int first = -1; *n = 0;
    if (s->background) { first = emit(l, LAY_RECT, 0, 0, 0, 0, s->background, k, s); if (first >= 0) (*n)++; }
    for (int j = 0; j < 4; j++) if (s->border_w[j]) { int i = emit(l, LAY_RECT, 0, 0, 0, 0, s->border_c[j], k, s); if (i >= 0) { if (first < 0) first = i; (*n)++; } }
    return first;
}
static void fill(struct L *l, const struct css_style *s, int slot, int x, int y, int w, int h) {
    if (slot < 0) return;
    unsigned i = (unsigned)slot;
    if (s->background) { struct lay_item *it = &l->o->it[i++]; it->x = x; it->y = y; it->w = w; it->h = h; }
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
    if (s->width.unit != CSS_AUTO && s->width.unit != CSS_NONE) { w = len(s->width, cw); if (s->border_box) w -= frame; }
    else if (s->floated) { int mn, mx; intrinsic(l, k, &mn, &mx, l->depth); int av = cw - e.ml - e.mr; w = mx - e.ml - e.mr - frame; if (mx > av) w = (mn > av ? mn : av) - e.ml - e.mr - frame; auto_l = auto_r = 0; }
    else { w = cw - e.ml - e.mr - frame; if (!(s->max_width.unit == CSS_PX || s->max_width.unit == CSS_PCT) || w <= len(s->max_width, cw) - (s->border_box ? frame : 0)) auto_l = auto_r = 0; }
    if (s->max_width.unit == CSS_PX || s->max_width.unit == CSS_PCT) { int m = len(s->max_width, cw); if (s->border_box) m -= frame; if (w > m) w = m; }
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
    /* a new formatting context keeps its children's margins in: the root, floats, inline-blocks, cells, flex containers */
    int bfc = l->d->n[k].parent == 0 || s->floated || s->display == CSS_D_INLINE_BLOCK || s->display == CSS_D_TABLE_CELL || s->display == CSS_D_FLEX;
    if (e.bt || e.pt || bfc) { top = y + p2; cy = top + e.bt + e.pt; f = flow(l, k, cx, cy, w, 0); }
    else {
        f = flow(l, k, cx, y, w, p2);
        top = f.first_set ? f.first : y;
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
static void cell_style(struct L *l, int c, int collapse, int *saved_k, struct css_style *saved) {   /* halve a cell's borders in the collapsing model */
    *saved_k = l->ovr_k; *saved = l->ovr;
    if (!collapse) return;
    struct css_style h = *S(l, c);
    for (int j = 0; j < 4; j++) h.border_w[j] /= 2;
    l->ovr = h; l->ovr_k = c;
}
static void cell_done(struct L *l, int saved_k, const struct css_style *saved) { l->ovr_k = saved_k; l->ovr = *saved; }
static int first_cell(const struct L *l, int k) {
    int g = -1, row = next_row(l, k, &g, -1);
    if (row < 0) return -1;
    for (int c = l->d->n[row].child; c >= 0; c = l->d->n[c].next) if (l->d->n[c].type == DOM_ELEM && S(l, c)->display == CSS_D_TABLE_CELL) return c;
    return -1;
}
static struct res table(struct L *l, int k, int x, int y, int cw, int pend) {
    const struct css_style *s = S(l, k);
    struct res r = { y, y, pend, 0, 0, -1, 0 };
    l->depth++;
    struct edges e; edges_of(s, cw, &e);
    int sk; struct css_style sv;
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
            cell_style(l, c, s->collapse, &sk, &sv); intrinsic(l, c, &mn, &mx, l->depth); cell_done(l, sk, &sv);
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
            cell_style(l, c, s->collapse, &sk, &sv);
            struct res cr = block(l, c, xx, yy, w, 0);
            cell_done(l, sk, &sv);
            ib[nc] = l->o->count; cells[nc] = c; cslot[nc] = cr.slot; cnslot[nc] = cr.nslot; ch[nc] = cr.bottom - cr.top; cx0[nc] = xx; cwid[nc] = w;
            if (S(l, c)->height.unit == CSS_PX && S(l, c)->height.v > ch[nc]) ch[nc] = S(l, c)->height.v;
            if (ch[nc] > rowh) rowh = ch[nc];
            nc++; xx += w + sp; col += span;
        }
        if (rs->height.unit == CSS_PX && rs->height.v > rowh) rowh = rs->height.v;
        for (int i = 0; i < nc; i++) {
            cell_style(l, cells[i], s->collapse, &sk, &sv);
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
            cell_done(l, sk, &sv);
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
    static struct L L; L.d = d; L.st = st; L.f = f; L.o = out; L.depth = 0; L.ovr_k = -1;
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

/* dom.c (25.1.0): HTML to a tree in one arena. See dom.h for what it does and does not do. The arena is filled from both
   ends: nodes grow up from its start, decoded text and attributes grow down from its end, so a page heavy in either
   still fits. html[0..n) must outlive the tree (a <style> block is kept as a pointer into it). */
#include "dom.h"

#define STACK 256

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int is_ws(int c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }
static int is_alpha(int c) { c = lower(c); return c >= 'a' && c <= 'z'; }
static int eq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static int in(const char *t, const char *const *list) { for (; *list; list++) if (eq(t, *list)) return 1; return 0; }

static const char *const VOIDS[] = { "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr", 0 };
static const char *const CLOSES_P[] = { "address", "article", "aside", "blockquote", "center", "details", "dialog", "dir", "div", "dl",
    "fieldset", "figcaption", "figure", "footer", "form", "h1", "h2", "h3", "h4", "h5", "h6", "header", "hgroup", "hr", "main", "menu",
    "nav", "ol", "p", "pre", "section", "summary", "table", "ul", 0 };
static const char *const HEADINGS[] = { "h1", "h2", "h3", "h4", "h5", "h6", 0 };
static const char *const QUIET_WS[] = { "#root", "html", "head", "table", "thead", "tbody", "tfoot", "tr", "ul", "ol", "dl", "select", "colgroup", 0 };

struct st { struct dom *d; char *top; int stack[STACK]; int depth; };

static char *take(struct st *s, unsigned n) {   /* n bytes off the top of the byte end, 0 when they would meet the nodes */
    char *lo = (char *)(s->d->n + s->d->count + 1);   /* room for at least the node this text or tag becomes */
    if (lo > s->top || (unsigned long)(s->top - lo) < n) { s->d->truncated = 1; return 0; }   /* 26.25.0: past the top already, when the last node took the last room: the difference wrapped and text landed on the nodes */
    s->top -= n; return s->top;
}
static void give_back(struct st *s, char *blk, unsigned reserved, unsigned used) {   /* keep the first used bytes, at the top */
    char *dst = blk + reserved - used;
    for (unsigned i = used; i-- > 0; ) dst[i] = blk[i];
    s->top = dst;
}

/* &name; and &#N; and &#xH; to UTF-8 at o, the bytes consumed after '&' (0: not an entity, the '&' is kept). */
struct ent { const char *name; unsigned cp; };
static const struct ent ENTS[] = { {"amp",'&'}, {"lt",'<'}, {"gt",'>'}, {"quot",'"'}, {"apos",'\''}, {"nbsp",0xA0}, {"copy",0xA9},
    {"reg",0xAE}, {"trade",0x2122}, {"hellip",0x2026}, {"mdash",0x2014}, {"ndash",0x2013}, {"lsquo",0x2018}, {"rsquo",0x2019},
    {"ldquo",0x201C}, {"rdquo",0x201D}, {"middot",0xB7}, {"bull",0x2022}, {"laquo",0xAB}, {"raquo",0xBB}, {"times",0xD7},
    {"divide",0xF7}, {"deg",0xB0}, {"euro",0x20AC}, {"pound",0xA3}, {"yen",0xA5}, {"cent",0xA2}, {"sect",0xA7}, {"para",0xB6},
    {"shy",0xAD}, {"zwnj",0x200C}, {"zwj",0x200D}, {"ensp",0x2002}, {"emsp",0x2003}, {"thinsp",0x2009}, {"larr",0x2190},
    {"rarr",0x2192}, {"uarr",0x2191}, {"darr",0x2193}, {"hearts",0x2665}, {"check",0x2713}, {"eacute",0xE9}, {"egrave",0xE8},
    {"aacute",0xE1}, {"agrave",0xE0}, {"ouml",0xF6}, {"uuml",0xFC}, {"auml",0xE4}, {"ccedil",0xE7}, {"szlig",0xDF}, {0,0} };
static unsigned utf8(unsigned cp, char *o) {
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) cp = 0xFFFD;
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | cp >> 6); o[1] = (char)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) { o[0] = (char)(0xE0 | cp >> 12); o[1] = (char)(0x80 | (cp >> 6 & 63)); o[2] = (char)(0x80 | (cp & 63)); return 3; }
    o[0] = (char)(0xF0 | cp >> 18); o[1] = (char)(0x80 | (cp >> 12 & 63)); o[2] = (char)(0x80 | (cp >> 6 & 63)); o[3] = (char)(0x80 | (cp & 63)); return 4;
}
static unsigned entity(const char *s, unsigned n, unsigned *cp) {
    if (n && s[0] == '#') {
        unsigned i = 1, v = 0, hex = 0, any = 0;
        if (i < n && (s[i] | 32) == 'x') hex = 1, i++;
        for (; i < n && i < 10; i++) {
            int c = lower(s[i]), dg = c >= '0' && c <= '9' ? c - '0' : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
            if (dg < 0) break;
            v = v * (hex ? 16 : 10) + (unsigned)dg; any = 1;
        }
        if (!any) return 0;
        *cp = v; return i < n && s[i] == ';' ? i + 1 : i;
    }
    for (const struct ent *e = ENTS; e->name; e++) {
        unsigned k = 0; while (e->name[k] && k < n && s[k] == e->name[k]) k++;
        if (!e->name[k]) { *cp = e->cp; return k < n && s[k] == ';' ? k + 1 : (k >= 2 ? k : 0); }
    }
    return 0;
}
static unsigned decode(const char *s, unsigned n, char *o) {   /* decoded length; never longer than n */
    unsigned j = 0;
    for (unsigned i = 0; i < n; ) {
        unsigned cp, k;
        if (s[i] == '&' && (k = entity(s + i + 1, n - i - 1, &cp)) != 0) {
            char u[4]; unsigned m = utf8(cp, u);
            if (m <= k + 1) { for (unsigned q = 0; q < m; q++) o[j++] = u[q]; i += k + 1; continue; }
        }
        o[j++] = s[i++];
    }
    return j;
}

static int node(struct st *s, int type, const char *tag) {
    struct dom *d = s->d;
    if ((char *)(d->n + d->count + 1) > s->top) { d->truncated = 1; return -1; }
    int k = (int)d->count++;
    struct dom_node *x = &d->n[k];
    x->type = (unsigned char)type; x->parent = x->child = x->last = x->next = -1; x->text = x->attrs = 0; x->tlen = x->alen = 0; x->style = -1;
    unsigned i = 0; if (tag) for (; tag[i] && i < DOM_TAG - 1; i++) x->tag[i] = tag[i];
    x->tag[i] = 0;
    int p = s->stack[s->depth - 1];
    x->parent = p;
    if (d->n[p].last >= 0) d->n[d->n[p].last].next = k; else d->n[p].child = k;
    d->n[p].last = k;
    return k;
}
static int open_at(struct st *s, const char *tag, const char *const *stop) {   /* depth index of the nearest open tag, or 0 */
    for (int i = s->depth - 1; i > 0; i--) {
        if (eq(s->d->n[s->stack[i]].tag, tag)) return i;
        if (stop && in(s->d->n[s->stack[i]].tag, stop)) return 0;
    }
    return 0;
}
static void close_to(struct st *s, int i) { if (i > 0) s->depth = i; }

static void text(struct st *s, const char *t, unsigned n) {
    if (!n) return;
    int quiet = 1; for (unsigned i = 0; i < n; i++) if (!is_ws(t[i])) { quiet = 0; break; }
    if (quiet && in(s->d->n[s->stack[s->depth - 1]].tag, QUIET_WS)) return;
    char *b = take(s, n); if (!b) return;
    unsigned m = decode(t, n, b);
    give_back(s, b, n, m);
    int k = node(s, DOM_TEXT, 0);
    if (k >= 0) { s->d->n[k].text = s->top; s->d->n[k].tlen = m; }
}

static int parse(struct dom *d, const char *h, unsigned n, void *arena, unsigned size, int keep) {
    if (size < 4 * sizeof(struct dom_node)) return 0;
    struct st S, *s = &S;
    d->n = (struct dom_node *)arena; d->cap = size / sizeof(struct dom_node); d->count = 0;
    d->buf = (char *)arena; d->size = size; d->used = 0; d->nsheet = 0; d->title = 0; d->title_len = 0; d->truncated = 0;
    s->d = d; s->top = (char *)arena + size; s->depth = 0;
    d->cap = (unsigned)((s->top - (char *)arena) / (long)sizeof(struct dom_node));   /* nodes may use it all; take() checks the meeting point */
    { struct dom_node *r = &d->n[0]; d->count = 1; r->type = DOM_ELEM; r->parent = r->child = r->last = r->next = -1; r->text = r->attrs = 0; r->tlen = r->alen = 0; r->style = -1;
      const char *rt = "#root"; for (int i = 0; i < 6; i++) r->tag[i] = rt[i]; }
    s->stack[0] = 0; s->depth = 1; d->body = 0;
    unsigned i = 0, t0 = 0;
    while (i < n && !d->truncated) {
        if (h[i] != '<' || i + 1 >= n) { i++; continue; }
        char c = h[i + 1];
        if (c == '!' || c == '?') {   /* comment, doctype, CDATA, processing instruction: dropped, or kept as comments (a doctype aside) */
            text(s, h + t0, i - t0);
            unsigned j = i + 2, from = c == '?' ? i + 1 : j, to;
            if (c == '!' && j + 1 < n && h[j] == '-' && h[j + 1] == '-') {
                j += 2; from = j;
                if (j < n && h[j] == '>') { to = j; j++; }   /* <!--> and <!---> are empty ones */
                else if (j + 1 < n && h[j] == '-' && h[j + 1] == '>') { to = j; j += 2; }
                else { while (j + 2 < n && !(h[j] == '-' && h[j + 1] == '-' && h[j + 2] == '>')) j++; to = j + 2 < n ? j : n; j += 3; }
            } else { while (j < n && h[j] != '>') j++; to = j; j++; }
            if (keep && !(c == '!' && from < n && lower(h[from]) == 'd')) {
                char *b = take(s, to - from); int k = b ? node(s, DOM_COMMENT, 0) : -1;
                if (k >= 0) { for (unsigned q = 0; q < to - from; q++) b[q] = h[from + q]; d->n[k].text = b; d->n[k].tlen = to - from; }
            }
            i = t0 = j > n ? n : j; continue;
        }
        int end = c == '/';
        unsigned j = i + 1 + (unsigned)end;
        if (j >= n || !is_alpha(h[j])) { i++; continue; }   /* a '<' that starts no tag is text */
        text(s, h + t0, i - t0);
        char tag[DOM_TAG]; unsigned tl = 0;
        while (j < n && !is_ws(h[j]) && h[j] != '>' && h[j] != '/') { if (tl < DOM_TAG - 1) tag[tl++] = (char)lower(h[j]); j++; }
        tag[tl] = 0;
        if (end) {
            while (j < n && h[j] != '>') j++;
            i = t0 = j < n ? j + 1 : n;
            if (eq(tag, "br")) { if (s->depth < STACK) node(s, DOM_ELEM, "br"); continue; }
            static const char *const SCOPE[] = { "table", "td", "th", 0 };
            int at = open_at(s, tag, in(tag, (const char *const[]){ "td", "th", "tr", "table", "tbody", "thead", "tfoot", 0 }) ? 0 : SCOPE);
            if (at) close_to(s, at);
            continue;
        }
        /* attributes, as name\0value\0, decoded; reserved at twice the tag's raw length, the most it can grow to */
        unsigned a0 = j, a1 = j; char q = 0;
        while (a1 < n && (q || h[a1] != '>')) { if (q) { if (h[a1] == q) q = 0; } else if (h[a1] == '"' || h[a1] == '\'') q = h[a1]; a1++; }
        unsigned res = 2 * (a1 - a0) + 4, used = 0; char *ab = take(s, res);
        int self_close = 0;
        while (ab && j < a1) {
            while (j < a1 && (is_ws(h[j]) || h[j] == '/')) { if (h[j] == '/' && j + 1 == a1) self_close = 1; j++; }
            if (j >= a1) break;
            unsigned ns = j; while (j < a1 && !is_ws(h[j]) && h[j] != '=' && !(h[j] == '/' && j + 1 == a1)) j++;
            if (j == ns && (j >= a1 || h[j] != '=')) { j++; continue; }   /* nothing a name can start with: step over it */
            for (unsigned k = ns; k < j; k++) ab[used++] = (char)lower(h[k]);
            ab[used++] = 0;
            while (j < a1 && is_ws(h[j])) j++;
            if (j < a1 && h[j] == '=') {
                j++; while (j < a1 && is_ws(h[j])) j++;
                unsigned vs, ve;
                if (j < a1 && (h[j] == '"' || h[j] == '\'')) { char qq = h[j++]; vs = j; while (j < a1 && h[j] != qq) j++; ve = j; if (j < a1) j++; }
                else { vs = j; while (j < a1 && !is_ws(h[j])) j++; ve = j; }
                used += decode(h + vs, ve - vs, ab + used);
            }
            ab[used++] = 0;
        }
        if (ab) give_back(s, ab, res, used);
        i = t0 = a1 < n ? a1 + 1 : n;
        if (d->truncated) break;
        /* implicit ends, as browsers close them */
        if (in(tag, CLOSES_P)) { static const char *const BS[] = { "button", "table", "td", "th", 0 }; close_to(s, open_at(s, "p", BS)); }
        if (in(tag, HEADINGS) && in(d->n[s->stack[s->depth - 1]].tag, HEADINGS)) close_to(s, s->depth - 1);
        if (eq(tag, "li")) { static const char *const L[] = { "ul", "ol", "menu", 0 }; close_to(s, open_at(s, "li", L)); }
        if (eq(tag, "dt") || eq(tag, "dd")) { static const char *const L[] = { "dl", 0 }; int a = open_at(s, "dt", L), b = open_at(s, "dd", L); close_to(s, a > b ? a : b); }
        if (eq(tag, "tr")) { static const char *const L[] = { "table", 0 }; close_to(s, open_at(s, "tr", L)); }
        if (eq(tag, "td") || eq(tag, "th")) { static const char *const L[] = { "tr", "table", 0 }; int a = open_at(s, "td", L), b = open_at(s, "th", L); close_to(s, a > b ? a : b); }
        if (eq(tag, "option") && eq(d->n[s->stack[s->depth - 1]].tag, "option")) close_to(s, s->depth - 1);
        if (eq(tag, "a")) { close_to(s, open_at(s, "a", 0)); }   /* an <a> inside an open <a> ends the first */
        int k = node(s, DOM_ELEM, tag);
        if (k < 0) break;
        if (ab) { d->n[k].attrs = s->top; d->n[k].alen = used; }
        if (eq(tag, "body") && !d->body) d->body = k;
        if (eq(tag, "link")) {
            const char *rel, *href; unsigned rn, hn;
            if (dom_attr(d, k, "rel", &rel, &rn) && rn == 10 && lower(rel[0]) == 's' && dom_attr(d, k, "href", &href, &hn) && d->nsheet < DOM_SHEETS) {
                d->sheet[d->nsheet] = href; d->sheet_len[d->nsheet] = hn; d->sheet_link[d->nsheet++] = 1;
            }
        }
        if (in(tag, VOIDS) || self_close) continue;
        if (eq(tag, "script") || eq(tag, "style") || eq(tag, "textarea") || eq(tag, "title") || eq(tag, "noscript")) {
            unsigned e = i;   /* raw text up to its own end tag */
            for (; e < n; e++) {
                if (h[e] != '<' || e + 1 + tl >= n || h[e + 1] != '/') continue;
                unsigned m = 0; while (m < tl && lower(h[e + 2 + m]) == tag[m]) m++;
                if (m == tl && (e + 2 + tl >= n || !is_alpha(h[e + 2 + tl]))) break;
            }
            if ((eq(tag, "script") || eq(tag, "style")) && e > i && s->depth < STACK) {   /* 26.2.0: the text kept raw (no entities) as its one child, for user/jsdom.c; the UA sheet hides both */
                char *c = take(s, e - i);
                if (c) {
                    for (unsigned q = 0; q < e - i; q++) c[q] = h[i + q];
                    s->stack[s->depth++] = k; int t = node(s, DOM_TEXT, 0); s->depth--;
                    if (t >= 0) { d->n[t].text = c; d->n[t].tlen = e - i; }
                    if (eq(tag, "style") && d->nsheet < DOM_SHEETS) { d->sheet[d->nsheet] = c; d->sheet_len[d->nsheet] = e - i; d->sheet_link[d->nsheet++] = 0; }   /* 26.0.0: in the arena, so the tree outlives the page */
                }
            }
            if (eq(tag, "textarea") || eq(tag, "title")) {
                s->stack[s->depth++] = k; text(s, h + i, e - i); s->depth--;
                if (eq(tag, "title") && d->n[k].child >= 0) { d->title = d->n[d->n[k].child].text; d->title_len = d->n[d->n[k].child].tlen; }
            }
            while (e < n && h[e] != '>') e++;
            i = t0 = e < n ? e + 1 : n;
            continue;
        }
        if (s->depth < STACK) s->stack[s->depth++] = k; else d->truncated = 1;
    }
    if (!d->truncated) text(s, h + t0, (i < n ? i : n) - t0);
    d->used = (unsigned)((char *)arena + size - s->top);
    return 1;
}

int dom_attr(const struct dom *d, int k, const char *name, const char **v, unsigned *vn) {
    const struct dom_node *x = &d->n[k];
    for (unsigned i = 0; i < x->alen; ) {
        const char *nm = x->attrs + i; unsigned l = 0; while (i + l < x->alen && nm[l]) l++;
        const char *val = nm + l + 1; unsigned m = 0; while (i + l + 1 + m < x->alen && val[m]) m++;
        if (eq(nm, name)) { if (v) *v = val; if (vn) *vn = m; return 1; }
        i += l + m + 2;
    }
    return 0;
}
int dom_has_class(const struct dom *d, int k, const char *w, unsigned wn) {
    const char *c; unsigned cn;
    if (!dom_attr(d, k, "class", &c, &cn)) return 0;
    for (unsigned i = 0; i < cn; ) {
        while (i < cn && is_ws(c[i])) i++;
        unsigned s = i; while (i < cn && !is_ws(c[i])) i++;
        if (i - s == wn) { unsigned m = 0; while (m < wn && c[s + m] == w[m]) m++; if (m == wn) return 1; }
    }
    return 0;
}
unsigned dom_elem_index(const struct dom *d, int k, unsigned *of) {
    unsigned at = 0, count = 0; int p = d->n[k].parent;
    for (int c = p >= 0 ? d->n[p].child : k; c >= 0; c = d->n[c].next) if (d->n[c].type == DOM_ELEM) { count++; if (c == k) at = count; }
    if (of) *of = count;
    return at;
}
int dom_prev_elem(const struct dom *d, int k) {
    int p = d->n[k].parent, prev = -1;
    if (p < 0) return -1;
    for (int c = d->n[p].child; c >= 0 && c != k; c = d->n[c].next) if (d->n[c].type == DOM_ELEM) prev = c;
    return prev;
}
int dom_parse(struct dom *d, const char *h, unsigned n, void *arena, unsigned size) { return parse(d, h, n, arena, size, 0); }
int dom_parse_keep(struct dom *d, const char *h, unsigned n, void *arena, unsigned size) { return parse(d, h, n, arena, size, 1); }

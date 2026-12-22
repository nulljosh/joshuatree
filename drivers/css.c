/* css.c (25.1.0): the cascade over dom.c's tree. See css.h for the selectors, at-rules and values it takes. Rules are
   parsed once into the caller's scratch: each comma-separated selector becomes one rule, its compounds stored right to
   left with the combinator before each, its specificity worked out, and its declaration block kept as a pointer into
   the sheet. Each element then collects the rules whose selectors match, sorts them by origin, specificity and order,
   and applies their declarations twice: font-size first (every other em is the element's own font size), then the rest.
   !important author declarations and the style attribute come last, as in a browser. */
#include "css.h"

#define FX CSS_FX
#define MATCH_MAX 384
#define CURRENT 1u          /* a border colour still to become the element's own colour (currentColor) */

struct comp { const char *s; unsigned short n; char comb; };
struct var { const char *n, *v; unsigned nl, vl; int prev; };   /* 26.20.0: --name: value, and the one set before it (a style keeps the newest) */
struct rule { unsigned first; unsigned char ncomp, ua, vars; const char *decl; unsigned dl; unsigned spec, order, need; };   /* need: key_bits of its last compound */
struct ctx {
    struct dom *d; struct rule *r; unsigned nr, rcap; struct comp *c; unsigned nc, ccap;
    int vw, vh, root_fs; unsigned order; int ua; struct var *v; int nv, vcap;
};

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int is_ws(int c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }
static int is_ident(int c) { c = lower(c); return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || (unsigned char)c >= 0x80 || c == '\\'; }
static int is_digit(int c) { return c >= '0' && c <= '9'; }
static int same(const char *s, unsigned n, const char *w) { unsigned i = 0; for (; i < n && w[i]; i++) if (lower(s[i]) != w[i]) return 0; return i == n && !w[i]; }
static int begins(const char *s, unsigned n, const char *w) { unsigned i = 0; for (; w[i]; i++) if (i >= n || lower(s[i]) != w[i]) return 0; return 1; }
static void trim(const char **s, unsigned *n) { while (*n && is_ws(**s)) (*s)++, (*n)--; while (*n && is_ws((*s)[*n - 1])) (*n)--; }

/* ---- the built-in sheet: what a browser draws an unstyled page with ---- */
static const char UA[] =
    "html,body,div,p,ul,ol,dl,dt,dd,h1,h2,h3,h4,h5,h6,header,footer,section,article,aside,nav,main,figure,figcaption,blockquote,"
    "pre,form,fieldset,address,hr,center,details,summary,menu,dir,hgroup,legend,dialog,search{display:block}"
    "head,script,style,title,meta,link,base,noscript,template,datalist,param,area,map,[hidden],input[type=hidden],dialog:not([open]){display:none}dialog{margin:auto;border:3px solid #000;padding:1em;background-color:#fff;color:#000}"
    "li{display:list-item}table{display:table;border-spacing:2px}tr{display:table-row}td,th{display:table-cell;padding:1px;vertical-align:middle}"
    "thead,tbody,tfoot{display:table-row-group}caption{display:block;text-align:center}"
    "img,input,button,select,textarea,video,iframe,canvas,svg,object,embed,progress,meter{display:inline-block}"
    "body{margin:8px}p,dl,figure,pre,ul,ol,menu,dir{margin:1em 0}blockquote,figure{margin:1em 40px}dd{margin-left:40px}"
    "ul,ol,menu,dir{padding-left:40px}ul,menu,dir{list-style-type:disc}ol{list-style-type:decimal}ul ul,ol ul{list-style-type:circle}"
    "ul ul ul,ol ul ul,ul ol ul{list-style-type:square}li ul,li ol{margin:0}"
    "h1{font-size:2em;margin:.67em 0}h2{font-size:1.5em;margin:.83em 0}h3{font-size:1.17em;margin:1em 0}"
    "h4{margin:1.33em 0}h5{font-size:.83em;margin:1.67em 0}h6{font-size:.67em;margin:2.33em 0}"
    "h1,h2,h3,h4,h5,h6,b,strong,th,legend{font-weight:bold}i,em,cite,var,dfn,address{font-style:italic}"
    "u,ins,a:link{text-decoration:underline}s,del,strike{text-decoration:line-through}a:link{color:#0000ee}"
    "pre,code,kbd,samp,tt,xmp,listing,plaintext{font-family:monospace}pre,xmp,listing,plaintext{white-space:pre}"
    "small,sub,sup{font-size:smaller}big{font-size:larger}center,th{text-align:center}nobr{white-space:nowrap}"
    "hr{border:1px inset #808080;margin:.5em 0}mark{background-color:#ffff00}"
    "fieldset{margin:0 2px;padding:.35em .75em .625em;border:2px groove #c0c0c0}"
    "input,select,button,textarea{font-size:13.3333px;font-family:sans-serif;font-weight:normal;border:2px inset #767676;padding:1px 2px}"
    "input,select,textarea{background-color:#fff}button,input[type=submit],input[type=button],input[type=reset]{background-color:#efefef;padding:1px 6px;border:2px outset #767676}"
    "button{text-align:center}select{border:1px solid #767676;padding:0}input[type=checkbox]{margin:3px 3px 3px 4px;padding:0;border:0}input[type=radio]{margin:3px 3px 0 5px;padding:0;border:0}";

/* ---- numbers, lengths, colours ---- */
static int number_hi(const char *s, unsigned n, unsigned *i, long *v) {   /* a number in 1/4096 units at s[*i]: .67em of 32px is 21.44, not 21.33 */
    unsigned j = *i; int neg = 0, any = 0; long w = 0, f = 0, fd = 1;
    if (j < n && (s[j] == '-' || s[j] == '+')) neg = s[j++] == '-';
    while (j < n && is_digit(s[j])) { if (w < 100000) w = w * 10 + (s[j] - '0'); j++; any = 1; }
    if (j < n && s[j] == '.') { j++; while (j < n && is_digit(s[j])) { if (fd < 100000) { f = f * 10 + (s[j] - '0'); fd *= 10; } j++; any = 1; } }
    if (!any) return 0;
    long x = w * 4096 + (f * 4096 + fd / 2) / fd;
    *v = neg ? -x : x; *i = j; return 1;
}
static int number(const char *s, unsigned n, unsigned *i, int *v) {   /* the same in 1/64 units, rounded */
    long x; if (!number_hi(s, n, i, &x)) return 0;
    *v = (int)(x >= 0 ? (x + 32) / 64 : -((-x + 32) / 64)); return 1;
}
/* calc(), min(), max(), clamp(): px and % in 1/64, or a bare number in 1/4096 */
struct mval { long px, pct, num; int isnum; };
static int length(const struct ctx *c, const char *s, unsigned n, int fs, struct css_len *o);
static int math(const struct ctx *c, const char *s, unsigned n, unsigned *i, int fs, int depth, struct mval *o);
static int math_one(const struct ctx *c, const char *s, unsigned n, unsigned *i, int fs, int depth, struct mval *o) {
    while (*i < n && is_ws(s[*i])) (*i)++;
    unsigned a = *i, b = a; int kind = -1;
    while (b < n && is_ident(s[b]) && !is_digit(s[b])) b++;
    if (b < n && s[b] == '(') {
        const char *w = s + a; unsigned wn = b - a;
        kind = !wn || same(w, wn, "calc") || same(w, wn, "-webkit-calc") ? 0 : same(w, wn, "min") ? 1 : same(w, wn, "max") ? 2 : same(w, wn, "clamp") ? 3 : -1;
        if (same(w, wn, "env")) {   /* 26.26.0: a phone's notch: none here */
            int in = 0; for (; b < n; b++) if (s[b] == '(') in++; else if (s[b] == ')' && !--in) break;
            if (b >= n) return 0;
            *i = b + 1; o->px = o->pct = o->num = 0; o->isnum = 0; return 1;
        }
        if (kind < 0 || depth > 12) return 0;
        struct mval x[3]; int k = 0; *i = b + 1;
        for (;;) {
            struct mval m; if (!math(c, s, n, i, fs, depth + 1, &m)) return 0;
            if (kind == 3) { if (k < 3) x[k++] = m; }
            else if (!k) { x[0] = m; k = 1; }
            else {   /* ponytail: a px against a % is compared against the viewport's width; layout would know the box */
                long p = m.px + m.pct * c->vw / (100 * FX) + m.num, q = x[0].px + x[0].pct * c->vw / (100 * FX) + x[0].num;
                if (kind == 1 ? p < q : p > q) x[0] = m;
            }
            while (*i < n && is_ws(s[*i])) (*i)++;
            if (*i < n && s[*i] == ',' && kind) { (*i)++; continue; }
            if (*i >= n || s[*i] != ')') return 0;
            (*i)++; break;
        }
        if (kind == 3) {
            if (k < 3) return 0;
            long v[3]; for (int j = 0; j < 3; j++) v[j] = x[j].px + x[j].pct * c->vw / (100 * FX) + x[j].num;
            x[0] = v[1] < v[0] ? x[0] : v[1] > v[2] ? x[2] : x[1];
        }
        *o = x[0]; return 1;
    }
    long h; unsigned j = a; if (!number_hi(s, n, &j, &h)) return 0;
    unsigned e = j; while (e < n && ((lower(s[e]) >= 'a' && lower(s[e]) <= 'z') || s[e] == '%')) e++;
    *i = e; o->px = o->pct = o->num = 0; o->isnum = e == j;
    if (e == j) { o->num = h; return 1; }
    struct css_len l; if (!length(c, s + a, e - a, fs, &l)) return 0;
    if (l.unit == CSS_PCT) o->pct = l.v; else o->px = l.v;
    return 1;
}
static int math_mul(const struct ctx *c, const char *s, unsigned n, unsigned *i, int fs, int depth, struct mval *o) {
    if (!math_one(c, s, n, i, fs, depth, o)) return 0;
    for (;;) {
        unsigned j = *i; while (j < n && is_ws(s[j])) j++;
        if (j >= n || (s[j] != '*' && s[j] != '/')) return 1;
        int div = s[j] == '/'; struct mval b; *i = j + 1;
        if (!math_one(c, s, n, i, fs, depth, &b)) return 0;
        if (div) { if (!b.isnum || !b.num) return 0; o->px = o->px * 4096 / b.num; o->pct = o->pct * 4096 / b.num; o->num = o->num * 4096 / b.num; }
        else {
            if (!b.isnum) { struct mval t = *o; *o = b; b = t; }
            if (!b.isnum) return 0;
            o->px = o->px * b.num / 4096; o->pct = o->pct * b.num / 4096; o->num = o->num * b.num / 4096;
        }
        const long M = 1L << 28;   /* a page's numbers never overflow the next step */
        if (o->px > M || o->px < -M || o->pct > M || o->pct < -M || o->num > M || o->num < -M) return 0;
    }
}
static int math(const struct ctx *c, const char *s, unsigned n, unsigned *i, int fs, int depth, struct mval *o) {
    if (!math_mul(c, s, n, i, fs, depth, o)) return 0;
    for (;;) {
        unsigned j = *i; while (j < n && is_ws(s[j])) j++;
        if (j >= n || (s[j] != '+' && s[j] != '-')) return 1;
        long g = s[j] == '-' ? -1 : 1; struct mval b; *i = j + 1;
        if (!math_mul(c, s, n, i, fs, depth, &b) || b.isnum != o->isnum) return 0;
        o->px += g * b.px; o->pct += g * b.pct; o->num += g * b.num;
        const long M = 1L << 28; if (o->px > M || o->px < -M || o->pct > M || o->pct < -M || o->num > M || o->num < -M) return 0;
    }
}
/* a length; fs is the font size em counts from (1/64 px). Returns 1 and *o, or 0 for a value it cannot use. */
static int length(const struct ctx *c, const char *s, unsigned n, int fs, struct css_len *o) {
    trim(&s, &n); o->px = 0;
    if (n > 4 && s[n - 1] == ')') {
        struct mval m; unsigned q = 0;
        if (!math_one(c, s, n, &q, fs, 0, &m) || q != n || (m.isnum && m.num)) return 0;
        if (m.pct) { if (m.px > 8000000 || m.px < -8000000) return 0; o->unit = CSS_PCT; o->v = (int)m.pct; o->px = (int)m.px; }
        else { o->unit = CSS_PX; o->v = (int)m.px; }
        return 1;
    }
    if (same(s, n, "auto")) { o->unit = CSS_AUTO; o->v = 0; return 1; }
    if (same(s, n, "none")) { o->unit = CSS_NONE; o->v = 0; return 1; }
    unsigned i = 0; long h;   /* h in 1/4096; every result in 1/64 px */
    if (!number_hi(s, n, &i, &h)) return 0;
    const char *u = s + i; unsigned un = n - i;
    long px; const long Q = 4096;
    if (!un) { if (h) return 0; px = 0; }   /* a bare number is only a length when it is 0 */
    else if (same(u, un, "px")) px = h / 64;
    else if (same(u, un, "%")) { o->unit = CSS_PCT; o->v = (int)(h / 64); return 1; }
    else if (same(u, un, "em")) px = h * fs / Q;
    else if (same(u, un, "rem")) px = h * c->root_fs / Q;
    else if (same(u, un, "ex") || same(u, un, "ch")) px = h * fs / Q / 2;
    else if (same(u, un, "pt")) px = h * 4 / 3 / 64;
    else if (same(u, un, "pc")) px = h * 16 / 64;
    else if (same(u, un, "in")) px = h * 96 / 64;
    else if (same(u, un, "cm")) px = h * 9600 / 254 / 64;
    else if (same(u, un, "mm")) px = h * 960 / 254 / 64;
    else if (same(u, un, "vw") || same(u, un, "cqw") || same(u, un, "cqi")) px = h * c->vw / 100 / Q;   /* 28.1.0: ponytail: a container's width is the window's, as it is for a page with no container */
    else if (same(u, un, "vh") || same(u, un, "svh") || same(u, un, "lvh") || same(u, un, "dvh")) px = h * c->vh / 100 / Q;
    else if (same(u, un, "vmin")) px = h * (c->vw < c->vh ? c->vw : c->vh) / 100 / Q;
    else if (same(u, un, "vmax")) px = h * (c->vw > c->vh ? c->vw : c->vh) / 100 / Q;
    else return 0;
    o->unit = CSS_PX; o->v = (int)px; return 1;
}

struct named { const char *n; unsigned rgb; };
static const struct named COLORS[] = { {"black",0x000000}, {"white",0xffffff}, {"red",0xff0000}, {"green",0x008000}, {"blue",0x0000ff},
    {"yellow",0xffff00}, {"gray",0x808080}, {"grey",0x808080}, {"silver",0xc0c0c0}, {"maroon",0x800000}, {"purple",0x800080},
    {"fuchsia",0xff00ff}, {"magenta",0xff00ff}, {"lime",0x00ff00}, {"olive",0x808000}, {"navy",0x000080}, {"teal",0x008080},
    {"aqua",0x00ffff}, {"cyan",0x00ffff}, {"orange",0xffa500}, {"pink",0xffc0cb}, {"brown",0xa52a2a}, {"gold",0xffd700},
    {"lightgray",0xd3d3d3}, {"lightgrey",0xd3d3d3}, {"darkgray",0xa9a9a9}, {"darkgrey",0xa9a9a9}, {"dimgray",0x696969},
    {"whitesmoke",0xf5f5f5}, {"gainsboro",0xdcdcdc}, {"beige",0xf5f5dc}, {"ivory",0xfffff0}, {"linen",0xfaf0e6},
    {"darkblue",0x00008b}, {"darkred",0x8b0000}, {"darkgreen",0x006400}, {"lightblue",0xadd8e6}, {"skyblue",0x87ceeb},
    {"steelblue",0x4682b4}, {"royalblue",0x4169e1}, {"dodgerblue",0x1e90ff}, {"cornflowerblue",0x6495ed}, {"midnightblue",0x191970},
    {"slategray",0x708090}, {"lightslategray",0x778899}, {"tomato",0xff6347}, {"crimson",0xdc143c}, {"firebrick",0xb22222},
    {"orangered",0xff4500}, {"coral",0xff7f50}, {"salmon",0xfa8072}, {"khaki",0xf0e68c}, {"indigo",0x4b0082}, {"violet",0xee82ee},
    {"plum",0xdda0dd}, {"orchid",0xda70d6}, {"tan",0xd2b48c}, {"chocolate",0xd2691e}, {"sienna",0xa0522d}, {"wheat",0xf5deb3},
    {"seagreen",0x2e8b57}, {"forestgreen",0x228b22}, {"limegreen",0x32cd32}, {"lightgreen",0x90ee90}, {"darkorange",0xff8c00},
    {"darkslategray",0x2f4f4f}, {"aliceblue",0xf0f8ff}, {"ghostwhite",0xf8f8ff}, {"honeydew",0xf0fff0}, {"lavender",0xe6e6fa},
    {"mintcream",0xf5fffa}, {"snow",0xfffafa}, {"rebeccapurple",0x663399}, {"turquoise",0x40e0d0}, {"lightyellow",0xffffe0}, {0,0} };
static int hexv(int c) { c = lower(c); return is_digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static int clamp255(long v) { return v < 0 ? 0 : v > 255 ? 255 : (int)v; }
static int args(const char *s, unsigned n, int *v, int *pct, int max) {   /* "a, b, c / d" or "a b c / d": up to max numbers */
    int k = 0; unsigned i = 0;
    while (i < n && k < max) {
        while (i < n && (is_ws(s[i]) || s[i] == ',' || s[i] == '/')) i++;
        if (i >= n) break;
        if (!number(s, n, &i, &v[k])) return -1;
        pct[k] = i < n && s[i] == '%';
        while (i < n && !is_ws(s[i]) && s[i] != ',' && s[i] != '/') i++;   /* deg, turn: units after a hue are taken as degrees */
        k++;
    }
    return k;
}
int css_color(const char *s, unsigned n, unsigned *out) {
    trim(&s, &n);
    if (!n) return 0;
    if (s[0] == '#') {
        int h[8]; unsigned m = n - 1;
        if (m != 3 && m != 4 && m != 6 && m != 8) return 0;
        for (unsigned i = 0; i < m; i++) if ((h[i] = hexv(s[1 + i])) < 0) return 0;
        unsigned r, g, b, a = 255;
        if (m <= 4) { r = (unsigned)h[0] * 17; g = (unsigned)h[1] * 17; b = (unsigned)h[2] * 17; if (m == 4) a = (unsigned)h[3] * 17; }
        else { r = (unsigned)(h[0] * 16 + h[1]); g = (unsigned)(h[2] * 16 + h[3]); b = (unsigned)(h[4] * 16 + h[5]); if (m == 8) a = (unsigned)(h[6] * 16 + h[7]); }
        *out = a << 24 | r << 16 | g << 8 | b; return 1;
    }
    if (same(s, n, "transparent")) { *out = 0; return 1; }
    unsigned p = 0; while (p < n && s[p] != '(') p++;
    if (p < n && s[n - 1] == ')') {
        int v[4], pc[4], k = args(s + p + 1, n - p - 2, v, pc, 4);
        if (k < 3) return 0;
        int a = 255;
        if (k == 4) a = clamp255(pc[3] ? ((long)v[3] * 255 / 100 + FX / 2) / FX : ((long)v[3] * 255 + FX / 2) / FX);   /* rounded, as browsers do */
        if (begins(s, p, "rgb")) {
            int ch[3]; for (int i = 0; i < 3; i++) ch[i] = clamp255(pc[i] ? ((long)v[i] * 255 / 100 + FX / 2) / FX : (v[i] + FX / 2) / FX);
            *out = (unsigned)a << 24 | (unsigned)ch[0] << 16 | (unsigned)ch[1] << 8 | (unsigned)ch[2]; return 1;
        }
        if (begins(s, p, "hsl")) {   /* in thousandths */
            long hh = ((long)v[0] / FX % 360 + 360) % 360, ss = (long)v[1] * 10 / FX, ll = (long)v[2] * 10 / FX;
            if (ss > 1000) ss = 1000; if (ll > 1000) ll = 1000; if (ss < 0) ss = 0; if (ll < 0) ll = 0;
            long cc = (1000 - (2 * ll - 1000 < 0 ? 1000 - 2 * ll : 2 * ll - 1000)) * ss / 1000;
            long hp = hh * 1000 / 60, mod = hp % 2000 - 1000; if (mod < 0) mod = -mod;
            long x = cc * (1000 - mod) / 1000, m = ll - cc / 2, r = 0, g = 0, b = 0;
            switch (hh / 60) { case 0: r = cc; g = x; break; case 1: r = x; g = cc; break; case 2: g = cc; b = x; break;
                               case 3: g = x; b = cc; break; case 4: r = x; b = cc; break; default: r = cc; b = x; }
            *out = (unsigned)a << 24 | (unsigned)clamp255(((r + m) * 255 + 500) / 1000) << 16 | (unsigned)clamp255(((g + m) * 255 + 500) / 1000) << 8 | (unsigned)clamp255(((b + m) * 255 + 500) / 1000);
            return 1;
        }
        return 0;
    }
    for (const struct named *c = COLORS; c->n; c++) if (same(s, n, c->n)) { *out = 0xFF000000u | c->rgb; return 1; }
    return 0;
}
static int color(const struct css_style *st, const char *s, unsigned n, unsigned *o) {
    const char *t = s; unsigned tn = n; trim(&t, &tn);
    if (same(t, tn, "currentcolor")) { *o = st->color; return 1; }
    return css_color(s, n, o);
}

/* the next space-separated token of v (brackets kept whole) */
static int token(const char *v, unsigned n, unsigned *i, const char **t, unsigned *tn) {
    while (*i < n && is_ws(v[*i])) (*i)++;
    if (*i >= n) return 0;
    unsigned s = *i; int depth = 0;
    while (*i < n && (depth || !is_ws(v[*i]))) { if (v[*i] == '(') depth++; else if (v[*i] == ')') depth--; (*i)++; }
    *t = v + s; *tn = *i - s; return 1;
}

/* ---- declarations ---- */
static void four(const struct ctx *c, const char *v, unsigned n, int fs, struct css_len *side) {   /* margin: 1 to 4 values */
    struct css_len x[4]; int k = 0; unsigned i = 0; const char *t; unsigned tn;
    while (k < 4 && token(v, n, &i, &t, &tn)) { if (!length(c, t, tn, fs, &x[k])) return; k++; }
    if (!k) return;
    if (k == 1) x[1] = x[0];
    if (k <= 2) x[2] = x[0];
    if (k <= 3) x[3] = x[1];
    for (int j = 0; j < 4; j++) side[j] = x[j];
}
static int border_style(const char *t, unsigned n) {
    static const char *const S[] = { "none", "solid", "dashed", "dotted", "double", "groove", "ridge", "inset", "outset", "hidden", 0 };
    for (int i = 0; S[i]; i++) if (same(t, n, S[i])) return i == 9 ? 0 : i;
    return -1;
}
static int border_width(const struct ctx *c, const char *t, unsigned n, int fs, int *w) {
    if (same(t, n, "thin")) { *w = 1 * FX; return 1; }
    if (same(t, n, "medium")) { *w = 3 * FX; return 1; }
    if (same(t, n, "thick")) { *w = 5 * FX; return 1; }
    struct css_len l; if (!length(c, t, n, fs, &l) || l.unit != CSS_PX) return 0;
    *w = l.v; return 1;
}
static void border(const struct ctx *c, struct css_style *st, const char *v, unsigned n, int from, int to) {   /* border: w style colour */
    int w = 3 * FX, s = 0; unsigned col = CURRENT; unsigned i = 0; const char *t; unsigned tn;
    while (token(v, n, &i, &t, &tn)) {
        int bs = border_style(t, tn); unsigned cc;
        if (bs >= 0) s = bs; else if (border_width(c, t, tn, st->font_size, &w)) ; else if (color(st, t, tn, &cc)) col = cc; else return;
    }
    for (int j = from; j <= to; j++) { st->border_w[j] = w; st->border_style[j] = (unsigned char)s; st->border_c[j] = col; }
}
static int font_size(const struct ctx *c, const char *v, unsigned n, int parent_fs, int *fs) {
    static const struct { const char *k; int px; } K[] = { {"xx-small",9}, {"x-small",10}, {"small",13}, {"medium",16}, {"large",18},
        {"x-large",24}, {"xx-large",32}, {"xxx-large",48}, {0,0} };
    for (int i = 0; K[i].k; i++) if (same(v, n, K[i].k)) { *fs = K[i].px * FX; return 1; }
    if (same(v, n, "smaller")) { *fs = parent_fs * 5 / 6; return 1; }
    if (same(v, n, "larger")) { *fs = parent_fs * 6 / 5; return 1; }
    struct css_len l;
    if (!length(c, v, n, parent_fs, &l)) return 0;
    if (l.unit == CSS_PCT) { long f = (long)l.v * parent_fs / 100 / FX + l.px; *fs = f > 0 ? (int)f : 0; return 1; }
    if (l.unit != CSS_PX || l.v < 0) return 0;
    *fs = l.v; return 1;
}
static int line_height(const struct ctx *c, const char *v, unsigned n, int fs, int *lh) {   /* < 0: a factor of the font size in 1/4096, kept so it inherits as one */
    if (same(v, n, "normal")) { *lh = 0; return 1; }
    unsigned i = 0; long x;
    if (number_hi(v, n, &i, &x) && i == n) { *lh = (int)-x; return 1; }
    struct mval m; i = 0;
    if (n > 4 && v[n - 1] == ')' && math_one(c, v, n, &i, fs, 0, &m) && i == n && m.isnum) { if (m.num < 0 || m.num > 1 << 24) return 0; *lh = (int)-m.num; return 1; }   /* calc(1.25 / 0.875) */
    struct css_len l;
    if (!length(c, v, n, fs, &l)) return 0;
    if (l.unit == CSS_PCT) { *lh = (int)((long)l.v * fs / 100 / FX) + l.px; return 1; }
    if (l.unit != CSS_PX) return 0;
    *lh = l.v; return 1;
}
static int weight(const char *v, unsigned n, int parent, int *w) {
    if (same(v, n, "normal")) { *w = 400; return 1; }
    if (same(v, n, "bold")) { *w = 700; return 1; }
    if (same(v, n, "bolder")) { *w = parent < 400 ? 400 : parent < 600 ? 700 : 900; return 1; }
    if (same(v, n, "lighter")) { *w = parent < 600 ? 100 : parent < 800 ? 400 : 700; return 1; }
    unsigned i = 0; int x;
    if (number(v, n, &i, &x) && i == n && x >= FX && x <= 1000 * FX) { *w = x / FX; return 1; }
    return 0;
}
static int family(const char *v, unsigned n) {   /* the first generic or well-known family in the list */
    for (unsigned i = 0; i < n; i++) {
        while (i < n && (is_ws(v[i]) || v[i] == '\'' || v[i] == '"')) i++;
        const char *s = v + i; unsigned m = n - i;
        if (begins(s, m, "monospace") || begins(s, m, "courier") || begins(s, m, "menlo") || begins(s, m, "consolas") || begins(s, m, "monaco") || begins(s, m, "ui-monospace") || begins(s, m, "sfmono") || begins(s, m, "sf mono")) return CSS_MONO;
        if (begins(s, m, "serif") || begins(s, m, "georgia") || begins(s, m, "times") || begins(s, m, "ui-serif") || begins(s, m, "palatino") || begins(s, m, "garamond")) return CSS_SERIF;
        if (begins(s, m, "sans-serif") || begins(s, m, "arial") || begins(s, m, "helvetica") || begins(s, m, "system-ui") || begins(s, m, "-apple-system") || begins(s, m, "verdana") || begins(s, m, "ui-sans")) return CSS_SANS;
        while (i < n && v[i] != ',') i++;
    }
    return -1;
}

static void inherit(struct css_style *st, const struct css_style *p, const char *prop, unsigned pn) {
    if (same(prop, pn, "color")) st->color = p->color;
    else if (same(prop, pn, "font-size")) st->font_size = p->font_size;
    else if (same(prop, pn, "font-weight")) st->weight = p->weight;
    else if (same(prop, pn, "background-color") || same(prop, pn, "background")) st->background = p->background;
    else if (same(prop, pn, "text-align")) st->align = p->align;
    else if (same(prop, pn, "line-height")) st->line_height = p->line_height;
    else if (same(prop, pn, "display")) st->display = p->display;
}

/* 26.20.0: custom properties. An element's chain starts at its parent's, so a lookup finds the nearest. var() is put in
   when a declaration is applied: name, else the fallback; left bounds the work a hostile page can ask for. */
static const struct var *var_get(const struct ctx *c, int at, const char *s, unsigned n) {
    for (; at >= 0; at = c->v[at].prev) if (c->v[at].nl == n) { unsigned i = 0; while (i < n && c->v[at].n[i] == s[i]) i++; if (i == n) return &c->v[at]; }
    return 0;
}
static void var_set(struct ctx *c, struct css_style *st, const char *s, unsigned n, const char *v, unsigned vn) {
    const struct var *o = var_get(c, st->vars, s, n);
    if ((o && o->v == v) || c->nv >= c->vcap) return;   /* the same rule gave it to an ancestor; or full, and the older value stays */
    struct var *x = &c->v[c->nv]; x->n = s; x->nl = n; x->v = v; x->vl = vn; x->prev = st->vars; st->vars = c->nv++;
}
static int var_put(const struct ctx *c, int at, const char *v, unsigned n, char *o, unsigned *on, unsigned cap, int *left) {
    for (unsigned i = 0; i < n; ) {
        if (!(begins(v + i, n - i, "var(") && (!i || !is_ident(v[i - 1])))) { if (*on >= cap) return 0; o[(*on)++] = v[i++]; continue; }
        if (--*left < 0) return 0;
        unsigned a = i + 4, e = a, comma = 0; int depth = 1;
        for (; e < n; e++) { if (v[e] == '(') depth++; else if (v[e] == ')' && !--depth) break; else if (v[e] == ',' && depth == 1 && !comma) comma = e; }
        if (e >= n) return 0;
        const char *nm = v + a; unsigned nn = (comma ? comma : e) - a; trim(&nm, &nn);
        const struct var *x = var_get(c, at, nm, nn); unsigned was = *on;
        if (!x || same(x->v, x->vl, "initial") || !var_put(c, at, x->v, x->vl, o, on, cap, left)) {
            *on = was; if (!comma || !var_put(c, at, v + comma + 1, e - comma - 1, o, on, cap, left)) return 0;
        }
        i = e + 1;
    }
    return 1;
}
static int flex_word(const char *v, unsigned n) {
    return same(v, n, "center") ? CSS_F_CENTER : same(v, n, "flex-end") || same(v, n, "end") || same(v, n, "right") ? CSS_F_END : same(v, n, "space-between") ? CSS_F_BETWEEN
         : same(v, n, "space-around") ? CSS_F_AROUND : same(v, n, "space-evenly") ? CSS_F_EVENLY : same(v, n, "stretch") || same(v, n, "normal") ? CSS_F_STRETCH
         : begins(v, n, "baseline") || begins(v, n, "first") ? CSS_F_BASELINE : same(v, n, "auto") ? CSS_F_AUTO : CSS_F_START;
}
/* 26.26.0: grid templates, kept once each in a table the styles point into by number. */
#define GRIDS 64
static struct css_grid grids[GRIDS]; static unsigned ngrid;
#define WHERES 1024
static struct css_where wheres[WHERES]; static unsigned nwhere;
const struct css_where *css_where(unsigned n) { return n && n <= nwhere ? &wheres[n - 1] : 0; }
const struct css_grid *css_grid(unsigned n) { return n && n <= ngrid ? &grids[n - 1] : 0; }
static int track_side(const struct ctx *c, const char *t, unsigned n, int fs, unsigned char *u, int *v) {
    unsigned i = 0; int x; struct css_len l; trim(&t, &n);
    *v = 0;
    if (n > 2 && (t[n - 2] | 32) == 'f' && (t[n - 1] | 32) == 'r' && number(t, n - 2, &i, &x) && i == n - 2 && x >= 0) { *u = CSS_G_FR; *v = x; return 1; }
    if (same(t, n, "auto") || same(t, n, "min-content") || same(t, n, "max-content") || begins(t, n, "fit-content")) { *u = CSS_G_AUTO; return 1; }
    if (!length(c, t, n, fs, &l) || (l.unit != CSS_PX && l.unit != CSS_PCT) || l.v < 0) return 0;
    *u = l.unit == CSS_PX ? CSS_G_PX : CSS_G_PCT; *v = l.v; return 1;
}
static int track(const struct ctx *c, const char *t, unsigned n, int fs, struct css_track *o) {
    o->rep = 1;
    if (begins(t, n, "minmax(") && t[n - 1] == ')') {
        unsigned a = 7, m = 7; int depth = 0; for (; m < n - 1 && (depth || t[m] != ','); m++) depth += t[m] == '(' ? 1 : t[m] == ')' ? -1 : 0;
        return m < n - 1 && track_side(c, t + a, m - a, fs, &o->lo, &o->min) && o->lo != CSS_G_FR && track_side(c, t + m + 1, n - 2 - m, fs, &o->hi, &o->max);
    }
    if (!track_side(c, t, n, fs, &o->hi, &o->max)) return 0;
    o->lo = o->hi == CSS_G_FR ? CSS_G_AUTO : o->hi; o->min = o->hi == CSS_G_FR ? 0 : o->max; return 1;
}
static int tracks(const struct ctx *c, const char *v, unsigned n, int fs, struct css_grid *g, int in) {   /* a list into g; 0 when it is not one */
    unsigned i = 0; const char *t; unsigned tn;
    for (;;) {
        while (i < n && is_ws(v[i])) i++;
        if (i < n && v[i] == '[') { while (i < n && v[i] != ']') i++; i++; continue; }   /* a line's name */
        if (!token(v, n, &i, &t, &tn)) return g->n > 0;
        if (!in && begins(t, tn, "repeat(") && t[tn - 1] == ')') {
            unsigned m = 7; while (m < tn && t[m] != ',') m++;
            const char *k = t + 7; unsigned kn = m - 7, q = 0, from = g->n; int x = 0; trim(&k, &kn);
            int fill = same(k, kn, "auto-fill") ? 1 : same(k, kn, "auto-fit") ? 2 : 0;
            if (m >= tn || (!fill && (!number(k, kn, &q, &x) || q != kn || x < FX)) || !tracks(c, t + m + 1, tn - 2 - m, fs, g, 1)) return 0;
            unsigned one = g->n - from, times = (unsigned)x / FX; if (times > 200) times = 200;
            if (fill) { g->n = from + 1; g->t[from].rep = fill == 1 ? 0 : 255; }
            else if (one == 1) g->t[from].rep = (unsigned char)times;
            else for (unsigned a = 1; a < times; a++) for (unsigned b = 0; b < one; b++) if (g->n < CSS_TRACKS) { g->t[g->n] = g->t[from + b]; g->n++; }
            continue;
        }
        if (g->n >= CSS_TRACKS) return 1;
        if (!track(c, t, tn, fs, &g->t[g->n])) return 0;
        g->n++;
    }
}
static int grid_of(const struct ctx *c, const char *v, unsigned n, int fs, unsigned char *o) {
    static struct css_grid g; for (unsigned i = 0; i < sizeof g; i++) ((char *)&g)[i] = 0;
    if (same(v, n, "none") || same(v, n, "auto") || same(v, n, "initial")) { *o = 0; return 1; }
    if (!tracks(c, v, n, fs, &g, 0)) return 0;
    for (unsigned k = 0; k <= ngrid && k < GRIDS; k++) {
        unsigned i = 0; if (k < ngrid) while (i < sizeof g && ((char *)&g)[i] == ((char *)&grids[k])[i]) i++;
        if (k == ngrid) { grids[ngrid++] = g; i = sizeof g; }
        if (i == sizeof g) { *o = (unsigned char)(k + 1); return 1; }
    }
    return 0;
}
static void place_one(const char *t, unsigned n, signed char *line, signed char *span) {
    unsigned i = 0; int x; trim(&t, &n);
    int sp = begins(t, n, "span") && n > 4 && is_ws(t[4]); if (sp) { t += 5; n -= 5; trim(&t, &n); }
    if (!number(t, n, &i, &x) || i != n) return;
    x /= FX; if (x > 100) x = 100; if (x < -100) x = -100;
    if (sp) { if (x > 0) *span = (signed char)x; } else *line = (signed char)x;
}
static void place(const char *v, unsigned n, struct css_place *p) {   /* a / b */
    unsigned m = 0; while (m < n && v[m] != '/') m++;
    p->from = p->to = 0; p->span = 1; place_one(v, m, &p->from, &p->span); if (m < n) place_one(v + m + 1, n - m - 1, &p->to, &p->span);
}
static int grid_apply(const struct ctx *c, struct css_style *st, const char *prop, unsigned pn, const char *v, unsigned n, int fs) {   /* 1: it was one of these */
    unsigned m = 0;
    if (same(prop, pn, "grid-template-columns")) grid_of(c, v, n, fs, &st->gcols);
    else if (same(prop, pn, "grid-template-rows")) grid_of(c, v, n, fs, &st->grows);
    else if (same(prop, pn, "grid-template")) { while (m < n && v[m] != '/') m++; if (m < n && v[0] != '"' && v[0] != '\'') { const char *a = v; unsigned an = m; trim(&a, &an); const char *b = v + m + 1; unsigned bn = n - m - 1; trim(&b, &bn); grid_of(c, a, an, fs, &st->grows); grid_of(c, b, bn, fs, &st->gcols); } }
    else if (same(prop, pn, "grid-auto-columns") || same(prop, pn, "grid-auto-rows")) grid_of(c, v, n, fs, &st->gauto);
    else if (same(prop, pn, "grid-auto-flow")) st->gflow = begins(v, n, "column");
    else if (same(prop, pn, "grid-column")) place(v, n, &st->gcol);
    else if (same(prop, pn, "grid-row")) place(v, n, &st->grow_);
    else if (same(prop, pn, "grid-column-start")) { st->gcol.from = 0; place_one(v, n, &st->gcol.from, &st->gcol.span); }
    else if (same(prop, pn, "grid-column-end")) { st->gcol.to = 0; place_one(v, n, &st->gcol.to, &st->gcol.span); }
    else if (same(prop, pn, "grid-row-start")) { st->grow_.from = 0; place_one(v, n, &st->grow_.from, &st->grow_.span); }
    else if (same(prop, pn, "grid-row-end")) { st->grow_.to = 0; place_one(v, n, &st->grow_.to, &st->grow_.span); }
    else if (same(prop, pn, "justify-items")) st->gitems = (unsigned char)flex_word(v, n);
    else if (same(prop, pn, "justify-self")) st->gself = (unsigned char)flex_word(v, n);
    else if (same(prop, pn, "place-items") || same(prop, pn, "place-self") || same(prop, pn, "place-content")) {
        unsigned i = 0; const char *a, *b; unsigned an, bn; if (!token(v, n, &i, &a, &an)) return 1;
        if (!token(v, n, &i, &b, &bn)) { b = a; bn = an; }
        unsigned char x = (unsigned char)flex_word(a, an), y = (unsigned char)flex_word(b, bn);
        if (same(prop, pn, "place-items")) { st->items = x; st->gitems = y; } else if (same(prop, pn, "place-self")) { st->self = x; st->gself = y; } else st->justify = y > CSS_F_EVENLY ? CSS_F_START : y;
    }
    else if (same(prop, pn, "object-fit")) st->fit = same(v, n, "cover") ? 1 : same(v, n, "contain") || same(v, n, "scale-down") ? 2 : 0;
    else if (same(prop, pn, "object-position")) {   /* words and percentages; a length counts as the middle */
        unsigned i = 0; const char *t; unsigned tn; int at = 0; st->fit_x = st->fit_y = 0;
        while (at < 2 && token(v, n, &i, &t, &tn)) {
            struct css_len x; int p = same(t, tn, "left") || same(t, tn, "top") ? -50 : same(t, tn, "right") || same(t, tn, "bottom") ? 50 : length(c, t, tn, fs, &x) && x.unit == CSS_PCT ? x.v / FX - 50 : 0;
            if (at || same(t, tn, "top") || same(t, tn, "bottom")) { st->fit_y = (signed char)(p < -50 ? -50 : p > 50 ? 50 : p); if (!at) at = 1; } else st->fit_x = (signed char)(p < -50 ? -50 : p > 50 ? 50 : p);
            at++;
        }
    }
    else if (same(prop, pn, "aspect-ratio")) {
        unsigned i = 0; int a = 0, b = FX; if (begins(v, n, "auto")) { v += 4; n -= 4; trim(&v, &n); } st->aspect = 0;
        if (!number(v, n, &i, &a)) return 1;
        while (i < n && (is_ws(v[i]) || v[i] == '/')) i++;
        if (i < n && !number(v, n, &i, &b)) return 1;
        if (a > 0 && b > 0) { long r = (long)a * 4096 / b; st->aspect = r < 1 ? 1 : r > 1 << 24 ? 1 << 24 : (int)r; }
    }
    else if (same(prop, pn, "border-radius")) {
        struct css_len x[4]; unsigned k = 0, i = 0; const char *t; unsigned tn; while (m < n && v[m] != '/') m++;
        while (k < 4 && token(v, m, &i, &t, &tn)) { if (!length(c, t, tn, fs, &x[k]) || (x[k].unit != CSS_PX && x[k].unit != CSS_PCT)) return 1; k++; }
        if (!k) return 1;
        if (k == 1) x[1] = x[0];
        if (k <= 2) x[2] = x[0];
        if (k <= 3) x[3] = x[1];
        st->round_pct = 0; for (k = 0; k < 4; k++) { st->round[k] = (unsigned short)(x[k].v < 0 ? 0 : x[k].v > 65535 ? 65535 : x[k].v); if (x[k].unit == CSS_PCT) st->round_pct |= (unsigned char)(1 << k); }
    }
    else {
        static const char *const R[] = { "border-top-left-radius", "border-top-right-radius", "border-bottom-right-radius", "border-bottom-left-radius" };
        struct css_len l; for (int k = 0; k < 4; k++) if (same(prop, pn, R[k])) {
            unsigned i = 0; const char *t; unsigned tn; if (!token(v, n, &i, &t, &tn) || !length(c, t, tn, fs, &l) || (l.unit != CSS_PX && l.unit != CSS_PCT)) return 1;
            st->round[k] = (unsigned short)(l.v < 0 ? 0 : l.v > 65535 ? 65535 : l.v); st->round_pct = (unsigned char)((st->round_pct & ~(1 << k)) | (l.unit == CSS_PCT) << k); return 1;
        }
        return 0;
    }
    return 1;
}
static int flex_apply(const struct ctx *c, struct css_style *st, const char *prop, unsigned pn, const char *v, unsigned n, int fs) {   /* 1: it was one of these */
    unsigned i = 0; int x; struct css_len l; const char *t; unsigned tn;
    if (same(prop, pn, "flex")) {
        st->grow = 0; st->shrink = FX; st->basis.unit = CSS_AUTO; st->basis.v = 0; st->basis.px = 0;
        if (same(v, n, "none")) { st->shrink = 0; return 1; }
        if (same(v, n, "auto")) { st->grow = FX; return 1; }
        if (same(v, n, "initial")) return 1;
        int k = 0, based = 0;
        while (token(v, n, &i, &t, &tn)) {
            unsigned q = 0;
            if (k < 2 && number(t, tn, &q, &x) && q == tn) { if (x < 0) return 1; if (k++) st->shrink = x; else st->grow = x; }
            else if (length(c, t, tn, fs, &l)) { st->basis = l; based = 1; }
        }
        if (k && !based) st->basis.unit = CSS_PX;
        else if (!k) st->grow = FX;
    }
    else if (same(prop, pn, "flex-grow")) { if (number(v, n, &i, &x) && x >= 0) st->grow = x; }
    else if (same(prop, pn, "flex-shrink")) { if (number(v, n, &i, &x) && x >= 0) st->shrink = x; }
    else if (same(prop, pn, "flex-basis")) { if (length(c, v, n, fs, &l)) st->basis = l; }
    else if (same(prop, pn, "flex-direction") || same(prop, pn, "flex-wrap") || same(prop, pn, "flex-flow")) {
        int both = same(prop, pn, "flex-flow"); if (both) st->fdir = st->wrap = 0;
        while (token(v, n, &i, &t, &tn)) {
            if (same(t, tn, "row")) st->fdir = 0; else if (same(t, tn, "row-reverse")) st->fdir = 1;
            else if (same(t, tn, "column")) st->fdir = 2; else if (same(t, tn, "column-reverse")) st->fdir = 3;
            else st->wrap = same(t, tn, "wrap") || same(t, tn, "wrap-reverse");
        }
    }
    else if (same(prop, pn, "justify-content")) { x = flex_word(v, n); st->justify = (unsigned char)(x > CSS_F_EVENLY ? CSS_F_START : x); }
    else if (same(prop, pn, "align-items")) st->items = (unsigned char)flex_word(v, n);
    else if (same(prop, pn, "align-self")) st->self = (unsigned char)flex_word(v, n);
    else if (same(prop, pn, "order")) { if (number(v, n, &i, &x)) st->order = x; }
    else if (same(prop, pn, "gap") || same(prop, pn, "row-gap") || same(prop, pn, "column-gap") || same(prop, pn, "grid-gap") || same(prop, pn, "grid-row-gap") || same(prop, pn, "grid-column-gap")) {
        int k = same(prop, pn, "column-gap") || same(prop, pn, "grid-column-gap"), both = same(prop, pn, "gap") || same(prop, pn, "grid-gap"), got = 0;
        while (token(v, n, &i, &t, &tn) && k < 2) { if (length(c, t, tn, fs, &l) && l.unit == CSS_PX) { st->gap[k] = l.v; got = 1; } else if (same(t, tn, "normal")) st->gap[k] = 0; if (!both) break; k++; }
        if (both && got && k == 1) st->gap[1] = st->gap[0];
    }
    else if (same(prop, pn, "min-width")) { if (length(c, v, n, fs, &l)) st->min_width = l; }
    else if (same(prop, pn, "overflow") || same(prop, pn, "overflow-x") || same(prop, pn, "overflow-y")) st->clip = !begins(v, n, "visible");
    else if (same(prop, pn, "clear")) st->clear = same(v, n, "left") ? 1 : same(v, n, "right") ? 2 : same(v, n, "both") ? 3 : 0;
    else if (same(prop, pn, "opacity")) { if (number(v, n, &i, &x)) st->faint = x == 0; }
    else if (same(prop, pn, "mask-image") || same(prop, pn, "-webkit-mask-image") || same(prop, pn, "mask") || same(prop, pn, "-webkit-mask")) st->masked = !same(v, n, "none");
    else return 0;
    return 1;
}
/* 30.29.0: a linear gradient is drawn as the one colour halfway between its ends. ponytail: a real ramp when a page needs one. */
static int gradient(const struct css_style *st, const char *v, unsigned n, unsigned *o) {
    unsigned at = n;   /* the last layer's: it is the one behind */
    for (unsigned i = 0; i + 16 < n; i++) if (begins(v + i, n - i, "linear-gradient(") && !(i && v[i - 1] == '-' && !(i >= 8 && begins(v + i - 8, 8, "-webkit-")))) at = i + 16;
    if (at >= n) return 0;
    unsigned first = 0, last = 0, c; int got = 0, depth = 0;
    for (unsigned a = at, i = at; i < n && depth >= 0; i++) {
        if (v[i] == '(') depth++;
        else if (v[i] == ')') depth--;
        if (depth < 0 || (depth == 0 && v[i] == ',')) {
            unsigned q = 0; const char *t; unsigned tn;
            if (token(v + a, i - a, &q, &t, &tn) && color(st, t, tn, &c)) { if (!got++) first = c; last = c; }
            a = i + 1;
        }
    }
    if (!got) return 0;
    *o = 0; for (int k = 0; k < 32; k += 8) *o |= (((first >> k & 255) + (last >> k & 255)) / 2) << k;
    return 1;
}
static struct css_where *where_of(struct css_style *st) {
    if (!st->place) {
        if (nwhere >= WHERES) return 0;
        struct css_where *w = &wheres[nwhere++]; for (unsigned i = 0; i < sizeof *w; i++) ((char *)w)[i] = 0;
        for (int j = 0; j < 4; j++) w->side[j].unit = CSS_AUTO;
        w->tx.unit = w->ty.unit = CSS_PX; st->place = (unsigned short)nwhere;
    }
    return &wheres[st->place - 1];
}
static int where_apply(const struct ctx *c, struct css_style *st, const char *prop, unsigned pn, const char *v, unsigned n, int fs) {
    struct css_len l; struct css_where *w;
    int j = same(prop, pn, "top") || same(prop, pn, "inset-block-start") ? 0 : same(prop, pn, "right") || same(prop, pn, "inset-inline-end") ? 1 : same(prop, pn, "bottom") || same(prop, pn, "inset-block-end") ? 2 : same(prop, pn, "left") || same(prop, pn, "inset-inline-start") ? 3 : -1;
    if (j >= 0) { if (length(c, v, n, fs, &l) && (w = where_of(st))) w->side[j] = l; return 1; }
    if (same(prop, pn, "inset")) { if ((w = where_of(st))) four(c, v, n, fs, w->side); return 1; }
    if (same(prop, pn, "inset-inline") || same(prop, pn, "inset-block")) {
        int a = same(prop, pn, "inset-inline") ? 3 : 0, b = a ? 1 : 2; unsigned i = 0; const char *t; unsigned tn;
        if (!token(v, n, &i, &t, &tn) || !length(c, t, tn, fs, &l) || !(w = where_of(st))) return 1;
        w->side[a] = w->side[b] = l; if (token(v, n, &i, &t, &tn) && length(c, t, tn, fs, &l)) w->side[b] = l;
        return 1;
    }
    if (same(prop, pn, "z-index")) {
        int neg = n && v[0] == '-', z = 0; for (unsigned i = (unsigned)neg; i < n && is_digit(v[i]) && z < 1000000; i++) z = z * 10 + v[i] - '0';
        if (z && (w = where_of(st))) w->z = neg ? -z : z; else if (st->place) wheres[st->place - 1].z = 0;
        return 1;
    }
    if (same(prop, pn, "clip") || same(prop, pn, "clip-path")) {
        int gone = begins(v, n, "rect(0") || begins(v, n, "rect(1px") || begins(v, n, "inset(50%") || begins(v, n, "inset(100%") || begins(v, n, "circle(0");
        if (gone && (w = where_of(st))) w->gone = 1; else if (st->place) wheres[st->place - 1].gone = 0;
        return 1;
    }
    if (same(prop, pn, "transform") || same(prop, pn, "translate")) {   /* the first translate; the rest of a transform is left out */
        unsigned i = 0, a, m; int only = 0; struct css_len x = { 0, CSS_PX, 0 }, y = x;
        if (lower(prop[pn - 1]) == 'e') { const char *t; unsigned tn; if (!token(v, n, &i, &t, &tn) || !length(c, t, tn, fs, &x)) x = y; else if (token(v, n, &i, &t, &tn) && !length(c, t, tn, fs, &y)) y.v = 0; }
        else {
            if (begins(v, n, "scale(0)")) { if ((w = where_of(st))) w->gone = 1; return 1; }
            while (i + 10 < n && !begins(v + i, n - i, "translate")) i++;
            if (i + 10 >= n) { if (st->place) wheres[st->place - 1].tx = wheres[st->place - 1].ty = x; return 1; }
            i += 9; only = lower(v[i]) == 'x' ? 1 : lower(v[i]) == 'y' ? 2 : 0; while (i < n && v[i] != '(') i++;
            a = ++i; int depth = 0; for (m = a; m < n && depth >= 0; m++) { if (v[m] == '(') depth++; else if (v[m] == ')') depth--; else if (v[m] == ',' && !depth) break; }
            if (depth < 0) m--;   /* at the ) */
            if (!length(c, v + a, m - a, fs, only == 2 ? &y : &x)) return 1;
            if (!only && m < n && v[m] == ',') { unsigned b = m + 1; depth = 0; for (m = b; m < n && depth >= 0; m++) { if (v[m] == '(') depth++; else if (v[m] == ')') depth--; else if (v[m] == ',' && !depth) break; } if (depth < 0) m--; if (!length(c, v + b, m - b, fs, &y)) y.v = 0, y.unit = CSS_PX; }
        }
        if ((w = where_of(st))) { w->tx = x; w->ty = y; }
        return 1;
    }
    return 0;
}
static void apply(struct ctx *c, struct css_style *st, const struct css_style *p, const char *prop, unsigned pn, const char *v, unsigned n, int pass) {
    trim(&v, &n);
    if (pn > 2 && prop[0] == '-' && prop[1] == '-') { if (pass < 0) var_set(c, st, prop, pn, v, n); return; }
    if (!n || pass < 0) return;
    if (pass == 0 && !same(prop, pn, "font-size") && !same(prop, pn, "font")) return;
    char put[768];
    for (unsigned i = 0; i + 4 < n; i++) if (v[i] == 'v' && begins(v + i, n - i, "var(")) {
        unsigned on = 0; int left = 64; if (!var_put(c, st->vars, v, n, put, &on, sizeof put, &left)) return;
        v = put; n = on; trim(&v, &n); if (!n) return; break;
    }
    if (pass == 0) {   /* font-size, and the font shorthand's size, before everything that counts in em */
        if (same(v, n, "inherit")) { if (same(prop, pn, "font-size")) st->font_size = p->font_size; return; }
        if (same(prop, pn, "font-size")) { int fs; if (font_size(c, v, n, p->font_size, &fs)) st->font_size = fs; }
        if (same(prop, pn, "font")) {
            unsigned i = 0; const char *t; unsigned tn;
            while (token(v, n, &i, &t, &tn)) {
                unsigned sl = 0; while (sl < tn && t[sl] != '/') sl++;
                int fs; if ((is_digit(t[0]) || t[0] == '.') && font_size(c, t, sl, p->font_size, &fs)) { st->font_size = fs; break; }
            }
        }
        return;
    }
    if (same(v, n, "inherit") || (same(v, n, "unset") && (same(prop, pn, "color") || same(prop, pn, "text-align")))) { inherit(st, p, prop, pn); return; }
    int fs = st->font_size; unsigned col; struct css_len l;
    if (same(prop, pn, "display")) {
        static const struct { const char *k; int d; } D[] = { {"none",CSS_D_NONE}, {"block",CSS_D_BLOCK}, {"inline",CSS_D_INLINE},
            {"inline-block",CSS_D_INLINE_BLOCK}, {"list-item",CSS_D_LIST_ITEM}, {"table",CSS_D_TABLE}, {"inline-table",CSS_D_INLINE_BLOCK},
            {"table-row",CSS_D_TABLE_ROW}, {"table-cell",CSS_D_TABLE_CELL}, {"table-row-group",CSS_D_TABLE_GROUP},
            {"table-header-group",CSS_D_TABLE_GROUP}, {"table-footer-group",CSS_D_TABLE_GROUP}, {"flex",CSS_D_FLEX},
            {"inline-flex",CSS_D_INLINE_BLOCK}, {"grid",CSS_D_BLOCK}, {"inline-grid",CSS_D_INLINE_BLOCK}, {"flow-root",CSS_D_BLOCK},
            {"contents",CSS_D_INLINE}, {"table-caption",CSS_D_BLOCK}, {0,0} };
        for (int i = 0; D[i].k; i++) if (same(v, n, D[i].k)) { st->display = (unsigned char)D[i].d; st->flexbox = same(v, n, "flex") || same(v, n, "inline-flex") ? 1 : same(v, n, "grid") || same(v, n, "inline-grid") ? 2 : 0; return; }   /* a value not known changes nothing, as in a browser */
        unsigned i = 0; const char *t; unsigned tn;   /* two-value syntax: "block flow", "inline flex" */
        if (token(v, n, &i, &t, &tn) && (same(t, tn, "block") || same(t, tn, "inline"))) {
            int in = same(t, tn, "inline"), fl = token(v, n, &i, &t, &tn) && same(t, tn, "flex");
            st->flexbox = (unsigned char)fl; st->display = in ? fl ? CSS_D_INLINE_BLOCK : CSS_D_INLINE : fl ? CSS_D_FLEX : CSS_D_BLOCK;
        }
    }
    else if (same(prop, pn, "color")) { if (color(st, v, n, &col)) st->color = col; }
    else if (same(prop, pn, "background-color")) { if (color(st, v, n, &col)) st->background = col; }
    else if (same(prop, pn, "background")) {
        unsigned i = 0; const char *t; unsigned tn;
        if (same(v, n, "none")) { st->background = 0; return; }
        while (token(v, n, &i, &t, &tn)) if (color(st, t, tn, &col)) { st->background = col; return; }
        if (gradient(st, v, n, &col)) st->background = col;
    }
    else if (same(prop, pn, "background-image")) { if (!st->background && gradient(st, v, n, &col)) st->background = col; }
    else if (same(prop, pn, "background-clip") || same(prop, pn, "-webkit-background-clip")) st->masked = same(v, n, "text");   /* its colour is for the letters, not a box behind them */
    else if (same(prop, pn, "font-weight")) { int w; if (weight(v, n, p->weight, &w)) st->weight = (unsigned short)w; }
    else if (same(prop, pn, "font-style")) st->italic = same(v, n, "italic") || same(v, n, "oblique");
    else if (same(prop, pn, "font-family")) { int f = family(v, n); if (f >= 0) st->family = (unsigned char)f; }
    else if (same(prop, pn, "font")) {   /* [style] [weight] size[/line-height] family */
        unsigned i = 0; const char *t; unsigned tn; int seen_size = 0;
        st->italic = 0; st->weight = 400; st->line_height = 0;
        while (token(v, n, &i, &t, &tn)) {
            if (!seen_size) {
                int w;
                if (same(t, tn, "italic") || same(t, tn, "oblique")) st->italic = 1;
                else if (weight(t, tn, p->weight, &w) && !same(t, tn, "normal")) st->weight = (unsigned short)w;
                else if (is_digit(t[0]) || t[0] == '.') {
                    seen_size = 1; unsigned sl = 0; while (sl < tn && t[sl] != '/') sl++;
                    int lh; if (sl < tn && line_height(c, t + sl + 1, tn - sl - 1, fs, &lh)) st->line_height = lh;
                    int f = family(v + i, n - i); if (f >= 0) st->family = (unsigned char)f;
                }
            }
        }
    }
    else if (same(prop, pn, "line-height")) { int lh; if (line_height(c, v, n, fs, &lh)) st->line_height = lh; }
    else if (same(prop, pn, "text-align")) {
        if (same(v, n, "center") || same(v, n, "-webkit-center")) st->align = CSS_CENTER;
        else if (same(v, n, "right") || same(v, n, "end")) st->align = CSS_RIGHT;
        else if (same(v, n, "justify")) st->align = CSS_JUSTIFY;
        else if (same(v, n, "left") || same(v, n, "start")) st->align = CSS_LEFT;
    }
    else if (same(prop, pn, "text-decoration") || same(prop, pn, "text-decoration-line")) {
        st->underline = st->strike = 0;
        for (unsigned i = 0; i < n; i++) { if (begins(v + i, n - i, "underline")) st->underline = 1; if (begins(v + i, n - i, "line-through")) st->strike = 1; }
    }
    else if (same(prop, pn, "white-space")) {
        st->white_space = same(v, n, "pre") ? CSS_WS_PRE : same(v, n, "nowrap") ? CSS_WS_NOWRAP : same(v, n, "pre-wrap") || same(v, n, "pre-line") || same(v, n, "break-spaces") ? CSS_WS_PRE_WRAP : CSS_WS_NORMAL;
    }
    else if (same(prop, pn, "list-style-type") || same(prop, pn, "list-style")) {
        unsigned i = 0; const char *t; unsigned tn;
        while (token(v, n, &i, &t, &tn)) {
            if (same(t, tn, "none")) st->list = CSS_LIST_NONE; else if (same(t, tn, "disc")) st->list = CSS_LIST_DISC;
            else if (same(t, tn, "circle")) st->list = CSS_LIST_CIRCLE; else if (same(t, tn, "square")) st->list = CSS_LIST_SQUARE;
            else if (same(t, tn, "decimal") || same(t, tn, "decimal-leading-zero") || begins(t, tn, "lower-") || begins(t, tn, "upper-")) st->list = CSS_LIST_DECIMAL;
        }
    }
    else if (same(prop, pn, "visibility")) st->visible = !same(v, n, "hidden") && !same(v, n, "collapse");
    else if (same(prop, pn, "position")) {
        st->position = same(v, n, "relative") ? CSS_RELATIVE : same(v, n, "absolute") ? CSS_ABSOLUTE : same(v, n, "fixed") ? CSS_FIXED : same(v, n, "sticky") ? CSS_STICKY : CSS_STATIC;
    }
    else if (same(prop, pn, "box-sizing")) st->border_box = same(v, n, "border-box");
    else if (same(prop, pn, "border-collapse")) st->collapse = same(v, n, "collapse");
    else if (same(prop, pn, "border-spacing")) { unsigned i = 0; const char *t; unsigned tn; if (token(v, n, &i, &t, &tn) && length(c, t, tn, fs, &l) && l.unit == CSS_PX) st->spacing = l.v; }
    else if (same(prop, pn, "vertical-align")) st->valign = same(v, n, "top") || same(v, n, "text-top") ? 1 : same(v, n, "middle") ? 2 : same(v, n, "bottom") || same(v, n, "text-bottom") ? 3 : 0;
    else if (same(prop, pn, "float")) st->floated = same(v, n, "left") ? 1 : same(v, n, "right") ? 2 : 0;
    else if (same(prop, pn, "margin")) four(c, v, n, fs, st->margin);
    else if (same(prop, pn, "padding")) four(c, v, n, fs, st->padding);
    else if (begins(prop, pn, "margin-") || begins(prop, pn, "padding-")) {
        int pad = lower(prop[0]) == 'p'; const char *side = prop + (pad ? 8 : 7); unsigned sn = pn - (pad ? 8 : 7);
        int j = same(side, sn, "top") || same(side, sn, "block-start") ? 0 : same(side, sn, "right") || same(side, sn, "inline-end") ? 1
              : same(side, sn, "bottom") || same(side, sn, "block-end") ? 2 : same(side, sn, "left") || same(side, sn, "inline-start") ? 3 : -1;
        if (same(side, sn, "block") || same(side, sn, "inline")) {
            struct css_len x[2]; int k = 0; unsigned i = 0; const char *t; unsigned tn;
            while (k < 2 && token(v, n, &i, &t, &tn)) { if (!length(c, t, tn, fs, &x[k])) return; k++; }
            if (!k) return; if (k == 1) x[1] = x[0];
            struct css_len *s = pad ? st->padding : st->margin; int a = lower(side[0]) == 'b' ? 0 : 3, b = a == 0 ? 2 : 1;
            s[a] = x[0]; s[b] = x[1]; return;
        }
        if (j >= 0 && length(c, v, n, fs, &l)) (pad ? st->padding : st->margin)[j] = l;
    }
    else if (flex_apply(c, st, prop, pn, v, n, fs) || grid_apply(c, st, prop, pn, v, n, fs) || where_apply(c, st, prop, pn, v, n, fs)) ;
    else if (same(prop, pn, "width")) { if (length(c, v, n, fs, &l)) st->width = l; }
    else if (same(prop, pn, "height")) { if (length(c, v, n, fs, &l)) st->height = l; }
    else if (same(prop, pn, "max-width")) { if (length(c, v, n, fs, &l)) st->max_width = l; }
    else if (same(prop, pn, "min-height")) { if (length(c, v, n, fs, &l)) st->min_height = l; }
    else if (same(prop, pn, "text-indent")) { if (length(c, v, n, fs, &l)) st->text_indent = l; }
    else if (same(prop, pn, "border")) border(c, st, v, n, 0, 3);
    else if (same(prop, pn, "border-top")) border(c, st, v, n, 0, 0);
    else if (same(prop, pn, "border-right")) border(c, st, v, n, 1, 1);
    else if (same(prop, pn, "border-bottom")) border(c, st, v, n, 2, 2);
    else if (same(prop, pn, "border-left")) border(c, st, v, n, 3, 3);
    else if (same(prop, pn, "border-width") || same(prop, pn, "border-style") || same(prop, pn, "border-color")) {
        int which = lower(prop[7]) == 'w' ? 0 : lower(prop[7]) == 's' ? 1 : 2;
        unsigned x[4]; int k = 0; unsigned i = 0; const char *t; unsigned tn;
        while (k < 4 && token(v, n, &i, &t, &tn)) {
            int w; unsigned cc; int bs;
            if (which == 0) { if (!border_width(c, t, tn, fs, &w)) return; x[k] = (unsigned)w; }
            else if (which == 1) { if ((bs = border_style(t, tn)) < 0) return; x[k] = (unsigned)bs; }
            else { if (!color(st, t, tn, &cc)) return; x[k] = cc; }
            k++;
        }
        if (!k) return;
        if (k == 1) x[1] = x[0]; if (k <= 2) x[2] = x[0]; if (k <= 3) x[3] = x[1];
        for (int j = 0; j < 4; j++) { if (which == 0) st->border_w[j] = (int)x[j]; else if (which == 1) st->border_style[j] = (unsigned char)x[j]; else st->border_c[j] = x[j]; }
    }
    else if (begins(prop, pn, "border-") && pn > 7) {   /* border-top-width, border-left-color, ... */
        const char *r = prop + 7; unsigned rn = pn - 7;
        int j = begins(r, rn, "top-") ? 0 : begins(r, rn, "right-") ? 1 : begins(r, rn, "bottom-") ? 2 : begins(r, rn, "left-") ? 3 : -1;
        if (j < 0) return;
        while (rn && r[0] != '-') r++, rn--;
        r++; rn--;
        int w, bs;
        if (same(r, rn, "width")) { if (border_width(c, v, n, fs, &w)) st->border_w[j] = w; }
        else if (same(r, rn, "style")) { if ((bs = border_style(v, n)) >= 0) st->border_style[j] = (unsigned char)bs; }
        else if (same(r, rn, "color")) { if (color(st, v, n, &col)) st->border_c[j] = col; }
    }
}

/* one declaration block: each "prop: value" with or without !important, as asked */
static void decls(struct ctx *c, struct css_style *st, const struct css_style *p, const char *b, unsigned n, int important, int pass) {
    unsigned i = 0;
    while (i < n) {
        while (i < n && (is_ws(b[i]) || b[i] == ';')) i++;
        if (i + 1 < n && b[i] == '/' && b[i + 1] == '*') { i += 2; while (i + 1 < n && !(b[i] == '*' && b[i + 1] == '/')) i++; i += 2; continue; }
        unsigned ps = i; while (i < n && b[i] != ':' && b[i] != ';') i++;
        if (i >= n || b[i] == ';') continue;
        const char *prop = b + ps; unsigned pn = i - ps; trim(&prop, &pn);
        i++;
        unsigned vs = i; int depth = 0; char q = 0;
        while (i < n && (q || depth || b[i] != ';')) {
            if (q) { if (b[i] == q) q = 0; } else if (b[i] == '"' || b[i] == '\'') q = b[i]; else if (b[i] == '(') depth++; else if (b[i] == ')') depth--;
            i++;
        }
        const char *v = b + vs; unsigned vn = i - vs; trim(&v, &vn);
        int imp = 0;
        if (vn >= 10) { unsigned e = vn; while (e && v[e - 1] != '!') e--; if (e && same(v + e, vn - e, "important")) { imp = 1; vn = e - 1; trim(&v, &vn); } }
        if (imp == important) apply(c, st, p, prop, pn, v, vn, pass);
    }
}

/* ---- selectors ---- */
static int attr_match(const struct dom *d, int k, const char *s, unsigned n) {   /* inside [ ] */
    unsigned i = 0; while (i < n && is_ws(s[i])) i++;
    unsigned ns = i; while (i < n && (is_ident(s[i]))) i++;
    char name[32]; unsigned nl = 0; for (unsigned j = ns; j < i && nl < 31; j++) name[nl++] = (char)lower(s[j]);
    name[nl] = 0;
    const char *v; unsigned vn;
    if (!dom_attr(d, k, name, &v, &vn)) return 0;
    while (i < n && is_ws(s[i])) i++;
    if (i >= n) return 1;
    char op = s[i] == '=' ? '=' : s[i]; if (op != '=') i++;
    if (i >= n || s[i] != '=') return 0;
    i++; while (i < n && is_ws(s[i])) i++;
    const char *w = s + i; unsigned wn = n - i;
    while (wn && (is_ws(w[wn - 1]))) wn--;
    int ci = wn >= 2 && (w[wn - 1] == 'i' || w[wn - 1] == 'I') && is_ws(w[wn - 2]); if (ci) { wn -= 2; while (wn && is_ws(w[wn - 1])) wn--; }
    if (wn && (w[0] == '"' || w[0] == '\'')) { w++; wn -= wn >= 2 ? 2 : 1; }
    #define CH(a, b) (ci ? lower(a) == lower(b) : (a) == (b))
    switch (op) {
    case '=': if (vn != wn) return 0; for (unsigned j = 0; j < wn; j++) if (!CH(v[j], w[j])) return 0; return 1;
    case '^': if (vn < wn) return 0; for (unsigned j = 0; j < wn; j++) if (!CH(v[j], w[j])) return 0; return wn > 0;
    case '$': if (vn < wn) return 0; for (unsigned j = 0; j < wn; j++) if (!CH(v[vn - wn + j], w[j])) return 0; return wn > 0;
    case '*': for (unsigned a = 0; a + wn <= vn; a++) { unsigned j = 0; while (j < wn && CH(v[a + j], w[j])) j++; if (j == wn && wn) return 1; } return 0;
    case '~': for (unsigned a = 0; a < vn; ) { while (a < vn && is_ws(v[a])) a++; unsigned b = a; while (b < vn && !is_ws(v[b])) b++;
                  if (b - a == wn) { unsigned j = 0; while (j < wn && CH(v[a + j], w[j])) j++; if (j == wn) return 1; } a = b; } return 0;
    case '|': if (vn < wn) return 0; for (unsigned j = 0; j < wn; j++) if (!CH(v[j], w[j])) return 0; return vn == wn || v[wn] == '-';
    }
    #undef CH
    return 0;
}
static int nth(const char *s, unsigned n, unsigned pos) {   /* an+b, odd, even against a position from 1 */
    trim(&s, &n);
    if (same(s, n, "odd")) return pos % 2 == 1;
    if (same(s, n, "even")) return pos % 2 == 0;
    long a = 0, b = 0; unsigned i = 0; int sign = 1, has_n = 0;
    unsigned j = 0; while (j < n && lower(s[j]) != 'n') j++;
    if (j < n) {
        has_n = 1;
        if (j == 0) a = 1; else if (j == 1 && s[0] == '-') a = -1; else if (j == 1 && s[0] == '+') a = 1;
        else { int x; unsigned q = 0; if (!number(s, j, &q, &x)) return 0; a = x / FX; }
        i = j + 1;
    }
    while (i < n && is_ws(s[i])) i++;
    if (i < n && (s[i] == '+' || s[i] == '-')) { sign = s[i] == '-' ? -1 : 1; i++; while (i < n && is_ws(s[i])) i++; }
    if (i < n) { int x; unsigned q = i; if (!number(s, n, &q, &x)) return 0; b = sign * (long)(x / FX); }
    if (!has_n) return (long)pos == b;
    if (a == 0) return (long)pos == b;
    long t = (long)pos - b;
    return t % a == 0 && t / a >= 0;
}
static int match_list(const struct dom *d, int k, const char *s, unsigned n);
static int after_seen;   /* the selector just matched ends in ::after: its declarations are not the element's */
static int compound(const struct dom *d, int k, const char *s, unsigned n) {
    const struct dom_node *x = &d->n[k];
    if (x->type != DOM_ELEM || k == 0) return 0;
    unsigned i = 0;
    while (i < n) {
        char c = s[i];
        if (c == '*') { i++; continue; }
        if (c == '.' || c == '#') {
            unsigned a = ++i; while (i < n && is_ident(s[i])) i++;
            if (c == '.') { if (!dom_has_class(d, k, s + a, i - a)) return 0; }
            else { const char *v; unsigned vn; if (!dom_attr(d, k, "id", &v, &vn) || vn != i - a) return 0; for (unsigned j = 0; j < vn; j++) if (v[j] != s[a + j]) return 0; }
            continue;
        }
        if (c == '[') { unsigned a = ++i; char q = 0; while (i < n && (q || s[i] != ']')) { if (q) { if (s[i] == q) q = 0; } else if (s[i] == '"' || s[i] == '\'') q = s[i]; i++; }
                        if (!attr_match(d, k, s + a, i - a)) return 0; i++; continue; }
        if (c == ':') {
            int el = i + 1 < n && s[i + 1] == ':'; i += (unsigned)el;
            unsigned a = ++i; while (i < n && is_ident(s[i])) i++;
            const char *p = s + a; unsigned pn = i - a, as = 0, an = 0;
            if (i < n && s[i] == '(') { int depth = 1; as = ++i; while (i < n && depth) { if (s[i] == '(') depth++; else if (s[i] == ')') depth--; i++; } an = depth ? i - as : i - 1 - as; }
            unsigned of, at;
            if (same(p, pn, "after")) { after_seen = 1; continue; }
            if (el) return 0;   /* any other pseudo-element is never an element */
            if (same(p, pn, "first-child")) { if (dom_elem_index(d, k, &of) != 1) return 0; }
            else if (same(p, pn, "last-child")) { at = dom_elem_index(d, k, &of); if (at != of) return 0; }
            else if (same(p, pn, "only-child")) { dom_elem_index(d, k, &of); if (of != 1) return 0; }
            else if (same(p, pn, "nth-child")) { if (!nth(s + as, an, dom_elem_index(d, k, &of))) return 0; }
            else if (same(p, pn, "nth-last-child")) { at = dom_elem_index(d, k, &of); if (!nth(s + as, an, of - at + 1)) return 0; }
            else if (same(p, pn, "link") || same(p, pn, "any-link")) { if (!same(x->tag, 1, "a") || x->tag[1] || !dom_attr(d, k, "href", 0, 0)) return 0; }
            else if (same(p, pn, "root")) { if (x->parent != 0 || !same(x->tag, 4, "html") || x->tag[4]) return 0; }
            else if (same(p, pn, "not")) { if (match_list(d, k, s + as, an)) return 0; }
            else if (same(p, pn, "is") || same(p, pn, "where") || same(p, pn, "matches")) { if (!match_list(d, k, s + as, an)) return 0; }
            else if (same(p, pn, "checked")) { if (!dom_attr(d, k, "checked", 0, 0) && !dom_attr(d, k, "selected", 0, 0)) return 0; }
            else if (same(p, pn, "disabled")) { if (!dom_attr(d, k, "disabled", 0, 0)) return 0; }
            else return 0;   /* :hover, :focus, :visited and the rest: a page at rest */
            continue;
        }
        if (is_ident(c)) {
            unsigned a = i; while (i < n && is_ident(s[i])) i++;
            unsigned m = i - a, j = 0;
            for (; j < m && x->tag[j]; j++) if (lower(s[a + j]) != x->tag[j]) return 0;
            if (j != m || x->tag[j]) return 0;
            continue;
        }
        return 0;   /* something this engine does not read: no match */
    }
    return 1;
}
static int match_list(const struct dom *d, int k, const char *s, unsigned n) {   /* :not() and :is() take simple compound lists */
    unsigned i = 0;
    while (i <= n) {
        unsigned a = i; int depth = 0; while (i < n && (depth || s[i] != ',')) { if (s[i] == '(') depth++; else if (s[i] == ')') depth--; i++; }
        const char *t = s + a; unsigned tn = i - a; trim(&t, &tn);
        if (tn && compound(d, k, t, tn)) return 1;
        i++;
    }
    return 0;
}
static int match_from(const struct ctx *c, const struct rule *r, int ci, int k) {
    const struct comp *p = &c->c[r->first + (unsigned)ci];
    if (!compound(c->d, k, p->s, p->n)) return 0;
    if (ci == 0) return 1;
    const struct dom *d = c->d;
    switch (p->comb) {
    case '>': { int q = d->n[k].parent; return q > 0 && match_from(c, r, ci - 1, q); }
    case '+': { int q = dom_prev_elem(d, k); return q >= 0 && match_from(c, r, ci - 1, q); }
    case '~': for (int q = dom_prev_elem(d, k); q >= 0; q = dom_prev_elem(d, q)) if (match_from(c, r, ci - 1, q)) return 1; return 0;
    default: for (int q = d->n[k].parent; q > 0; q = d->n[q].parent) if (match_from(c, r, ci - 1, q)) return 1; return 0;
    }
}

static unsigned specificity(const char *s, unsigned n) {
    unsigned a = 0, b = 0, cc = 0;
    for (unsigned i = 0; i < n; ) {
        char ch = s[i];
        if (ch == '#') { a++; i++; while (i < n && is_ident(s[i])) i++; }
        else if (ch == '.' || ch == '[') { b++; if (ch == '[') { while (i < n && s[i] != ']') i++; } i++; while (i < n && is_ident(s[i])) i++; }
        else if (ch == ':') {
            int el = i + 1 < n && s[i + 1] == ':'; i += el ? 2 : 1;
            unsigned p = i; while (i < n && is_ident(s[i])) i++;
            int where = same(s + p, i - p, "where"), inner = same(s + p, i - p, "not") || same(s + p, i - p, "is") || where;
            if (i < n && s[i] == '(') {
                unsigned as = ++i; int depth = 1; while (i < n && depth) { if (s[i] == '(') depth++; else if (s[i] == ')') depth--; i++; }
                if (inner && !where) { unsigned e = as, end = depth ? i : i - 1; while (e < end && s[e] != ',') e++; unsigned x = specificity(s + as, e - as); a += x >> 16; b += x >> 8 & 255; cc += x & 255; }
            }
            if (!inner) { if (el) cc++; else b++; }
        }
        else if (is_ident(ch)) { cc++; while (i < n && is_ident(s[i])) i++; }
        else i++;
    }
    if (a > 255) a = 255; if (b > 255) b = 255; if (cc > 255) cc = 255;
    return a << 16 | b << 8 | cc;
}
/* 2026-12-19: most rules cannot match most elements, and finding that out a character at a time took a second or more on a
   long Wikipedia page, with the pointer standing still. Each tag, class and id stands for two bits of 32; a rule whose last
   compound asks for a bit the element does not have is passed over. It only ever says no to what compound() would too. */
static unsigned key_bits(char kind, const char *s, unsigned n) {
    unsigned h = 2166136261u ^ (unsigned char)kind;
    for (unsigned i = 0; i < n; i++) h = (h ^ (unsigned char)(kind == 't' ? lower(s[i]) : s[i])) * 16777619u;
    h ^= h >> 15; return 1u << (h & 31) | 1u << (h >> 8 & 31);
}
static unsigned rule_bits(const char *s, unsigned n) {
    unsigned b = 0;
    for (unsigned i = 0; i < n; ) {
        char ch = s[i], q = 0; int depth = 0;
        if (ch == '(' || ch == '[') {   /* what is inside asks nothing of the element itself */
            do { if (q) { if (s[i] == q) q = 0; } else if (s[i] == '"' || s[i] == '\'') q = s[i]; else if (s[i] == '(' || s[i] == '[') depth++; else if (s[i] == ')' || s[i] == ']') depth--; i++; } while (i < n && depth);
            continue;
        }
        int named = ch == '.' || ch == '#' || ch == ':';
        if (!named && !is_ident(ch)) { i++; continue; }
        if (named) i++;
        if (ch == ':' && i < n && s[i] == ':') i++;
        unsigned a = i; while (i < n && is_ident(s[i])) i++;
        if (ch != ':') b |= key_bits(ch == '.' ? 'c' : ch == '#' ? 'i' : 't', s + a, i - a);
    }
    return b;
}
static unsigned elem_bits(const struct dom *d, int k) {
    const char *v, *t = d->n[k].tag; unsigned vn, tn = 0; while (t[tn]) tn++;
    unsigned b = key_bits('t', t, tn);
    if (dom_attr(d, k, "id", &v, &vn)) b |= key_bits('i', v, vn);
    if (dom_attr(d, k, "class", &v, &vn)) for (unsigned i = 0; i < vn; ) {
        while (i < vn && is_ws(v[i])) i++;
        unsigned a = i; while (i < vn && !is_ws(v[i])) i++;
        if (i > a) b |= key_bits('c', v + a, i - a);
    }
    return b;
}
static void add_rule(struct ctx *c, const char *s, unsigned n, const char *decl, unsigned dl) {
    trim(&s, &n);
    if (!n || c->nr >= c->rcap) return;
    unsigned first = c->nc; char comb = ' ';
    unsigned i = 0;
    while (i < n) {
        while (i < n && is_ws(s[i])) i++;
        if (i < n && (s[i] == '>' || s[i] == '+' || s[i] == '~')) { comb = s[i++]; continue; }
        if (i >= n) break;
        unsigned a = i; int depth = 0; char q = 0;
        while (i < n && (q || depth || (!is_ws(s[i]) && s[i] != '>' && s[i] != '+' && s[i] != '~'))) {
            if (q) { if (s[i] == q) q = 0; } else if (s[i] == '"' || s[i] == '\'') q = s[i]; else if (s[i] == '(' || s[i] == '[') depth++; else if (s[i] == ')' || s[i] == ']') depth--;
            i++;
        }
        if (c->nc >= c->ccap || c->nc - first >= 32) { c->nc = first; return; }
        c->c[c->nc].s = s + a; c->c[c->nc].n = (unsigned short)(i - a); c->c[c->nc].comb = c->nc == first ? 0 : comb; c->nc++;
        comb = ' ';
    }
    if (c->nc == first) return;
    struct rule *r = &c->r[c->nr++];
    r->first = first; r->ncomp = (unsigned char)(c->nc - first); r->ua = (unsigned char)c->ua; r->decl = decl; r->dl = dl;
    r->vars = 0; for (unsigned q = 0; q + 2 < dl && !r->vars; q++) if (decl[q] == '-' && decl[q + 1] == '-') { unsigned b = q; while (b && is_ws(decl[b - 1])) b--; r->vars = !b || decl[b - 1] == ';' || decl[b - 1] == '/'; }
    r->need = rule_bits(c->c[c->nc - 1].s, c->c[c->nc - 1].n);
    r->spec = specificity(s, n); r->order = c->order++;
}

static int media_ok(const struct ctx *c, const char *s, unsigned n) {
    unsigned i = 0;
    while (i <= n) {
        unsigned a = i; while (i < n && s[i] != ',') i++;
        const char *q = s + a; unsigned qn = i - a; trim(&q, &qn);
        int ok = 1, neg = 0; unsigned j = 0; const char *t; unsigned tn;
        while (token(q, qn, &j, &t, &tn)) {
            if (same(t, tn, "not")) neg = 1;
            else if (same(t, tn, "only") || same(t, tn, "and") || same(t, tn, "screen") || same(t, tn, "all")) ;
            else if (t[0] == '(') {   /* (feature: value) */
                const char *f = t + 1; unsigned fn = tn >= 2 ? tn - 2 : 0, k = 0;
                while (k < fn && f[k] != ':') k++;
                const char *nm = f; unsigned nn = k; trim(&nm, &nn);
                const char *v = f + k + 1; unsigned vn = k < fn ? fn - k - 1 : 0; trim(&v, &vn);
                struct css_len l; int vok = vn && length(c, v, vn, 16 * FX, &l) && l.unit == CSS_PX;
                long px = vok ? l.v / FX : 0;
                if (same(nm, nn, "min-width")) ok &= vok && c->vw / FX >= px;
                else if (same(nm, nn, "max-width")) ok &= vok && c->vw / FX <= px;
                else if (same(nm, nn, "min-height")) ok &= vok && c->vh / FX >= px;
                else if (same(nm, nn, "max-height")) ok &= vok && c->vh / FX <= px;
                else if (same(nm, nn, "prefers-color-scheme")) ok &= same(v, vn, "light");
                else if (same(nm, nn, "orientation")) ok &= same(v, vn, "landscape") == (c->vw > c->vh);
                else if (same(nm, nn, "hover") || same(nm, nn, "any-hover")) ok &= same(v, vn, "hover");
                else if (same(nm, nn, "pointer") || same(nm, nn, "any-pointer")) ok &= same(v, vn, "fine");
                else if (same(nm, nn, "prefers-reduced-motion")) ok &= same(v, vn, "no-preference");
                else ok = 0;
            }
            else ok = 0;   /* print, speech, or a type this is not */
        }
        if (ok != neg) return 1;
        i++;
    }
    return 0;
}
static unsigned block_end(const char *s, unsigned n, unsigned i) {   /* s[i] is '{': the index of its '}' (or n) */
    int depth = 0; char q = 0;
    for (; i < n; i++) {
        if (q) { if (s[i] == '\\') i++; else if (s[i] == q) q = 0; continue; }
        if (s[i] == '"' || s[i] == '\'') q = s[i];
        else if (s[i] == '/' && i + 1 < n && s[i + 1] == '*') { i += 2; while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++; i++; }
        else if (s[i] == '{') depth++;
        else if (s[i] == '}' && --depth == 0) return i;
    }
    return n;
}
static void sheet(struct ctx *c, const char *s, unsigned n) {
    unsigned i = 0;
    while (i < n) {
        while (i < n && (is_ws(s[i]) || s[i] == ';' || s[i] == '}')) i++;
        if (i + 1 < n && s[i] == '/' && s[i + 1] == '*') { i += 2; while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++; i += 2; continue; }
        if (i + 3 < n && s[i] == '<' && s[i + 1] == '!' && s[i + 2] == '-' && s[i + 3] == '-') { i += 4; continue; }
        if (i + 2 < n && s[i] == '-' && s[i + 1] == '-' && s[i + 2] == '>') { i += 3; continue; }
        if (i >= n) break;
        unsigned a = i; char q = 0;
        while (i < n && (q || (s[i] != '{' && s[i] != ';'))) { if (q) { if (s[i] == q) q = 0; } else if (s[i] == '"' || s[i] == '\'') q = s[i]; i++; }
        if (i >= n) break;
        if (s[i] == ';') { i++; continue; }   /* @import, @charset, a stray statement */
        unsigned e = block_end(s, n, i);
        const char *pre = s + a; unsigned pn = i - a; trim(&pre, &pn);
        if (pn && pre[0] == '@') {
            if (begins(pre, pn, "@media") && media_ok(c, pre + 6, pn - 6)) sheet(c, s + i + 1, e - i - 1);
            else if (begins(pre, pn, "@layer") || begins(pre, pn, "@supports") || begins(pre, pn, "@container")) {
                if (begins(pre, pn, "@layer") || !begins(pre + 9, pn - 9, " not")) sheet(c, s + i + 1, e - i - 1);
            }
        } else {
            unsigned j = 0;
            while (j <= pn) {   /* one rule per selector in the list */
                unsigned b = j; int depth = 0;
                while (j < pn && (depth || pre[j] != ',')) { if (pre[j] == '(' || pre[j] == '[') depth++; else if (pre[j] == ')' || pre[j] == ']') depth--; j++; }
                add_rule(c, pre + b, j - b, s + i + 1, e > i ? e - i - 1 : 0);
                j++;
            }
        }
        i = e + 1;
    }
}

static int clears(const char *s, unsigned n) {   /* 26.20.0: do these declarations say clear: both, left or right? All that is read of an ::after */
    for (unsigned i = 0; i + 6 < n; i++) {
        if ((i && !is_ws(s[i - 1]) && s[i - 1] != ';' && s[i - 1] != '/') || !same(s + i, 5, "clear")) continue;
        unsigned j = i + 5; while (j < n && is_ws(s[j])) j++;
        if (j >= n || s[j] != ':') continue;
        j++; while (j < n && is_ws(s[j])) j++;
        return begins(s + j, n - j, "both") || begins(s + j, n - j, "left") || begins(s + j, n - j, "right");
    }
    return 0;
}
static void initial(struct css_style *st) {
    unsigned char *b = (unsigned char *)st; for (unsigned i = 0; i < sizeof *st; i++) b[i] = 0;
    st->display = CSS_D_INLINE; st->visible = 1; st->weight = 400; st->color = 0xFF000000u; st->font_size = 16 * FX; st->family = CSS_SERIF;   /* a browser's default face is a serif */
    for (int j = 0; j < 4; j++) { st->border_c[j] = CURRENT; st->border_w[j] = 3 * FX; }
    st->width.unit = st->height.unit = CSS_AUTO; st->max_width.unit = CSS_NONE; st->min_height.unit = CSS_PX;
    st->vars = -1; st->shrink = FX; st->basis.unit = st->min_width.unit = CSS_AUTO; st->items = st->gitems = CSS_F_STRETCH; st->self = st->gself = CSS_F_AUTO; st->gcol.span = st->grow_.span = 1;
}
static void hints(struct ctx *c, struct css_style *st, int k) {   /* presentational attributes: under every author rule */
    const struct dom *d = c->d; const char *v; unsigned vn; unsigned col; struct css_len l;
    if (dom_attr(d, k, "align", &v, &vn) && st->display != CSS_D_INLINE && st->display != CSS_D_INLINE_BLOCK)
        st->align = same(v, vn, "center") || same(v, vn, "middle") ? CSS_CENTER : same(v, vn, "right") ? CSS_RIGHT : same(v, vn, "justify") ? CSS_JUSTIFY : st->align;
    if (dom_attr(d, k, "bgcolor", &v, &vn) && css_color(v, vn, &col)) st->background = col;
    if (d->n[k].tag[0] == 'f' && same(d->n[k].tag, 4, "font") && dom_attr(d, k, "color", &v, &vn) && css_color(v, vn, &col)) st->color = col;
    if (dom_attr(d, k, "width", &v, &vn)) { unsigned e = 0; while (e < vn && (is_digit(v[e]) || v[e] == '.')) e++;
        if (e && length(c, v, e == vn ? vn : e + (v[e] == '%'), st->font_size, &l)) st->width = l; else if (e == vn && e) { int x; unsigned q = 0; if (number(v, vn, &q, &x)) { st->width.unit = CSS_PX; st->width.v = x; } } }
    if (dom_attr(d, k, "height", &v, &vn)) { int x; unsigned q = 0; if (number(v, vn, &q, &x)) { st->height.unit = q < vn && v[q] == '%' ? CSS_PCT : CSS_PX; st->height.v = x; } }
}

unsigned css_cascade(struct dom *d, const char *const *sh, const unsigned *len, unsigned nsheet, struct css_style *out, unsigned max,
                     unsigned vw, unsigned vh, void *scratch, unsigned scratch_size) {
    struct ctx C, *c = &C;
    c->d = d; c->vw = (int)vw * FX; c->vh = (int)vh * FX; c->root_fs = 16 * FX; c->order = 0;
    ngrid = nwhere = 0; c->nv = 0; c->vcap = (int)(scratch_size / 4 / sizeof(struct var)); c->v = (struct var *)scratch;   /* a quarter for the custom properties */
    scratch = (char *)scratch + (unsigned)c->vcap * sizeof(struct var); scratch_size -= (unsigned)c->vcap * (unsigned)sizeof(struct var);
    c->rcap = scratch_size / 2 / sizeof(struct rule); c->r = (struct rule *)scratch; c->nr = 0;
    c->c = (struct comp *)((char *)scratch + c->rcap * sizeof(struct rule)); c->ccap = (scratch_size - c->rcap * (unsigned)sizeof(struct rule)) / sizeof(struct comp); c->nc = 0;
    c->ua = 1; sheet(c, UA, sizeof UA - 1);
    c->ua = 0; for (unsigned i = 0; i < nsheet; i++) if (sh[i]) sheet(c, sh[i], len[i]);
    unsigned ns = 0;
    struct css_style root; initial(&root); root.display = CSS_D_BLOCK;
    for (unsigned k = 0; k < d->count; k++) {
        struct dom_node *x = &d->n[k];
        if (x->type != DOM_ELEM) continue;
        if (ns >= max) return k == 0 ? 0 : ns;
        const struct css_style *p = x->parent >= 0 && d->n[x->parent].style >= 0 ? &out[d->n[x->parent].style] : &root;
        struct css_style *st = &out[ns]; x->style = (int)ns++;
        initial(st);
        st->color = p->color; st->font_size = p->font_size; st->line_height = p->line_height; st->weight = p->weight; st->italic = p->italic;
        st->align = p->align; st->white_space = p->white_space; st->list = p->list; st->family = p->family; st->visible = p->visible;
        st->underline = p->underline; st->strike = p->strike; st->text_indent = p->text_indent; st->collapse = p->collapse; st->spacing = p->spacing; st->vars = p->vars;
        if (k == 0) { st->display = CSS_D_BLOCK; continue; }
        if (p->display == CSS_D_NONE) { st->display = CSS_D_NONE; continue; }   /* nothing under display:none is drawn */
        unsigned m[MATCH_MAX]; unsigned nm = 0, bits = elem_bits(d, (int)k);
        for (unsigned r = 0; r < c->nr && nm < MATCH_MAX; r++) if (!(c->r[r].need & ~bits) && (after_seen = 0, match_from(c, &c->r[r], c->r[r].ncomp - 1, (int)k))) {
            if (after_seen) { if (clears(c->r[r].decl, c->r[r].dl)) st->clearfix = 1; continue; }
            unsigned long long key = (unsigned long long)!c->r[r].ua << 56 | (unsigned long long)c->r[r].spec << 24 | c->r[r].order;
            unsigned j = nm++;
            while (j > 0) {
                const struct rule *o = &c->r[m[j - 1]];
                unsigned long long ok = (unsigned long long)!o->ua << 56 | (unsigned long long)o->spec << 24 | o->order;
                if (ok <= key) break;
                m[j] = m[j - 1]; j--;
            }
            m[j] = r;
        }
        const char *inl; unsigned il; int has_inline = dom_attr(d, (int)k, "style", &inl, &il);
        for (int pass = -1; pass < 2; pass++) {   /* custom properties, font sizes, the rest */
            int hinted = 0;
            for (unsigned j = 0; j < nm; j++) {
                if (pass == 1 && !hinted && !c->r[m[j]].ua) { hints(c, st, (int)k); hinted = 1; }
                if (pass >= 0 || c->r[m[j]].vars) decls(c, st, p, c->r[m[j]].decl, c->r[m[j]].dl, 0, pass);
            }
            if (pass == 1 && !hinted) hints(c, st, (int)k);
            if (has_inline) decls(c, st, p, inl, il, 0, pass);
            for (unsigned j = 0; j < nm; j++) if (!c->r[m[j]].ua && (pass >= 0 || c->r[m[j]].vars)) decls(c, st, p, c->r[m[j]].decl, c->r[m[j]].dl, 1, pass);
            if (has_inline) decls(c, st, p, inl, il, 1, pass);
        }
        if (x->parent == 0 && x->tag[0] == 'h' && x->tag[1] == 't') c->root_fs = st->font_size;   /* rem counts from <html> */
        if (st->floated && st->display != CSS_D_NONE && st->display != CSS_D_TABLE && st->display != CSS_D_LIST_ITEM) st->display = CSS_D_BLOCK;   /* a float is a block */
        if (st->faint) st->visible = 0;
        if (st->masked) st->background = 0;   /* ponytail: an icon cut from its colour by an SVG mask is left out, not drawn as a square; draw it when SVG is drawn */
        for (int j = 0; j < 4; j++) {
            if (st->border_c[j] == CURRENT) st->border_c[j] = st->color;
            if (!st->border_style[j]) st->border_w[j] = 0;
        }
    }
    return ns;
}

const struct css_style *css_of(const struct dom *d, const struct css_style *styles, int k) {
    while (k >= 0 && d->n[k].style < 0) k = d->n[k].parent;
    return k >= 0 ? &styles[d->n[k].style] : 0;
}

/* jsdom.c (26.2.0): the tree a page's scripts change, and the few calls they change it through. drivers/dom.c parses
   the page; its nodes are copied here into a tree that can grow and move (dom.c's arena only grows). The DOM a script
   sees (document, Element, classList, style, events, timers) is JavaScript, user/jsdom_prelude.js, built over a handful
   of calls on __dom that take and give node numbers: kept small so the part in C stays easy to check, and the part in JS
   easy to grow. The document is node 0. Nothing is freed while a page runs; the run frees it all at the end. */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include "jsdom.h"
#include "../drivers/dom.h"
#include "jsdom_prelude.h"
#include "webgl.h"

#define JN_FRAG 11            /* a DocumentFragment: its children move, not it */
#define MAX_TIMERS 1000       /* timer callbacks one page may run */
struct jn {
    unsigned char type, ran;  /* DOM_ELEM, DOM_TEXT or JN_FRAG; ran: a script that has run */
    char tag[DOM_TAG];
    int parent, first, last, next, prev;
    int content;                    /* a <template>'s DocumentFragment, outside the tree as Chrome keeps it; -1 */
    char *text; unsigned tlen;      /* a text node's text */
    char *attrs; unsigned alen;     /* name\0value\0 pairs, as dom.c keeps them */
};
static struct jn *N;
static int nn, ncap;
static void (*say)(const char *);

static char *dup_n(const char *s, unsigned n) { char *p = malloc(n + 1); if (p) { memcpy(p, s, n); p[n] = 0; } return p; }
static int jn_new(int type, const char *tag) {
    char t[DOM_TAG]; unsigned tn = 0;   /* 26.9.0: copied first; a tag from N itself (clone) went with the old array when it grew */
    if (tag) for (; tag[tn] && tn < DOM_TAG - 1; tn++) t[tn] = (char)(tag[tn] >= 'A' && tag[tn] <= 'Z' ? tag[tn] + 32 : tag[tn]);
    t[tn] = 0;
    if (nn == ncap) {
        int c = ncap ? ncap * 2 : 1024;
        struct jn *m = realloc(N, (size_t)c * sizeof *N);
        if (!m) return -1;
        N = m; ncap = c;
    }
    struct jn *x = &N[nn];
    memset(x, 0, sizeof *x);
    x->type = (unsigned char)type; x->parent = x->first = x->last = x->next = x->prev = x->content = -1;
    if (tag) memcpy(x->tag, t, tn + 1);
    return nn++;
}
static int ok(int h) { return h >= 0 && h < nn; }
static void detach(int c) {
    struct jn *x = &N[c]; int p = x->parent;
    if (p < 0) return;
    if (x->prev >= 0) N[x->prev].next = x->next; else N[p].first = x->next;
    if (x->next >= 0) N[x->next].prev = x->prev; else N[p].last = x->prev;
    x->parent = x->prev = x->next = -1;
}
static int contains(int a, int b) { for (; b >= 0; b = N[b].parent) if (a == b) return 1; return 0; }
static int insert(int p, int c, int before) {   /* 0, or -1 when it would make a cycle or before is not p's child */
    if (!ok(p) || !ok(c) || c == 0 || contains(c, p) || (before >= 0 && (!ok(before) || N[before].parent != p))) return -1;
    if (N[c].type == JN_FRAG) {   /* its children, in order */
        while (N[c].first >= 0) { int k = N[c].first; detach(k); if (insert(p, k, before)) return -1; }
        return 0;
    }
    detach(c);
    struct jn *x = &N[c]; x->parent = p;
    if (before < 0) { x->prev = N[p].last; if (N[p].last >= 0) N[N[p].last].next = c; else N[p].first = c; N[p].last = c; }
    else { x->next = before; x->prev = N[before].prev; if (x->prev >= 0) N[x->prev].next = c; else N[p].first = c; N[before].prev = c; }
    return 0;
}

/* ---- dom.c's tree into this one ---- */
static void import(const struct dom *d, int k, int into, int depth) {
    for (int c = d->n[k].child; c >= 0; c = d->n[c].next) {
        const struct dom_node *s = &d->n[c];
        int h = jn_new(s->type, s->type == DOM_ELEM ? s->tag : 0);
        if (h < 0) return;
        if (s->type == DOM_TEXT) { N[h].text = dup_n(s->text, s->tlen); N[h].tlen = N[h].text ? s->tlen : 0; }
        else if (s->alen) { N[h].attrs = malloc(s->alen); if (N[h].attrs) { memcpy(N[h].attrs, s->attrs, s->alen); N[h].alen = s->alen; } }
        insert(into, h, -1);
        int kids = h;
        if (s->type == DOM_ELEM && !strcmp(s->tag, "template")) { kids = N[h].content = jn_new(JN_FRAG, "#frag"); if (kids < 0) return; }
        if (s->type == DOM_ELEM && depth < 256) import(d, c, kids, depth + 1);
    }
}
/* A fragment (innerHTML, insertAdjacentHTML, document.write) is parsed inside a wrapper element dom.c has no rules for,
   so a leading space is kept as text, as it is in a <div>, and not dropped as at the top of a page. */
static const char WRAP[] = "<jsdomfrag>";
static int parse_into(const char *html, unsigned n, int p, int before, int whole) {   /* 0, or -1 out of memory */
    unsigned wn = whole ? 0 : sizeof WRAP - 1, size = 24 * (n + wn) + 65536;
    char *src = whole ? (char *)html : malloc(n + wn);
    void *arena = malloc(size);
    if (!arena || !src) { free(arena); if (!whole) free(src); return -1; }
    if (!whole) { memcpy(src, WRAP, wn); memcpy(src + wn, html, n); }
    struct dom d;
    int r = -1;
    if (dom_parse(&d, src, n + wn, arena, size)) {
        int f = jn_new(JN_FRAG, "#frag"), from = whole ? 0 : d.n[0].child;
        if (f >= 0 && from >= 0) { import(&d, from, f, 0); insert(p, f, before); r = 0; }
        else if (f >= 0) r = 0;
    }
    free(arena); if (!whole) free(src);
    return r;
}

/* ---- attributes ---- */
static const char *attr_of(int h, const char *name, unsigned *vn) {
    struct jn *x = &N[h];
    for (unsigned i = 0; i < x->alen; ) {
        const char *nm = x->attrs + i; unsigned l = (unsigned)strlen(nm);
        const char *v = nm + l + 1; unsigned m = (unsigned)strlen(v);
        if (!strcmp(nm, name)) { *vn = m; return v; }
        i += l + m + 2;
    }
    return 0;
}
static void attr_set(int h, const char *name, const char *val, int remove) {   /* rebuilt whole: attributes are few */
    struct jn *x = &N[h];
    unsigned nl = (unsigned)strlen(name), vl = val ? (unsigned)strlen(val) : 0, cap = x->alen + nl + vl + 2, o = 0, found = 0;
    char *b = malloc(cap ? cap : 1);
    if (!b) return;
    for (unsigned i = 0; i < x->alen; ) {
        const char *nm = x->attrs + i; unsigned l = (unsigned)strlen(nm);
        const char *v = nm + l + 1; unsigned m = (unsigned)strlen(v);
        if (!strcmp(nm, name)) { found = 1; if (!remove) { memcpy(b + o, nm, l + 1); o += l + 1; memcpy(b + o, val, vl + 1); o += vl + 1; } }
        else { memcpy(b + o, nm, l + m + 2); o += l + m + 2; }
        i += l + m + 2;
    }
    if (!found && !remove) { memcpy(b + o, name, nl + 1); o += nl + 1; memcpy(b + o, val, vl + 1); o += vl + 1; }
    free(x->attrs); x->attrs = b; x->alen = o;
}

/* ---- text out: textContent and HTML ---- */
struct sb { char *p; unsigned n, cap; int bad; };
static void put(struct sb *b, const char *s, unsigned n) {
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        unsigned c = b->cap ? b->cap : 4096; while (c < b->n + n + 1) c *= 2;
        char *m = realloc(b->p, c); if (!m) { b->bad = 1; return; }
        b->p = m; b->cap = c;
    }
    memcpy(b->p + b->n, s, n); b->n += n; b->p[b->n] = 0;
}
static void puts_(struct sb *b, const char *s) { put(b, s, (unsigned)strlen(s)); }
static void text_of(int h, struct sb *b) {   /* 26.9.0: a walk, not recursion: a script's 200000-deep tree overflowed the stack */
    if (N[h].type == DOM_TEXT) { put(b, N[h].text ? N[h].text : "", N[h].tlen); return; }
    int c = N[h].first;
    while (c >= 0 && c != h) {
        if (N[c].type == DOM_TEXT) put(b, N[c].text ? N[c].text : "", N[c].tlen);
        if (N[c].first >= 0) { c = N[c].first; continue; }
        while (c >= 0 && c != h && N[c].next < 0) c = N[c].parent;
        if (c < 0 || c == h) break;
        c = N[c].next;
    }
}
static void escaped(struct sb *b, const char *s, unsigned n, int attr) {
    unsigned from = 0;
    for (unsigned i = 0; i < n; i++) {
        const char *e = s[i] == '&' ? "&amp;" : s[i] == '"' && attr ? "&quot;" : s[i] == '<' && !attr ? "&lt;" : s[i] == '>' && !attr ? "&gt;"
                      : (unsigned char)s[i] == 0xC2 && i + 1 < n && (unsigned char)s[i + 1] == 0xA0 ? "&nbsp;" : 0;
        if (!e) continue;
        put(b, s + from, i - from); puts_(b, e);
        from = i + 1 + ((unsigned char)s[i] == 0xC2);
        if ((unsigned char)s[i] == 0xC2) i++;
    }
    put(b, s + from, n - from);
}
static const char *const VOIDS[] = { "area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr", 0 };
static int is_void(const char *t) { for (int i = 0; VOIDS[i]; i++) if (!strcmp(t, VOIDS[i])) return 1; return 0; }
static void html_of(int h, struct sb *b, int outer, int depth) {
    struct jn *x = &N[h];
    if (x->type == DOM_TEXT) {
        int raw = x->parent >= 0 && (!strcmp(N[x->parent].tag, "script") || !strcmp(N[x->parent].tag, "style"));
        if (raw) put(b, x->text ? x->text : "", x->tlen); else escaped(b, x->text ? x->text : "", x->tlen, 0);
        return;
    }
    int el = outer && x->type == DOM_ELEM && x->tag[0] != '#';
    if (el) {
        put(b, "<", 1); puts_(b, x->tag);
        for (unsigned i = 0; i < x->alen; ) {
            const char *nm = x->attrs + i; unsigned l = (unsigned)strlen(nm);
            const char *v = nm + l + 1; unsigned m = (unsigned)strlen(v);
            put(b, " ", 1); put(b, nm, l); put(b, "=\"", 2); escaped(b, v, m, 1); put(b, "\"", 1);
            i += l + m + 2;
        }
        put(b, ">", 1);
        if (is_void(x->tag)) return;
    }
    int from = x->content >= 0 ? N[x->content].first : x->first;   /* a <template> shows its content */
    if (depth < 512) for (int c = from; c >= 0; c = N[c].next) html_of(c, b, 1, depth + 1);
    if (el) { put(b, "</", 2); puts_(b, x->tag); put(b, ">", 1); }
}
static int clone(int h, int deep) {   /* 26.9.0: 512 levels deep at most, as html_of; a deeper tree overflowed the stack */
    static int depth;
    int k = jn_new(N[h].type, N[h].tag);
    if (k < 0) return -1;
    if (N[h].text) { N[k].text = dup_n(N[h].text, N[h].tlen); N[k].tlen = N[k].text ? N[h].tlen : 0; }
    if (N[h].alen) { N[k].attrs = malloc(N[h].alen); if (N[k].attrs) { memcpy(N[k].attrs, N[h].attrs, N[h].alen); N[k].alen = N[h].alen; } }
    if (deep && depth < 512) { depth++; for (int c = N[h].first; c >= 0; c = N[c].next) { int d = clone(c, 1); if (d >= 0) insert(k, d, -1); } depth--; }
    return k;
}

/* ---- __dom, the calls the prelude builds the DOM from. Each takes node numbers; a bad one is a TypeError. ---- */
static int arg_h(JSContext *ctx, JSValueConst v, int *h) {
    int32_t i;
    if (JS_ToInt32(ctx, &i, v) || !ok(i)) { JS_ThrowTypeError(ctx, "not a node"); return -1; }
    *h = i; return 0;
}
#define H0 int h; if (arg_h(ctx, argv[0], &h)) return JS_EXCEPTION;
static JSValue f_link(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)this_val; (void)argc;
    H0
    int r = magic == 0 ? N[h].type == JN_FRAG ? 11 : N[h].type : magic == 1 ? N[h].parent : magic == 2 ? N[h].first : magic == 3 ? N[h].last : magic == 4 ? N[h].next : N[h].prev;
    return JS_NewInt32(ctx, r);
}
static JSValue f_tag(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) { (void)this_val; (void)argc; H0 return JS_NewString(ctx, N[h].tag); }
static JSValue f_text(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; H0
    struct sb b = {0}; text_of(h, &b);
    JSValue r = b.bad ? JS_ThrowOutOfMemory(ctx) : JS_NewStringLen(ctx, b.p ? b.p : "", b.n);
    free(b.p); return r;
}
static JSValue f_settext(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {   /* a text node's data, or an element's only child */
    (void)this_val; (void)argc; H0
    size_t n; const char *s = JS_ToCStringLen(ctx, &n, argv[1]);
    if (!s) return JS_EXCEPTION;
    if (N[h].type == DOM_TEXT) { free(N[h].text); N[h].text = dup_n(s, (unsigned)n); N[h].tlen = N[h].text ? (unsigned)n : 0; }
    else {
        while (N[h].first >= 0) detach(N[h].first);
        if (n) { int t = jn_new(DOM_TEXT, 0); if (t >= 0) { N[t].text = dup_n(s, (unsigned)n); N[t].tlen = N[t].text ? (unsigned)n : 0; insert(h, t, -1); } }
    }
    JS_FreeCString(ctx, s); return JS_UNDEFINED;
}
static JSValue f_attr(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {   /* 0 get, 1 set, 2 remove */
    (void)this_val; (void)argc; H0
    const char *name = JS_ToCString(ctx, argv[1]);
    if (!name) return JS_EXCEPTION;
    char low[64]; unsigned i = 0; for (; name[i] && i < sizeof low - 1; i++) low[i] = (char)(name[i] >= 'A' && name[i] <= 'Z' ? name[i] + 32 : name[i]); low[i] = 0;
    JS_FreeCString(ctx, name);
    if (N[h].type != DOM_ELEM) return magic ? JS_UNDEFINED : JS_NULL;
    if (magic == 0) { unsigned vn; const char *v = attr_of(h, low, &vn); return v ? JS_NewStringLen(ctx, v, vn) : JS_NULL; }
    if (magic == 2) { attr_set(h, low, 0, 1); return JS_UNDEFINED; }
    const char *val = JS_ToCString(ctx, argv[2]);
    if (!val) return JS_EXCEPTION;
    attr_set(h, low, val, 0); JS_FreeCString(ctx, val);
    return JS_UNDEFINED;
}
static JSValue f_names(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; H0
    JSValue a = JS_NewArray(ctx); uint32_t k = 0;
    for (unsigned i = 0; i < N[h].alen; ) {
        const char *nm = N[h].attrs + i; unsigned l = (unsigned)strlen(nm), m = (unsigned)strlen(nm + l + 1);
        JS_SetPropertyUint32(ctx, a, k++, JS_NewStringLen(ctx, nm, l));
        i += l + m + 2;
    }
    return a;
}
static JSValue f_create(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {   /* 0 element, 1 text, 2 fragment */
    (void)this_val; (void)argc;
    if (magic == 2) { int h = jn_new(JN_FRAG, "#frag"); return h < 0 ? JS_ThrowOutOfMemory(ctx) : JS_NewInt32(ctx, h); }
    size_t n; const char *s = JS_ToCStringLen(ctx, &n, argv[0]);
    if (!s) return JS_EXCEPTION;
    int h = jn_new(magic ? DOM_TEXT : DOM_ELEM, magic ? 0 : s);
    if (h >= 0 && magic) { N[h].text = dup_n(s, (unsigned)n); N[h].tlen = N[h].text ? (unsigned)n : 0; }
    JS_FreeCString(ctx, s);
    return h < 0 ? JS_ThrowOutOfMemory(ctx) : JS_NewInt32(ctx, h);
}
static JSValue f_insert(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; H0
    int c, before;
    if (arg_h(ctx, argv[1], &c)) return JS_EXCEPTION;
    if (JS_ToInt32(ctx, &before, argv[2])) return JS_EXCEPTION;
    if (insert(h, c, before)) return JS_ThrowTypeError(ctx, "HierarchyRequestError: that node cannot go there");
    return JS_UNDEFINED;
}
static JSValue f_remove(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) { (void)this_val; (void)argc; H0 detach(h); return JS_UNDEFINED; }
static JSValue f_parse(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {   /* (html, parent, before) */
    (void)this_val; (void)argc;
    int p, before;
    if (arg_h(ctx, argv[1], &p) || JS_ToInt32(ctx, &before, argv[2])) return JS_EXCEPTION;
    size_t n; const char *s = JS_ToCStringLen(ctx, &n, argv[0]);
    if (!s) return JS_EXCEPTION;
    int r = parse_into(s, (unsigned)n, p, before, 0);
    JS_FreeCString(ctx, s);
    return r ? JS_ThrowOutOfMemory(ctx) : JS_UNDEFINED;
}
static JSValue f_html(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {   /* (h, outer) */
    (void)this_val; (void)argc; H0
    struct sb b = {0}; html_of(h, &b, JS_ToBool(ctx, argv[1]), 0);
    JSValue r = b.bad ? JS_ThrowOutOfMemory(ctx) : JS_NewStringLen(ctx, b.p ? b.p : "", b.n);
    free(b.p); return r;
}
static JSValue f_clone(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; H0
    int k = clone(h, JS_ToBool(ctx, argv[1]));
    return k < 0 ? JS_ThrowOutOfMemory(ctx) : JS_NewInt32(ctx, k);
}
static JSValue f_content(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {   /* a <template>'s fragment, made on first ask */
    (void)this_val; (void)argc; H0
    if (N[h].content < 0) { int f = jn_new(JN_FRAG, "#frag"); if (f < 0) return JS_ThrowOutOfMemory(ctx); N[h].content = f; }
    return JS_NewInt32(ctx, N[h].content);
}
static JSValue f_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {   /* console.*: one line, "jsdom: " in front */
    (void)this_val;
    struct sb b = {0}; puts_(&b, "jsdom: ");
    for (int i = 0; i < argc; i++) {
        size_t n; const char *s = JS_ToCStringLen(ctx, &n, argv[i]);
        if (i) put(&b, " ", 1);
        if (s) { put(&b, s, (unsigned)(n > 400 ? 400 : n)); JS_FreeCString(ctx, s); }
    }
    if (!b.bad && say) say(b.p);
    free(b.p); return JS_UNDEFINED;
}
static const JSCFunctionListEntry DOM_FUNCS[] = {
    JS_CFUNC_MAGIC_DEF("type", 1, f_link, 0), JS_CFUNC_MAGIC_DEF("parent", 1, f_link, 1), JS_CFUNC_MAGIC_DEF("first", 1, f_link, 2),
    JS_CFUNC_MAGIC_DEF("last", 1, f_link, 3), JS_CFUNC_MAGIC_DEF("next", 1, f_link, 4), JS_CFUNC_MAGIC_DEF("prev", 1, f_link, 5),
    JS_CFUNC_DEF("tag", 1, f_tag), JS_CFUNC_DEF("text", 1, f_text), JS_CFUNC_DEF("settext", 2, f_settext),
    JS_CFUNC_MAGIC_DEF("attr", 2, f_attr, 0), JS_CFUNC_MAGIC_DEF("setattr", 3, f_attr, 1), JS_CFUNC_MAGIC_DEF("rmattr", 2, f_attr, 2),
    JS_CFUNC_DEF("names", 1, f_names), JS_CFUNC_MAGIC_DEF("element", 1, f_create, 0), JS_CFUNC_MAGIC_DEF("textnode", 1, f_create, 1),
    JS_CFUNC_MAGIC_DEF("fragment", 0, f_create, 2), JS_CFUNC_DEF("insert", 3, f_insert), JS_CFUNC_DEF("remove", 1, f_remove),
    JS_CFUNC_DEF("parse", 3, f_parse), JS_CFUNC_DEF("html", 2, f_html), JS_CFUNC_DEF("clone", 2, f_clone), JS_CFUNC_DEF("log", 1, f_log),
    JS_CFUNC_DEF("content", 1, f_content),
};

static void report(JSContext *ctx, const char *where) {
    JSValue e = JS_GetException(ctx);
    const char *s = JS_ToCString(ctx, e);
    char line[512];
    snprintf(line, sizeof line, "jsdom: %s: %s", where, s ? s : "an exception");
    if (say) say(line);
    if (s) JS_FreeCString(ctx, s);
    JS_FreeValue(ctx, e);
}
static int call(JSContext *ctx, const char *fn, int arg, const char *where) {   /* a prelude function: its result as a bool, -1 on a throw */
    JSValue g = JS_GetGlobalObject(ctx), f = JS_GetPropertyStr(ctx, g, fn), a = JS_NewInt32(ctx, arg);
    JSValue r = JS_Call(ctx, f, g, 1, &a);
    int out = JS_IsException(r) ? (report(ctx, where), -1) : JS_ToBool(ctx, r);
    JS_FreeValue(ctx, r); JS_FreeValue(ctx, f); JS_FreeValue(ctx, g);
    return out;
}
static void jobs(JSRuntime *rt) {
    for (int k = 0; k < 100000; k++) {
        JSContext *c; int r = JS_ExecutePendingJob(rt, &c);
        if (r == 0) break;
        if (r < 0) report(c, "promise");
    }
}
static int scripts(int h, int *list, int n, int max) {   /* the page's scripts, in document order */
    for (int c = N[h].first; c >= 0 && n < max; c = N[c].next) {
        if (N[c].type != DOM_ELEM) continue;
        if (!strcmp(N[c].tag, "script")) list[n++] = c; else n = scripts(c, list, n, max);
    }
    return n;
}
/* While a script runs, the parser has not reached what follows it: those nodes are taken out (each level's later
   siblings, from the script out to the document) and put back after it, behind whatever it appended or wrote. So a
   script that appends to <body> lands where Chrome puts it, and getElementById finds no element further down. */
struct held { int node, parent; };
static struct held *hide_rest(int s, int *count) {
    int n = 0, cap = 64;
    struct held *l = malloc(cap * sizeof *l);
    if (!l) return 0;
    for (int x = s; x > 0 && N[x].parent >= 0; x = N[x].parent) {
        int p = N[x].parent;
        while (N[x].next >= 0) {
            if (n == cap) { struct held *m = realloc(l, (cap *= 2) * sizeof *l); if (!m) { *count = n; return l; } l = m; }
            int c = N[x].next; detach(c); l[n].node = c; l[n++].parent = p;
        }
    }
    *count = n; return l;
}
static void put_back(struct held *l, int n) { for (int i = 0; i < n; i++) insert(l[i].parent, l[i].node, -1); free(l); }
static int runnable(int h) {   /* JavaScript by its type (modules wait for 27's loader) */
    unsigned vn; const char *t = attr_of(h, "type", &vn);
    if (!t || !*t) return 1;
    return !strcmp(t, "text/javascript") || !strcmp(t, "application/javascript") || !strcmp(t, "text/ecmascript");
}
static jsdom_load load_fn;
static void *load_u;
/* One script: an inline one's text, or the k-th external one (k counts every <script src> of the page as first
   parsed, in order: the numbering the loader and arch/arm64/webjs.c share). A deferred one runs with the page whole. */
static void run_script(JSContext *ctx, JSRuntime *rt, int s, int i, int ext, int deferred) {
    N[s].ran = 1;
    char name[24]; snprintf(name, sizeof name, "script %d", i + 1);
    char *text = 0; unsigned tn = 0;
    unsigned vn; const char *src = attr_of(s, "src", &vn);
    if (src) {
        text = load_fn ? load_fn(load_u, ext, src, &tn) : 0;
        if (!text) { char line[300]; snprintf(line, sizeof line, "jsdom: %s: %.200s did not load", name, src); if (say) say(line); return; }
    } else { struct sb b = {0}; text_of(s, &b); text = b.p; tn = b.n; }
    int nheld = 0; struct held *held = deferred ? 0 : hide_rest(s, &nheld);
    if (call(ctx, "__before", s, name) >= 0) {
        JSValue r = JS_Eval(ctx, text ? text : "", tn, src ? src : name, JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(r)) report(ctx, name);
        JS_FreeValue(ctx, r);
    }
    free(text);
    call(ctx, "__after", s, name);
    if (held) put_back(held, nheld);
    jobs(rt);
}

static void settle(JSContext *ctx, JSRuntime *rt) { jobs(rt); for (int t = 0; t < MAX_TIMERS && call(ctx, "__tick", 0, "timer") > 0; t++) jobs(rt); }
static int call_s(JSContext *ctx, const char *fn, const char *arg, const char *where) {   /* as call, with a string */
    JSValue g = JS_GetGlobalObject(ctx), f = JS_GetPropertyStr(ctx, g, fn), a = JS_NewString(ctx, arg);
    JSValue r = JS_Call(ctx, f, g, 1, &a);
    int out = JS_IsException(r) ? (report(ctx, where), -1) : JS_ToBool(ctx, r);
    JS_FreeValue(ctx, r); JS_FreeValue(ctx, a); JS_FreeValue(ctx, f); JS_FreeValue(ctx, g);
    return out;
}

/* The page that is open: one at a time, as everything here is. */
static JSRuntime *RT; static JSContext *CX; static unsigned sum;
static double ms_now(void) {
#ifdef JT_QJS
    return (double)clock() / 1000;   /* user/libc's: the generic timer, in microseconds */
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1e6;
#endif
}
static JSValue f_ms(JSContext *c, JSValueConst t, int n, JSValueConst *v) { (void)t; (void)n; (void)v; return JS_NewFloat64(c, ms_now()); }
static int call_i(const char *fn, int arg, const char *line) {   /* a prelude function's number, -1 on a throw */
    JSValue g = JS_GetGlobalObject(CX), f = JS_GetPropertyStr(CX, g, fn), a = line ? JS_NewString(CX, line) : JS_NewInt32(CX, arg), r = JS_Call(CX, f, g, 1, &a);
    int out = -1; if (JS_IsException(r)) report(CX, fn); else JS_ToInt32(CX, &out, r);
    JS_FreeValue(CX, r); JS_FreeValue(CX, a); JS_FreeValue(CX, f); JS_FreeValue(CX, g);
    return out;
}
static char *page(int prevented, unsigned *outn) {   /* the document as it stands */
    struct sb b = {0};
    call(CX, "__stamp", prevented, "stamp");
    puts_(&b, "<!DOCTYPE html>");
    html_of(0, &b, 0, 0);
    if (b.bad) { free(b.p); return 0; }
    *outn = b.n; return b.p;
}
static unsigned sum_of(const char *p, unsigned n) { unsigned s = 2166136261u; for (unsigned i = 0; i < n; i++) s = (s ^ (unsigned char)p[i]) * 16777619u; return s; }
void jsdom_close(void) {
    if (CX) JS_FreeContext(CX);
    if (RT) JS_FreeRuntime(RT);
    CX = 0; RT = 0;
    for (int i = 0; i < nn; i++) { free(N[i].text); free(N[i].attrs); }
    free(N); N = 0; nn = ncap = 0;
}
char *jsdom_open(const char *html, unsigned n, const struct jsdom_view *view, const char *url, const char *events, unsigned *outn, void (*log)(const char *line), jsdom_load load, void *u) {
    jsdom_close();
    say = log; load_fn = load; load_u = u;
    char *out = 0;
    webgl_done();   /* the last page's pictures; this one's stay for webgl_picture */
    if (jn_new(DOM_ELEM, "#root") != 0 || parse_into(html, n, 0, -1, 1)) return 0;
    JSRuntime *rt = RT = JS_NewRuntime();
    if (!rt) return 0;
    JS_SetMemoryLimit(rt, 64 << 20);
    JS_SetMaxStackSize(rt, 512 << 10);
    JSContext *ctx = CX = JS_NewContext(rt);
    if (!ctx) return 0;
    JSValue g = JS_GetGlobalObject(ctx), d = JS_NewObject(ctx);
    JS_SetPropertyFunctionList(ctx, d, DOM_FUNCS, sizeof DOM_FUNCS / sizeof DOM_FUNCS[0]);
    JS_SetPropertyStr(ctx, d, "ms", JS_NewCFunction(ctx, f_ms, "ms", 0));
    JS_SetPropertyStr(ctx, g, "__dom", d);
    JS_SetPropertyStr(ctx, g, "__url", JS_NewString(ctx, url ? url : "about:blank"));
    if (view) JS_SetPropertyStr(ctx, g, "__stay", JS_NewBool(ctx, view->stay));
    webgl_init(ctx, g);
    JSValue v = JS_Eval(ctx, JSDOM_PRELUDE, sizeof JSDOM_PRELUDE - 1, "jsdom_prelude.js", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(v)) report(ctx, "prelude");
    else {
        if (view && view->w > 0 && view->h > 0) { JS_SetPropertyStr(ctx, g, "innerWidth", JS_NewInt32(ctx, view->w)); JS_SetPropertyStr(ctx, g, "innerHeight", JS_NewInt32(ctx, view->h)); JS_SetPropertyStr(ctx, g, "outerWidth", JS_NewInt32(ctx, view->w)); JS_SetPropertyStr(ctx, g, "outerHeight", JS_NewInt32(ctx, view->h)); }
        int list[256], ext[256], later[256], k = scripts(0, list, 0, 256), nlater = 0, e = 0;
        unsigned vn;
        for (int i = 0; i < k; i++) ext[i] = attr_of(list[i], "src", &vn) ? e++ : -1;
        for (int i = 0; i < k; i++) {   /* in order; defer and async (with a src) wait for the whole page, as Chrome runs them */
            int s = list[i];
            if (N[s].ran || N[s].parent < 0 || !runnable(s)) continue;
            if (ext[i] >= 0 && (attr_of(s, "defer", &vn) || attr_of(s, "async", &vn))) { later[nlater++] = i; continue; }
            run_script(ctx, rt, s, i, ext[i], 0);
        }
        for (int j = 0; j < nlater; j++) if (!N[list[later[j]]].ran) run_script(ctx, rt, list[later[j]], later[j], ext[later[j]], 1);
        call(ctx, "__loaded", 0, "load");
        settle(ctx, rt);
        int prevented = 0;
        for (const char *e = events; e && *e; ) {   /* 26.4.0: the clicks so far, in order, each settled before the next */
            const char *end = e; while (*end && *end != '\n') end++;
            char one[256]; unsigned l = (unsigned)(end - e) < sizeof one - 1 ? (unsigned)(end - e) : sizeof one - 1;
            memcpy(one, e, l); one[l] = 0;
            if (l) { prevented = call_s(ctx, "__event", one, "click") > 0; settle(ctx, rt); }
            e = *end ? end + 1 : end;
        }
        out = page(prevented, outn);
        if (out) sum = sum_of(out, *outn);
    }
    JS_FreeValue(ctx, v); JS_FreeValue(ctx, g);
    return out;
}
int jsdom_stay(void) { return CX && call_i("__golive", 0, 0) > 0; }
int jsdom_step(int frame) { int ms = call_i("__step", frame, 0); jobs(RT); return ms < 0 ? 1000 : ms; }
int jsdom_event(const char *line) {
    if (line[0] >= '0' && line[0] <= '9') { int p = call_s(CX, "__event", line, "click") > 0; jobs(RT); return p; }
    call_i("__input", 0, line); jobs(RT); return 0;
}
char *jsdom_page(int prevented, int always, unsigned *outn) {
    char *p = page(prevented, outn); if (!p) return 0;
    unsigned s = sum_of(p, *outn);
    if (s == sum && !always) { free(p); return 0; }
    sum = s; return p;
}
char *jsdom_run(const char *html, unsigned n, const char *url, const char *events, unsigned *outn, void (*log)(const char *line), jsdom_load load, void *u) {
    char *out = jsdom_open(html, n, 0, url, events, outn, log, load, u);
    jsdom_close();
    return out;
}

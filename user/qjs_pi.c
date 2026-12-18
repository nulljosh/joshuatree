/* qjs (26.1.0, toward 27's browser, part two): QuickJS (third_party/quickjs) as a Pi app over user/libc. The Terminal
   runs it as `qjs FILE` or `qjs -e "CODE"`. A small host, not QuickJS's own qjs.c (whose std and os modules are POSIX):
   the globals print and console.log write a line to the Terminal, std.gc runs the collector, and os.setTimeout queues a
   function (the delay is not kept: timers run in the order set, once the promise jobs before them are done; a page's
   event loop is the browser's, later in 27). A script runs to its end, then its jobs and timers, and an uncaught
   exception prints as "qjs: " and its message and stack, exit 1.
   26.2.0: `qjs --page IN OUT URL [CLICKS]` is Blackcomb's (arch/arm64/webjs.c): the page in IN runs its scripts over user/jsdom.c's
   DOM and the page they leave goes to OUT, exit 0; 1 when it could not (the browser then shows the page as it came). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jtsys.h"
#include "../third_party/quickjs/quickjs.h"
#include "jsdom.h"
#include "webgl.h"
#include <time.h>

static char line[1024];
static JSValue print(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    for (int i = 0; i < argc; i++) {
        size_t n; const char *s = JS_ToCStringLen(ctx, &n, argv[i]);
        if (!s) return JS_EXCEPTION;
        if (i) fputc(' ', stdout);
        fwrite(s, 1, n, stdout);
        JS_FreeCString(ctx, s);
    }
    fputc('\n', stdout); fflush(stdout);
    return JS_UNDEFINED;
}
static JSValue gc(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    JS_RunGC(JS_GetRuntime(ctx));
    return JS_UNDEFINED;
}
#define TIMERS 64
static JSValue timers[TIMERS];
static int ntimers;
static JSValue set_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_ThrowTypeError(ctx, "setTimeout: not a function");
    if (ntimers == TIMERS) return JS_ThrowRangeError(ctx, "setTimeout: more than 64 waiting");
    timers[ntimers++] = JS_DupValue(ctx, argv[0]);
    return JS_NewInt32(ctx, ntimers);
}
static void report(JSContext *ctx) {
    JSValue e = JS_GetException(ctx);
    const char *s = JS_ToCString(ctx, e);
    printf("qjs: %s\n", s ? s : "an exception");
    if (s) JS_FreeCString(ctx, s);
    if (JS_IsError(ctx, e)) {
        JSValue st = JS_GetPropertyStr(ctx, e, "stack");
        if (!JS_IsUndefined(st)) { const char *t = JS_ToCString(ctx, st); if (t) { printf("%s", t); JS_FreeCString(ctx, t); } }
        JS_FreeValue(ctx, st);
    }
    JS_FreeValue(ctx, e);
    fflush(stdout);
}
static char *slurp(const char *name, size_t *n) {   /* 26.23.0: by JT_SYS_READAT, 256 KiB at a time: an open file is 64 KiB at most, and three.js is ten times that */
    size_t cap = 256u << 10, got = 0; char *b = malloc(cap + 1);
    while (b) {
        int r = jt_readat(name, (unsigned)got, b + got, (unsigned)(cap - got));
        if (r < 0 && !got) { free(b); return 0; }
        if (r <= 0) break;
        got += (size_t)r;
        if (got < cap) continue;
        char *nb = cap < (8u << 20) ? realloc(b, cap * 2 + 1) : 0; if (!nb) free(b);
        b = nb; cap *= 2;
    }
    if (b) { b[got] = 0; *n = got; }
    return b;
}
static int run(const char *src, size_t n, const char *name) {
    JSRuntime *rt = JS_NewRuntime(); if (!rt) { printf("qjs: out of memory\n"); return 1; }
    JSContext *ctx = JS_NewContext(rt); if (!ctx) { printf("qjs: out of memory\n"); return 1; }
    JSValue g = JS_GetGlobalObject(ctx), con = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, g, "print", JS_NewCFunction(ctx, print, "print", 1));
    JS_SetPropertyStr(ctx, con, "log", JS_NewCFunction(ctx, print, "log", 1));
    JS_SetPropertyStr(ctx, g, "console", con);
    JSValue std = JS_NewObject(ctx), os = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, std, "gc", JS_NewCFunction(ctx, gc, "gc", 0));
    JS_SetPropertyStr(ctx, g, "std", std);
    JS_SetPropertyStr(ctx, os, "setTimeout", JS_NewCFunction(ctx, set_timeout, "setTimeout", 2));
    JS_SetPropertyStr(ctx, os, "platform", JS_NewString(ctx, "joshuatree"));
    JS_SetPropertyStr(ctx, g, "os", os);
    JS_FreeValue(ctx, g);
    int bad = 0;
    JSValue v = JS_Eval(ctx, src, n, name, JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(v)) { report(ctx); bad = 1; }
    JS_FreeValue(ctx, v);
    int t = 0;
    while (!bad) {   /* promise jobs until none are left, then the next timer, until neither is */
        JSContext *c;
        int r = JS_ExecutePendingJob(rt, &c);
        if (r < 0) { report(c); bad = 1; break; }
        if (r > 0) continue;
        if (t == ntimers) break;
        JSValue f = timers[t++], res = JS_Call(ctx, f, JS_UNDEFINED, 0, 0);
        if (JS_IsException(res)) { report(ctx); bad = 1; }
        JS_FreeValue(ctx, res); JS_FreeValue(ctx, f);
    }
    for (; t < ntimers; t++) JS_FreeValue(ctx, timers[t]);   /* the ones an exception left unrun */
    ntimers = 0;
    JS_FreeContext(ctx); JS_FreeRuntime(rt);
    return bad;
}

static void say(const char *l) { printf("%s\n", l); }
static char *load(void *u, int k, const char *src, unsigned *n) {   /* 26.3.0: arch/arm64/webjs.c fetched the k-th <script src> to S01.JS on */
    (void)u; (void)src;
    char name[16]; snprintf(name, sizeof name, "S%02d.JS", k + 1);
    size_t m; char *b = slurp(name, &m);
    if (b) *n = (unsigned)m;
    return b;
}
/* 26.25.0: an address the page's scripts ask for while they run: the kernel fetches it (arch/arm64/webjs.c), from the page's own site only */
#define NET_MAX (6u << 20)
static char *net(void *u, const char *url, unsigned *n, int *status) {
    (void)u;
    static char *buf; if (!buf && !(buf = malloc(NET_MAX))) return 0;   /* only what is written to is ever real memory */
    struct jt_page_ask q = { url, buf, (unsigned)strlen(url), NET_MAX };
    if (jt_page(JT_PAGE_ASK, &q, 0) != 0) return 0;
    long r; while ((r = jt_page(JT_PAGE_GOT, status, 0)) == -11) jt_sched_yield();
    char *b = r >= 0 ? malloc((size_t)r + 1) : 0; if (!b) return 0;
    memcpy(b, buf, (size_t)r); b[r] = 0; *n = (unsigned)r;
    return b;
}
/* 26.23.0: a page that draws in 3D stays here for as long as Blackcomb shows it. Its canvases are stretched into the one buffer
   the browser draws from, at the size they have on the screen ("C k x y w h pw ph", a line the browser sends once it has laid the page
   out, with pw x ph in screen pixels); what the person does comes a line at a time; and the page goes back whenever its text or
   elements changed, at most four times a second. It needs no files from here on, and gives up the right to them and to
   the network: what it fetches, it asks the kernel for (26.25.0). A page built of modules stays too, as its start is too long to go
   through again at each click. The browser ends it when the page is left. */
static struct jt_page_pic pics[JT_PAGE_PICS]; static int npics; static char *pixels;
static int ints(const char *s, int *v, int max) { int n = 0; while (n < max) { char *e; long x = strtol(s, &e, 10); if (e == s) break; v[n++] = (int)x; s = e; } return n; }
static void place(const char *l) {
    int v[7], i = 0; if (ints(l + 1, v, 7) != 7) return;
    int k = v[0], pw = v[5], ph = v[6];
    if (pw < 1 || ph < 1 || pw > 4096 || ph > 4096) return;
    while (i < npics && pics[i].k != k) i++;
    if (i == JT_PAGE_PICS || (i < npics && pics[i].w == pw && pics[i].h == ph)) return;
    pics[i].k = k; pics[i].w = pw; pics[i].h = ph; if (i == npics) npics++;
    unsigned off = 0; for (i = 0; i < npics; i++) { pics[i].off = off; off += (unsigned)pics[i].w * (unsigned)pics[i].h * 4; }
    while (jt_page(JT_PAGE_BUSY, 0, 0) & 1) jt_sched_yield();
    long at = jt_page(JT_PAGE_MAP, pics, (unsigned)npics);
    pixels = at > 0 ? (char *)at : 0;
    if (!pixels) { printf("qjs: the page's pictures are too big to show\n"); fflush(stdout); }
    else for (i = 0; i < npics; i++) webgl_show(pics[i].k, (unsigned *)(pixels + pics[i].off), pics[i].w, pics[i].h, pics[i].w);
}
static void stay(void) {
    static char ev[1100]; char *sent = 0; clock_t told = 0, t0 = clock(), drawn = 0; unsigned frames = 0;
    jt_pledge(0);
    for (;;) {
        int n, always = 0, prevented = 0, busy = (int)jt_page(JT_PAGE_BUSY, 0, 0), drew = 0;
        while ((n = (int)jt_page(JT_PAGE_EVENT, ev, sizeof ev - 1)) > 0) {
            ev[n] = 0;
            if (ev[0] == 'C') place(ev);
            if (ev[0] >= '0' && ev[0] <= '9') { prevented = jsdom_event(ev); always = 1; } else jsdom_event(ev);
        }
        int due = !(busy & 1) && (npics > 0 || clock() - drawn >= 16000); if (due) drawn = clock();   /* with no picture to wait for, requestAnimationFrame is 60 times a second */
        int wait = jsdom_step(due);
        if (pixels && !(busy & 1)) {
            for (int i = 0; i < npics; i++) if (webgl_drew(pics[i].k)) { webgl_show(pics[i].k, (unsigned *)(pixels + pics[i].off), pics[i].w, pics[i].h, pics[i].w); drew = 1; }
            if (drew) { jt_page(JT_PAGE_SHOW, 0, 0); if (++frames == 50) { printf("qjs: 50 frames in %d ms\n", (int)((clock() - t0) / 1000)); fflush(stdout); } }
        }
        if (always || (!(busy & 2) && clock() - told >= 250000)) {
            while (jt_page(JT_PAGE_BUSY, 0, 0) & 2) jt_sched_yield();
            unsigned on; char *p = jsdom_page(prevented, always, &on); told = clock();
            if (p) { free(sent); sent = p; jt_page(JT_PAGE_HTML, p, on); }
        }
        if (!drew || wait > 0) jt_sched_yield();
    }
}
/* "IN OUT URL [CLICKS]", the clicks comma separated element numbers (26.4.0); or 26.7.0's "IN OUT @ARGS", ARGS a file
   whose first line is the URL and each later line one event (jsdom.h), as the kernel's 255 byte argument line cut a long
   address short. */
static int page(char *p) {
    char *w[4]; int k = 0;
    while (*p && k < 4) { while (*p == ' ') p++; if (!*p) break; w[k++] = p; while (*p && *p != ' ') p++; if (*p) *p++ = 0; }
    if (k < 2) { printf("usage: qjs --page IN OUT [URL | @ARGS]\n"); return 2; }
    if (k > 3) for (char *c = w[3]; *c; c++) if (*c == ',') *c = '\n';
    char *argf = 0;
    if (k > 2 && w[2][0] == '@') {
        size_t an; argf = slurp(w[2] + 1, &an);
        if (!argf) { printf("qjs: cannot open %s\n", w[2] + 1); return 1; }
        char *nl = strchr(argf, '\n');
        w[2] = argf; k = 3;
        if (nl) { *nl = 0; if (nl[1]) { w[3] = nl + 1; k = 4; } }
    }
    size_t n; char *src = slurp(w[0], &n);
    if (!src) { printf("qjs: cannot open %s\n", w[0]); return 1; }
    struct jsdom_view view = { 0, 0, 1 };   /* 26.23.0: "URL WIDTH HEIGHT", the window's size in CSS px */
    if (k > 2) { char *sp = strchr(w[2], ' '); if (sp) { *sp = 0; int v[2]; if (ints(sp + 1, v, 2) == 2) { view.w = v[0]; view.h = v[1]; } } }
    jsdom_net(net, 0);
    unsigned on; char *out = jsdom_open(src, (unsigned)n, &view, k > 2 ? w[2] : "about:blank", k > 3 ? w[3] : 0, &on, say, load, 0);
    free(src); free(argf);
    if (!out) { printf("qjs: the page did not run\n"); return 1; }
    int bad = jt_writefile(w[1], out, on) < 0;   /* 26.23.0: whole, so a page over 64 KiB gets back too */
    free(out);
    if (bad) { printf("qjs: cannot write %s\n", w[1]); return 1; }
    printf("qjs: page %u bytes\n", on); fflush(stdout);
    if (jt_page(JT_PAGE_BUSY, 0, 0) >= 0 && jsdom_stay() && jt_page(JT_PAGE_UP, 0, 0) == 0) stay();
    return 0;
}

__attribute__((section(".text.start"), used))
void _start(void) {
    int n = jt_args(line, sizeof line - 1);
    if (n < 0) n = 0;
    line[n] = 0;
    char *p = line; while (*p == ' ') p++;
    if (p[0] == '-' && p[1] == 'e' && (p[2] == ' ' || !p[2])) {   /* -e CODE: the rest of the line, outer quotes taken off */
        p += 2; while (*p == ' ') p++;
        size_t l = strlen(p);
        if (l >= 2 && (p[0] == '"' || p[0] == '\'') && p[l - 1] == p[0]) { p[l - 1] = 0; p++; l -= 2; }
        exit(run(p, l, "<cmdline>"));
    }
    if (!strncmp(p, "--page ", 7)) exit(page(p + 7));
    if (!*p) { printf("usage: qjs FILE, qjs -e CODE or qjs --page IN OUT URL\n"); exit(2); }
    char *e = p; while (*e && *e != ' ') e++; *e = 0;
    size_t len; char *src = slurp(p, &len);
    if (!src) { printf("qjs: cannot open %s\n", p); exit(1); }
    exit(run(src, len, p));
}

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
static char *slurp(const char *name, size_t *n) {
    FILE *f = fopen(name, "rb"); if (!f) return 0;
    size_t cap = 65536, got = 0; char *b = malloc(cap + 1);
    for (size_t r; b && (r = fread(b + got, 1, cap - got, f)) > 0; ) { got += r; if (got == cap) { char *nb = realloc(b, cap * 2 + 1); if (!nb) { free(b); b = 0; break; } b = nb; cap *= 2; } }
    fclose(f);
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
    unsigned on; char *out = jsdom_run(src, (unsigned)n, k > 2 ? w[2] : "about:blank", k > 3 ? w[3] : 0, &on, say, load, 0);
    free(src); free(argf);
    if (!out) { printf("qjs: the page did not run\n"); return 1; }
    FILE *f = fopen(w[1], "wb");
    int bad = !f || fwrite(out, 1, on, f) != on;
    if (f && fclose(f)) bad = 1;
    free(out);
    if (bad) { printf("qjs: cannot write %s\n", w[1]); return 1; }
    printf("qjs: page %u bytes\n", on); fflush(stdout);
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

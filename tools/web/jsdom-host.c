/* jsdom-host (26.2.0): user/jsdom.c on the host. `jsdom-host page.html [url]` prints the page its scripts leave, and
   the "jsdom: " lines (console, errors) on stderr. A <script src> is read from beside the page (26.3.0). With JT_LIVE=1 the page is kept
   running, as the Pi keeps it, and each event is told to it. Built by tools/checks/qjs_host.py for jsdom-host-check.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "jsdom.h"
#include "webgl.h"
/* a file to read, or 0: on Linux a folder opens too, and tells its size as LONG_MAX */
static FILE *file_at(const char *path) { struct stat st; return stat(path, &st) == 0 && S_ISREG(st.st_mode) ? fopen(path, "rb") : 0; }
static void say(const char *l) { fprintf(stderr, "%s\n", l); }
static char dir[1024];
static char *load(void *u, int k, const char *src, unsigned *n) {   /* a script beside the page (src relative to it, no scheme) */
    (void)u; (void)k;
    if (strstr(src, "://") || src[0] == '/') return 0;
    char path[2048]; snprintf(path, sizeof path, "%s/%s", dir, src);
    FILE *f = file_at(path); if (!f) return 0;
    fseek(f, 0, SEEK_END); long m = ftell(f); rewind(f);
    char *b = malloc((size_t)m + 1);
    if (!b || fread(b, 1, (size_t)m, f) != (size_t)m) { fclose(f); free(b); return 0; }
    fclose(f); b[m] = 0; *n = (unsigned)m; return b;
}
/* JT_SITE names a file of "ADDRESS<TAB>STATUS<TAB>FILE" lines, what module imports and fetch are answered from; without it,
   an address under the page's own is read from beside the page. JT_NET=1 prints each one asked for. */
static char page_at[1024];
static char *file(const char *path, unsigned *n) {
    FILE *f = file_at(path); if (!f) return 0;
    fseek(f, 0, SEEK_END); long m = ftell(f); rewind(f);
    char *b = malloc((size_t)m + 1);
    if (!b || fread(b, 1, (size_t)m, f) != (size_t)m) { fclose(f); free(b); return 0; }
    fclose(f); b[m] = 0; *n = (unsigned)m; return b;
}
static char *get(void *u, const char *url, unsigned *n, int *status) {
    (void)u;
    const char *site = getenv("JT_SITE"); char *b = 0;
    if (site) {
        FILE *f = fopen(site, "r"); char l[4096];
        while (f && !b && fgets(l, sizeof l, f)) {
            char *t = strchr(l, '\t'), *p = t ? strchr(t + 1, '\t') : 0; if (!p) continue;
            *t = 0; p[strcspn(p, "\n")] = 0; if (strcmp(l, url)) continue;
            *status = atoi(t + 1); b = file(p + 1, n);
        }
        if (f) fclose(f);
    } else {
        const char *s = strrchr(page_at, '/'); size_t k = s ? (size_t)(s - page_at) + 1 : 0;
        if (k && !strncmp(url, page_at, k)) { char path[2048]; snprintf(path, sizeof path, "%s/%.*s", dir, (int)strcspn(url + k, "?#"), url + k); b = file(path, n); *status = 200; if (!b) { b = calloc(1, 1); *n = 0; *status = 404; } }
    }
    if (getenv("JT_NET")) fprintf(stderr, "net: %s %s\n", b ? "got" : "MISSING", url);
    return b;
}
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: jsdom-host page.html [url]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    char *b = malloc((size_t)n + 1); if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) return 1;
    fclose(f); b[n] = 0;
    snprintf(dir, sizeof dir, "%s", argv[1]); char *sl = strrchr(dir, '/'); if (sl) *sl = 0; else strcpy(dir, ".");
    snprintf(page_at, sizeof page_at, "%s", argc > 2 ? argv[2] : "about:blank"); jsdom_net(get, 0);
    unsigned on; char *o; const char *ev = argc > 3 ? argv[3] : "";
    if (getenv("JT_LIVE")) {
        struct jsdom_view v = { 784, 600, 1 };
        o = jsdom_open(b, (unsigned)n, &v, argc > 2 ? argv[2] : "about:blank", 0, &on, say, load, 0);
        int up = o && jsdom_stay(); fprintf(stderr, "live: %s\n", up ? "the page stays up" : "the page ended");
        for (int k = 0; up && k < 3; k++) jsdom_step(1);
        while (up && *ev) {
            char l[1100]; unsigned m = (unsigned)strcspn(ev, "\n"); snprintf(l, sizeof l, "%.*s", (int)m, ev); ev += m + (ev[m] != 0);
            if (!l[0]) continue;
            int p = jsdom_event(l); for (int k = 0; k < 3; k++) jsdom_step(1);
            unsigned q; char *t = jsdom_page(p, 1, &q); if (t) { free(o); o = t; on = q; }
        }
        if (up) { unsigned q; char *t = jsdom_page(0, 0, &q); fprintf(stderr, "live: %s\n", t ? "changed with nobody there" : "still"); free(t); }
        jsdom_close();
    } else o = jsdom_run(b, (unsigned)n, argc > 2 ? argv[2] : "about:blank", ev, &on, say, load, 0);
    if (!o) { fprintf(stderr, "jsdom-host: the page did not run\n"); return 1; }
    fwrite(o, 1, on, stdout); putchar('\n');
    if (getenv("JT_CANVAS")) for (int k = 1; k < 16; k++) {   /* 26.25.0: each canvas's picture, as DIR/canvasN.pam */
        int w, h; unsigned char *px; if (!webgl_picture(k, &w, &h, &px)) continue;
        char path[1200]; snprintf(path, sizeof path, "%s/canvas%d.pam", getenv("JT_CANVAS"), k); FILE *c = fopen(path, "wb");
        if (c) { fprintf(c, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", w, h); fwrite(px, 4, (size_t)w * (size_t)h, c); fclose(c); }
        free(px);
    }
    webgl_done();
    free(o); free(b); return 0;
}

/* jsdom-host (26.2.0): user/jsdom.c on the host. `jsdom-host page.html [url]` prints the page its scripts leave, and
   the "jsdom: " lines (console, errors) on stderr. A <script src> is read from beside the page (26.3.0). Built by tools/checks/qjs_host.py for jsdom-host-check.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jsdom.h"
#include "webgl.h"
static void say(const char *l) { fprintf(stderr, "%s\n", l); }
static char dir[1024];
static char *load(void *u, int k, const char *src, unsigned *n) {   /* a script beside the page (src relative to it, no scheme) */
    (void)u; (void)k;
    if (strstr(src, "://") || src[0] == '/') return 0;
    char path[2048]; snprintf(path, sizeof path, "%s/%s", dir, src);
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); long m = ftell(f); rewind(f);
    char *b = malloc((size_t)m + 1);
    if (!b || fread(b, 1, (size_t)m, f) != (size_t)m) { fclose(f); free(b); return 0; }
    fclose(f); b[m] = 0; *n = (unsigned)m; return b;
}
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: jsdom-host page.html [url]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    char *b = malloc((size_t)n + 1); if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) return 1;
    fclose(f); b[n] = 0;
    snprintf(dir, sizeof dir, "%s", argv[1]); char *sl = strrchr(dir, '/'); if (sl) *sl = 0; else strcpy(dir, ".");
    unsigned on; char *o = jsdom_run(b, (unsigned)n, argc > 2 ? argv[2] : "about:blank", argc > 3 ? argv[3] : 0, &on, say, load, 0);
    if (!o) { fprintf(stderr, "jsdom-host: the page did not run\n"); return 1; }
    fwrite(o, 1, on, stdout); putchar('\n');
    if (getenv("JT_CANVAS")) for (int k = 1; k < 16; k++) {   /* 27: each canvas's picture, as DIR/canvasN.pam */
        int w, h; unsigned char *px; if (!webgl_picture(k, &w, &h, &px)) continue;
        char path[1200]; snprintf(path, sizeof path, "%s/canvas%d.pam", getenv("JT_CANVAS"), k); FILE *c = fopen(path, "wb");
        if (c) { fprintf(c, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", w, h); fwrite(px, 4, (size_t)w * (size_t)h, c); fclose(c); }
        free(px);
    }
    webgl_done();
    free(o); free(b); return 0;
}

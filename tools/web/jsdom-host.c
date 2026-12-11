/* jsdom-host (26.2.0): user/jsdom.c on the host. `jsdom-host page.html [url]` prints the page its scripts leave, and
   the "jsdom: " lines (console, errors) on stderr. Built by tools/checks/qjs_host.py for jsdom-host-check.py. */
#include <stdio.h>
#include <stdlib.h>
#include "jsdom.h"
static void say(const char *l) { fprintf(stderr, "%s\n", l); }
int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: jsdom-host page.html [url]\n"); return 2; }
    FILE *f = fopen(argv[1], "rb"); if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    char *b = malloc((size_t)n + 1); if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) return 1;
    fclose(f); b[n] = 0;
    unsigned on; char *o = jsdom_run(b, (unsigned)n, argc > 2 ? argv[2] : "about:blank", &on, say);
    if (!o) { fprintf(stderr, "jsdom-host: the page did not run\n"); return 1; }
    fwrite(o, 1, on, stdout); putchar('\n');
    free(o); free(b); return 0;
}

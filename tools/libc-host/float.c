/* Host harness for user/libc's float text (tools/checks/libc-float-host-check.py). It is built with user/libc/printf.c
   and fmt.c renamed to jt_* (-D), next to the host's own libc. Each stdin line is either
   "P<format> <hex bits>": print the double with jt_snprintf, a tab, then the host's snprintf, or
   "S <text>": print the bits jt_strtod reads from the text. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int jt_snprintf(char *s, size_t n, const char *fmt, ...);
double jt_strtod(const char *s, char **e);
int __jt_fput(FILE *f, const unsigned char *p, size_t n) { (void)f; (void)p; (void)n; return 0; }
int main(void) {
    static char line[4096], a[2048], b[2048];
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        char *sp = strchr(line, ' ');
        if (!sp) continue;
        *sp = 0;
        if (line[0] == 'P') {
            unsigned long long u = strtoull(sp + 1, 0, 16); double d; memcpy(&d, &u, 8);
            jt_snprintf(a, sizeof a, line + 1, d); snprintf(b, sizeof b, line + 1, d);
            printf("%s\t%s\n", a, b);
        } else {
            char *end; double d = jt_strtod(sp + 1, &end); unsigned long long u; memcpy(&u, &d, 8);
            printf("%016llx %d\n", u, (int)(end - (sp + 1)));
        }
    }
    return 0;
}

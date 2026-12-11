/* lua (22.1.0, toward 23's ports): Lua 5.4.7's own interpreter (third_party/lua/src/lua.c, its main renamed lua_main)
   as a Pi app, over user/libc. The Terminal runs it as `lua FILE` or `lua -e "CODE"`; the words come from JT_SYS_ARGS and
   are split here like a shell would, double and single quotes kept together. */
#include <stdlib.h>
#include "jtsys.h"

int lua_main(int argc, char **argv);

static char line[1024];
static char *words[64];

__attribute__((section(".text.start"), used))
void _start(void) {
    int n = jt_args(line, sizeof line - 1), argc = 0;
    if (n < 0) n = 0;
    line[n] = 0;
    words[argc++] = "lua";
    char *p = line, *o = line;
    while (*p && argc < 63) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        words[argc++] = o;
        char q = 0;
        for (; *p; p++) {
            if (q) { if (*p == q) { q = 0; continue; } }
            else if (*p == '"' || *p == '\'') { q = *p; continue; }
            else if (*p == ' ' || *p == '\t') { p++; break; }
            if (*p == '\\' && p[1] && q == '"') p++;
            *o++ = *p;
        }
        *o++ = 0;
    }
    words[argc] = 0;
    exit(lua_main(argc, words));
}

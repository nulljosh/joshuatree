/* cat: copies FILE (or stdin) to stdout, the way Unix cat does.
 *
 *     cat FILE
 *     cat          copy stdin
 *
 * A ring-3 program on libjt, installed as CAT.BIN at boot next to WC.BIN. The text shell's own `cat` stays the
 * built-in; this one is what `exec CAT.BIN FILE` and a pipe run. */
#include "libjt/stdio.h"
#include "jtsys.h"

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : 0;
    int fd = 0;
    if (path) {
        fd = jt_open(path, JT_O_RDONLY);
        if (fd < 0) {
            char line[80];
            int n = snprintf(line, sizeof line, "cat: cannot open %s, errno %d\n", path, -fd);
            jt_write(2, line, (unsigned)n < sizeof line ? (unsigned)n : sizeof line - 1);
            jt_exit(1);
        }
    }
    char buf[255];
    for (;;) {
        int n = jt_read(fd, buf, sizeof buf);
        if (n <= 0) break;
        jt_write(1, buf, (unsigned)n);
    }
    if (path) jt_close(fd);
    jt_exit(0);
}

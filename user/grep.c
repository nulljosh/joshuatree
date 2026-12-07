/* grep: prints the lines of FILE (or stdin) that contain a fixed string, the way Unix grep -F does.
 *
 *     grep TEXT FILE
 *     grep TEXT        search stdin
 *
 * Exits 0 if any line matched, 1 if none did, 2 on a usage or open error. No regular expressions: the pattern is
 * plain text. A line longer than the buffer is searched in pieces. Installed as GREP.BIN at boot. */
#include "libjt/stdio.h"
#include "libjt/string.h"
#include "jtsys.h"

#define LINE_MAX 255

static int flush_line(char *line, int len, const char *pat) {
    line[len] = 0;
    if (strstr(line, pat)) {
        line[len++] = '\n';
        jt_write(1, line, (unsigned)len);
        return 1;
    }
    return 0;
}

__attribute__((section(".text.start"), used))
void _start(int argc, char **argv) {
    if (argc < 2) {
        static const char usage[] = "usage: grep TEXT [FILE]\n";
        jt_write(2, usage, sizeof usage - 1);
        jt_exit(2);
    }
    const char *pat = argv[1];
    const char *path = argc > 2 ? argv[2] : 0;
    int fd = 0;
    if (path) {
        fd = jt_open(path, JT_O_RDONLY);
        if (fd < 0) {
            char msg[80];
            int n = snprintf(msg, sizeof msg, "grep: cannot open %s, errno %d\n", path, -fd);
            jt_write(2, msg, (unsigned)n < sizeof msg ? (unsigned)n : sizeof msg - 1);
            jt_exit(2);
        }
    }
    char buf[255], line[LINE_MAX + 2];
    int len = 0, matched = 0;
    for (;;) {
        int n = jt_read(fd, buf, sizeof buf);
        if (n <= 0) break;
        for (int i = 0; i < n; i++) {
            if (buf[i] == '\n') { matched |= flush_line(line, len, pat); len = 0; }
            else {
                line[len++] = buf[i];
                if (len == LINE_MAX) { matched |= flush_line(line, len, pat); len = 0; }
            }
        }
    }
    if (len) matched |= flush_line(line, len, pat);
    if (path) jt_close(fd);
    jt_exit(matched ? 0 : 1);
}

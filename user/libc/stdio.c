/* user/libc stdio (22.1.0): buffered FILEs over the open, read, write, lseek and close syscalls, and one printf engine for
   every printf (printf.c). stdout is line buffered, stderr not at all. */
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <stdio.h>
#include "../jtsys.h"

#define F_READ 1
#define F_WRITE 2
#define F_EOF 4
#define F_ERR 8
#define F_STATIC 16
#define F_TEMP 32
#define FBUF 4096
struct _jt_file {
    int fd, flags, mode, ungot;
    unsigned char *buf; size_t cap, rpos, rend, wlen;
    char *temp;                 /* tmpfile's name, removed on close */
    struct _jt_file *next;
};
static unsigned char out_buf[FBUF], in_buf[FBUF];
static struct _jt_file f_in = { 0, F_READ | F_STATIC, _IOFBF, -1, in_buf, FBUF, 0, 0, 0, 0, 0 };
static struct _jt_file f_out = { 1, F_WRITE | F_STATIC, _IOLBF, -1, out_buf, FBUF, 0, 0, 0, 0, 0 };
static struct _jt_file f_err = { 2, F_WRITE | F_STATIC, _IONBF, -1, 0, 0, 0, 0, 0, 0, 0 };
FILE *stdin = &f_in, *stdout = &f_out, *stderr = &f_err;
static FILE *open_files;

static int sys_write_all(int fd, const unsigned char *p, size_t n) {
    while (n) {
        int w = jt_write(fd, p, n > 0x10000 ? 0x10000 : (unsigned)n);
        if (w <= 0) return -1;
        p += w; n -= (size_t)w;
    }
    return 0;
}
static int flush_out(FILE *f) {
    if (!f->wlen) return 0;
    int r = sys_write_all(f->fd, f->buf, f->wlen);
    f->wlen = 0;
    if (r) { f->flags |= F_ERR; return EOF; }
    return 0;
}
static void drop_read(FILE *f) {   /* switching to write or seeking: give back what was read ahead */
    size_t ahead = f->rend - f->rpos + (f->ungot >= 0);
    if (ahead) jt_lseek(f->fd, -(int)ahead, SEEK_CUR);
    f->rpos = f->rend = 0; f->ungot = -1;
}
static int ensure_buf(FILE *f) {
    if (f->buf || f->mode == _IONBF) return 1;
    f->buf = malloc(FBUF);
    if (!f->buf) { f->mode = _IONBF; return 1; }
    f->cap = FBUF;
    return 1;
}
int fflush(FILE *f) {
    if (!f) {
        int r = fflush(stdout) | fflush(stderr);
        for (FILE *g = open_files; g; g = g->next) r |= fflush(g);
        return r;
    }
    if (f->wlen) return flush_out(f);
    if (f->rend > f->rpos || f->ungot >= 0) drop_read(f);
    return 0;
}
void __jt_stdio_flush_all(void) { fflush(0); }

int __jt_fput(FILE *f, const unsigned char *p, size_t n) {
    if (!(f->flags & F_WRITE)) { f->flags |= F_ERR; errno = EBADF; return -1; }
    if (f->rend > f->rpos || f->ungot >= 0) drop_read(f);
    ensure_buf(f);
    if (f->mode == _IONBF || !f->buf) { if (sys_write_all(f->fd, p, n)) { f->flags |= F_ERR; return -1; } return 0; }
    if (n >= f->cap) { if (flush_out(f) || sys_write_all(f->fd, p, n)) { f->flags |= F_ERR; return -1; } return 0; }
    if (f->wlen + n > f->cap && flush_out(f)) return -1;
    memcpy(f->buf + f->wlen, p, n); f->wlen += n;
    if (f->mode == _IOLBF && memchr(p, '\n', n)) return flush_out(f) ? -1 : 0;
    return 0;
}
static int refill(FILE *f) {
    if (!(f->flags & F_READ)) { f->flags |= F_ERR; errno = EBADF; return 0; }
    if (f->wlen && flush_out(f)) return 0;
    if (f == stdin) fflush(stdout);   /* a prompt shows before the program waits for its answer */
    ensure_buf(f);
    unsigned char one; unsigned char *b = f->buf ? f->buf : &one; size_t cap = f->buf ? f->cap : 1;
    int r = jt_read(f->fd, b, (unsigned)cap);
    if (r < 0) { f->flags |= F_ERR; return 0; }
    if (r == 0) { f->flags |= F_EOF; return 0; }
    if (!f->buf) { f->ungot = one; return 1; }
    f->rpos = 0; f->rend = (size_t)r;
    return 1;
}
int fgetc(FILE *f) {
    if (f->ungot >= 0) { int c = f->ungot; f->ungot = -1; return c; }
    if (f->rpos == f->rend && !refill(f)) return EOF;
    if (f->ungot >= 0) { int c = f->ungot; f->ungot = -1; return c; }
    return f->buf[f->rpos++];
}
int getc(FILE *f) { return fgetc(f); }
int getchar(void) { return fgetc(stdin); }
int ungetc(int c, FILE *f) { if (c == EOF || f->ungot >= 0) return EOF; f->ungot = (unsigned char)c; f->flags &= ~F_EOF; return (unsigned char)c; }
size_t fread(void *p, size_t size, size_t n, FILE *f) {
    size_t want = size * n, got = 0;
    if (!want) return 0;
    unsigned char *o = p;
    if (f->ungot >= 0) { o[got++] = (unsigned char)f->ungot; f->ungot = -1; }
    while (got < want) {
        size_t have = f->rend - f->rpos;
        if (have) { size_t c = have < want - got ? have : want - got; memcpy(o + got, f->buf + f->rpos, c); f->rpos += c; got += c; continue; }
        if (want - got >= FBUF && (f->flags & F_READ)) {   /* big reads go straight in */
            if (f->wlen && flush_out(f)) break;
            int r = jt_read(f->fd, o + got, (unsigned)(want - got > 0x10000 ? 0x10000 : want - got));
            if (r < 0) { f->flags |= F_ERR; break; }
            if (r == 0) { f->flags |= F_EOF; break; }
            got += (size_t)r; continue;
        }
        if (!refill(f)) break;
        if (f->ungot >= 0) { o[got++] = (unsigned char)f->ungot; f->ungot = -1; }
    }
    return got / size;
}
char *fgets(char *s, int n, FILE *f) {
    int i = 0;
    while (i < n - 1) {
        int c = fgetc(f);
        if (c == EOF) break;
        s[i++] = (char)c;
        if (c == '\n') break;
    }
    if (!i || (f->flags & F_ERR && !i)) return 0;
    s[i] = 0;
    return s;
}
size_t fwrite(const void *p, size_t size, size_t n, FILE *f) { if (!size || !n) return 0; return __jt_fput(f, p, size * n) ? 0 : n; }
int fputc(int c, FILE *f) { unsigned char b = (unsigned char)c; return __jt_fput(f, &b, 1) ? EOF : b; }
int putc(int c, FILE *f) { return fputc(c, f); }
int putchar(int c) { return fputc(c, stdout); }
int fputs(const char *s, FILE *f) { return __jt_fput(f, (const unsigned char *)s, strlen(s)) ? EOF : 0; }
int puts(const char *s) { return fputs(s, stdout) == EOF || fputc('\n', stdout) == EOF ? EOF : 0; }
int feof(FILE *f) { return (f->flags & F_EOF) != 0; }
int ferror(FILE *f) { return (f->flags & F_ERR) != 0; }
void clearerr(FILE *f) { f->flags &= ~(F_EOF | F_ERR); }
int setvbuf(FILE *f, char *buf, int mode, size_t size) {
    if (f->wlen) flush_out(f);
    f->mode = mode;
    if (mode != _IONBF && buf && size) { if (!(f->flags & F_STATIC) && f->buf) free(f->buf); f->buf = (unsigned char *)buf; f->cap = size; f->flags |= F_STATIC; }
    return 0;
}
void setbuf(FILE *f, char *buf) { setvbuf(f, buf, buf ? _IOFBF : _IONBF, BUFSIZ); }
int fseek(FILE *f, long off, int whence) {
    if (f->wlen && flush_out(f)) return -1;
    if (whence == SEEK_CUR) off -= (long)(f->rend - f->rpos) + (f->ungot >= 0);
    f->rpos = f->rend = 0; f->ungot = -1;
    int r = jt_lseek(f->fd, (int)off, whence);
    if (r < 0) { errno = ESPIPE; return -1; }
    f->flags &= ~F_EOF;
    return 0;
}
long ftell(FILE *f) {
    int r = jt_lseek(f->fd, 0, SEEK_CUR);
    if (r < 0) { errno = ESPIPE; return -1; }
    return (long)r - (long)(f->rend - f->rpos) - (f->ungot >= 0) + (long)f->wlen;
}
void rewind(FILE *f) { fseek(f, 0, SEEK_SET); clearerr(f); }
int fgetpos(FILE *f, fpos_t *pos) { long p = ftell(f); if (p < 0) return -1; *pos = p; return 0; }
int fsetpos(FILE *f, const fpos_t *pos) { return fseek(f, *pos, SEEK_SET); }

static int mode_flags(const char *m, int *fl) {
    int plus = strchr(m, '+') != 0, o;
    switch (m[0]) {
    case 'r': o = plus ? JT_O_RDWR : JT_O_RDONLY; *fl = F_READ | (plus ? F_WRITE : 0); break;
    case 'w': o = (plus ? JT_O_RDWR : JT_O_WRONLY) | JT_O_CREAT | JT_O_TRUNC; *fl = F_WRITE | (plus ? F_READ : 0); break;
    case 'a': o = (plus ? JT_O_RDWR : JT_O_WRONLY) | JT_O_CREAT | JT_O_APPEND; *fl = F_WRITE | (plus ? F_READ : 0); break;
    default: errno = EINVAL; return -1;
    }
    return o;
}
/* 22.2.0: the kernel takes paths under JT/ with no "." parts, so "./x.lua" (Lua's package.path) and "a/./b" lose them */
static const char *plain_path(const char *p, char *buf, size_t cap) {
    size_t n = 0;
    while (*p) {
        if (p[0] == '.' && (p[1] == '/' || !p[1])) { p += p[1] ? 2 : 1; continue; }
        while (*p && *p != '/') { if (n + 1 >= cap) return "/";   /* too long for the kernel anyway: a path it refuses */
                                   buf[n++] = *p++; }
        while (*p == '/') p++;
        if (*p) { if (n + 1 >= cap) return "/"; buf[n++] = '/'; }
    }
    while (n && buf[n - 1] == '/') n--;
    buf[n] = 0;
    return buf;
}
static FILE *open_into(FILE *f, const char *path, const char *mode) {
    int fl, o = mode_flags(mode, &fl);
    if (o < 0) return 0;
    char pb[128];
    int fd = jt_open(plain_path(path, pb, sizeof pb), o);
    if (fd < 0) { errno = -fd < 200 ? -fd : ENOENT; return 0; }
    f->fd = fd; f->flags = fl | (f->flags & F_STATIC); f->mode = _IOFBF; f->ungot = -1; f->rpos = f->rend = f->wlen = 0;
    return f;
}
FILE *fopen(const char *path, const char *mode) {
    FILE *f = calloc(1, sizeof *f);
    if (!f) return 0;
    if (!open_into(f, path, mode)) { free(f); return 0; }
    f->next = open_files; open_files = f;
    return f;
}
static void unlist(FILE *f) { for (FILE **p = &open_files; *p; p = &(*p)->next) if (*p == f) { *p = f->next; return; } }
int fclose(FILE *f) {
    int r = fflush(f);
    if (jt_close(f->fd) < 0) r = EOF;
    if (f->temp) { jt_unlink(f->temp); free(f->temp); f->temp = 0; }
    if (f->flags & F_STATIC) { f->flags = F_STATIC; return r; }
    unlist(f);
    if (f->buf) free(f->buf);
    free(f);
    return r;
}
FILE *freopen(const char *path, const char *mode, FILE *f) {
    fflush(f);
    jt_close(f->fd);
    if (!path) { errno = EINVAL; return 0; }
    return open_into(f, path, mode) ? f : 0;
}
static unsigned tmp_seq;
char *tmpnam(char *s) {
    static char name[L_tmpnam];
    char *o = s ? s : name;
    unsigned t = 0; jt_time(&t);
    snprintf(o, L_tmpnam, "tmp%u_%u", t % 100000, ++tmp_seq);
    return o;
}
FILE *tmpfile(void) {
    char n[L_tmpnam]; tmpnam(n);
    FILE *f = fopen(n, "w+");
    if (f) f->temp = strdup(n);
    return f;
}
int remove(const char *path) { char pb[128]; int r = jt_unlink(plain_path(path, pb, sizeof pb)); if (r < 0) { errno = ENOENT; return -1; } return 0; }
int rename(const char *from, const char *to) {   /* no rename call: copy, then remove the old one */
    FILE *a = fopen(from, "r");
    if (!a) return -1;
    FILE *b = fopen(to, "w");
    if (!b) { fclose(a); return -1; }
    char buf[1024]; size_t n; int bad = 0;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) { bad = 1; break; }
    bad |= ferror(a); fclose(a);
    if (fclose(b) || bad) { remove(to); errno = EIO; return -1; }
    return remove(from);
}
void perror(const char *s) { if (s && *s) fprintf(stderr, "%s: %s\n", s, strerror(errno)); else fprintf(stderr, "%s\n", strerror(errno)); }


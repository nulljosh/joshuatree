/* M3d: the file calls of user/jtsys.h for the one EL0 app, with the i386 semantics docs/ARCHITECTURE.md gives them (the
   same errnos, the open() limit (8 KB, 64 KB since 22.2.0), 255 bytes a read or write, five descriptors, 3 to 7; NFDS since). They run over drivers/fat.c on
   the partition emmc.c mounted: the Pi's SD card, or the virtio disk on QEMU's virt machine. An app's paths are relative
   to the card's JT/ folder, its root: Notes asks for "NOTES/NOTES/N0000001.TXT" and gets JT/NOTES/NOTES/N0000001.TXT. No
   leading slash, no "." or ".." parts, at most 63 bytes and 8 parts, so nothing outside JT/ is reachable, the boot files
   least of all. Every user pointer goes through main.c's span checks before a byte moves, one byte at a time for a path.

   A descriptor is a whole-file buffer, as on i386: open loads the file (65536 bytes at most since 22.2.0, a bigger one is -EINVAL), read
   and write work on the buffer at the descriptor's offset, and close writes it back with fat_replace_file and reads it
   back to compare (-EIO when they differ). The kernel's heap never frees, so the five buffers are static. An app that
   exits or faults has its descriptors closed for it, the flush included (main.c app_end).

   fat.c has one current directory for the whole kernel. A call walks from the root into JT/ and down the path, then puts
   the cursor back where it found it (fat_cwd_set), so the Terminal's ls and cat still start at the root. That is only
   safe because one EL0 app runs at a time and is only ever parked at a yield, never inside a call: two apps, or an app
   preempted mid-call, would need fat.c's state per caller first. */
#include "emmc.h"
#include "accounts.h"
#include "home.h"
#include "kmain.h"   /* APP_SLOTS, for JT_SYS_ARGS */
#include "../../drivers/fat.h"

int user_in_range(unsigned long a, unsigned long n);   /* main.c: memory the app may have the kernel read */
int user_writable(unsigned long a, unsigned long n);   /* main.c: memory the kernel may store into for it (never code) */

#define EIO     5
#define EACCES 13
#define EBADF   9
#define EAGAIN 11
#define EFAULT 14
#define EINVAL 22
#define EISDIR 21
#define EMFILE 24
#define EFBIG  27
#define ENOSPC 28
#define ESPIPE 29
#define ENOENT  2
#define ENOSYS 38
#define O_ACCMODE 0x003
#define O_WRONLY  0x001
#define O_CREAT   0x040
#define O_TRUNC   0x200
#define O_APPEND  0x400
#define IO_MAX 255                 /* bytes a read or write moves per call */
#define OPEN_MAX_FILE 65536        /* 22.2.0: 64 KB, for Lua's test files (8 KB before) */
#define PATH_MAX 63                /* bytes of path, the NUL not counted */
#define PATH_DEPTH 8
#define FIRST_FD 3
#define NFDS 32                    /* 4.0: several apps at once, each with a few; 32 since 22.2.0 (12 before): Lua opens 15 before its collector closes them */
#define READDIR_MAX 64
#define DIRENT_NAME 32             /* struct jt_dirent { char name[32]; unsigned size, is_dir; }: 40 bytes, no pointers, the same on LP64 */
#define READFILE_CAP_MAX (6u << 20)

unsigned ufile_owner;   /* 4.0: the app (slot + 1) whose calls these are, set by main.c before each run; 0 is the boot self-test */
struct ufd { unsigned owner; int used, dirty, stale; unsigned size, pos, flags; char home[HOME_DIR_MAX + 1]; char name[PATH_MAX + 1]; char data[OPEN_MAX_FILE + 1]; };
static struct ufd fds[NFDS];
static char back[OPEN_MAX_FILE + 1];   /* close's read-back */
static long copy_path(unsigned long a, char *out) {   /* -EFAULT off the app's memory, -EINVAL with no NUL in 64 bytes */
    for (unsigned i = 0; i <= PATH_MAX; i++) {
        if (!user_in_range(a + i, 1)) return -EFAULT;
        out[i] = ((const char *)a)[i];
        if (!out[i]) return 0;
    }
    return -EINVAL;
}
/* 23.1.0: unveil, after OpenBSD's. Each app (by ufile_owner) has up to VEIL_MAX paths it named with JT_SYS_UNVEIL, each
   with its perms; once it has named one, or locked the list, a path it did not name is not there (-ENOENT) and one named
   without the perm a call needs is -EACCES. The closest named folder decides, so "NOTES" with r and "NOTES/DRAFTS" with
   rwc lets it write drafts and only read the rest. Paths are the app's own, relative to its root, and can hold no "." or
   ".." part, so a prefix match on whole parts is the whole story; FAT names match whatever the case. */
#define VEIL_MAX 8
#define EPERM 1
#define E2BIG 7
#define V_R 1u
#define V_W 2u
#define V_C 4u
static struct { char path[PATH_MAX + 1]; unsigned perms; } veil[APP_SLOTS + 1][VEIL_MAX];
static unsigned char veil_n[APP_SLOTS + 1], veil_locked[APP_SLOTS + 1];
void ufile_veil_reset(unsigned owner) { veil_n[owner] = 0; veil_locked[owner] = 0; }   /* main.c, as an app loads */
static char up(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static unsigned veil_match(const char *v, const char *path) {   /* parts of path v covers (1 + its length), 0 for none */
    unsigned i = 0;
    if (!v[0]) return 1;   /* "": the whole root */
    while (v[i] && up(v[i]) == up(path[i])) i++;
    return !v[i] && (!path[i] || path[i] == '/') ? i + 1 : 0;
}
static long veil_check(const char *path, unsigned need) {
    unsigned o = ufile_owner, best = 0, perms = 0;
    if (!veil_n[o] && !veil_locked[o]) return 0;
    for (unsigned i = 0; i < veil_n[o]; i++) { unsigned m = veil_match(veil[o][i].path, path); if (m > best) { best = m; perms = veil[o][i].perms; } }
    if (!best) return -ENOENT;
    return (need & ~perms) ? -EACCES : 0;
}
static long copy_veiled(unsigned long a, char *out, unsigned need) {
    long err = copy_path(a, out);
    return err ? err : veil_check(out, need);
}
static long u_unveil(unsigned long upath, unsigned long uperms) {
    unsigned o = ufile_owner;
    if (!upath && !uperms) { veil_locked[o] = 1; return 0; }
    if (veil_locked[o]) return -EPERM;
    char path[PATH_MAX + 1], pr[8];
    long err = copy_path(upath, path);
    if (err) return err;
    unsigned perms = 0;
    for (unsigned i = 0;; i++) {
        if (i == sizeof pr || !user_in_range(uperms + i, 1)) return i == sizeof pr ? -EINVAL : -EFAULT;
        char c = ((const char *)uperms)[i];
        if (!c) break;
        if (c == 'r') perms |= V_R; else if (c == 'w') perms |= V_W; else if (c == 'c') perms |= V_C; else return -EINVAL;
    }
    unsigned n = 0; while (path[n]) n++;
    while (n && path[n - 1] == '/') path[--n] = 0;   /* "NOTES/" is "NOTES" */
    if (path[0] == '/') return -EINVAL;
    for (unsigned i = 0, s = 0; i <= n; i++) if (i == n || path[i] == '/') {   /* no empty, "." or ".." part, as path_enter */
        unsigned len = i - s;
        if (n && (!len || (len == 1 && path[s] == '.') || (len == 2 && path[s] == '.' && path[s + 1] == '.'))) return -EINVAL;
        s = i + 1;
    }
    for (unsigned i = 0; i < veil_n[o]; i++) {
        const char *v = veil[o][i].path; unsigned k = 0;
        while (v[k] && up(v[k]) == up(path[k])) k++;
        if (!v[k] && !path[k]) { veil[o][i].perms = perms; return 0; }   /* named again: the new perms */
    }
    if (veil_n[o] == VEIL_MAX) return -E2BIG;
    for (unsigned i = 0; i <= n; i++) veil[o][veil_n[o]].path[i] = path[i];
    veil[o][veil_n[o]++].perms = perms;
    return 0;
}
static unsigned saved_cwd;
static void path_leave(void) { fat_cwd_set(saved_cwd); }
/* Split `path` in place and stand in the folder that holds its last `keep` parts (1: a file or folder to open, make or
   remove; 0: a folder to list), starting from JT/ (made first when `make`), or from the signed-in person's JT/HOME/<name>/
   (`home`, made too) when there are accounts. *leaf is what is left. On an error nothing has
   moved. */
unsigned ufile_shared;   /* 16.2.0: the app (slot + 1) whose root is JT/ itself whoever is signed in: plankc, while it builds Samantha's app (main.c userrun_wait) */
static const char *cur_home(char *buf) { return !(ufile_shared && ufile_shared == ufile_owner) && home_mine(buf) ? buf : 0; }   /* 4.11.0: the signed-in person's folder name, 0 with no accounts */
static long path_enter(char *path, int keep, char **leaf, int make, const char *home) {
    char *comp[PATH_DEPTH + 1];
    int n = 0;
    *leaf = path;
    if (path[0] == '/') return -EINVAL;
    if (path[0]) {
        for (char *p = path;;) {
            if (n > PATH_DEPTH) return -EINVAL;
            comp[n++] = p;
            char *q = p;
            while (*q && *q != '/') q++;
            long len = q - p;
            if (len == 0 || (len == 1 && p[0] == '.') || (len == 2 && p[0] == '.' && p[1] == '.')) return -EINVAL;
            if (!*q) break;
            *q = 0;
            p = q + 1;
        }
    }
    if (n < keep || n - keep > PATH_DEPTH) return -EINVAL;
    if (n == 1 && accounts_protected(comp[0])) return -EACCES;   /* 4.10.0: JT/USERS.TXT and JT/SUDOERS.TXT belong to the account commands, not to an app */
    if (!sd_ready()) return -ENOENT;   /* no card: nothing is there */
    saved_cwd = fat_cwd_get();
    fat_cwd_set(0);
    if (!sd_enter_jt(make)) { path_leave(); return -ENOENT; }
    if (home && !home_in(home, make)) { path_leave(); return -ENOENT; }   /* 4.11.0: with accounts the app's root is JT/HOME/<name>/, never the shared JT/ */
    for (int i = 0; i < n - keep; i++) if (!fat_chdir(comp[i])) { path_leave(); return -ENOENT; }
    *leaf = n ? comp[n - 1] : path;
    return 0;
}
/* 22.2.0: descriptors on one file see each other's writes, as POSIX promises and Lua's files.lua checks (one descriptor
   writing unbuffered, another reading). A write, a close's write-back or a writefile marks every other descriptor on that
   path stale; a stale one, before its next read or seek, takes the bytes of a sibling still holding unsaved writes, or
   reads the card again. One holding unsaved writes of its own keeps them. */
static int same_file(const struct ufd *a, const char *name, const char *home) {
    for (int i = 0; ; i++) { if (a->name[i] != name[i]) return 0; if (!name[i]) break; }
    for (int i = 0; ; i++) { char h = home ? home[i] : 0; if (a->home[i] != h) return 0; if (!h) break; }
    return 1;
}
static void mark_others(const struct ufd *g, const char *name, const char *home) {
    for (int i = 0; i < NFDS; i++) if (fds[i].used && &fds[i] != g && same_file(&fds[i], name, home)) fds[i].stale = 1;
}
static void refresh(struct ufd *f) {
    if (!f->stale) return;
    f->stale = 0;
    if (f->dirty) return;
    for (int i = 0; i < NFDS; i++) {
        struct ufd *g = &fds[i];
        if (g->used && g != f && g->dirty && same_file(g, f->name, f->home[0] ? f->home : 0)) {
            for (unsigned k = 0; k < g->size; k++) f->data[k] = g->data[k];
            f->size = g->size;
            if (f->pos > f->size) f->pos = f->size;
            return;
        }
    }
    char walk[PATH_MAX + 1], *leaf;
    for (int i = 0; i <= PATH_MAX; i++) { walk[i] = f->name[i]; if (!f->name[i]) break; }
    if (path_enter(walk, 1, &leaf, 0, f->home[0] ? f->home : 0)) return;
    int n = fat_read_file(leaf, f->data, OPEN_MAX_FILE + 1);
    path_leave();
    if (n < 0 || n > OPEN_MAX_FILE) return;   /* gone or too big now: keep what was read */
    f->size = (unsigned)n;
    if (f->pos > f->size) f->pos = f->size;
}
static struct ufd *fd_of(unsigned long fd) { return fd >= FIRST_FD && fd < FIRST_FD + NFDS && fds[fd - FIRST_FD].used && fds[fd - FIRST_FD].owner == ufile_owner ? &fds[fd - FIRST_FD] : 0; }   /* an app's own descriptors only */

static long u_open(unsigned long upath, unsigned long flags) {
    if (flags & ~(unsigned long)(O_ACCMODE | O_CREAT | O_TRUNC | O_APPEND)) return -EINVAL;
    unsigned acc = (unsigned)(flags & O_ACCMODE);
    if (acc == O_ACCMODE) return -EINVAL;
    if (!acc && (flags & (O_CREAT | O_TRUNC | O_APPEND))) return -EINVAL;   /* nothing is written back from a read-only fd */
    char name[PATH_MAX + 1], walk[PATH_MAX + 1], *leaf;
    long err = copy_veiled(upath, name, ((flags & O_ACCMODE) != O_WRONLY ? V_R : 0) | ((flags & (O_ACCMODE | O_TRUNC | O_APPEND)) ? V_W : 0) | ((flags & O_CREAT) ? V_C : 0));
    if (err) return err;
    int slot = -1;
    for (int i = 0; i < NFDS; i++) if (!fds[i].used) { slot = i; break; }
    if (slot < 0) return -EMFILE;
    struct ufd *f = &fds[slot];
    char hb[HOME_DIR_MAX + 1];
    const char *home = cur_home(hb);
    for (int i = 0; i <= PATH_MAX; i++) { walk[i] = name[i]; if (!name[i]) break; }
    if ((err = path_enter(walk, 1, &leaf, (flags & O_CREAT) != 0, home))) return err;
    int n = fat_read_file(leaf, f->data, OPEN_MAX_FILE + 1);
    if (n > OPEN_MAX_FILE) { path_leave(); return -EINVAL; }   /* bigger than one open holds: refused, never cut */
    int exists = n >= 0;   /* 22.2.0: an empty file opens (fat_read_file is -1 only when there is none); before, empty read as missing, as on i386 */
    if (!exists && !(flags & O_CREAT)) { path_leave(); return -ENOENT; }
    if (!exists && !fat_replace_file(leaf, "", 0)) { path_leave(); return -ENOSPC; }   /* O_CREAT lands now */
    path_leave();
    /* O_TRUNC of a file that exists lands at close with the new bytes, in one fat_replace_file, so a power cut
       before close leaves the old file, never an empty one (4.13.0) */
    f->used = 1; f->dirty = exists && (flags & O_TRUNC); f->owner = ufile_owner; f->flags = (unsigned)flags; f->stale = 0;
    f->size = exists && !(flags & O_TRUNC) ? (unsigned)n : 0;
    f->pos = flags & O_APPEND ? f->size : 0;
    for (int i = 0; i <= PATH_MAX; i++) { f->name[i] = name[i]; if (!name[i]) break; }
    for (int i = 0; i <= HOME_DIR_MAX; i++) f->home[i] = home ? home[i] : 0;   /* the flush goes where the open went, whoever is signed in by then */
    return FIRST_FD + slot;
}
static long u_read(unsigned long fd, unsigned long buf, unsigned long len) {
    if (len > IO_MAX) len = IO_MAX;
    if (!len) return 0;
    if (!user_writable(buf, len)) return -EFAULT;   /* the buffer before the descriptor, as i386 */
    if (fd == 0) return -EAGAIN;                    /* no keyboard stream on ARM: nothing is ever queued */
    struct ufd *f = fd_of(fd);
    if (!f || (f->flags & O_ACCMODE) == O_WRONLY) return -EBADF;
    refresh(f);
    unsigned n = f->size - f->pos < len ? f->size - f->pos : (unsigned)len;
    for (unsigned i = 0; i < n; i++) ((char *)buf)[i] = f->data[f->pos + i];
    f->pos += n;
    return n;
}
static long u_write(unsigned long fd, unsigned long buf, unsigned long len) {
    if (len > IO_MAX) len = IO_MAX;
    struct ufd *f = fd_of(fd);
    if (!f || !(f->flags & O_ACCMODE)) return -EBADF;
    if (f->flags & O_APPEND) f->pos = f->size;
    if (!len) return 0;
    if (f->pos + len > OPEN_MAX_FILE) return -EFBIG;   /* nothing written, never a short write */
    if (!user_in_range(buf, len)) return -EFAULT;
    for (unsigned i = 0; i < len; i++) f->data[f->pos + i] = ((const char *)buf)[i];
    f->pos += (unsigned)len;
    if (f->pos > f->size) f->size = f->pos;
    f->dirty = 1;
    mark_others(f, f->name, f->home[0] ? f->home : 0);
    return (long)len;
}
static long u_lseek(unsigned long fd, int off, unsigned long whence) {
    if (fd < FIRST_FD) return -ESPIPE;   /* 0, 1 and 2 are streams */
    struct ufd *f = fd_of(fd);
    if (!f) return -EBADF;
    refresh(f);
    long base = whence == 0 ? 0 : whence == 1 ? (long)f->pos : whence == 2 ? (long)f->size : -1;
    if (base < 0) return -EINVAL;
    long np = base + off;
    if (np < 0 || np > (long)f->size) return -EINVAL;   /* past the end would be a hole of bytes nobody wrote */
    f->pos = (unsigned)np;
    return np;
}
static long flush(struct ufd *f) {   /* the buffer back to the card, then read back and compared */
    if (!f->dirty) return 0;
    char walk[PATH_MAX + 1], *leaf;
    for (int i = 0; i <= PATH_MAX; i++) { walk[i] = f->name[i]; if (!f->name[i]) break; }
    if (path_enter(walk, 1, &leaf, 0, f->home[0] ? f->home : 0)) return -EIO;   /* its folder went away since open */
    int ok = fat_replace_file(leaf, f->data, f->size), n = ok ? fat_read_file(leaf, back, sizeof back) : -1;
    path_leave();
    if (n < 0 || (unsigned)n != f->size) return -EIO;
    for (unsigned i = 0; i < f->size; i++) if (back[i] != f->data[i]) return -EIO;
    f->dirty = 0;
    mark_others(f, f->name, f->home[0] ? f->home : 0);
    return 0;
}
static long u_close(unsigned long fd) {   /* the descriptor goes even when the flush fails */
    struct ufd *f = fd_of(fd);
    if (!f) return -EBADF;
    long err = flush(f);
    f->used = 0;
    return err;
}
static unsigned char stage[READDIR_MAX][DIRENT_NAME + 8];
static unsigned dir_total;
static void collect(const char *name, unsigned size, int is_dir) {
    unsigned i = dir_total++, k = 0;
    if (i >= READDIR_MAX) return;   /* counted, not stored: the answer says the listing was cut */
    unsigned char *d = stage[i];
    for (; name[k] && k < DIRENT_NAME - 1; k++) d[k] = (unsigned char)name[k];
    for (; k < DIRENT_NAME; k++) d[k] = 0;
    if (is_dir) size = 0;
    for (int b = 0; b < 4; b++) { d[DIRENT_NAME + b] = (unsigned char)(size >> 8 * b); d[DIRENT_NAME + 4 + b] = b ? 0 : is_dir != 0; }
}
static long u_readdir(unsigned long upath, unsigned long out, unsigned long max) {
    char walk[PATH_MAX + 1], *leaf;
    long err = copy_veiled(upath, walk, V_R);
    if (err) return err;
    if (max > READDIR_MAX) max = READDIR_MAX;
    if (max && !user_writable(out, max * (DIRENT_NAME + 8))) return -EFAULT;   /* the whole array, before anything runs */
    if (walk[0] == '.' && !walk[1]) walk[0] = 0;
    char hb[HOME_DIR_MAX + 1];
    if ((err = path_enter(walk, 0, &leaf, 0, cur_home(hb)))) return err;
    dir_total = 0;
    fat_list(collect);
    path_leave();
    unsigned n = dir_total < max ? dir_total : (unsigned)max;
    for (unsigned i = 0; i < n; i++) for (unsigned b = 0; b < DIRENT_NAME + 8; b++) ((unsigned char *)out)[i * (DIRENT_NAME + 8) + b] = stage[i][b];
    return dir_total;
}
static long u_mkdir(unsigned long upath) {
    char walk[PATH_MAX + 1], *leaf;
    long err = copy_veiled(upath, walk, V_C);
    if (err) return err;
    char hb[HOME_DIR_MAX + 1];
    if ((err = path_enter(walk, 1, &leaf, 1, cur_home(hb)))) return err;
    int ok = fat_mkdir(leaf);
    path_leave();
    return ok ? 0 : -ENOSPC;   /* a taken name, a full card or a full folder: fat.c answers only yes or no */
}
static long u_unlink(unsigned long upath) {
    char walk[PATH_MAX + 1], *leaf;
    long err = copy_veiled(upath, walk, V_C);
    if (err) return err;
    char hb[HOME_DIR_MAX + 1];
    if ((err = path_enter(walk, 1, &leaf, 0, cur_home(hb)))) return err;
    if (fat_chdir(leaf)) { path_leave(); return -EISDIR; }   /* a folder: never removed through unlink */
    int ok = fat_delete(leaf);
    path_leave();
    return ok ? 0 : -ENOENT;
}
int feeds_read(const char *leaf, char *buf, unsigned cap);   /* feeds.c */
static long u_readfile(unsigned long upath, unsigned long buf, unsigned long cap) {
    if (!cap || cap > READFILE_CAP_MAX) return -EINVAL;
    char walk[PATH_MAX + 1], *leaf;
    long err = copy_veiled(upath, walk, V_R);
    if (err) return err;
    if (!user_writable(buf, cap)) return -EFAULT;
    char hb[HOME_DIR_MAX + 1];
    int n = feeds_read(walk, (char *)buf, (unsigned)cap);   /* 7.6.0: Stocks' live quotes, kept in RAM by feeds.c */
    if (n >= 0) return n;
    if ((err = path_enter(walk, 1, &leaf, 0, cur_home(hb)))) return err;
    n = fat_read_file(leaf, (void *)buf, (unsigned)cap);
    path_leave();
    return n > 0 ? n : -ENOENT;
}

/* SYS_READAT (403, 6.1.0): len bytes of a file from byte off, into a user buffer, through fat_read_at; Movies streams
   clips bigger than READFILE's 6 MB with it. The argument block and the whole buffer are checked before anything runs. */
struct readat_args { unsigned long buf; unsigned int off, len; };
/* 30.1.0: whole sectors that lie together come off the card in one command, 64 KB at a time, and not one command each:
   Music opens a WAV of 40 MB with this. The bounce buffer is the kernel's own, since an app's pages are scattered. */
static int read_runs(const char *leaf, unsigned off, unsigned char *out, unsigned len) {
    static unsigned char run[64 * 1024] __attribute__((aligned(64)));
    unsigned at = 0;
    while (at < len) {
        unsigned lba, left = len - at; int n = left >= 1024 && !((off + at) % 512) ? fat_extent(leaf, off + at, left < sizeof run ? left : sizeof run, &lba) : -1;
        n = n > 0 ? n & ~511 : n;
        if (n > 0 && sd_read_run(lba, (unsigned)n / 512, run)) { for (int i = 0; i < n; i++) out[at + (unsigned)i] = run[i]; at += (unsigned)n; continue; }
        unsigned step = (off + at) % 512 ? 512 - (off + at) % 512 : 0;   /* up to the next whole sector, or the tail */
        if (!step || step > left) step = left < 4096 ? left : 4096;
        if ((n = fat_read_at(leaf, off + at, out + at, step)) <= 0) return at ? (int)at : n;
        at += (unsigned)n;
        if ((unsigned)n < step) break;   /* the end of the file */
    }
    return (int)at;
}
static long u_readat(unsigned long upath, unsigned long uargs) {
    if (!user_writable(uargs, sizeof(struct readat_args))) return -EFAULT;
    struct readat_args a = *(const struct readat_args *)uargs;
    if (!a.len || a.len > READFILE_CAP_MAX) return -EINVAL;
    char walk[PATH_MAX + 1], *leaf;
    long err = copy_veiled(upath, walk, V_R);
    if (err) return err;
    if (!user_writable(a.buf, a.len)) return -EFAULT;
    char hb[HOME_DIR_MAX + 1];
    if ((err = path_enter(walk, 1, &leaf, 0, cur_home(hb)))) return err;
    int n = read_runs(leaf, a.off, (unsigned char *)a.buf, a.len);
    path_leave();
    return n < 0 ? -ENOENT : n;
}

/* JT_SYS_WRITEFILE (405, 6.69.0): a whole file from one user buffer, READFILE's twin, for output past what one open holds
   (plankc's assembly). The path rules are open's with O_CREAT, the bytes land in one fat_replace_file, so a cut leaves the
   old file or the new one. */
static long u_writefile(unsigned long upath, unsigned long buf, unsigned long len) {
    if (len > READFILE_CAP_MAX) return -EFBIG;
    if (len && !user_in_range(buf, len)) return -EFAULT;
    char walk[PATH_MAX + 1], *leaf;
    long err = copy_veiled(upath, walk, V_W | V_C);
    if (err) return err;
    char name[PATH_MAX + 1];
    for (int i = 0; i <= PATH_MAX; i++) { name[i] = walk[i]; if (!walk[i]) break; }
    char hb[HOME_DIR_MAX + 1];
    if ((err = path_enter(walk, 1, &leaf, 1, cur_home(hb)))) return err;
    int ok = fat_replace_file(leaf, (const void *)buf, (unsigned)len);
    if (ok) mark_others(0, name, cur_home(hb));   /* 22.2.0: descriptors open on it read it again */
    path_leave();
    return ok ? (long)len : -ENOSPC;
}

/* JT_SYS_ARGS (404, 6.69.0): the words after `userrun NAME`, for the app that slot runs. cmd.c hands them over before the
   start, app_start gives them to the slot it picks, so an app opened any other way (Spotlight, the dock) has none. */
#define ARGS_MAX 255
static char args_next[ARGS_MAX + 1];
static unsigned args_next_n;
static char args_of[APP_SLOTS + 1][ARGS_MAX + 1];
static unsigned args_n[APP_SLOTS + 1];
void ufile_args_next(const char *s, unsigned n) {
    if (n > ARGS_MAX) n = ARGS_MAX;
    for (unsigned i = 0; i < n; i++) args_next[i] = s[i];
    args_next_n = n;
}
void ufile_args_start(unsigned slot) {
    for (unsigned i = 0; i < args_next_n; i++) args_of[slot + 1][i] = args_next[i];
    args_n[slot + 1] = args_next_n;
    args_next_n = 0;
}
/* JT_SYS_LAUNCH_REQUEST (396, 7.7.0 on the Pi): an app asks the desktop to open a table app by name, with ARG as that
   app's words (Files opens a song in Music). Only kept here; main.c's app_tick opens it between app turns, never inside
   one. app_dock takes table names only, so nothing on the card is started this way. */
static char launch_name[PATH_MAX + 1], launch_arg[PATH_MAX + 1];
static long u_launch(unsigned long uname, unsigned long uarg) {
    char nm[PATH_MAX + 1], ar[PATH_MAX + 1];
    long err = copy_path(uname, nm);
    if (err) return err;
    ar[0] = 0;
    if (uarg && (err = copy_path(uarg, ar))) return err;
    unsigned n = 0; while (nm[n]) n++;
    if (!n || n > 15) return -EINVAL;
    for (unsigned i = 0; i <= n; i++) launch_name[i] = nm[i];
    for (unsigned i = 0; i <= PATH_MAX && (launch_arg[i] = ar[i]); i++) ;
    return 0;
}
/* JT_SYS_FEED (406, 7.7.0): an app asks for a live feed in RAM. 1 is Stocks with its own watchlist, up to 8 symbols of
   capital letters, digits, dots and dashes between commas; anything else is refused before it reaches a URL. */
int feeds_stocks_for(const char *syms);   /* feeds.c */
static long u_feed(unsigned long kind, unsigned long uarg) {
    char a[8 * 11];   /* 8 symbols of up to 10, 7 commas and the NUL: longer than a path, so not copy_path */
    if (kind != 1) return -EINVAL;
    unsigned n = 0, commas = 0, len = 0;
    for (;; n++) {
        if (n >= sizeof a) return -EINVAL;
        if (!user_in_range(uarg + n, 1)) return -EFAULT;
        char c = a[n] = ((const char *)uarg)[n];
        if (!c) break;
        if (c == ',') { if (!len) return -EINVAL; commas++; len = 0; continue; }
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-') || ++len > 10 || (len == 1 && (c == '.' || c == '-'))) return -EINVAL;   /* the Worker's rule */
    }
    if (!len || commas > 7) return -EINVAL;
    return feeds_stocks_for(a) ? 0 : -EIO;
}
/* JT_SYS_NOTIFY (413, 13.7.0): one line for the menu bar, under the app's own name so an app cannot pass for the system. Kept here
   and shown by app_tick between app turns, as a launch is; a newer one replaces one not shown yet. */
static char notify_line[64];
/* 13.13.0, JT_SYS_PRINT (title, text, len): the text as a PDF on the first printer that answers (print.c), so an app
   prints without knowing about IPP or mDNS. 0 when the printer took it, -EIO when none answered or it said no. Up to
   32 KB; print.c's lines go to the UART, not the Terminal. ponytail: the call blocks the loop while it asks and sends,
   a few seconds at most; a background job when apps print big things. */
int print_find(char *name, unsigned ncap, char *host, unsigned hcap, unsigned *port, char *path, unsigned pcap);
int print_text(const char *host, unsigned short port, const char *path, const char *user, const char *job, const char *text, unsigned len);
extern void (*cmd_out)(const char *s);
void uart_puts(const char *s);
void *kmalloc(unsigned int n); void kfree(void *p);
long ufile_print(unsigned long utitle, unsigned long utext, unsigned long len, const char *user) {
    char t[PATH_MAX + 1], name[64], host[20], path[48]; unsigned port;
    int ask_busy(void);   /* ask.c: Samantha's request holds the one connection and the heap */
    if (ask_busy()) return -EAGAIN;
    long err = copy_path(utitle, t);
    if (err) return err;
    if (len > 32768 || !user_in_range(utext, len)) return -EFAULT;
    char *k = kmalloc((unsigned)len + 1);
    if (!k) return -EIO;
    for (unsigned long i = 0; i < len; i++) k[i] = ((const char *)utext)[i];
    void (*saved)(const char *) = cmd_out; cmd_out = uart_puts;
    long r = -EIO;
    if (print_find(name, sizeof name, host, sizeof host, &port, path, sizeof path)) {
        uart_puts("print: found "); uart_puts(name); uart_puts("\n");
        if (print_text(host, (unsigned short)port, path, user, t, k, (unsigned)len)) r = 0;
    } else uart_puts("print: no printer answered\n");
    cmd_out = saved;
    kfree(k);
    return r;
}
long ufile_notify(unsigned long utext, const char *app) {
    char t[PATH_MAX + 1];
    long err = copy_path(utext, t);
    if (err) return err;
    if (!t[0]) return -EINVAL;
    unsigned n = 0;
    while (*app && n < 16) notify_line[n++] = *app++;
    notify_line[n++] = ':'; notify_line[n++] = ' ';
    for (unsigned i = 0; t[i] && n < sizeof notify_line - 1; i++) notify_line[n++] = (t[i] < ' ' || t[i] > '~') ? '?' : t[i];
    notify_line[n] = 0;
    return 0;
}
int ufile_notify_take(char *out) {   /* main.c: 1 and the line, once */
    if (!notify_line[0]) return 0;
    for (unsigned i = 0; i < sizeof notify_line; i++) out[i] = notify_line[i];
    notify_line[0] = 0;
    return 1;
}
int ufile_launch_take(char *name, char *arg) {   /* main.c: 1 and the request, once */
    if (!launch_name[0]) return 0;
    for (unsigned i = 0; i <= PATH_MAX; i++) { name[i] = launch_name[i]; arg[i] = launch_arg[i]; }
    launch_name[0] = 0;
    return 1;
}
static long u_args(unsigned long buf, unsigned long cap) {
    if (ufile_owner > APP_SLOTS) return -EINVAL;
    unsigned n = args_n[ufile_owner];
    if (cap < n) n = (unsigned)cap;
    if (n && !user_writable(buf, n)) return -EFAULT;
    for (unsigned i = 0; i < n; i++) ((char *)buf)[i] = args_of[ufile_owner][i];
    return n;
}

/* main.c's exc_el0_sync: the file calls, by user/jtsys.h's numbers; -ENOSYS for anything else. */
long ufile_syscall(unsigned long n, unsigned long a0, unsigned long a1, unsigned long a2) {
    switch (n) {
    case 3:   return u_read(a0, a1, a2);
    case 4:   return u_write(a0, a1, a2);
    case 5:   return u_open(a0, a1);
    case 6:   return u_close(a0);
    case 19:  return u_lseek(a0, (int)a1, a2);
    case 388: return u_readdir(a0, a1, a2);
    case 389: return u_mkdir(a0);
    case 390: return u_unlink(a0);
    case 396: return u_launch(a0, a1);
    case 406: return u_feed(a0, a1);
    case 401: return u_readfile(a0, a1, a2);
    case 403: return u_readat(a0, a1);
    case 404: return u_args(a0, a1);
    case 405: return u_writefile(a0, a1, a2);
    case 422: return u_unveil(a0, a1);   /* 23.1.0 */
    }
    return -ENOSYS;
}
/* An app ended (exit, fault or its red dot): every descriptor it left open is closed, written back first. */
void ufile_release(void) {
    for (int i = 0; i < NFDS; i++) if (fds[i].used && fds[i].owner == ufile_owner) u_close(FIRST_FD + (unsigned long)i);
}
/* Power (4.16.0): every descriptor with unwritten bytes goes to the card before a restart or shutdown; returns how many were
   written, -1 when one failed. The descriptors stay open (the machine is about to go), so nothing here frees anything. */
int ufile_sync(void) {
    int n = 0, bad = 0;
    for (int i = 0; i < NFDS; i++) if (fds[i].used && fds[i].dirty) { if (flush(&fds[i])) bad = 1; else n++; }
    return bad ? -1 : n;
}
/* The power check's build (main.c POWER_FILE_TEST) calls this: a file an app wrote and has not closed, as Notes is mid-save. */
void ufile_selftest_dirty(const char *name, const char *text) {
    struct ufd *f = &fds[NFDS - 1];
    unsigned n = 0, k = 0;
    while (text[n] && n < 64) { f->data[n] = text[n]; n++; }
    for (; name[k] && k < PATH_MAX; k++) f->name[k] = name[k];
    f->name[k] = 0; f->home[0] = 0;
    f->used = f->dirty = 1; f->owner = 0; f->flags = O_WRONLY; f->size = f->pos = n;
}
/* Folders an app expects before it runs, made inside JT/ (JT/ too) when missing: Notes gets NOTES/NOTES, its default
   folder, as i386's notes_check_support makes it. Without NOTES/ it would fall back to loose files in its root. */
void ufile_mkdirs(const char *path) {
    char walk[PATH_MAX + 1], *leaf;
    unsigned i = 0;
    for (; path[i] && i < PATH_MAX; i++) walk[i] = path[i];
    walk[i] = 0;
    char hb[HOME_DIR_MAX + 1];
    const char *home = cur_home(hb);
    if (path_enter(walk, 0, &leaf, 1, home) == 0) { path_leave(); return; }   /* all there already */
    for (unsigned k = 0; k <= i; k++) {   /* one more part at a time */
        if (path[k] != '/' && path[k]) continue;
        for (unsigned j = 0; j < k; j++) walk[j] = path[j];
        walk[k] = 0;
        if (path_enter(walk, 1, &leaf, 1, home)) return;
        fat_mkdir(leaf);   /* fails harmlessly when it is there */
        path_leave();
    }
}
/* 16.2.0: "take a note" and "remind me to" (ask.c). Both land where the app looks, in the app root (JT/, or JT/HOME/<name>/ with
   accounts). A note is the first free NOTES/NOTES/Nnnnnnnn.TXT, its first line the title. A reminder joins REMINDER.TXT above the
   done ones, in user/remindpi.c's format. 1 when written; remind_add says 2 when the list is full. */
#define REMIND_N 24      /* user/remindpi.c MAXR and TEXT_N - 1 */
#define REMIND_LEN 47
void app_reload(const char *name);   /* appwin.c */
/* 30.7.0, for 34: what the last writer below should have left on the card, and whether it is there. Read back from the file, on its own
   path, so a write that said yes and kept nothing is caught. samplan.h asks after each step. */
static char pf_path[32], pf_text[60]; static unsigned pf_n; static int pf_not;
void proof_clear(void) { pf_path[0] = 0; }
static void proof_of(const char *path, const char *t, unsigned n, int gone) {
    unsigned i = 0; for (; path[i] && i < sizeof pf_path - 1; i++) pf_path[i] = path[i];
    pf_path[i] = 0; pf_n = n < sizeof pf_text ? n : sizeof pf_text; pf_not = gone;
    for (i = 0; i < pf_n; i++) pf_text[i] = t[i];
}
int proof_holds(void) {   /* 1 it is there, 0 it is not, -1 nothing was to be written */
    static char b[2048]; char walk[32], *leaf, hb[HOME_DIR_MAX + 1]; int found = 0;
    if (!pf_path[0]) return -1;
    for (unsigned i = 0; i < sizeof walk; i++) walk[i] = pf_path[i];
    if (path_enter(walk, 1, &leaf, 0, cur_home(hb))) return pf_not;
    for (unsigned at = 0; !found; ) {
        int got = fat_read_at(leaf, at, b, sizeof b); if (got <= 0) break;
        for (int i = 0; !found && i + (int)pf_n <= got; i++) { unsigned k = 0; while (k < pf_n && b[i + (int)k] == pf_text[k]) k++; found = k == pf_n; }
        if (got < (int)sizeof b) break;
        at += sizeof b - sizeof pf_text;
    }
    path_leave();
    return found != pf_not;
}
int note_add(const char *t, unsigned n) {
    char p[32] = "NOTES/NOTES/N0000000.TXT", walk[32], *leaf, c, hb[HOME_DIR_MAX + 1];
    if (!n || !sd_ready()) return 0;
    ufile_mkdirs("NOTES/NOTES");
    const char *home = cur_home(hb);
    for (int i = 0; i < 32; i++) walk[i] = p[i];
    if (path_enter(walk, 1, &leaf, 1, home)) return 0;
    int ok = 0;
    for (unsigned k = 1; k < 10000; k++) {
        for (int i = 7, v = (int)k; i >= 1; i--, v /= 10) leaf[i] = (char)('0' + v % 10);
        if (fat_read_at(leaf, 0, &c, 1) >= 0) continue;   /* taken */
        p[12] = 'N'; for (int i = 0; i < 8; i++) p[12 + i] = leaf[i];
        proof_of(p, t, n, 0);
        ok = fat_replace_file(leaf, t, n);
        break;
    }
    path_leave();
    if (ok) app_reload("notes");
    return ok;
}
/* 30.2.0: a file read to be written back whole. fat_read_file stops at a sector the card will not give and returns what it had,
   which is whole sectors: so a length of whole sectors with more of the file after it is a read cut short, and -2 here. Writing
   that back would lose the rest. */
static int read_whole(const char *leaf, char *in, unsigned cap) {
    unsigned lba; int got = fat_read_file(leaf, in, cap);
    return got >= 0 && got < (int)cap && !(got & 511) && fat_extent(leaf, (unsigned)got, 512, &lba) ? -2 : got;
}
int remind_add(const char *t, unsigned n) {
    static char in[REMIND_N * (REMIND_LEN + 4) + 1], out[sizeof in + REMIND_LEN + 4];
    char walk[16] = "REMINDER.TXT", *leaf, hb[HOME_DIR_MAX + 1];
    if (!n) return 0;
    if (n > REMIND_LEN) n = REMIND_LEN;
    proof_of("REMINDER.TXT", t, n, 0);
    if (path_enter(walk, 1, &leaf, 1, cur_home(hb))) return 0;
    int got = read_whole(leaf, in, sizeof in - 1), full = 0, ok = 0;
    unsigned o = 0, items = 0, put = 0;
    if (got == -2) { path_leave(); return 0; }
    if (got < 0) got = 0;
    if (got < (int)sizeof in - 1) {   /* a longer file is not one this can rewrite whole: left alone */
        for (int i = 0; i <= got; ) {
            int e = i; while (e < got && in[e] != '\n') e++;
            int item = e - i >= 3 && (in[i] == '0' || in[i] == '1');
            if (!put && (i >= got || (item && in[i] == '1'))) { out[o++] = '0'; out[o++] = ' '; for (unsigned k = 0; k < n; k++) out[o++] = t[k]; out[o++] = '\n'; put = 1; }
            if (item) { items++; while (i < e) out[o++] = in[i++]; out[o++] = '\n'; }
            i = e + 1;
        }
        if (!put) { out[o++] = '0'; out[o++] = ' '; for (unsigned k = 0; k < n; k++) out[o++] = t[k]; out[o++] = '\n'; }
        full = items >= REMIND_N;
        if (!full) ok = fat_replace_file(leaf, out, o);
    }
    path_leave();
    if (ok) app_reload("reminders");
    return full ? 2 : ok;
}
/* 30.2.0: Samantha keeps a day in Calendar and a symbol in Stocks (samapps.h), in the two apps' own files. EVENTS.TXT is one
   "YYYY-MM-DD|text" line a day: a second thing on a day joins the first after a comma. WATCH.TXT is a symbol a line, and until
   the person has changed it there is none, and Stocks shows its own eight (user/stocks_pi.c DEF_SYM). */
#define EVENT_N 64       /* user/calendar.c EVENTS_MAX and EVENT_TEXT_MAX - 1 */
#define EVENT_LEN 39
int event_add(const char *date, const char *t, unsigned n) {
    static char in[EVENT_N * 64 + 1], out[sizeof in + 64];
    char walk[16] = "EVENTS.TXT", *leaf, hb[HOME_DIR_MAX + 1];
    if (!n) return 0;
    proof_of("EVENTS.TXT", t, n < 20 ? n : 20, 0);   /* a day holds 40 letters, and may have had some */
    if (path_enter(walk, 1, &leaf, 1, cur_home(hb))) return 0;
    int got = read_whole(leaf, in, sizeof in - 1), r = 0;
    unsigned o = 0, days = 0, put = 0;
    if (got == -2) { path_leave(); return 0; }
    if (got < 0) got = 0;
    if (got < (int)sizeof in - 1) {   /* a longer file is not one this can rewrite whole: left alone */
        r = 1;
        for (int i = 0, e; i < got; i = e + 1) {
            for (e = i; e < got && in[e] != '\n'; ) e++;
            int end = e; while (end > i && (in[end - 1] == '\r' || in[end - 1] == ' ')) end--;
            if (end == i) continue;
            for (int k = i; k < end; k++) out[o++] = in[k];
            int same = !put && end - i >= 11; for (int k = 0; same && k < 10; k++) same = in[i + k] == date[k];
            if (same) {
                unsigned had = (unsigned)(end - i - 11);
                if (had + (had ? 2 : 0) >= EVENT_LEN) { r = 2; break; }
                if (had) { out[o++] = ','; out[o++] = ' '; had += 2; }
                if (had > 2 && had + n > EVENT_LEN) { r = 2; break; }   /* half of a second thing would read as something else */
                for (unsigned k = 0; k < n && had < EVENT_LEN; k++, had++) out[o++] = t[k] == '|' || t[k] == '\n' ? ' ' : t[k];
                put = 1;
            }
            out[o++] = '\n'; days++;
        }
        if (r == 1 && !put) {
            if (days >= EVENT_N) r = 3;
            else { for (int k = 0; k < 10; k++) out[o++] = date[k]; out[o++] = '|'; for (unsigned k = 0; k < n && k < EVENT_LEN; k++) out[o++] = t[k] == '|' || t[k] == '\n' ? ' ' : t[k]; out[o++] = '\n'; }
        }
        if (r == 1) r = fat_replace_file(leaf, out, o) ? 1 : 0;
    }
    path_leave();
    if (r == 1) app_reload("calendar");
    return r;
}
int watch_set(const char *sym, unsigned n, int on) {
    static const char start[] = "AAPL\nMSFT\nGOOGL\nAMZN\nTSLA\nNVDA\nMETA\nNFLX\n";
    char in[256], out[8 * 12 + 16], walk[16] = "WATCH.TXT", *leaf, hb[HOME_DIR_MAX + 1];
    if (!n || n > 10) return 0;
    proof_of("WATCH.TXT", sym, n, !on);
    if (path_enter(walk, 1, &leaf, 1, cur_home(hb))) return 0;
    int got = read_whole(leaf, in, sizeof in - 1), r;
    if (got == -2) { path_leave(); return 0; }
    if (got <= 0) for (got = 0; start[got]; got++) in[got] = start[got];
    unsigned o = 0, rows = 0, was = 0;
    for (int i = 0, e; i < got && rows < 8; i = e + 1) {
        for (e = i; e < got && in[e] != '\n' && in[e] != '\r'; ) e++;
        unsigned l = (unsigned)(e - i), same = l == n;
        if (!l || l > 10) continue;
        for (unsigned k = 0; same && k < n; k++) same = in[i + (int)k] == sym[k];
        was |= same;
        if (same && !on) continue;
        for (unsigned k = 0; k < l; k++) out[o++] = in[i + (int)k];
        out[o++] = '\n'; rows++;
    }
    if (on ? was : !was) r = 3;
    else if (on && rows >= 8) r = 2;
    else {
        if (on) { for (unsigned k = 0; k < n; k++) out[o++] = sym[k]; out[o++] = '\n'; }
        r = fat_replace_file(leaf, out, o) ? 1 : 0;
    }
    path_leave();
    if (r == 1) app_reload("stocks");
    return r;
}
#include "samfiles.h"   /* 30.4.0: the town Weather shows, a draft in Mail, a song by its name */
#include "findidx.h"    /* 30.9.0: what Spotlight finds besides apps */
#include "sammem.h"     /* 30.5.0: what Samantha was asked to remember */
/* 16.2.0: the release image carries plankc (userapps.S) and its runtime. The runtime goes where plankc reads it, PLANKC/RT.PK in
   the app root, when the one there is missing or another version's. Nothing in a build without PLANKC_APP=. */
extern const char plankc_rt[]; extern const unsigned long plankc_rt_len;
int plankc_inside(void) { return plankc_rt_len != 0; }
void plankc_runtime(int shared) {   /* shared: JT/ itself, for Samantha's build; else the signed-in person's root, for `userrun plankc` */
    unsigned n = (unsigned)plankc_rt_len, same = 0;
    char hb[HOME_DIR_MAX + 1];
    static char part[512];
    const char *home = shared ? 0 : cur_home(hb);
    if (!n || !sd_ready()) return;
    saved_cwd = fat_cwd_get();
    fat_cwd_set(0);
    if (sd_enter_jt(1) && (!home || home_in(home, 1)) && (fat_chdir("PLANKC") || (fat_mkdir("PLANKC") && fat_chdir("PLANKC")))) {
        for (int k; same <= n && (k = fat_read_at("RT.PK", same, part, sizeof part)) > 0; same += (unsigned)k) {
            int i = 0;
            while (i < k && same + (unsigned)i < n && part[i] == plankc_rt[same + (unsigned)i]) i++;
            if (i < k) { same = 0; break; }   /* another version's */
        }
        if (same != n) fat_replace_file("RT.PK", plankc_rt, n);
    }
    path_leave();
}
/* 13.14.0: a scan lands where Photos looks, PHOTOS/ in the app root (JT/, or JT/HOME/<name>/ with accounts), as the first
   free SCANnnnn.JPG; name gets it. 1 when written. */
int photo_save_next(const void *d, unsigned n, char *name, unsigned ncap) {
    char hb[HOME_DIR_MAX + 1], c;
    const char *home = cur_home(hb);
    if (ncap < 13 || !sd_ready()) return 0;
    saved_cwd = fat_cwd_get();
    fat_cwd_set(0);
    if (!sd_enter_jt(1) || (home && !home_in(home, 1))) { path_leave(); return 0; }
    if (!fat_chdir("PHOTOS") && !(fat_mkdir("PHOTOS") && fat_chdir("PHOTOS"))) { path_leave(); return 0; }
    int ok = 0;
    for (unsigned k = 1; k < 10000; k++) {
        const char *b = "SCAN0000.JPG";
        for (int i = 0; i < 13; i++) name[i] = b[i];
        for (int i = 7, v = (int)k; i >= 4; i--, v /= 10) name[i] = (char)('0' + v % 10);
        if (fat_read_at(name, 0, &c, 1) >= 0) continue;   /* taken */
        ok = fat_replace_file(name, d, n);
        break;
    }
    path_leave();
    return ok;
}

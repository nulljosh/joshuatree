/* user/libc malloc (22.1.0): boundary tags and segregated free lists over JT_SYS_BRK, for ports that allocate and free
   all the time (Lua's collector). A block is an 8-byte head (its size, and two bits: this block in use, the one before in
   use), then the payload, 16-byte aligned; a free block also keeps its size in its last 8 bytes and sits in a bin, exact
   sizes below 1 KiB and powers of two above. Neighbours merge on free. The space past the last block (the top) grows by
   asking the kernel for more, 256 KiB at a time. */
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include "../jtsys.h"

typedef unsigned long sz;
#define INUSE 1UL
#define PINUSE 2UL
#define FLAGS 3UL
#define MINBLK 32UL
#define NBINS 96
struct blk { sz head; struct blk *next, *prev; };
static struct blk *bins[NBINS];
static char *top, *end;          /* [top, end): not yet a block */
static sz top_pinuse = PINUSE;   /* whether the block just below top is in use */

static sz bsize(struct blk *b) { return b->head & ~FLAGS; }
static struct blk *at(void *p, sz off) { return (struct blk *)((char *)p + off); }
static int bin_of(sz s) {
    if (s < 1024) return (int)(s >> 4);   /* 2..63 */
    int b = 64; s >>= 10;
    while (s > 1 && b < NBINS - 1) { s >>= 1; b++; }
    return b;
}
static void unlink_blk(struct blk *b) {
    if (b->prev) b->prev->next = b->next; else bins[bin_of(bsize(b))] = b->next;
    if (b->next) b->next->prev = b->prev;
}
static void insert_blk(struct blk *b, sz s) {   /* b is free with size s: tag it and file it */
    b->head = s | (b->head & PINUSE);
    *(sz *)((char *)b + s - 8) = s;
    int i = bin_of(s);
    b->prev = 0; b->next = bins[i];
    if (bins[i]) bins[i]->prev = b;
    bins[i] = b;
    struct blk *n = at(b, s);
    if ((char *)n < top) n->head &= ~PINUSE;
    else top_pinuse = 0;
}
static int grow(sz need) {
    if (!end) {
        long t = jt_syscall(JT_SYS_BRK, 0, 0, 0);
        if (t <= 0) return 0;
        char *base = (char *)(unsigned long)(unsigned)t;
        top = end = base;
        sz pad = (16 - ((unsigned long)top + 8) % 16) % 16;   /* payloads 16-aligned */
        need += pad;
        if (!grow(need)) { top = end = 0; return 0; }
        top += pad;
        return 1;
    }
    sz step = (need + 0x3FFFF) & ~(sz)0x3FFFF;
    long t = jt_syscall(JT_SYS_BRK, (jt_arg)(end + step), 0, 0);
    if (t <= 0 || (char *)(unsigned long)(unsigned)t != end + step) return 0;
    end += step;
    return 1;
}
static void split(struct blk *b, sz s, sz want) {   /* b in use, size s: keep want, free the rest if it is a block */
    if (s - want < MINBLK) { b->head = s | (b->head & PINUSE) | INUSE; struct blk *n = at(b, s); if ((char *)n < top) n->head |= PINUSE; else top_pinuse = PINUSE; return; }
    b->head = want | (b->head & PINUSE) | INUSE;
    struct blk *r = at(b, want), *n = at(b, s);
    sz rs = s - want;
    if ((char *)n == top) { top = (char *)r; top_pinuse = PINUSE; return; }   /* the rest goes back to the top */
    if (!(n->head & INUSE)) { unlink_blk(n); rs += bsize(n); }                /* or joins a free neighbour */
    r->head = PINUSE;
    insert_blk(r, rs);
}
static sz need_of(size_t n) { sz s = (n + 8 + 15) & ~(sz)15; return s < MINBLK ? MINBLK : s; }

void *malloc(size_t n) {
    if (n > ((sz)1 << 40)) { errno = ENOMEM; return 0; }
    sz s = need_of(n);
    for (int i = bin_of(s); i < NBINS; i++)
        for (struct blk *b = bins[i]; b; b = b->next)
            if (bsize(b) >= s) { unlink_blk(b); split(b, bsize(b), s); return (char *)b + 8; }
    if ((sz)(end - top) < s && !grow(s - (sz)(end - top))) { errno = ENOMEM; return 0; }
    struct blk *b = (struct blk *)top;
    b->head = s | INUSE | top_pinuse;
    top += s; top_pinuse = PINUSE;
    return (char *)b + 8;
}
size_t malloc_usable_size(void *p) { return p ? bsize((struct blk *)((char *)p - 8)) - 8 : 0; }   /* 26.1.0, for QuickJS: the block less its head (a used block has no foot) */
void free(void *p) {
    if (!p) return;
    struct blk *b = (struct blk *)((char *)p - 8);
    sz s = bsize(b);
    struct blk *n = at(b, s);
    if ((char *)n < top && !(n->head & INUSE)) { unlink_blk(n); s += bsize(n); }
    if (!(b->head & PINUSE)) { sz ps = *(sz *)((char *)b - 8); struct blk *pb = at(b, 0 - ps); unlink_blk(pb); b = pb; s += ps; }
    if ((char *)b + s == top) { top_pinuse = b->head & PINUSE; top = (char *)b; return; }
    b->head &= PINUSE;
    insert_blk(b, s);
}
void *realloc(void *p, size_t n) {
    if (!p) return malloc(n);
    if (!n) { free(p); return 0; }
    struct blk *b = (struct blk *)((char *)p - 8);
    sz s = bsize(b), want = need_of(n);
    if (want <= s) { split(b, s, want); return p; }
    struct blk *nx = at(b, s);
    if ((char *)nx == top) {   /* the last block grows into the top */
        if ((sz)(end - top) < want - s && !grow(want - s - (sz)(end - top))) goto move;
        top = (char *)b + want; top_pinuse = PINUSE;
        b->head = want | (b->head & PINUSE) | INUSE;
        return p;
    }
    if (!(nx->head & INUSE) && s + bsize(nx) >= want) { unlink_blk(nx); split(b, s + bsize(nx), want); return p; }
move:;
    void *q = malloc(n);
    if (!q) return 0;
    memcpy(q, p, s - 8);
    free(p);
    return q;
}
void *calloc(size_t n, size_t size) {
    if (size && n > ((sz)1 << 40) / size) { errno = ENOMEM; return 0; }
    void *p = malloc(n * size);
    if (p) memset(p, 0, n * size);
    return p;
}

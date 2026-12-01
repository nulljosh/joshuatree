#!/usr/bin/env python3
"""13.2.0, the V3D GPU brought up by hand (arch/arm64/gpu.c, the `gpu` command).

Part 1, on the host: gpu.c runs against a fake firmware mailbox and fake registers. A Pi 4 that answers every step reads
back "gpu: V3D 4.2, 1 core, MMU, L3 cache 0 KB", and one ordered trace of mailbox tags and register writes is Linux's:
the bridge ID, clock 5 on then off, PM_GRAFX with the password and V3DRSTN while the clock is off, clock on at its top
rate, the bridge's master port, then its slave. A tag whose response bit is clear,
a bridge that is not "brdg" and a bridge that never drops ACK each stop it with a line and no V3D register read. Broken
copies (no response-bit gate, no ACK wait) must fail.
13.20.1 adds gpu_copy: the same job with a LOAD_TILE_BUFFER_GENERAL (packet 30) per tile, the fake V3D reads the source
rectangle at the load's address and writes it to the destination, and a copy with a wrong source address, no load or a
wrong load stride must fail.
13.28.0 adds `gpu bench` (v14, slice 3): five presents each way, the CPU's (a stand-in that takes longer) and the V3D's, a
line with each frame's time and the V3D's split into cache cleans and the job, every pixel matching the source, and
"the V3D is faster"; a bench with no back buffer refuses. A list longer than gpu_cl holds (2048x2048, 1024 tiles) is a
bad rectangle, not an overrun. A bench that skips the V3D's copy and a paint with no tile bound must fail.
14.1.2: with `gpu present on`, the bench's CPU copies (main.c's fb_copy) still run on the CPU, not through the V3D's present,
and presenting stays on after; a bench that leaves presenting on for them must fail.
13.29.0 adds gpu_present (`gpu present on`, v14 slice 4): off, it copies nothing; on, a dirty rectangle at x=5 is widened to
x=4 and copied pixel for pixel; a 1920x1600 frame is split into bands one list holds and copied whole; a V3D that hangs
makes it return 0 with presenting off, one failure counted, the reason kept and nothing said (a line would redraw the
screen back into the present). A present that stays on after a failure and one with no widening to 4 pixels must fail.
Part 2, QEMU: `gpu` typed in virt's Terminal says "gpu: no V3D on this machine", and `gpu test` (13.29.0) reports a FAIL bring-up and stops. raspi4b has no keyboard, so the gpu image
(-DGPU_TEST) runs it once the screen is up: it has no bridge, so one line ("gpu: no V3D bridge"), no V3D register read,
and the boot goes on to the desktop with no crash.
The real GPU on a real board is docs/TESTING.md.

Skips (exit 0) when clang, ld.lld or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-gpu-check.py   (from the repo root)
"""
import json, shutil, socket, subprocess, sys, time
from pathlib import Path
from scratch import scratch_dir

ROOT = Path(__file__).resolve().parents[2]
ARCH = ROOT / "arch/arm64"
TMP = Path(scratch_dir("arm64-gpu"))
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)

HOST = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define GPU_HOST_TEST
#define PI_BUILD
#define GPU_FLUSH() (void)0
volatile unsigned mbox[36];
static unsigned deny_bit, bridge = 0x62726467u, ack_stuck, grafx = 0x1000;
static unsigned long tr[24][3], nt, ntag, nw; static int v3d_reads;   /* one ordered trace: 'T' tag, 'W' write, 'B' bridge ID read */
static void rec(unsigned long k, unsigned long a, unsigned long v) { if (nt >= 24) return; tr[nt][0] = k; tr[nt][1] = a; tr[nt][2] = v; nt++; }
static unsigned asb_m = 1, asb_s = 1;   /* stopped: REQ_STOP set */
int mbox_call(void) {
    assert(mbox[5] == 5); rec('T', mbox[2], mbox[6]); ntag++;
    mbox[4] = deny_bit ? 8 : 0x80000000u | 8;
    if (mbox[2] == 0x00030004u || mbox[2] == 0x00038002u) mbox[6] = 500000000u;
    return 1;
}
/* the fake V3D's control list engine, after gpu.c below */
static void job_start(unsigned end); static unsigned job_rfc(void); static void job_l2t(unsigned v);
static unsigned long qba;
static unsigned *job_base, *job_src_base;   /* the host buffers the 32-bit store and load addresses land in */
void dcache_clean(void *p, unsigned long n);
static unsigned GR(unsigned long a) {
    if (a == 0xFEC04138UL) return job_rfc();
    if (a >= 0xFEC00000UL && a < 0xFEC08000UL) v3d_reads++;
    if (a == 0xFEC11020UL) { rec('B', a, 0); return bridge; }
    if (a == 0xFE10010CUL) return grafx;
    if (a == 0xFEC1100CUL) return asb_m | (ack_stuck || (asb_m & 1) ? 2 : 0);
    if (a == 0xFEC11008UL) return asb_s | (ack_stuck || (asb_s & 1) ? 2 : 0);
    if (a == 0xFEC0000CUL) return 0x124;   /* hub IDENT1: TVER 4, REV 2, 1 core */
    if (a == 0xFEC00010UL) return 1u << 8; /* hub IDENT2: MMU */
    return 0;
}
static void GW(unsigned long a, unsigned v) {
    rec('W', a, v); nw++;
    if (a == 0xFE10010CUL) grafx = v & 0xffffff;
    if (a == 0xFEC1100CUL) asb_m = v & 1;
    if (a == 0xFEC11008UL) asb_s = v & 1;
    if (a == 0xFEC04164UL) qba = v;
    if (a == 0xFEC0416cUL) job_start(v);
    if (a == 0xFEC04030UL) job_l2t(v);
}
static unsigned long now_t;
static unsigned long gpu_now(void) { return now_t += 10; }
static unsigned long gpu_hz(void) { return 1000000; }
#include "gpu.c"
/* The fake CLE walks gpu_cl with its own packet table (V3D 4.2 lengths, Mesa's v3d_packet.xml) and runs it only when the
   list is the one Mesa would send (cl_ok below). It also wants the list and the target cleaned out of the CPU cache and
   the L2T flushed before QEA, and QBA before QEA.
   The frame count moves on the third read after (the GPU takes time), and the pixels reach memory only at the L2T clean. */
static int hang, cl_clean, tgt_clean, l2t_flushed, pending, done, tmu; static unsigned rfc, rfc_left, job_rgba;
void dcache_clean(void *p, unsigned long n) { if (p == gpu_cl && n == sizeof gpu_cl) cl_clean = 1; else tgt_clean = 1; }
static unsigned le(const unsigned char *p, int n) { unsigned v = 0; while (n--) v = v << 8 | p[n]; return v; }
/* The list must be Mesa's shape: COMMON (w x h), clear colours, COLOR, Z/S last, SUPERTILE_CFG naming the tile grid, a
   first tile that stores nothing and clears, then every tile of the grid once, each stored as RT0 raster rgba8 at the
   rectangle's top left with the row stride, a clear between tiles, and END_OF_TILE, FLUSH_VCD_CACHE, END_OF_RENDERING. */
static unsigned job_w, job_h, job_stride, job_addr, job_tiles;
static unsigned job_loads, job_lstride, job_laddr;   /* LOAD_TILE_BUFFER_GENERAL tiles, their source stride and address */
static int cl_ok(unsigned end) {
    static const unsigned char head[] = { 121, 121, 121, 121, 122, 124, 26, 29, 25, 27 };
    job_loads = 0;
    if (hang || qba != (unsigned)(unsigned long)gpu_cl || end <= qba || end - qba > sizeof gpu_cl || !cl_clean || !tgt_clean || !l2t_flushed) return 0;
    const unsigned char *p = gpu_cl, *e = gpu_cl + (end - qba); unsigned k = 0, tw = 0, th = 0, n = 0; static unsigned char seen[32 * 32];
    while (p < e) {
        int len = *p == 121 || *p == 122 ? 9 : *p == 124 ? 4 : *p == 29 ? 13 : *p == 25 ? 2 : 1;
        if (p + len > e) return 0;
        if (k < sizeof head) {
            if (*p != head[k]) return 0;
            if (k == 0) { if (p[1] & 15) return 0; job_w = le(p + 2, 2); job_h = le(p + 4, 2); }
            if (k == 1) { if ((p[1] & 15) != 3) return 0; job_rgba = le(p + 2, 4); }
            if ((k == 2 && (p[1] & 15) != 1) || (k == 3 && (p[1] & 15) != 2)) return 0;
            if (k == 4) {
                unsigned long long v = (unsigned long long)le(p + 5, 4) << 32 | le(p + 1, 4);
                tw = (v >> 32) & 0xfff; th = (v >> 44) & 0xfff;
                if ((v & 0xffff) || ((v >> 16) & 255) != tw || ((v >> 24) & 255) != th || tw != (job_w + 63) / 64 || th != (job_h + 63) / 64 || tw > 32 || th > 32) return 0;
                memset(seen, 0, sizeof seen);
            }
            if (k == 7 && (p[1] & 15) != 8) return 0;
            if (k == 8 && p[1] != 3) return 0;
            p += len; k++; continue;
        }
        /* one real tile: coords, an optional load from the source, END_OF_LOADS, the store, then CLEAR+END_OF_TILE (fill), or
           END_OF_TILE alone (copy: a loaded tile needs no clear), or the last END_OF_TILE, VCD flush, end */
        if (*p != 124) return 0;
        unsigned c = le(p + 1, 3), tx = c & 0xfff, ty = c >> 12;
        if (tx >= tw || ty >= th || seen[ty * 32 + tx]++) return 0;
        p += 4;
        int has_load = p < e && *p == 30;
        if (has_load) {
            if (p + 13 > e) return 0;
            unsigned long long lw = (unsigned long long)le(p + 5, 4) << 32 | le(p + 1, 4);
            if ((lw & 15) || ((lw >> 4) & 7) || ((lw >> 12) & 63) != 27 || (lw >> 48) != job_h) return 0;   /* RT0, raster, rgba8 */
            unsigned ls = (lw >> 28) & 0xfffff, la = le(p + 9, 4);
            if (job_loads && (ls != job_lstride || la != job_laddr)) return 0;
            job_lstride = ls; job_laddr = la; job_loads++; p += 13;
        }
        if (p >= e || *p++ != 26) return 0;
        if (p + 13 > e || *p != 29) return 0;
        unsigned long long w = (unsigned long long)le(p + 5, 4) << 32 | le(p + 1, 4);
        if ((w & 15) || ((w >> 4) & 7) || ((w >> 12) & 63) != 27 || (w >> 48) != job_h) return 0;
        unsigned st = (w >> 28) & 0xfffff, ad = le(p + 9, 4);
        if (n && (st != job_stride || ad != job_addr)) return 0;
        job_stride = st; job_addr = ad; n++; p += 13;
        if (n == tw * th) { if (e - p != 3 || p[0] != 27 || p[1] != 19 || p[2] != 13) return 0; p = e; break; }
        if (has_load) { if (e - p < 1 || p[0] != 27) return 0; p += 1; }
        else { if (e - p < 3 || p[0] != 25 || p[1] != 3 || p[2] != 27) return 0; p += 3; }
    }
    job_tiles = n;
    if (job_loads && (job_loads != n || job_lstride < job_w * 4)) return 0;   /* all tiles loaded, or none */
    return k == sizeof head && n && n == tw * th && job_stride >= job_w * 4;
}
/* The pixels land where a real V3D puts them: the store address is 32 bits, so the host buffer's upper bits come back on */
static void job_write(void) {
    unsigned char *base = (unsigned char *)(((unsigned long)(job_base ? job_base : gpu_px) & ~0xffffffffUL) | job_addr);
    unsigned char *src = (unsigned char *)(((unsigned long)job_src_base & ~0xffffffffUL) | job_laddr);   /* the load's address */
    for (unsigned j = 0; j < job_h; j++) for (unsigned i = 0; i < job_w; i++)
        if (job_loads) memcpy(base + (unsigned long)j * job_stride + i * 4, src + (unsigned long)j * job_lstride + i * 4, 4);
        else memcpy(base + (unsigned long)j * job_stride + i * 4, &job_rgba, 4);
}
static void job_start(unsigned end) { if (cl_ok(end)) { pending = 1; rfc_left = 3; } qba = 0; cl_clean = tgt_clean = l2t_flushed = 0; }
static unsigned job_rfc(void) { if (pending && !--rfc_left) { pending = 0; done = 1; rfc++; } return rfc; }
static void job_l2t(unsigned v) {
    if (v == 1) l2t_flushed = 1;
    if (v == 0x100 && done) tmu = 1;
    if (v == 5 && done && tmu) { job_write(); done = tmu = 0; }
}
static int cpu_calls;
static void slow_cpu_copy(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; cpu_calls++; now_t += 50000; }
static unsigned *fbs, *fbb;   /* main.c's fb_copy, as the bench gets it: the V3D first while presenting, else the CPU */
static void fb_copy_like(int x, int y, int w, int h) { if (gpu_present(fbs, fbb, 320, x, y, w, h)) return; cpu_calls++; now_t += 50000; }
static char said[512];
static void say(const char *s) { strncat(said, s, sizeof said - strlen(said) - 1); }
static void reset(void) { nt = ntag = nw = 0; v3d_reads = 0; said[0] = 0; gpu_up = 0; asb_m = asb_s = 1; grafx = 0x1000; deny_bit = ack_stuck = 0; bridge = 0x62726467u; }
int main(void) {
    reset();
    assert(gpu_bringup(say) == 1);
    assert(strstr(said, "gpu: V3D clock 500 MHz, opening the bridge\n") && strstr(said, "gpu: V3D 4.2, 1 core, MMU, L3 cache 0 KB") && strstr(said, "gpu: ready\n"));
    /* Linux's order: the bridge ID at probe; clock on, off; the reset lifted with the clock off; clock on at its top rate; master, slave */
    unsigned long want[8][3] = { {'B', 0xFEC11020UL, 0}, {'T', 0x00030004u, 0}, {'T', 0x00038001u, 1}, {'T', 0x00038001u, 0},
        {'W', 0xFE10010CUL, 0x5a000000u | 0x1000 | 0x40}, {'T', 0x00038001u, 1}, {'T', 0x00038002u, 500000000u},
        {'W', 0xFEC1100CUL, 0x5a000000u | 2} };
    assert(nt == 12 && !memcmp(tr, want, sizeof want) && tr[8][0] == 'W' && tr[8][1] == 0xFEC11008UL);
    assert(tr[10][1] == 0xFEC04034UL && tr[10][2] == 0 && tr[11][1] == 0xFEC04038UL && tr[11][2] == ~0u);   /* L2T flush range */
    assert(gpu_bringup(say) == 1 && strstr(said, "already up"));
    /* the clear job: twice, two colours, and the writes in Linux's order: L2T flush, slices, QBA, QEA last, TMU, L2T clean */
    for (unsigned c = 0; c < 2; c++) {
        unsigned rgba = c ? 0xff0000ffu : 0xff2c50b5u;
        nt = 0; said[0] = 0;
        assert(gpu_clear(say, rgba) == 1);
        char line[64]; snprintf(line, sizeof line, "gpu: the V3D cleared 64x64 pixels to 0x%08x\n", rgba); assert(strstr(said, line));
        for (unsigned i = 0; i < 64 * 64; i++) assert(gpu_px[i] == rgba);
        unsigned long order[6][2] = { {0xFEC04030UL, 1}, {0xFEC04024UL, 0x0f0f0f0fu}, {0xFEC04164UL, (unsigned)(unsigned long)gpu_cl},
            {0xFEC0416cUL, (unsigned)(unsigned long)gpu_cl + gcn}, {0xFEC04030UL, 0x100}, {0xFEC04030UL, 5} };
        assert(nt == 6);
        for (int i = 0; i < 6; i++) assert(tr[i][0] == 'W' && tr[i][1] == order[i][0] && tr[i][2] == order[i][1]);
    }
    /* gpu fill: a 200x100 panel at 16,10 of a 320x240 screen whose rows are 336 pixels apart: 4x2 tiles, the edges clipped,
       every pixel inside painted and none outside touched */
    { static unsigned scr[336 * 240] __attribute__((aligned(16)));
      job_base = scr; memset(scr, 0x11, sizeof scr); said[0] = 0;
      assert(gpu_fill(say, scr, 336, 16, 10, 200, 100, 0xff2c50b5u) == 1);
      assert(strstr(said, "gpu: the V3D painted 200x100 pixels on the screen\n") && job_tiles == 8 && job_stride == 336 * 4);
      for (unsigned j = 0; j < 240; j++) for (unsigned i = 0; i < 336; i++) {
          int in = i >= 16 && i < 216 && j >= 10 && j < 110;
          assert(scr[j * 336 + i] == (in ? 0xff2c50b5u : 0x11111111u));
      }
      said[0] = 0; assert(gpu_fill(say, scr, 336, 2, 10, 64, 64, 1) == 0 && strstr(said, "bad rectangle"));
      said[0] = 0; assert(gpu_fill(say, scr, 336, 0, 0, 4096, 64, 1) == 0 && strstr(said, "bad rectangle"));
      job_base = gpu_px; }
    /* gpu_copy: a 150x90 rectangle at (8,6) of a 256-pixel source (its own 128-row buffer, a pattern that names each pixel) into
       (32,20) of a 300-pixel destination: 3x2 tiles, the edges clipped, every pixel inside copied, none outside touched, the source unchanged */
    { static unsigned sbuf[256 * 128] __attribute__((aligned(16))), dbuf[300 * 128] __attribute__((aligned(16)));
      for (unsigned j = 0; j < 128; j++) for (unsigned i = 0; i < 256; i++) sbuf[j * 256 + i] = 0xa0000000u + j * 4096 + i;
      memset(dbuf, 0x22, sizeof dbuf);
      job_base = dbuf; job_src_base = sbuf; said[0] = 0;
      assert(gpu_copy(say, sbuf + 6 * 256 + 8, 256, dbuf + 20 * 300 + 32, 300, 150, 90) == 1);
      assert(strstr(said, "gpu: the V3D copied 150x90 pixels\n") && job_tiles == 6 && job_loads == 6 && job_lstride == 256 * 4 && job_stride == 300 * 4);
      for (unsigned j = 0; j < 128; j++) for (unsigned i = 0; i < 300; i++) {
          int in = i >= 32 && i < 182 && j >= 20 && j < 110;
          assert(dbuf[j * 300 + i] == (in ? sbuf[(6 + j - 20) * 256 + (8 + i - 32)] : 0x22222222u));
      }
      for (unsigned j = 0; j < 128; j++) for (unsigned i = 0; i < 256; i++) assert(sbuf[j * 256 + i] == 0xa0000000u + j * 4096 + i);
      said[0] = 0; assert(gpu_copy(say, sbuf, 256, dbuf, 300, 0, 10) == 0 && strstr(said, "bad rectangle"));
      said[0] = 0; assert(gpu_copy(say, sbuf, 100, dbuf, 300, 150, 90) == 0 && strstr(said, "bad rectangle"));
      job_base = gpu_px; }
    /* gpu bench: a 320x200 frame, five presents each way; the stand-in CPU copy is slow, so the V3D wins, and its frame
       must be the back buffer's, pixel for pixel */
    { static unsigned bsrc[320 * 200] __attribute__((aligned(16))), bdst[320 * 200] __attribute__((aligned(16)));
      for (unsigned i = 0; i < 320 * 200; i++) bsrc[i] = 0xb0000000u + i;
      memset(bdst, 0, sizeof bdst);
      job_base = bdst; job_src_base = bsrc; said[0] = 0; cpu_calls = 0;
      assert(gpu_bench(say, bsrc, bdst, 320, 320, 200, slow_cpu_copy) == 1);
      assert(cpu_calls == 5 && strstr(said, "gpu bench 320x200, a frame: cpu ") && strstr(said, " ms (cache cleans ") && strstr(said, ", the V3D ")
             && strstr(said, "gpu: the V3D is faster, frames match\n") && job_tiles == 20 && job_loads == 20);
      for (unsigned i = 0; i < 320 * 200; i++) assert(bdst[i] == bsrc[i]);
      said[0] = 0; assert(gpu_bench(say, bsrc, bsrc, 320, 320, 200, slow_cpu_copy) == 0 && strstr(said, "no back buffer"));
      /* 14.1.2: with `gpu present on` the five CPU copies are still the CPU's, never the V3D's present, and presenting stays on */
      fbs = bdst; fbb = bsrc; gpu_presenting = 1; cpu_calls = 0; said[0] = 0; unsigned pn = gpu_present_n;
      assert(gpu_bench(say, bsrc, bdst, 320, 320, 200, fb_copy_like) == 1 && cpu_calls == 5 && gpu_present_n == pn && gpu_presenting == 1);
      gpu_presenting = 0;
      job_base = gpu_px; }
    /* gpu_present: off does nothing; on copies a widened rectangle; a big frame in bands; a hang falls back quietly */
    { static unsigned pb[320 * 200] __attribute__((aligned(16))), ps[320 * 200] __attribute__((aligned(16)));
      for (unsigned i = 0; i < 320 * 200; i++) { pb[i] = 0xc0000000u + i; ps[i] = 0x33333333u; }
      job_base = ps; job_src_base = pb; said[0] = 0;
      gpu_presenting = 0; assert(gpu_present(ps, pb, 320, 5, 3, 50, 40) == 0 && ps[3 * 320 + 5] == 0x33333333u);
      gpu_presenting = 1;
      assert(gpu_present(ps, pb, 320, 5, 3, 50, 40) == 1 && gpu_present_n == 1 && !said[0]);
      for (unsigned j = 0; j < 200; j++) for (unsigned i = 0; i < 320; i++) {
          int in = i >= 4 && i < 56 && j >= 3 && j < 43;   /* x 5..55 widened to 4..56 */
          assert(ps[j * 320 + i] == (in ? pb[j * 320 + i] : 0x33333333u));
      }
      static unsigned bb[1920 * 1600] __attribute__((aligned(16))), bs[1920 * 1600] __attribute__((aligned(16)));
      for (unsigned i = 0; i < 1920 * 1600; i++) { bb[i] = 0xd0000000u + i; bs[i] = 0; }
      job_base = bs; job_src_base = bb;
      assert(gpu_present(bs, bb, 1920, 0, 0, 1920, 1600) == 1 && gpu_present_n == 2);
      assert(!memcmp(bs, bb, sizeof bs));   /* 30 tiles a row: bands of 1536 and 64 rows */
      hang = 1; said[0] = 0;
      assert(gpu_present(bs, bb, 1920, 0, 0, 64, 64) == 0 && !gpu_presenting && gpu_present_fails == 1 && !said[0] && strstr(glast, "gpu: the job hung"));
      hang = 0; gpu_presenting = 0;
      job_base = gpu_px; }
    /* one list holds 720 tiles: a 2048x2048 frame is refused before a byte of it is written */
    said[0] = 0; assert(gpu_paint(gpu_px, 2048, 2048, 2048, 1, 0, 0) == 0 && strstr(said, "bad rectangle"));
    hang = 1; said[0] = 0;   /* a V3D that never finishes: the poll times out and says where the CLE stopped */
    assert(gpu_clear(say, 1) == 0 && strstr(said, "gpu: the job hung (CT1CS ")); hang = 0;
    job_base = gpu_px;
    reset();
    assert(gpu_clear(say, 1) == 0 && strstr(said, "gpu: not up, run gpu first") && nw == 0 && v3d_reads == 0);
    reset(); deny_bit = 1;
    assert(gpu_bringup(say) == 0 && strstr(said, "refused the V3D clock") && nw == 0 && v3d_reads == 0);
    reset(); bridge = 0;
    assert(gpu_bringup(say) == 0 && strstr(said, "no V3D bridge (id 0x00000000)") && nw == 0 && ntag == 0 && v3d_reads == 0);
    reset(); ack_stuck = 1;
    assert(gpu_bringup(say) == 0 && strstr(said, "bridge did not answer") && v3d_reads == 0);
    assert(gpu_ver(0x124) == 42 && gpu_ver(0x117) == 71);
    puts("host ok");
    return 0;
}
'''
c, exe = TMP / "gpu_host.c", TMP / "gpu_host"
c.write_text(HOST)
src = (ARCH / "gpu.c").read_text()
def host(text):
    (TMP / "gpu.c").write_text(text)
    b = subprocess.run(["clang", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-fsanitize=address,undefined",
                        "-I", str(TMP), str(c), "-o", str(exe)], capture_output=True, text=True)
    if b.returncode: return "build: " + b.stderr[-400:]
    return subprocess.run([str(exe)], capture_output=True, text=True, timeout=10)
def host_rc(text):
    r = host(text)
    return r if isinstance(r, str) else r.returncode
r = host(src)
assert not isinstance(r, str) and r.returncode == 0, "gpu.c failed on the host: %s" % (r if isinstance(r, str) else r.stderr[-600:])
for name, a, b in (("no response-bit gate", "!(mbox[4] & 0x80000000u) || ", ""),
                   ("no ACK wait", "for (unsigned long t0 = gpu_now(); GR(reg) & 2u;) if (gpu_now() - t0 > gpu_hz() / 1000) return 0;", ""),
                   ("QEA before QBA", "GW(GPU_CORE0 + GPU_CT1QBA, GPU_BUS(gpu_cl));\n    GW(GPU_CORE0 + GPU_CT1QEA, GPU_BUS(gpu_cl) + gcn);",
                    "GW(GPU_CORE0 + GPU_CT1QEA, GPU_BUS(gpu_cl) + gcn);\n    GW(GPU_CORE0 + GPU_CT1QBA, GPU_BUS(gpu_cl));"),
                   ("no END_OF_RENDERING", "cb(27); cb(19); cb(13);", "cb(27); cb(19);"),
                   ("no Z/S clear values", "cb(121); cw(2 | (0x3f800000ull << 16), 8);", ""),
                   ("the list left in the CPU cache", "dcache_clean(gpu_cl, sizeof gpu_cl);", ""),
                   ("no L2T flush first", "GW(GPU_CORE0 + GPU_L2TCACTL, 1);   /* L2TFLS, mode flush */", ""),
                   ("no wait for the frame", "for (unsigned long t0 = gpu_now(); GR(GPU_CORE0 + GPU_RFC) == f0;)", "for (unsigned long t0 = gpu_now(); 0;)"),
                   ("no L2T clean after", "GW(GPU_CORE0 + GPU_L2TCACTL, 1 | (2u << 1));", ""),
                   ("the store at the wrong address", "cw(GPU_BUS(dst), 4);", "cw(GPU_BUS(dst) + 256, 4);"),
                   ("no clear between tiles", "if (!src) { cb(25); cb(3); }", ""),
                   ("one tile only", "for (unsigned tx = 0; tx < tw; tx++) {", "for (unsigned tx = 0; tx < 1; tx++) {"),
                   ("no CPU cache clean of the target", "dcache_clean(dst, span);   /* no dirty", "(void)span;   /* no dirty"),
                   ("the copy's load from the wrong source address", "cw(GPU_BUS(src), 4);", "cw(GPU_BUS(src) + 256, 4);"),
                   ("the copy with no load per tile", "if (src) cload(src, spitch, h);", ""),
                   ("the copy's load with the wrong stride", "((unsigned long long)spitch * 4 << 28)", "((unsigned long long)(spitch + 1) * 4 << 28)"),
                   ("no up check", "if (!gpu_up) { show(\"gpu: not up, run gpu first\\n\"); return 0; }   /* paint */", ""),
                   ("a bench that times the V3D's present as the CPU's", "int was = gpu_presenting; gpu_presenting = 0;", "int was = gpu_presenting;"),
                   ("a bench that skips the V3D's copy", "for (int i = 0; i < 5; i++) if (!gpu_paint(dst, pitch, w, h, 0, src, pitch)) return 0;", ""),
                   ("no tile bound", "if (tw * th > GPU_TILES) { show(\"gpu: bad rectangle\\n\"); return 0; }", ""),
                   ("a present that stays on after a failure", "if (!ok) { gpu_presenting = 0; gpu_present_fails++; return 0; }", "if (!ok) { gpu_present_fails++; return 0; }"),
                   ("a present with no widening to 4 pixels", "int x0 = x & ~3; w = (w + (x - x0) + 3) & ~3;", "int x0 = x;")):
    assert a in src, "mutation anchor gone: " + name
    assert host_rc(src.replace(a, b, 1)) != 0, "the copy with %s passed" % name
print("PASS: host: Linux's sequence on a fake Pi 4 reads back V3D 4.2; a refused tag, a missing bridge and a stuck ACK stop "
      "before any V3D register is read; `gpu clear` hands a fake V3D Mesa's clear list and reads its colour back, and refuses "
      "before bring-up; `gpu_copy` loads each tile from the source and the fake V3D copies the pattern, edges clipped "
      "(sixteen broken copies fail); `gpu bench` times five presents each way (the CPU's on the CPU even while presenting), splits the V3D's into cache cleans and the job "
      "and checks every pixel; a list too long for gpu_cl is refused; `gpu present` copies widened rectangles and big frames in "
      "bands and falls back to the CPU quietly when the V3D hangs", flush=True)

subprocess.run(["make", "-s", "-C", str(ARCH), "kernel8.elf", "gpu-kernel8.img"], check=True, capture_output=True)

# virt: the real command, typed in the Terminal
log, qmp = TMP / "uart-virt", TMP / "qmp-virt"
for f in (log, qmp):
    if f.exists(): f.unlink()
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-nic", "none",
                      "-global", "virtio-mmio.force-legacy=false", "-device", "virtio-keyboard-device", "-device", "ramfb",
                      "-display", "none", "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % qmp, "-kernel", str(ARCH / "kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
uart = lambda: log.read_text(errors="replace") if log.exists() else ""
def wait_for(text, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        if text in uart()[after:]: return True
        time.sleep(0.1)
    return False
try:
    assert wait_for("M2 input ready", 60), "virt did not boot: " + uart()[-400:]
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(20); s.connect(str(qmp)); f = s.makefile("rw"); f.readline()
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    def key(*k): cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.1)
    cmd("qmp_capabilities")
    key("f2"); wait_for("terminal open", 10)
    n = len(uart())
    for ch in "gpu": key(ch)
    key("ret")
    ok = wait_for("gpu: no V3D on this machine", 15, n)
    print("  %s: virt: `gpu` in the Terminal says it has no V3D" % ("ok" if ok else "FAIL")); assert ok, uart()[n:][-600:]
    n = len(uart())
    for ch in ("g", "p", "u", "spc", "c", "l", "e", "a", "r"): key(ch)
    key("ret")
    ok = wait_for("gpu: no V3D on this machine", 15, n)
    print("  %s: virt: `gpu clear` says so too" % ("ok" if ok else "FAIL")); assert ok, uart()[n:][-600:]
    n = len(uart())
    for ch in ("g", "p", "u", "spc", "t", "e", "s", "t"): key(ch)
    key("ret")
    ok = wait_for("gpu test: stopped, the V3D did not come up", 15, n) and "gpu test: FAIL bring-up" in uart()[n:]
    print("  %s: virt: 13.29.0 `gpu test` runs on the machine itself and stops at a FAIL bring-up" % ("ok" if ok else "FAIL")); assert ok, uart()[n:][-600:]
    assert "KERNEL CRASH" not in uart()
finally:
    q.kill(); q.wait()

# raspi4b: no keyboard there, so the gpu image runs it once the screen is up
log = TMP / "uart-raspi4b"
if log.exists(): log.unlink()
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "raspi4b", "-display", "none", "-serial", "null", "-serial", "file:" + str(log),
                      "-kernel", str(ARCH / "gpu-kernel8.img")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    wait_for("boot done", 90)
    out = uart()
finally:
    q.kill(); q.wait()
lines = [l for l in out.splitlines() if l.startswith("gpu:")]
ok = len(lines) == 1 and (lines[0].startswith("gpu: no V3D bridge") or "refused" in lines[0])
print("  %s: raspi4b stops at its first refusal and reads no V3D register: %s" % ("ok" if ok else "FAIL", lines)); assert ok
ok = "boot done" in out and "KERNEL CRASH" not in out
print("  %s: the Pi image boots on to the desktop" % ("ok" if ok else "FAIL")); assert ok
print("PASS: gpu.c brings the V3D up in Linux's order on a fake Pi 4 and stops safely at every refusal; `gpu` on virt says none; raspi4b stops at its first refusal and boots on", flush=True)

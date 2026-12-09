/* 13.2.0: the Pi 4's V3D GPU, brought up by hand. The first step to graphics acceleration: `gpu` powers it and reads back
   what it is; nothing draws on it yet, and boot never touches it.

   The sequence is Linux's, from the Pi 4's own device tree (bcm2711-rpi.dtsi: the PM block's "v3d" clock is firmware
   clock 5) and drivers/pmdomain/bcm/bcm2835-power.c (bcm2835_asb_power_on for BCM2835_POWER_DOMAIN_GRAFX_V3D; on a 2711
   the firmware keeps the GRAFX power switch on, so there is no power switch step):
     1. the bridge at 0x7ec11000 ("rpivid_asb") must say "brdg" (0x62726467) in its ID register, or this is not a 2711;
     2. the firmware turns clock 5 on, then off (mailbox tag 0x00038001; its top rate asked first with 0x00030004), so the
        reset sees clocks, as Linux's 1 us pulse does;
     3. with the clock off, PM_GRAFX gets V3DRSTN (bit 6), written with the PM password 0x5a000000;
     4. the clock goes on again at its top rate (0x00038001, 0x00038002);
     5. the bridge's master then slave port leave stop (bit 0 cleared) and must drop ACK (bit 1) within a millisecond;
     6. only then are the hub's and core 0's ident registers read: version = IDENT1 bits 3:0 * 10 + bits 7:4 (v3d_drv.c),
        42 on a 2711.
   A refused tag or a silent bridge stops the sequence before any V3D register is read, since a read of an unclocked
   block can hang the bus. The registers are v3d_regs.h's. QEMU's virt has no V3D and says so. */
#ifndef GPU_HOST_TEST
#include "kmain.h"
#define GR(a) REG(a)
#define GW(a, v) (REG(a) = (v))
#define GPU_FLUSH() do { if (fb) fb_flush(0, 0, (int)fb_w, (int)fb_h); } while (0)
__attribute__((unused)) static unsigned long gpu_now(void) { unsigned long c; __asm__ volatile ("isb\n mrs %0, cntpct_el0" : "=r"(c)); return c; }
__attribute__((unused)) static unsigned long gpu_hz(void) { unsigned long f; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(f)); return f ? f : 54000000; }
#endif

#define GPU_TAG_MAX_RATE 0x00030004u
#define GPU_TAG_CLK_STATE 0x00038001u
#define GPU_TAG_CLK_RATE 0x00038002u
#define GPU_CLK_V3D 5u
#define GPU_PM_GRAFX 0xFE10010CUL
#define GPU_PM_PASSWORD 0x5a000000u
#define GPU_PM_V3DRSTN (1u << 6)
#define GPU_ASB 0xFEC11000UL
#define GPU_ASB_S 0x08
#define GPU_ASB_M 0x0c
#define GPU_ASB_ID 0x20
#define GPU_BRDG 0x62726467u
#define GPU_HUB 0xFEC00000UL
#define GPU_CORE0 0xFEC04000UL
/* core 0's registers for one render job (v3d_regs.h) */
#define GPU_MISCCFG 0x018
#define GPU_SLCACTL 0x024
#define GPU_L2TCACTL 0x030
#define GPU_L2TFLSTA 0x034
#define GPU_L2TFLEND 0x038
#define GPU_CT1CS 0x104
#define GPU_CT1CA 0x114
#define GPU_RFC 0x138
#define GPU_CT1QBA 0x164
#define GPU_CT1QEA 0x16c
/* the V3D sits on the 2711's SCB bus, which has no dma-ranges (bcm2711.dtsi): it sees ARM addresses as they are, not the
   0xC0000000 alias the legacy DMA engines need (audio.c) */
#define GPU_BUS(p) ((unsigned)(unsigned long)(p))

int gpu_up;   /* 1 once the ident read back as a V3D */
unsigned gpu_ver(unsigned ident1) { return (ident1 & 15) * 10 + ((ident1 >> 4) & 15); }

#if !defined(PI_BUILD) && !defined(GPU_HOST_TEST)
int gpu_bringup(void (*say)(const char *)) { say("gpu: no V3D on this machine\n"); return 0; }
int gpu_clear(void (*say)(const char *), unsigned rgba) { (void)rgba; say("gpu: no V3D on this machine\n"); return 0; }
int gpu_fill(void (*say)(const char *), unsigned *scr, unsigned pitch, int x, int y, int w, int h, unsigned px) { (void)scr; (void)pitch; (void)x; (void)y; (void)w; (void)h; (void)px; say("gpu: no V3D on this machine\n"); return 0; }
int gpu_copy(void (*say)(const char *), unsigned *src, unsigned spitch, unsigned *dst, unsigned dpitch, int w, int h) { (void)src; (void)spitch; (void)dst; (void)dpitch; (void)w; (void)h; say("gpu: no V3D on this machine\n"); return 0; }
int gpu_bench(void (*say)(const char *), unsigned *src, unsigned *dst, unsigned pitch, unsigned w, unsigned h, void (*cpu_copy)(int, int, int, int)) { (void)src; (void)dst; (void)pitch; (void)w; (void)h; (void)cpu_copy; say("gpu: no V3D on this machine\n"); return 0; }
int gpu_presenting; unsigned gpu_present_n, gpu_present_fails; static const char glast[1] = "";
int gpu_present(unsigned *scan, unsigned *back, unsigned pitch, int x, int y, int w, int h) { (void)scan; (void)back; (void)pitch; (void)x; (void)y; (void)w; (void)h; return 0; }
#else
/* One clock tag for clock 5, value then a zero (SET_CLOCK_RATE's skip-turbo). 1 with *out the answer, 0 refused: the call
   or the tag's own response bit (bit 31 of the size word, as power.h checks it). */
static int gpu_clock(unsigned tag, unsigned val, unsigned *out) {
    unsigned m[] = { 9 * 4, 0, tag, 12, 0, GPU_CLK_V3D, val, 0, 0 };
    for (unsigned i = 0; i < 9; i++) mbox[i] = m[i];
    if (!mbox_call() || !(mbox[4] & 0x80000000u) || mbox[5] != GPU_CLK_V3D) return 0;
    *out = mbox[6];
    return 1;
}

static int gpu_asb_on(unsigned long reg) {   /* bcm2835_asb_control(.., true): leave stop, wait for ACK to drop */
    GW(reg, GPU_PM_PASSWORD | (GR(reg) & ~1u));
    for (unsigned long t0 = gpu_now(); GR(reg) & 2u;) if (gpu_now() - t0 > gpu_hz() / 1000) return 0;
    return 1;
}

static char gl[96]; static unsigned gn;
static void ga(const char *s) { while (*s && gn < sizeof gl - 1) gl[gn++] = *s++; gl[gn] = 0; }
static void gd(unsigned v) { char t[12]; int i = 0; do t[i++] = (char)('0' + v % 10); while (v /= 10); while (i) { char c[2] = { t[--i], 0 }; ga(c); } }
static void gx(unsigned v) { ga("0x"); for (int s = 28; s >= 0; s -= 4) { char c[2] = { "0123456789abcdef"[(v >> s) & 15], 0 }; ga(c); } }

/* The bring-up; each step's line goes to say, and to the screen at once: if a step hangs the bus on a board, the last line
   shown names it. Returns 1 when the GPU answered. */
static void (*gsay)(const char *);
/* 13.29.0: while gpu_present runs, a line would redraw the screen, and the redraw comes straight back into gpu_present.
   So a present is quiet: its reason is kept in glast for `gpu present`, nothing is drawn. */
static int gquiet; static char glast[96];
static void show(const char *s) {
    if (gquiet) { unsigned i = 0; for (; s[i] && s[i] != '\n' && i < sizeof glast - 1; i++) glast[i] = s[i]; glast[i] = 0; return; }
    gsay(s); GPU_FLUSH();
}
static void showl(void) { ga("\n"); show(gl); gn = 0; }
int gpu_bringup(void (*say)(const char *)) {
    gsay = say; gn = 0;
    if (gpu_up) { show("gpu: V3D already up\n"); return 1; }
    unsigned id = GR(GPU_ASB + GPU_ASB_ID);   /* Linux reads it at probe, before any clock */
    if (id != GPU_BRDG) { ga("gpu: no V3D bridge (id "); gx(id); ga(")"); showl(); return 0; }
    unsigned max = 0, got = 0;
    if (!gpu_clock(GPU_TAG_MAX_RATE, 0, &max) || !max || !gpu_clock(GPU_TAG_CLK_STATE, 1, &got) || !gpu_clock(GPU_TAG_CLK_STATE, 0, &got)) {
        show("gpu: the firmware refused the V3D clock\n"); return 0;
    }
    ga("gpu: lifting the V3D reset (PM_GRAFX "); gx(GR(GPU_PM_GRAFX)); ga(")"); showl();
    GW(GPU_PM_GRAFX, GPU_PM_PASSWORD | (GR(GPU_PM_GRAFX) & 0x00ffffffu) | GPU_PM_V3DRSTN);   /* with the clock off, as Linux */
    if (!gpu_clock(GPU_TAG_CLK_STATE, 1, &got) || !gpu_clock(GPU_TAG_CLK_RATE, max, &got)) { show("gpu: the firmware refused the V3D clock\n"); return 0; }
    ga("gpu: V3D clock "); gd(got / 1000000); ga(" MHz, opening the bridge"); showl();
    if (!gpu_asb_on(GPU_ASB + GPU_ASB_M) || !gpu_asb_on(GPU_ASB + GPU_ASB_S)) { show("gpu: the V3D bridge did not answer\n"); return 0; }
    show("gpu: reading the V3D ident\n");
    unsigned i1 = GR(GPU_HUB + 0x0c), i2 = GR(GPU_HUB + 0x10), c0 = GR(GPU_CORE0 + 0x00), v = gpu_ver(i1);
    if (v < 40 || v > 79) { ga("gpu: V3D did not identify (hub ident1 "); gx(i1); ga(")"); showl(); return 0; }
    ga("gpu: V3D "); gd(v / 10); ga("."); gd(v % 10); ga(", "); gd((i1 >> 8) & 15); ga((i1 >> 8 & 15) == 1 ? " core, " : " cores, ");
    ga(i2 & (1u << 8) ? "MMU, " : "no MMU, "); ga("L3 cache "); gd(i2 & 255); ga(" KB, core ident "); gx(c0); showl();
    GW(GPU_CORE0 + GPU_MISCCFG, 1);   /* v3d_init_core: OVRTMUOUT, and the L2T flush range covers all memory */
    GW(GPU_CORE0 + GPU_L2TFLSTA, 0);
    GW(GPU_CORE0 + GPU_L2TFLEND, ~0u);
    gpu_up = 1;
    show("gpu: ready\n");
    return 1;
}

/* 13.4.1: the first job the V3D runs, a render control list (RCL) that clears tiles to a colour and stores them to memory.
   No binning, no shaders, MMU off. The packets are V3D 4.2's (Mesa's v3d_packet.xml, MIT), in the order Mesa's v3dx_rcl.c
   emits them: the common config first, the Z/stencil clear values last; a first tile that stores nothing and clears the
   tile buffer (Mesa's own workaround), then each real tile stored as raster RGBA8. The caches go as Linux's v3d_gem.c does
   them: L2T flushed and the slices invalidated before, the TMU write cache and L2T cleaned after. Done is the render frame
   count moving (CT1 queues one frame).
   13.20.0 (v14, slice 1): the same job over any rectangle of 64x64 tiles. The store's address is the rectangle's top left
   and its stride the row length in bytes; the V3D adds each tile's place from its coordinates and clips the last row and
   column to the frame. After a stored tile, a CLEAR_TILE_BUFFERS sets the buffer back to the clear colour for the next.
   `gpu fill` points it at the screen's back buffer, so the V3D paints pixels you can see. */
#define GPU_MAX 2048   /* frame side, in pixels: 32x32 tiles at most */
#define GPU_TILES 720  /* 13.28.0: tiles one list holds: 69 bytes of head and tail, at most 32 a tile, in gpu_cl's 24 KB (2048x2048 overran it) */
static unsigned char gpu_cl[24 * 1024] __attribute__((aligned(256)));
static unsigned gpu_px[64 * 64] __attribute__((aligned(4096)));
static unsigned gcn;
static unsigned long gt_cache, gt_job;   /* ticks gpu_paint spent in the CPU's cache cleans and on the V3D's job */
static void cb(unsigned v) { gpu_cl[gcn++] = (unsigned char)v; }
static void cw(unsigned long long v, int n) { while (n--) { cb((unsigned)v & 255); v >>= 8; } }
static int gpu_wait(unsigned long reg, unsigned bit) {
    for (unsigned long t0 = gpu_now(); GR(reg) & bit;) if (gpu_now() - t0 > gpu_hz() / 100) return 0;
    return 1;
}
/* One LOAD_TILE_BUFFER_GENERAL (packet 30, V3D 4.2) for RT0: the tile's pixels come from the source rectangle's top left,
   raster rgba8, row stride spitch * 4. The V3D adds each tile's place, as it does for the store. */
static void cload(unsigned *src, unsigned spitch, unsigned h) {
    cb(30); cw(((unsigned long long)27 << 12) | ((unsigned long long)spitch * 4 << 28) | ((unsigned long long)h << 48), 8); cw(GPU_BUS(src), 4);
}
/* Paint w x h pixels at dst (rows pitch pixels apart). With src (rows spitch apart), each tile is loaded from src first and
   no clear goes between tiles, so the result is src's pixels; with src NULL the tiles start from rgba, as before.
   1 done, 0 with a line said. */
static int gpu_paint(unsigned *dst, unsigned pitch, unsigned w, unsigned h, unsigned rgba, unsigned *src, unsigned spitch) {
    if (!gpu_up) { show("gpu: not up, run gpu first\n"); return 0; }   /* paint */
    if (!w || !h || w > GPU_MAX || h > GPU_MAX || w > pitch || ((unsigned long)dst & 15)) { show("gpu: bad rectangle\n"); return 0; }
    if (src && (spitch < w || spitch > 65536 || ((unsigned long)src & 15))) { show("gpu: bad rectangle\n"); return 0; }
    unsigned tw = (w + 63) / 64, th = (h + 63) / 64;
    if (tw * th > GPU_TILES) { show("gpu: bad rectangle\n"); return 0; }   /* the list would run past gpu_cl */
    unsigned long span = ((unsigned long)(h - 1) * pitch + w) * 4;
    unsigned long sspan = src ? ((unsigned long)(h - 1) * spitch + w) * 4 : 0;
    gcn = 0;
    cb(121); cw(((unsigned long long)w << 8) | ((unsigned long long)h << 24) | (1ull << 46) | (1ull << 47), 8);   /* COMMON: w x h, 1 RT, early Z off, depth_24 */
    cb(121); cw(3 | ((unsigned long long)rgba << 8), 8);                          /* CLEAR_COLORS_PART1 for RT0 */
    cb(121); cw(1 | (2u << 6), 8);                                                 /* COLOR: RT0 32 bpp, internal type 8 */
    cb(121); cw(2 | (0x3f800000ull << 16), 8);                                     /* ZS_CLEAR_VALUES: Z 1.0, last */
    cb(122); cw(((unsigned long long)tw << 16) | ((unsigned long long)th << 24) | ((unsigned long long)tw << 32) | ((unsigned long long)th << 44), 8);   /* SUPERTILE_CFG: 1x1 supertiles */
    cb(124); cw(0, 3); cb(26);                                                     /* TILE_COORDINATES 0,0; END_OF_LOADS */
    cb(29); cw(8, 12);                                                             /* STORE_TILE_BUFFER_GENERAL: none */
    cb(25); cb(3); cb(27);                                                         /* CLEAR_TILE_BUFFERS RTs and Z/S; END_OF_TILE */
    for (unsigned ty = 0; ty < th; ty++)
        for (unsigned tx = 0; tx < tw; tx++) {
            cb(124); cw(tx | ty << 12, 3);                                         /* TILE_COORDINATES */
            if (src) cload(src, spitch, h);                                        /* this tile's pixels from the source */
            cb(26);                                                                /* END_OF_LOADS */
            cb(29); cw((27ull << 12) | ((unsigned long long)pitch * 4 << 28) | ((unsigned long long)h << 48), 8); cw(GPU_BUS(dst), 4);   /* RT0, raster rgba8 */
            if (tx + 1 < tw || ty + 1 < th) { if (!src) { cb(25); cb(3); } cb(27); }   /* the next tile starts from the clear colour, or from its load */
        }
    cb(27); cb(19); cb(13);                                                        /* END_OF_TILE, FLUSH_VCD_CACHE, END_OF_RENDERING */
    unsigned long tc = gpu_now();   /* 13.28.0: gpu bench splits a frame into the CPU's cache cleans and the V3D's job */
    dcache_clean(gpu_cl, sizeof gpu_cl);
    dcache_clean(dst, span);   /* no dirty CPU line left to land on top of what the GPU writes */
    if (src) dcache_clean(src, sspan);   /* nor under what it reads */
    unsigned long tj = gpu_now(); gt_cache += tj - tc;
    GW(GPU_CORE0 + GPU_L2TCACTL, 1);   /* L2TFLS, mode flush */
    if (!gpu_wait(GPU_CORE0 + GPU_L2TCACTL, 1)) { show("gpu: the L2T flush never finished\n"); return 0; }
    GW(GPU_CORE0 + GPU_SLCACTL, 0x0f0f0f0fu);
    unsigned f0 = GR(GPU_CORE0 + GPU_RFC);
    GW(GPU_CORE0 + GPU_CT1QBA, GPU_BUS(gpu_cl));
    GW(GPU_CORE0 + GPU_CT1QEA, GPU_BUS(gpu_cl) + gcn);   /* this write starts the job */
    for (unsigned long t0 = gpu_now(); GR(GPU_CORE0 + GPU_RFC) == f0;)
        if (gpu_now() - t0 > gpu_hz() / 10) {
            ga("gpu: the job hung (CT1CS "); gx(GR(GPU_CORE0 + GPU_CT1CS)); ga(", at "); gx(GR(GPU_CORE0 + GPU_CT1CA)); ga(")"); showl();
            return 0;
        }
    GW(GPU_CORE0 + GPU_L2TCACTL, 1u << 8);   /* TMUWCF, then L2TFLS in clean mode */
    if (!gpu_wait(GPU_CORE0 + GPU_L2TCACTL, 1u << 8)) { show("gpu: the TMU write cache never cleaned\n"); return 0; }
    GW(GPU_CORE0 + GPU_L2TCACTL, 1 | (2u << 1));
    if (!gpu_wait(GPU_CORE0 + GPU_L2TCACTL, 1)) { show("gpu: the L2T clean never finished\n"); return 0; }
    tc = gpu_now(); gt_job += tc - tj;
    dcache_clean(dst, span);   /* dc civac: drops any stale line before the CPU reads what the GPU wrote */
    gt_cache += gpu_now() - tc;
    return 1;
}
int gpu_clear(void (*say)(const char *), unsigned rgba) {
    gsay = say; gn = 0;
    for (unsigned i = 0; i < 64 * 64; i++) gpu_px[i] = 0;
    if (!gpu_paint(gpu_px, 64, 64, 64, rgba, 0, 0)) return 0;
    unsigned bad = 0;
    for (unsigned i = 0; i < 64 * 64; i++) bad += gpu_px[i] != rgba;
    if (bad) { ga("gpu: the V3D ran but "); gd(bad); ga(" of 4096 pixels are wrong (first "); gx(gpu_px[0]); ga(")"); showl(); return 0; }
    ga("gpu: the V3D cleared 64x64 pixels to "); gx(rgba); showl();
    return 1;
}
/* 13.20.0: the V3D paints a w x h rectangle of the screen at x,y (x a multiple of 4) in the screen's own pixel format, then
   the CPU checks every pixel and shows it. */
int gpu_fill(void (*say)(const char *), unsigned *scr, unsigned pitch, int x, int y, int w, int h, unsigned px) {
    gsay = say; gn = 0;
    if (!scr || x < 0 || y < 0 || w <= 0 || h <= 0 || (x & 3)) { show("gpu: bad rectangle\n"); return 0; }
    unsigned *dst = scr + (unsigned long)y * pitch + (unsigned)x;
    if (!gpu_paint(dst, pitch, (unsigned)w, (unsigned)h, px, 0, 0)) return 0;
    unsigned bad = 0;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) bad += dst[(unsigned long)j * pitch + (unsigned)i] != px;
    if (bad) { ga("gpu: the V3D ran but "); gd(bad); ga(" pixels are wrong"); showl(); return 0; }
    ga("gpu: the V3D painted "); gd((unsigned)w); ga("x"); gd((unsigned)h); ga(" pixels on the screen"); showl();
    return 1;
}
/* 13.20.1 (v14, slice 2): the V3D copies a w x h rectangle from src (rows spitch apart) to dst (rows dpitch apart). Each tile
   is loaded from the source and stored to the destination, so the copy is the compositing primitive. The CPU then checks
   every pixel against the source. */
int gpu_copy(void (*say)(const char *), unsigned *src, unsigned spitch, unsigned *dst, unsigned dpitch, int w, int h) {
    gsay = say; gn = 0;
    if (!src || !dst || w <= 0 || h <= 0 || spitch < (unsigned)w || dpitch < (unsigned)w) { show("gpu: bad rectangle\n"); return 0; }
    if (!gpu_paint(dst, dpitch, (unsigned)w, (unsigned)h, 0, src, spitch)) return 0;
    unsigned bad = 0;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) bad += dst[(unsigned long)j * dpitch + (unsigned)i] != src[(unsigned long)j * spitch + (unsigned)i];
    if (bad) { ga("gpu: the V3D ran but "); gd(bad); ga(" pixels are wrong"); showl(); return 0; }
    ga("gpu: the V3D copied "); gd((unsigned)w); ga("x"); gd((unsigned)h); ga(" pixels"); showl();
    return 1;
}
/* 13.28.0 (v14, slice 3): `gpu bench`, the question v14 turns on: is the V3D's present of a frame faster than the CPU's?
   Five presents each way, back buffer to scanout, as big as one list holds: the CPU's (cpu_copy, main.c's fb_copy: the
   copy and its cache clean), then the V3D's (gpu_paint with a load per tile), whose time is split into the CPU's cache
   cleans around the job and the job itself. The scanout gets the same pixels either way, so the screen does not change;
   then every pixel is checked. The numbers say what slice 4 is: a present through the V3D, the scanout mapped
   write-combining first, or the V3D drawing something else. */
extern int gpu_presenting;   /* gpu_present's switch, below */
static void gms(unsigned long t) { unsigned long d = t * 10000 / gpu_hz(); gd((unsigned)(d / 10)); ga("."); gd((unsigned)(d % 10)); ga(" ms"); }
int gpu_bench(void (*say)(const char *), unsigned *src, unsigned *dst, unsigned pitch, unsigned w, unsigned h, void (*cpu_copy)(int, int, int, int)) {
    gsay = say; gn = 0;
    if (!gpu_up) { show("gpu: not up, run gpu first\n"); return 0; }
    if (!src || !dst || src == dst || !w || !h) { show("gpu: no back buffer to copy from\n"); return 0; }
    if (w > GPU_MAX) w = GPU_MAX;
    unsigned rows = GPU_TILES / ((w + 63) / 64) * 64; if (h > rows) h = rows;
    /* 14.1.2: the CPU's copy is fb_copy, which hands a rectangle to gpu_present first: with `gpu present on` the "cpu" time
       was the V3D's own present. Presenting is off for those five and back as it was after. */
    int was = gpu_presenting; gpu_presenting = 0;
    unsigned long t = gpu_now();
    for (int i = 0; i < 5; i++) cpu_copy(0, 0, (int)w, (int)h);
    unsigned long cpu = gpu_now() - t;
    gpu_presenting = was;
    gt_cache = gt_job = 0; t = gpu_now();
    for (int i = 0; i < 5; i++) if (!gpu_paint(dst, pitch, w, h, 0, src, pitch)) return 0;
    unsigned long gpu = gpu_now() - t, bad = 0;
    for (unsigned j = 0; j < h; j++) for (unsigned i = 0; i < w; i++) bad += dst[(unsigned long)j * pitch + i] != src[(unsigned long)j * pitch + i];
    ga("gpu bench "); gd(w); ga("x"); gd(h); ga(", a frame: cpu "); gms(cpu / 5); ga(", gpu "); gms(gpu / 5);
    ga(" (cache cleans "); gms(gt_cache / 5); ga(", the V3D "); gms(gt_job / 5); ga(")"); showl();
    if (bad) { ga("gpu: the V3D's frame has "); gd((unsigned)bad); ga(" wrong pixels"); showl(); return 0; }
    show(gpu < cpu ? "gpu: the V3D is faster, frames match\n" : "gpu: the CPU is faster, frames match\n");
    return 1;
}
/* 13.29.0 (v14, slice 4): `gpu present on`. main.c's fb_copy, the one place the back buffer reaches the screen, hands each
   dirty rectangle here first. The V3D copies it (a load and a store per tile, as gpu copy), widened left to a multiple of
   4 pixels (the store wants 16-byte rows) and split into bands one list holds. Synchronous for now: the CPU waits, so
   nothing draws into the back buffer under a running job. Any failure turns presenting off and returns 0, and the caller
   copies with the CPU, so the screen is never left stale; the reason waits in glast for `gpu present`. */
int gpu_presenting; unsigned gpu_present_n, gpu_present_fails;
int gpu_present(unsigned *scan, unsigned *back, unsigned pitch, int x, int y, int w, int h) {
    if (!gpu_presenting) return 0;
    if (!gpu_up || !scan || !back || x < 0 || y < 0 || w <= 0 || h <= 0) return 0;
    int x0 = x & ~3; w = (w + (x - x0) + 3) & ~3;
    if (x0 + w > (int)pitch) w = (int)pitch - x0;
    if (w <= 0 || w > GPU_MAX) return 0;   /* wider than one list: the CPU, presenting stays on */
    int band = (int)(GPU_TILES / ((unsigned)(w + 63) / 64)) * 64; if (band > GPU_MAX) band = GPU_MAX;
    gquiet = 1; glast[0] = 0;
    int ok = 1;
    for (int r = 0; r < h && ok; r += band) {
        unsigned long o = (unsigned long)(y + r) * pitch + (unsigned)x0;
        ok = gpu_paint(scan + o, pitch, (unsigned)w, (unsigned)(h - r < band ? h - r : band), 0, back + o, pitch);
    }
    gquiet = 0;
    if (!ok) { gpu_presenting = 0; gpu_present_fails++; return 0; }
    gpu_present_n++;
    return 1;
}
#endif

#ifndef GPU_HOST_TEST
extern void (*cmd_out)(const char *s);
static int gpu_word(const char *q, const char *w) { for (; *w; w++, q++) if (*q != *w) return 0; return 1; }
void fb_copy_now(int x, int y, int w, int h);   /* main.c: the CPU's present */
static void gpu_num(const char *a, unsigned v, const char *b) {   /* one line for cmd_out: a, v, b */
    char t[96]; unsigned k = 0, i = 0; char d[12];
    while (*a && k < 60) t[k++] = *a++;
    do d[i++] = (char)('0' + v % 10); while ((v /= 10) && i < 11);
    while (i) t[k++] = d[--i];
    while (*b && k < 94) t[k++] = *b++;
    t[k] = 0; cmd_out(t);
}
/* 13.29.0: `gpu test`, the v14 board test on the Pi itself, nothing on the Mac: bring-up, a clear, a fill and a copy on the
   screen, the bench, then one full-screen present through the V3D, each PASS or FAIL, and one summary line. Presenting is
   left off; `gpu present on` keeps it. */
static int gpu_test_step(const char *name, int ok, int *pass) { cmd_out(ok ? "gpu test: PASS " : "gpu test: FAIL "); cmd_out(name); cmd_out("\n"); *pass += ok; return ok; }
static int gpu_test(void) {   /* 17.1.0: returns how many of the six passed, for `board` */
    int pass = 0;
    if (!gpu_test_step("bring-up", gpu_bringup(cmd_out), &pass)) { cmd_out("gpu test: stopped, the V3D did not come up\n"); return pass; }
    if (!gpu_test_step("clear", gpu_clear(cmd_out, 0xff2c50b5u), &pass)) { cmd_out("gpu test: stopped, the V3D ran no job\n"); return pass; }
    int w = (int)fb_w / 3 & ~15, h = (int)fb_h / 3, x = ((int)fb_w - w) / 2 & ~15, y = ((int)fb_h - h) / 2;
    gpu_test_step("fill", gpu_fill(cmd_out, fb, fb_pitch, x, y, w, h, fb_color(0xb5502cu) | 0xff000000u), &pass);
    gpu_test_step("copy", gpu_copy(cmd_out, fb, fb_pitch, fb + w, fb_pitch, w, h), &pass);
    fb_flush(0, 0, (int)fb_w, (int)fb_h);
    gpu_test_step("bench", gpu_bench(cmd_out, fb, fb_scan, fb_pitch, fb_w, fb_h, fb_copy_now), &pass);
    unsigned n0 = gpu_present_n, f0 = gpu_present_fails;
    gpu_presenting = 1; fb_copy_now(0, 0, (int)fb_w, (int)fb_h); gpu_presenting = 0;   /* fb_copy itself: fb_flush only notes the rectangle while a redraw holds the screen */
    gpu_test_step("present", gpu_present_n > n0 && gpu_present_fails == f0, &pass);
    if (gpu_present_fails != f0) { cmd_out("gpu test: the present fell back: "); cmd_out(glast); cmd_out("\n"); }
    desk_redraw();   /* 15.1.2: fill and copy drew into fb itself; the board showed a window's title bar torn by the copy */
    gpu_num("gpu test: ", (unsigned)pass, pass == 6 ? " of 6 passed. gpu present on to keep the V3D presenting\n" : " of 6 passed. Send these lines\n");
    return pass;
}
int gpu_test_passes(void) { return gpu_test(); }   /* board.c */
int gpu_command(const char *q, unsigned n) {   /* cmd.c: `gpu`, `gpu clear`, `gpu fill`, `gpu copy`, `gpu bench`, `gpu present [on|off]`, `gpu test` */
    if (n < 3 || q[0] != 'g' || q[1] != 'p' || q[2] != 'u') return 0;
    if (n == 3) { gpu_bringup(cmd_out); return 1; }
    if (n == 8 && gpu_word(q + 3, " test")) { gpu_test(); return 1; }
    if (n >= 11 && gpu_word(q + 3, " present")) {   /* 13.29.0 */
        if (n == 14 && gpu_word(q + 11, " on")) {
#if defined(PI_BUILD)
            if (!gpu_up) { cmd_out("gpu: not up, run gpu first\n"); return 1; }
            gpu_presenting = 1; cmd_out("gpu: the V3D presents every frame now (gpu present off for the CPU)\n");
#else
            cmd_out("gpu: no V3D on this machine\n");
#endif
            return 1;
        }
        if (n == 15 && gpu_word(q + 11, " off")) { gpu_presenting = 0; cmd_out("gpu: the CPU presents every frame\n"); return 1; }
        if (n != 11) return 0;
        cmd_out(gpu_presenting ? "gpu: presenting through the V3D\n" : "gpu: presenting with the CPU\n");
        gpu_num("gpu: ", gpu_present_n, " frames by the V3D\n");
        if (gpu_present_fails) { gpu_num("gpu: ", gpu_present_fails, " fell back to the CPU, last: "); cmd_out(glast); cmd_out("\n"); }
        return 1;
    }
    if (n == 9 && gpu_word(q + 3, " clear")) { gpu_clear(cmd_out, 0xff2c50b5u); return 1; }   /* terracotta #b5502c as RGBA8 bytes */
    if (n == 9 && gpu_word(q + 3, " bench")) { gpu_bench(cmd_out, fb, fb_scan, fb_pitch, fb_w, fb_h, fb_copy_now); return 1; }
    if (n != 8) return 0;
    if (gpu_word(q + 3, " copy")) {   /* the top-left third of the back buffer, one third to the right */
        int w = (int)fb_w / 3 & ~15, h = (int)fb_h / 3;
        if (gpu_copy(cmd_out, fb, fb_pitch, fb + w, fb_pitch, w, h)) fb_flush(w, 0, w, h);
        return 1;
    }
    if (!gpu_word(q + 3, " fill")) return 0;
    /* a terracotta panel in the middle of the screen, a third of each side; the next redraw of that spot paints over it */
    int w = (int)fb_w / 3 & ~15, h = (int)fb_h / 3, x = ((int)fb_w - w) / 2 & ~15, y = ((int)fb_h - h) / 2;
    if (gpu_fill(cmd_out, fb, fb_pitch, x, y, w, h, fb_color(0xb5502cu) | 0xff000000u)) fb_flush(x, y, w, h);
    return 1;
}
#endif

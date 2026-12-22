/* crash.c: cut out of main.c (the god-file split). The crash screen: an unexpected exception at EL1 reported on the UART and drawn as a panel, then a quiet halt. Built as part of main.o (the Makefile's MAINSRC) with
   main.c's own flags; what it shares with main.c is declared in kmain.h. */
#include "kmain.h"
#include "lang.h"
/* ---- The crash screen. An unexpected exception at EL1 (a kernel bug; the deliberate EL0 faults are answered in
   exc_el0_sync) ends here: the report goes out on the UART first, then onto the screen as a red panel over whatever was
   drawn, then the core sleeps in a wfe loop for good. Nothing here uses floating point or the console (which may be
   the thing that faulted): the UART is written raw and the panel is the 8x16 VGA font, integer stores only, cleaned
   out of the data cache so a real GPU shows it. A fault inside this code halts quietly rather than looping. ---- */
#define CRASH_BG 0x00900000
#define CRASH_ROWS 12
#define CRASH_COLS 100
static char crash_txt[CRASH_ROWS][CRASH_COLS];
static unsigned crash_row, crash_col;
static void crash_c(char c) { if (crash_row < CRASH_ROWS && crash_col < CRASH_COLS - 1) crash_txt[crash_row][crash_col++] = c; }
static void crash_s(const char *s) { while (*s) crash_c(*s++); }
static void crash_x(unsigned long v) { crash_s("0x"); for (int i = 60; i >= 0; i -= 4) crash_c("0123456789abcdef"[(v >> i) & 15]); }
static void crash_nl(void) { if (crash_row < CRASH_ROWS) crash_txt[crash_row][crash_col] = 0; crash_row++; crash_col = 0; }
static const char *crash_class(unsigned ec) {
    switch (ec) {
    case 0x00: return "unknown reason";   case 0x01: return "wfi or wfe trapped";   case 0x07: return "floating point access trapped";
    case 0x0e: return "illegal execution state";   case 0x15: return "svc";   case 0x20: case 0x21: return "instruction abort";
    case 0x22: return "pc alignment fault";   case 0x24: case 0x25: return "data abort";   case 0x26: return "sp alignment fault";
    case 0x2c: return "floating point exception";   case 0x2f: return "serror";   case 0x3c: return "brk";
    default: return "exception";
    }
}
void crash(const struct frame *f) {
    static int crashing;
    __asm__ volatile ("msr daifset, #3" ::: "memory");   /* no interrupt may run while we report */
    if (crashing++) for (;;) __asm__ volatile ("wfe");   /* a second fault, in here: stay quiet and halted */
    con_live = 0;   /* console_putc only keeps the log from now on: the screen is ours */
    unsigned long far; __asm__ volatile ("mrs %0, far_el1" : "=r"(far));
    unsigned ec = (unsigned)(f->esr >> 26), fsc = (unsigned)(f->esr & 0x3f);
    crash_s("KERNEL CRASH: "); crash_s(crash_class(ec));
    if (ec == 0x20 || ec == 0x21 || ec == 0x24 || ec == 0x25) {
        crash_s((fsc & 0x3c) == 0x0c ? ", permission fault level " : (fsc & 0x3c) == 0x04 ? ", translation fault level " : (fsc & 0x3c) == 0x08 ? ", access flag fault level " : ", fault code ");
        crash_c((char)('0' + ((fsc & 0x3c) == 0x0c || (fsc & 0x3c) == 0x04 || (fsc & 0x3c) == 0x08 ? (fsc & 3) : fsc % 10)));
    }
    crash_nl();
    crash_s("ESR "); crash_x(f->esr); crash_s(" EC "); crash_x(ec); crash_nl();
    crash_s("FAR "); crash_x(far); crash_nl();
    crash_s("ELR "); crash_x(f->elr); crash_nl();
    crash_s("last console lines:"); crash_nl();
    unsigned end = con_p.len;
    if (end && con_p.log[end - 1] == '\n') end--;
    unsigned start = end; int nl = 0;
    while (start > 0) { if (con_p.log[start - 1] == '\n' && ++nl >= 5) break; start--; }
    for (unsigned i = start; i < end; i++) { if (con_p.log[i] == '\n') crash_nl(); else if (con_p.log[i] != '\r') crash_c(con_p.log[i]); }
    crash_nl();
    crash_s("halted: this core sleeps in a wfe loop"); crash_nl();
    for (unsigned r = 0; r < CRASH_ROWS && r < crash_row; r++) {   /* the UART first: it works whatever state the screen is in */
        for (const char *p = crash_txt[r]; *p; p++) con_tx(*p);
        con_tx('\n');
    }
    if (fb) {
        fb_defer = fb_mute = 0;   /* a fault inside a batch: the crash screen goes out now */
        int s = ((int)fb_h * 10 / 600 + 5) / 10; if (s < 1) s = 1;
        int px = 16 * s, py = 32 * s, pw = (int)fb_w - 32 * s, ph = 16 * s * (CRASH_ROWS + 2);
        fb_rect(px, py, pw, ph, CRASH_BG);
        unsigned white = fb_color(0x00ffffff);
        int cols = (pw - 16 * s) / (8 * s);
        for (unsigned r = 0; r < CRASH_ROWS && r < crash_row; r++)
            for (int c = 0; c < cols && crash_txt[r][c]; c++) {
                char ch = crash_txt[r][c];
                if (ch < VGAFONT_FIRST || ch > VGAFONT_LAST) continue;
                const unsigned char *g = vgafont + (ch - VGAFONT_FIRST) * 16;
                int gx0 = px + 8 * s + c * 8 * s, gy0 = py + 8 * s + (int)r * 16 * s;
                for (int gy = 0; gy < 16; gy++) for (int gx = 0; gx < 8; gx++) if (g[gy] & (0x80 >> gx))
                    for (int a = 0; a < s; a++) for (int b = 0; b < s; b++) fb[(unsigned)(gy0 + gy * s + a) * fb_pitch + (unsigned)(gx0 + gx * s + b)] = white;
            }
        fb_flush(px, py, pw, ph);   /* out of the data cache to RAM: the GPU reads RAM */
    }
    for (;;) __asm__ volatile ("wfe");
}

/* Desktop slice 2: the dock is the i386 desktop's own painters (kernel/gui_paint.c) and layout (kernel/dock_geom.c),
   linked into this build. They draw through five window.h calls, answered here over the framebuffer: a 1080p or
   taller screen is the i386 desktop's 960x540 grid at scale 2, anything smaller is scale 1. */
#include "../../drivers/window.h"
#include "../../lib/ease.h"
#include "../../drivers/png.h"
#include "../../kernel/dock_geom.h"
#include "../../kernel/gui_paint.h"
#include "../../kernel/icon_art.h"
const unsigned char *const *const icon_art = ICON_ART;   /* keys.c draws the Launchpad from the same art: one copy of the PNGs */
const unsigned int *const icon_art_len = ICON_ART_LEN;
#include "../../kernel/boot_mark.h"
#ifndef DOCK_PCT_BOOT
#define DOCK_PCT_BOOT 7   /* arm64-1080-check.py builds with 5 */
#endif
int dock_scale_pct = DOCK_PCT_BOOT;   /* the i386 default (Settings can change it there; nothing does here yet) */
unsigned int window_scale(void) { return fb_h >= 1080 && fb_w >= 1600 ? 2 : 1; }   /* 8.13.0: and wide, so a 720x1280 panel standing up keeps its 720 */
unsigned int window_width(void) { return fb_w / window_scale(); }
unsigned int window_height(void) { return fb_h / window_scale(); }
/* Offscreen painting. On the Pi the framebuffer is the live scanout: a window repainted in place shows every half-drawn
   state (the cleared well, then the text going back) as flicker. off_begin copies the window's rectangle into a
   window-sized buffer and points fb at it, shifted so the same screen coordinates land inside it (fb_pitch becomes the
   window's width); the painters then draw as usual. off_end points fb back and copies the finished rectangle to the real
   screen row by row, top to bottom, in one pass. The buffer is one bump-heap block (2.3 MB for the 900x630 window at
   1080p), taken once at boot and kept; if the heap cannot give it, off_begin says 0 and the caller paints in place. */
unsigned *off_buf, *off_real;
static unsigned off_cap, off_real_pitch, off_x, off_y, off_w, off_h;
static int clip_x0, clip_y0, clip_x1 = 1 << 30, clip_y1 = 1 << 30;   /* window_pixel_phys stays inside the buffer while it is the target */
static void off_copy_row(unsigned *d, const unsigned *s, unsigned n) {
    unsigned long *dl = (unsigned long *)d; const unsigned long *sl = (const unsigned long *)s;
    unsigned i = 0;
    if ((((unsigned long)d | (unsigned long)s) & 7) == 0) for (; i + 2 <= n; i += 2) *dl++ = *sl++;
    for (d += i, s += i; i < n; i++) *d++ = *s++;
}
void off_reserve(int w, int h) { off_buf = kmalloc((unsigned)(w * h) * 4); off_cap = off_buf ? (unsigned)(w * h) : 0; }   /* once at boot, before any heap_mark: a mark's release would otherwise rewind over a block taken inside it */
int off_begin(int x, int y, int w, int h) {   /* physical pixels */
    if (off_on || !fb) return 0;
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > (int)fb_w || y + h > (int)fb_h) return 0;
    if (!off_buf || (unsigned)(w * h) > off_cap) return 0;
    off_x = (unsigned)x; off_y = (unsigned)y; off_w = (unsigned)w; off_h = (unsigned)h;
    for (unsigned j = 0; j < off_h; j++) off_copy_row(off_buf + j * off_w, fb + (off_y + j) * fb_pitch + off_x, off_w);
    off_real = fb; off_real_pitch = fb_pitch;
    fb = (unsigned *)((unsigned long)off_buf - ((unsigned long)off_y * off_w + off_x) * 4);
    fb_pitch = off_w;
    clip_x0 = x; clip_y0 = y; clip_x1 = x + w; clip_y1 = y + h;
    off_on = 1;
    return 1;
}
void off_end(void) {
    if (!off_on) return;
    fb = off_real; fb_pitch = off_real_pitch; off_on = 0;
    clip_x0 = clip_y0 = 0; clip_x1 = clip_y1 = 1 << 30;
    for (unsigned j = 0; j < off_h; j++) off_copy_row(fb + (off_y + j) * fb_pitch + off_x, off_buf + j * off_w, off_w);
    fb_flush((int)off_x, (int)off_y, (int)off_w, (int)off_h);
}
unsigned long off_screen_hash(int x, int y, int w, int h) {   /* FNV-1a over a rectangle of the REAL screen, whichever buffer fb points at (the trace build's proof) */
    unsigned *r = off_on ? off_real : fb; unsigned p = off_on ? off_real_pitch : fb_pitch; unsigned long v = 1469598103934665603UL;
    for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) v = (v ^ r[(unsigned)j * p + (unsigned)i]) * 1099511628211UL;
    return v;
}
void window_pixel_phys(int px, int py, unsigned int color) {
    if (px >= clip_x0 && py >= clip_y0 && px < clip_x1 && py < clip_y1 && px >= 0 && py >= 0 && px < (int)fb_w && py < (int)fb_h) fb[(unsigned)py * fb_pitch + (unsigned)px] = fb_color(color);
}
unsigned int window_get_pixel_phys(int px, int py) {
    return px >= clip_x0 && py >= clip_y0 && px < clip_x1 && py < clip_y1 && px >= 0 && py >= 0 && px < (int)fb_w && py < (int)fb_h ? fb_color(fb[(unsigned)py * fb_pitch + (unsigned)px]) : 0;
}
void window_fill_rect_phys(int px, int py, int w, int h, unsigned int color) {   /* 21: cut to the clip and the screen once, then whole rows */
    int x0 = px > clip_x0 ? px : clip_x0, y0 = py > clip_y0 ? py : clip_y0, x1 = px + w < clip_x1 ? px + w : clip_x1, y1 = py + h < clip_y1 ? py + h : clip_y1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)fb_w) x1 = (int)fb_w;
    if (y1 > (int)fb_h) y1 = (int)fb_h;
    unsigned c = fb_color(color);
    for (int y = y0; y < y1; y++) { unsigned *d = fb + (unsigned)y * fb_pitch; for (int x = x0; x < x1; x++) d[x] = c; }
}
/* 21: the painters stay inside a rectangle (physical px) while a drag recomposes only what it uncovered. desk_compose sets it;
   off_begin's own clip wins while an offscreen buffer is the target. app_blit reads it to blit only the rows and columns inside. */
void paint_clip(int x0, int y0, int x1, int y1) { if (!off_on) { clip_x0 = x0; clip_y0 = y0; clip_x1 = x1; clip_y1 = y1; } }
void paint_unclip(void) { if (!off_on) { clip_x0 = clip_y0 = 0; clip_x1 = clip_y1 = 1 << 30; } }
void paint_clip_get(int *r) { r[0] = clip_x0; r[1] = clip_y0; r[2] = clip_x1; r[3] = clip_y1; }
/* Slice 3: the logical calls the circle, capsule and window frame painters make. There is never an offscreen target
   here, and a logical pixel is a window_scale() square, as in drivers/window.c. */
int window_has_target(void) { return 0; }
void window_pixel(int x, int y, unsigned int color) { int s = (int)window_scale(); window_fill_rect_phys(x * s, y * s, s, s, color); }
void window_rect(int x, int y, int w, int h, unsigned int color) { int s = (int)window_scale(); window_fill_rect_phys(x * s, y * s, w * s, h * s, color); }
/* The painters' text: DejaVu Sans at 12 on the logical grid, the i386 UI size (a 24 pixel face in a 32 pixel line at
   scale 2), with the baseline 12.5 below the line box's top. Nothing draws before text_init has loaded the faces. */
void gui_text(const char *s, int x, int y, unsigned int fg) {
    int k = (int)window_scale();
    if (y * k >= clip_y1 || (y + 20) * k <= clip_y0 || x * k >= clip_x1) return;   /* 21: its line is outside the clip */
    if (see_on) see_gui(x, y + 12, s, gui_text_width(s));   /* samsee.h: Samantha is looking at this window */
    if (text_ok) text_draw(2, s, x * k, y * k + 25 * k / 2, 120 * k, fb_color(fg), fb, fb_pitch, (int)fb_w, (int)fb_h);
}
int gui_text_width(const char *s) { int k = (int)window_scale(); return text_ok ? text_width(2, s, 120 * k) / k : 0; }
/* The icon text (window labels): bold sans, face 0..3 a 16, 20, 24 or 28 physical pixel face times
   mul, as i386's wx_text, with the line box's top at logical ly; DejaVu's ascent puts the baseline 93% of a face down. */
void gui_icon_text(const char *s, int lx, int ly, int face, int mul, unsigned int fg) {
    int k = (int)window_scale(), px = (16 + 4 * face) * mul;
    if (see_on && text_ok) see_gui(lx, ly + px * 93 / 100 / k, s, text_width(1, s, px * 10) / k);
    if (text_ok) text_draw(1, s, lx * k, ly * k + px * 93 / 100, px * 10, fb_color(fg), fb, fb_pitch, (int)fb_w, (int)fb_h);
}
int gui_icon_text_w(const char *s, int face, int mul) { int k = (int)window_scale(); return text_ok ? (text_width(1, s, (16 + 4 * face) * mul * 10) + k - 1) / k : 0; }
/* The wallpaper is already on the screen, so reading the framebuffer is reading the wallpaper, as long as the dock is
   painted before anything else covers its band. */
unsigned int gui_wallpaper_sample(int px, int py, int sway) { (void)sway; return window_get_pixel_phys(px, py); }
/* 2.25: the brand mark in the menu bar's corner, as on i386 (gui_draw_mark_sized): the small copy of the scribbled
   tree from kernel/boot_mark.h, box-filtered to T physical pixels and blended in ink over what is there, its ground
   (menu_mark_acc, 3.0) in terracotta. Drawn bigger than stored (the boot screen, 220 px at 1080p), it blends the four
   nearest stored pixels instead, so the curves stay smooth rather than stepping in 2 to 3 pixel blocks. */
static unsigned mark_lerp_n(const unsigned char *m, int n, int x0, int y0, int wx, int wy) {
    int x1 = x0 + 1 < n ? x0 + 1 : x0, y1 = y0 + 1 < n ? y0 + 1 : y0;
    return (unsigned)(((m[y0 * n + x0] * (256 - wx) + m[y0 * n + x1] * wx) * (256 - wy)
                     + (m[y1 * n + x0] * (256 - wx) + m[y1 * n + x1] * wx) * wy) >> 16);
}
static unsigned mark_lerp(const unsigned char *m, int x0, int y0, int wx, int wy) { return mark_lerp_n(m, MENU_MARK_W, x0, y0, wx, wy); }
#ifdef QUIET_BOOT
/* The splash's mark over a known flat ground written straight to the screen, so nothing depends on what was there
   before. 8.0, Apple style: the flat glyph in one ink (splash_mark.h, 400 px coverage), each screen pixel the
   average coverage of the stored pixels under it. */
#include "splash_mark.h"
#include "../../drivers/inflate.h"
static unsigned char splash_mark_cov[SPLASH_MARK_W * SPLASH_MARK_H];   /* 13.27.3: unpacked from splash_mark_z on first use */
void splash_mark(int cx, int cy, int T, unsigned bg) {
    static int ready;   /* 0 not yet, 1 ready, -1 damaged: no mark, the grey ground and bar still draw */
    if (!ready) ready = inflate_checked(splash_mark_z, sizeof splash_mark_z, splash_mark_cov, sizeof splash_mark_cov, SPLASH_MARK_Z_SUM) ? -1 : 1;
    if (ready < 0) return;
    const unsigned ink = 0x001C1C1E;
    int ox = cx - T / 2, oy = cy - T / 2, n = SPLASH_MARK_W;
    for (int row = 0; row < T; row++) for (int col = 0; col < T; col++) {
        int x0 = col * n / T, x1 = (col + 1) * n / T, y0 = row * n / T, y1 = (row + 1) * n / T;
        if (x1 <= x0) x1 = x0 + 1;   /* past 400 px (a screen over 1440 tall) one stored pixel serves several */
        if (y1 <= y0) y1 = y0 + 1;
        unsigned as = 0, k = (unsigned)((x1 - x0) * (y1 - y0));
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) as += splash_mark_cov[y * n + x];
        if (!as) continue;
        unsigned a = as / k, out = 0;
        for (int sh = 0; sh <= 16; sh += 8)   /* ink over the ground, lane by lane */
            out |= ((((ink >> sh) & 0xFF) * a + ((bg >> sh) & 0xFF) * (255 - a)) / 255) << sh;
        fb_rect(ox + col, oy + row, 1, 1, out);
    }
    fb_flush(ox, oy, T, T);   /* out of the data cache to RAM: the GPU reads RAM, so unflushed rows reached the Pi screen as torn slivers */
}
#endif
void menu_mark_paint(int cx, int cy, int T, unsigned ink) {
    int ox = cx - T / 2, oy = cy - T / 2;
    for (int row = 0; row < T; row++) for (int col = 0; col < T; col++) {
        unsigned a, g;
        if (T > MENU_MARK_W) {   /* sample point in 1/256 stored pixels, centre to centre */
            int fx = (2 * col + 1) * MENU_MARK_W * 128 / T - 128, fy = (2 * row + 1) * MENU_MARK_H * 128 / T - 128;
            if (fx < 0) fx = 0;
            if (fy < 0) fy = 0;
            a = mark_lerp(menu_mark_cov, fx >> 8, fy >> 8, fx & 255, fy & 255);
            g = mark_lerp(menu_mark_acc, fx >> 8, fy >> 8, fx & 255, fy & 255);
        } else {
            int c0 = col * MENU_MARK_W / T, c1 = (col + 1) * MENU_MARK_W / T, r0 = row * MENU_MARK_H / T, r1 = (row + 1) * MENU_MARK_H / T;
            if (c1 == c0) c1 = c0 + 1;
            if (r1 == r0) r1 = r0 + 1;
            int sum = 0, gsum = 0, n = (c1 - c0) * (r1 - r0);
            for (int y = r0; y < r1; y++) for (int x = c0; x < c1; x++) { sum += menu_mark_cov[y * MENU_MARK_W + x]; gsum += menu_mark_acc[y * MENU_MARK_W + x]; }
            a = (unsigned)(sum / n); g = (unsigned)(gsum / n);
        }
        if (!a) continue;
        unsigned d = window_get_pixel_phys(ox + col, oy + row), out = 0;
        for (int sh = 0; sh <= 16; sh += 8)
            out |= ((((ink >> sh) & 0xFF) * (a - g) + ((MARK_GROUND >> sh) & 0xFF) * g + ((d >> sh) & 0xFF) * (255 - a)) / 255) << sh;
        window_pixel_phys(ox + col, oy + row, out);
    }
}
/* The live Calendar tile shows a month and day once network time is available. */
unsigned long net_clock_utc(void);   /* ip.c: UTC seconds once the network has told us, 0 before */
unsigned long civil_days(long y, unsigned m, unsigned d);
void clock_local(unsigned long utc, unsigned *hh, unsigned *mm, unsigned *mon, unsigned *day);
long clock_year;   /* the local year of the last clock_local call */
#ifdef CAL_TEST_UTC
unsigned long cal_utc(void) { return CAL_TEST_UTC; }   /* the caltest build: a fixed date for arm64-calicon-check.py */
#elif defined(MUSIC_TEST_UTC)
unsigned long cal_utc(void) { return MUSIC_TEST_UTC + cnt_now() / cnt_hz(); }   /* the musictest build: a clock that ticks, which paces Music's `music: at` lines (arm64-music-check.py) */
#else
unsigned long cal_utc(void) { return net_clock_utc(); }
#endif
long clock_offset(unsigned long utc);   /* seconds to subtract from UTC for Vancouver wall time (the one time-zone path) */
unsigned long cal_local(void) { unsigned long u = cal_utc(); return u ? u - (unsigned long)clock_offset(u) : 0; }   /* 0 stays 0: no clock yet */
int cal_shown = -1;   /* the day the tile shows, as a y/m/d number; -1 is the plain art */
int cal_today(void) {   /* today's y/m/d number, or -1 with no clock */
    unsigned long u = cal_utc(); if (!u) return -1;
    unsigned h, m, mo, dd; clock_local(u, &h, &m, &mo, &dd);
    return (int)(clock_year * 12 + (long)mo - 1) * 32 + (int)dd;
}
void cal_overlay(unsigned *tile, int pw, int today) {
    static const char *const months[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    unsigned mo = (unsigned)(today / 32 % 12), d = (unsigned)(today % 32);
    char day[3]; int n = 0;
    if (d >= 10) day[n++] = '0' + d / 10;
    day[n++] = '0' + d % 10; day[n] = 0;
    int x0 = pw * 16 / 128, x1 = pw * 112 / 128;
    for (int y = pw * 44 / 128; y < pw * 113 / 128; y++) {   /* 15.13.0: the day squares go, each row filled from the page on either side of them, as the PC does (clockicon.c) */
        unsigned l = tile[y * pw + x0], r = tile[y * pw + x1];
        for (int x = x0 + 1; x < x1; x++) tile[y * pw + x] = gui_lerp(l, r, x - x0, x1 - x0);
    }
    int month_size = pw * 16 / 10, day_size = pw * 38 / 10;
    text_draw(1, months[mo], (pw - text_width(1, months[mo], month_size)) / 2,
              pw * 26 / 128, month_size, 0x00FFFFFF, tile, pw, pw, pw);
    text_draw(1, day, (pw - text_width(1, day, day_size)) / 2,
              pw * 99 / 128, day_size, 0x001C1C1E, tile, pw, pw, pw);   /* 15.12.0: both centred, the month on the glass art's band (it ends at 35 of 128) */
}
int dock_tile(int slot, int shadow) {   /* one slot's art onto the dock; shadow 0 repaints the tile alone, its corners keep the old shadow */
    int size = DOCK_ICON, pw = size * (int)window_scale(), drawn = 0;
    int icon = lp_art(dock_tiles[slot]), cx = gui_slot_x(slot) + size / 2, cy_bottom = gui_dock_y0() + DOCK_PAD + size;
    if (shadow) gui_draw_icon_shadow(cx, cy_bottom, size);
    unsigned long mark = heap_mark();   /* the bump heap never frees: the decode and the tile are rolled back */
    unsigned int *tile = kmalloc((unsigned)(pw * pw) * 4);
    unsigned char *art = 0;
    unsigned aw = 0, ah = 0, ach = 0;
    if (tile && png_decode(ICON_ART[icon], ICON_ART_LEN[icon], &art, &aw, &ah, &ach) == 0 && art && aw == ICON_ART_SIZE && ah == ICON_ART_SIZE && ach == 4) {
        gui_icon_art_scale(art, tile, pw, gui_tray);
        if (icon == 2) { cal_shown = cal_today(); if (cal_shown >= 0) cal_overlay(tile, pw, cal_shown); }   /* ICON_ART[2], Calendar */
        if (!shadow) for (int i = 0; i < pw * pw; i++) if (tile[i] >> 24) tile[i] = gui_tray;   /* 15.13.0: the soft edge is on the screen already; mixing it in twice would harden it */
        gui_blit_tile(tile, cx - size / 2, cy_bottom - size, size, gui_tray);
        drawn = 1;
    }
    heap_release(mark);
    return drawn;
}
int dock_mag_on(void);   /* 6.3.0, below */
static unsigned dots_shown;   /* 4.26.0: the slots whose running-app dot is on the screen now */
/* 30.22.0, windows under the dock (Joshua, on the board: "it's like there's an invisible barrier 80% of the way down the
   screen"). Everything shares one picture, fb, so a window low on the screen painted the dock away, and none was let that far.
   While one is there (dock_under) the strip from dock_under_top down holds the wallpaper and the windows alone. The dock is
   drawn over a copy of it, in mag_copy, each time the strip changes, and only that copy goes to the screen: so every window
   painter goes on as it was, and the dock's own painters just note what it should look like (hov, mag_on, dots_shown).
   With no window under it nothing here runs. */
int dock_under, dock_under_top;
static int band_dirty, hov = -1;
void dock_band_touch(void) { band_dirty = 1; }
static int tiles_draw(void);
void dock_paint(void) {
    dots_shown = 0;
    if (dock_under) { band_dirty = 1; return; }   /* a fresh dock has none: dock_dots_tick draws them again on the next pass */
    gui_draw_dock_tray();
    uart_puts("M1d dock "); uart_dec((unsigned)tiles_draw()); uart_puts(" icons\n");
}
/* Slice 3: the hover label, the i386 one (gui_draw_dock_label). The first hover keeps a copy of the dock's band, so
   moving to another slot or to none puts the plain band back before the next label; nothing is allocated until then.
   The pointer drives it (slice 4, below); the dockhover test build calls it once at boot. Names follow APPS[] in
   kernel/kernel.c for GUI_DOCK_DEFAULT_ORDER (arm64-m1c-check.py compares them). */
const char *const dock_names[GUI_ICON_COUNT] = {"Apps", "Files", "Mail", "Calendar", "Notes", "Reminders", "Terminal", "Samantha", "Weather", "Stocks", "Settings", "Trash"};
/* 15.11.0: the dock's tiles, each a slot of the Spotlight table: the twelve above, with Blackcomb, Photos, Music and Movies
   before Settings and the Trash (roadmap: the dock grows to the default macOS set that exists here). A click, a dock key
   or the reader turns a tile into its slot here; positions, magnify and the dots stay in tiles. */
int dock_count = DOCK_TILES;   /* 30.25.0: the tiles drawn now, the open apps' own among them (guests_tick) */
int dock_tiles[DOCK_MAX] = {1, 0, SPOT_BROWSER, 2, SPOT_GAME0 + 11, 3, 5, 4, SPOT_GAME0 + 10, SPOT_MUSIC, 7, 8, 9, 6, DOCK_SETTINGS, GUI_ICON_COUNT - 1};   /* macOS's order: Finder, Launchpad, Safari, Mail, Photos, Calendar, Reminders, Notes, TV, Music, then ours */
const char *dock_tile_name(int t) { int s = dock_tiles[t]; return s < GUI_ICON_COUNT ? dock_names[s] : spot_name(s); }   /* English, for the UART */
int dock_tile_str(int t) { int s = dock_tiles[t]; return s < GUI_ICON_COUNT ? S_DOCK0 + s : s == SPOT_GAME0 + 11 ? S_PHOTOS : s == SPOT_MUSIC ? S_MUSIC : s == SPOT_GAME0 + 10 ? S_MOVIES : -1; }   /* lang.h's word for a tile; -1 for Blackcomb, a name */
const char *dock_tile_label(int t) { int id = dock_tile_str(t); return id >= 0 ? tr(id) : spot_name(dock_tiles[t]); }
unsigned *dock_band, *dock_mem;   /* dock_mem is the band copy's memory, taken at boot like the Browser's buffer so no mark's release can rewind over it */
int cur_on;           /* slice 4: the pointer's arrow is on the screen */
void cur_hide(void);
void cur_show(void);
/* The band copy starts DOCK_BAND_LIFT above band_top: the label's capsule sits right at band_top and its soft edge reaches
   about five pixels higher, which a copy from band_top itself left behind over the line above the dock (6.3.0). */
int dock_band_y(void) { return (gui_dock_band_top() - DOCK_BAND_LIFT) * (int)window_scale(); }
void dock_hover(int slot) {
    if (dock_under) {   /* 30.22.0: noted, and drawn with the strip */
        hov = slot; band_dirty = 1;
        if (slot >= 0 && slot < dock_count) { con_quiet = 1; uart_puts("M1d hover "); uart_dec((unsigned)slot); uart_putc(' '); uart_puts(dock_tile_name(slot)); uart_putc('\n'); }
        return;
    }
    int top = dock_band_y(), rows = (int)fb_h - top;
    int arrow = cur_on;
    cur_hide();   /* the band copy must never hold the arrow, or every later restore paints a ghost of it */
    if (!dock_band) {
        unsigned long mark = heap_mark();
        dock_band = dock_mem ? dock_mem : kmalloc((unsigned)rows * fb_pitch * 4);
        if (!dock_band) { heap_release(mark); uart_puts("oom dock hover\n"); return; }
        for (unsigned i = 0; i < (unsigned)rows * fb_pitch; i++) dock_band[i] = fb[(unsigned)top * fb_pitch + i];
    } else for (unsigned i = 0; i < (unsigned)rows * fb_pitch; i++) fb[(unsigned)top * fb_pitch + i] = dock_band[i];
    if (slot >= 0 && slot < dock_count) {
        if (reader_on) gui_draw_dock_label((int)(fb_w / window_scale()) / 2, gui_dock_y0(), reader_line(slot));   /* 10.0.0: the screen reader's caption, centred over the dock */
        else gui_draw_dock_label(gui_slot_x(slot) + DOCK_ICON / 2, gui_dock_y0(), dock_tile_label(slot));   /* 9.2.0: in the picked language; the UART line stays English */
        con_quiet = 1;   /* the UART only: a pointer sweeping the dock would fill the Console */
        uart_puts("M1d hover "); uart_dec((unsigned)slot); uart_putc(' '); uart_puts(dock_tile_name(slot)); uart_putc('\n');
    }
    fb_flush(0, top, (int)fb_w, rows);
    if (arrow) cur_show();
}
/* 4.26.0: the running-app dots (Joshua, 2026-10-07: "a little light below the icon, like macOS, so if the Console is open
   you can see it"). A tile is open when its EL0 app has a slot, and the Terminal's when the Console or Terminal window is
   up (they share one window). The main loop calls this every pass; it draws only when the set changes, and writes the
   same pixels into the hover band copy so a hover label's restore keeps them. */
static int app_up(int slot) {
    if (slot == SPOT_CALC) return calc_live;   /* 30.25.0: these four and Settings are the kernel's own windows too */
    if (slot == GUI_ICON_COUNT) return clock_live;
    if (slot == GUI_ICON_COUNT + 1) return brick_live;
    if (slot == SPOT_SETTINGS) return settings_live;
    if (slot == SPOT_BROWSER) return browser_live;   /* 15.11.0: Blackcomb is drawn by the kernel, no EL0 app */
    if (slot == 6) return con_live;
    if (slot == 0 || slot == 7 || slot == GUI_ICON_COUNT - 1) return 0;   /* Apps (the Launchpad), Samantha (the Terminal's sam), Trash */
    const char *n = dock_app_name(slot);
    for (unsigned k = 0; k < APP_SLOTS; k++) {
        if (!apps[k].cur) continue;
        const char *a = apps[k].cur->name; unsigned i = 0;
        while (n[i] && (n[i] | 32) == a[i]) i++;
        if (!n[i] && !a[i]) return 1;
    }
    return 0;
}
static int slot_open(int tile) { return app_up(dock_tiles[tile]); }
#define DOT_BOX 41   /* the pixels a dot can touch, (DOCK_DOT_R + 3) * scale either side of its centre, up to scale 4 */
static unsigned dot_under[DOCK_MAX][DOT_BOX * DOT_BOX];   /* what each dot covers: put back exactly when it goes */
static void guests_tick(void);
void dock_dots_tick(void) {
    dock_under_tick(); dock_band_tick();
    if (dock_mag_on()) { dock_mag_tick(); return; }   /* 6.3.0: no dots under a magnified dock (the next pass after it draws them); 6.4.0: its grow-in */
    if (!fb || login_live) return;
#ifdef QUIET_BOOT
    if (splash_on) return;
#endif
    guests_tick();
    unsigned m = 0;
    for (int s = 0; s < dock_count; s++) if (slot_open(s)) m |= 1u << s;
    if (m == dots_shown) return;
    int arrow = cur_on, sc = (int)window_scale(), top = dock_band_y(), r = (DOCK_DOT_R + 3) * sc;
    if (2 * r + 1 > DOT_BOX) return;
    cur_hide();
    if (dock_under) band_dirty = 1;
    else for (int s = 0; s < dock_count; s++) {
        if (!((m ^ dots_shown) >> s & 1)) continue;
        int on = m >> s & 1, cx = (gui_slot_x(s) + DOCK_ICON / 2) * sc, cy = (gui_dock_y0() + DOCK_PAD + DOCK_ICON + DOCK_DOT_DY) * sc;
        for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) {   /* save under it before it is drawn, or put that back */
            int px = cx + x, py = cy + y;
            if (py < 0 || py >= (int)fb_h || px < 0 || px >= (int)fb_w) continue;
            unsigned *u = &dot_under[s][(y + r) * DOT_BOX + (x + r)], *f = &fb[(unsigned)py * fb_pitch + (unsigned)px];
            if (on) *u = *f; else *f = *u;
        }
        if (on) gui_draw_dock_dot(s);
        if (dock_band) for (int y = cy - r; y <= cy + r; y++) for (int x = cx - r; x <= cx + r; x++)
            if (y >= top && y < (int)fb_h && x >= 0 && x < (int)fb_w) dock_band[(unsigned)(y - top) * fb_pitch + (unsigned)x] = fb[(unsigned)y * fb_pitch + (unsigned)x];
        fb_flush(cx - r, cy - r, 2 * r + 1, 2 * r + 1);   /* physical pixels, like dock_hover's */
    }
    if (arrow) cur_show();
    dots_shown = m;
    char b[DOCK_MAX + 12] = "dock dots "; int n = 10;   /* one 0 or 1 per slot, for tools/checks/dockdots-check.py */
    for (int k = 0; k < dock_count; k++) b[n++] = (char)('0' + (m >> k & 1));
    b[n++] = '\n'; b[n] = 0;
    con_quiet = 1; uart_puts(b);
}

/* 6.3.0: the magnifying dock (the Mac OS X 2000 introduction). With the pointer on the dock, the tiles within three slots of
   it grow, up to 1.6 times at the pointer (1.3 on Small, none when Settings turns it off, 7.4.0), on a smooth falloff; the tray widens to hold them, and the layout shifts so the
   tile under the pointer stays under it. Tiles grow upward into the room between the tray and the lowest window (MAG_ROOM:
   windows end at band_top - 22), with the hover label above the grown tile, so nothing a window draws is ever covered.
   The rows from MAG_ROOM above the tray to the bottom of the screen are copied once when the pointer arrives and put back
   exactly when it leaves. The decoded icon art is kept from the first hover, so a move redraws without a PNG decode. */
extern int dock_mag;   /* 7.4.0, settings.c: 0 off, 1 small, 2 large */
static const int mag_pct[3] = { 100, 130, 160 };   /* at the pointer */
#define MAG_REACH 300   /* hundredths of a slot either side that grow */
#define MAG_ROOM  46    /* logical px above the tray: wallpaper only (the lowest window ends band_top - 22) */
#define MAG_IN_MS 150   /* 6.4.0: the grow-in on arrival, on the shared ease_out */
static unsigned char *mag_art[DOCK_MAX];   /* by kept(): the Trash keeps its place when it moves along, and the open apps' come after it */
static int kept(int tile) { return tile == dock_count - 1 ? DOCK_TILES - 1 : tile < DOCK_TILES - 1 ? tile : tile + 1; }
static unsigned *mag_copy;
static int mag_on, mag_slot = -2, mag_mx, mag_amt = 1000;   /* mag_amt: how far grown in, thousandths */
static unsigned long mag_t0;
static int mag_skip_in;   /* the next arrival is fully grown at once (dock_magnify_now) */
static unsigned long mag_ms(void) { unsigned long f, c; __asm__ volatile ("mrs %0, cntfrq_el0\n mrs %1, cntpct_el0" : "=r"(f), "=r"(c)); return c / ((f ? f : 54000000) / 1000); }
int dock_mag_on(void) { return mag_on; }
void dock_mag_forget(void) { mag_on = 0; mag_slot = -2; }   /* the desktop was repainted: the copy is stale */
static int mag_cache(void) {
    for (int s = 0; s < dock_count; s++) if (!mag_art[s]) {
        int icon = lp_art(dock_tiles[s]);
        unsigned char *art = 0; unsigned aw = 0, ah = 0, ach = 0;
        if (png_decode(ICON_ART[icon], ICON_ART_LEN[icon], &art, &aw, &ah, &ach) || !art || aw != ICON_ART_SIZE || ah != ICON_ART_SIZE || ach != 4) return 0;
        mag_art[s] = art;
    }
    return 1;
}
/* The pointer is on the dock: the tray's own rows, from a tile's width before the first to a tile's width after the last. */
int dock_mag_zone(int lx, int ly) {
    if (spot_live || !dock_mag) return 0;   /* the Launchpad card and Spotlight reach into the room above the tray */
    int y0 = gui_dock_y0(), x0 = gui_dock_x0();
    return ly >= y0 && ly < y0 + DOCK_ICON + 2 * DOCK_PAD && lx >= x0 - DOCK_ICON && lx < x0 + gui_dock_w() + DOCK_ICON;
}
void dock_unmagnify(void) {
    if (!mag_on) return;
    if (dock_under) { mag_on = 0; mag_slot = -2; hov = -1; band_dirty = 1; con_quiet = 1; uart_puts("dock magnify off\n"); return; }
    int sc = (int)window_scale(), top = (gui_dock_y0() - MAG_ROOM) * sc, rows = (int)fb_h - top;
    int arrow = cur_on; cur_hide();
    for (unsigned i = 0; i < (unsigned)rows * fb_pitch; i++) fb[(unsigned)top * fb_pitch + i] = mag_copy[i];
    fb_flush(0, top, (int)fb_w, rows);
    mag_on = 0; mag_slot = -2;
    con_quiet = 1; uart_puts("dock magnify off\n");
    if (arrow) cur_show();
}
void dock_settle(void) {   /* 26.28.0: the dock at rest, no label. Spotlight opened over a grown dock kept half its label among the pixels it puts back on close */
    dock_unmagnify();
    if ((dock_band || dock_under) && hover_slot >= 0) { dock_hover(-1); hover_slot = -1; }
}
void dock_magnify_now(int mx, int slot) { mag_skip_in = 1; dock_magnify(mx, slot); mag_skip_in = 0; }   /* after a click on a tile: no second grow-in */
/* 8.9.0: at most one magnified frame each 33 ms. Each frame puts the whole band back and scales every grown tile, and a
   mouse sends a report every few milliseconds, so on the board (1080p) the frames queued up behind each other and the
   whole machine stalled while the pointer was on the dock (Joshua, 2026-11-01). A move inside the 33 ms is kept and
   drawn by the main loop's next tick. */
static int mag_pend, mag_pend_mx, mag_pend_slot;
static unsigned long mag_last;
void dock_mag_tick(void) {   /* 6.4.0: the grow-in, from the main loop; 8.9.0: and the move that was held back */
    if (!mag_on) return;
    if (mag_amt < 1000 || (mag_pend && mag_ms() - mag_last >= 33)) dock_magnify(mag_pend ? mag_pend_mx : mag_mx, mag_pend ? mag_pend_slot : mag_slot);
}
/* 7.6.0: what the magnifying dock keeps, taken once when the desktop is first drawn (dock_mag_reserve), never from
   inside dock_magnify. The heap has no free, only marks: a buffer first taken while a mark was held (voice mode's
   vm_mark across loop passes, a `sam` reply's) was freed by its release and then written again as the dock's. So the
   band copy, the decoded art and one tile per slot are sized here for the biggest dock Settings allows. A tile keeps
   the slot's resting size (all but the 2 to 4 near the pointer are at it); a grown one is scaled on a scratch tile
   that its frame gives back (7.5.5 rescaled all eleven every frame, about 0.9 ms each at 1080p in QEMU). */
static unsigned *mag_tile[DOCK_MAX];
static int mag_tpw[DOCK_MAX], mag_tcal[DOCK_MAX], mag_tcap;
static unsigned mag_ttray[DOCK_MAX];   /* 18.14.0: the tray each kept tile was blended against; a new theme re-blends */
static unsigned mag_copy_cap;   /* words */
extern int dock_scale_pct;
static int guest_max;   /* the open apps' tiles there is memory for */
void dock_mag_reserve(void) {
    if (mag_copy || !fb) return;
    int was = dock_scale_pct, sc = (int)window_scale();
    dock_scale_pct = 25;   /* settings.c's SET_DOCK_MAX: the biggest tile and the tallest band */
    int big = DOCK_ICON, top = (gui_dock_y0() - MAG_ROOM) * sc;
    dock_scale_pct = was;
    if (top < 0) top = 0;
    mag_copy_cap = ((unsigned)fb_h - (unsigned)top) * fb_pitch;
    if (!mag_cache() || !(mag_copy = kmalloc(mag_copy_cap * 4))) { uart_puts("oom dock magnify\n"); mag_copy_cap = 0; return; }
    mag_tcap = big * sc;
    for (int i = 0; i < DOCK_MAX; i++) if (!(mag_tile[i] = kmalloc((unsigned)(mag_tcap * mag_tcap) * 4))) break;
    while (guest_max < DOCK_GUESTS && (mag_art[DOCK_TILES + guest_max] = kmalloc(ICON_ART_SIZE * ICON_ART_SIZE * 4))) guest_max++;
}
static unsigned *mag_tile_at(int i, int pw) {   /* the slot's resting tile, scaled once; 0 for any other size */
    int cal = dock_tiles[i] == 3 ? cal_shown : -1;   /* slot 3, the live Calendar (tile 5 in 15.11.0's order): its date is drawn on the tile */
    i = kept(i);
    if (pw != DOCK_ICON * (int)window_scale() || pw > mag_tcap || !mag_tile[i]) return 0;
    if (mag_tpw[i] != pw || mag_tcal[i] != cal || mag_ttray[i] != gui_tray) {
        gui_icon_art_scale(mag_art[i], mag_tile[i], pw, gui_tray);
        if (cal >= 0) cal_overlay(mag_tile[i], pw, cal);
        mag_tpw[i] = pw; mag_tcal[i] = cal; mag_ttray[i] = gui_tray;
    }
    return mag_tile[i];
}
/* 30.25.0: an open app with no tile of its own has one while it is open, before the Trash, with its light, as on a Mac
   (Joshua, 2026-12-21: "Open apps need a light in the dock too"; Vancouver Vice had none). They stand in the order they were
   opened. The tray widens and every tile keeps its size, so on a screen with no room for one more nothing changes.
   ponytail: apps from the card (JT/APPS) have no art and no fixed slot, so they still show nowhere; give them both with #1210. */
static void guests_tick(void) {
    extern int desktop_up;
    if (!desktop_up || spot_live || win_dragging()) return;
    int own = DOCK_TILES - 1, had = dock_count - DOCK_TILES, step = DOCK_ICON + DOCK_GAP, n = 0, now[DOCK_GUESTS];
    int room = ((int)window_width() - 80 - (gui_dock_w() - had * step)) / step;   /* 40 either side, for the grown dock */
    if (room > guest_max) room = guest_max;
    for (int k = 0; k < had; k++) if (n < room && app_up(dock_tiles[own + k])) now[n++] = dock_tiles[own + k];
    for (int s = GUI_ICON_COUNT; s <= SPOT_LAST && n < room; s++) {
        int has = s == SPOT_FINDER;   /* Files is its tile */
        for (int i = 0; i < own; i++) has |= dock_tiles[i] == s;
        for (int i = 0; i < n; i++) has |= now[i] == s;
        if (!has && app_up(s)) now[n++] = s;
    }
    int same = n == had;
    for (int k = 0; k < n && same; k++) same = now[k] == dock_tiles[own + k];
    if (same) return;
    for (int k = 0; k < n; k++) {
        int icon = lp_art(dock_tiles[own + k] = now[k]);
        unsigned long mark = heap_mark();
        unsigned char *art = 0; unsigned aw = 0, ah = 0, ach = 0;
        if (png_decode(ICON_ART[icon], ICON_ART_LEN[icon], &art, &aw, &ah, &ach) == 0 && art && aw == ICON_ART_SIZE && ah == ICON_ART_SIZE && ach == 4)
            for (unsigned i = 0; i < ICON_ART_SIZE * ICON_ART_SIZE; i++) ((unsigned *)mag_art[DOCK_TILES + k])[i] = ((unsigned *)art)[i];
        heap_release(mark);
        mag_tpw[DOCK_TILES + k] = 0;
    }
    dock_tiles[own + n] = GUI_ICON_COUNT - 1; dock_count = DOCK_TILES + n;
    dots_shown = 0; dock_sel = -1;
    dock_relayout();
    con_quiet = 1; uart_puts("dock guests:");
    for (int k = 0; k < n; k++) { uart_puts(k ? ", " : " "); uart_puts(dock_tile_name(own + k)); }
    uart_puts(n ? "\n" : " none\n");
}
static int mag_sl = -1;   /* the tile under the pointer, for the strip's own drawing (30.22.0) */
static int mag_at(int i, int mx) {   /* tile i's size, from its distance to the pointer */
    int size = DOCK_ICON, step = DOCK_ICON + DOCK_GAP, c = gui_slot_x(i) + size / 2, d = (mx > c ? mx - c : c - mx) * 100 / step, w = d < MAG_REACH ? MAG_REACH - d : 0;
    int s = size + size * (mag_pct[dock_mag] - 100) / 100 * w * w / (MAG_REACH * MAG_REACH) * mag_amt / 1000;
    return s > size + MAG_ROOM - 26 + DOCK_PAD ? size + MAG_ROOM - 26 + DOCK_PAD : s;   /* the grown tile and its label stay inside the room */
}
static int mag_size(int mx, int slot) { return slot >= 0 && slot < dock_count ? mag_at(slot, mx) : 0; }
static int mag_draw(int mx, int slot) {   /* the dock as grown as mag_amt says, over whatever is there; the size of slot's tile */
    int sc = (int)window_scale(), size = DOCK_ICON, step = DOCK_ICON + DOCK_GAP, y0 = gui_dock_y0(), cy_bottom = y0 + DOCK_PAD + size;
    int sz[DOCK_MAX], left[DOCK_MAX], cum = 0;
    for (int i = 0; i < dock_count; i++) {
        int s = mag_at(i, mx);
        sz[i] = s; left[i] = cum; cum += s + DOCK_GAP;
    }
    int total = cum - DOCK_GAP, x0 = gui_slot_x(0), end = gui_slot_x(dock_count - 1) + size;
    int ax = mx < x0 ? x0 : mx >= end ? end - 1 : mx, k = (ax - x0) / step, frac = (ax - x0) % step;   /* where the pointer sits, in slots */
    int anchor = left[k] + (frac > size ? sz[k] + (frac - size) : frac * sz[k] / size);   /* the same place in the grown layout */
    int shift = ax - anchor;
    gui_draw_dock_tray_at(shift - DOCK_PAD, total + 2 * DOCK_PAD);
    for (int i = 0; i < dock_count; i++) {
        int lx = shift + left[i], cx = lx + sz[i] / 2, pw = sz[i] * sc;
        gui_draw_icon_shadow(cx, cy_bottom, sz[i]);
        unsigned *tile = mag_tile_at(i, pw);
        if (tile) gui_blit_tile(tile, lx, cy_bottom - sz[i], sz[i], gui_tray);
        else {   /* no room for the kept tiles: one scratch tile, scaled every time, as before 7.5.5 */
            unsigned long mark = heap_mark();
            if ((tile = kmalloc((unsigned)(pw * pw) * 4))) {
                gui_icon_art_scale(mag_art[kept(i)], tile, pw, gui_tray);
                if (dock_tiles[i] == 3 && cal_shown >= 0) cal_overlay(tile, pw, cal_shown);
                gui_blit_tile(tile, lx, cy_bottom - sz[i], sz[i], gui_tray);
            }
            heap_release(mark);
        }
        if (slot_open(i)) gui_draw_dock_dot_at(cx);
    }
    if (slot >= 0 && slot < dock_count) gui_draw_dock_label(shift + left[slot] + sz[slot] / 2, y0 + 8 * mag_amt / 1000 - (sz[slot] - size), dock_tile_label(slot));   /* frame zero of a grow-in is dock_hover's spot; grown, 2 above the tile, inside MAG_ROOM */
    return slot >= 0 && slot < dock_count ? sz[slot] : 0;
}
void dock_magnify(int mx, int slot) {
    if (mag_on && mag_amt == 1000 && mag_ms() - mag_last < 33) { mag_pend = 1; mag_pend_mx = mx; mag_pend_slot = slot; return; }   /* 8.9.0 */
    mag_pend = 0; mag_last = mag_ms();
    int sc = (int)window_scale(), size = DOCK_ICON, top = (gui_dock_y0() - MAG_ROOM) * sc, rows = (int)fb_h - top;
    if (top < 0 || !fb) return;
    int arrow = cur_on; fb_hold(); cur_hide();   /* the band and the arrow reach the screen as one copy: no blink of the arrow on a grow-in frame */
    if (!mag_on) {
        if (!mag_copy || (unsigned)rows * fb_pitch > mag_copy_cap) { if (arrow) cur_show(); fb_release(); return; }   /* nothing kept (dock_mag_reserve): no magnify */
        if (dock_band) dock_hover(-1);                      /* any label off first: the copy holds the plain dock */
        if (!dock_under) for (unsigned i = 0; i < (unsigned)rows * fb_pitch; i++) mag_copy[i] = fb[(unsigned)top * fb_pitch + i];
        mag_on = 1; mag_t0 = mag_skip_in ? 0 : mag_ms(); mag_skip_in = 0;
    } else if (!dock_under) for (unsigned i = 0; i < (unsigned)rows * fb_pitch; i++) fb[(unsigned)top * fb_pitch + i] = mag_copy[i];
    unsigned long e = mag_ms() - mag_t0;
    int was = mag_amt; mag_amt = ease_out(e >= MAG_IN_MS ? 1000 : (int)(e * 1000 / MAG_IN_MS)); mag_mx = mx;
    int grown = dock_under ? mag_size(mx, slot) : mag_draw(mx, slot);
    mag_sl = slot;
    fb_flush(0, top, (int)fb_w, rows);
    if (slot != mag_slot || (mag_amt == 1000 && was < 1000)) {   /* a new tile, or the grow-in done */
        mag_slot = slot; con_quiet = 1;
        uart_puts("dock magnify "); uart_dec((unsigned)(slot < 0 ? 99 : slot)); uart_puts(" size "); uart_dec((unsigned)grown);
        uart_puts(" of "); uart_dec((unsigned)size); uart_putc('\n');
        if (slot >= 0) { con_quiet = 1; uart_puts("M1d hover "); uart_dec((unsigned)slot); uart_putc(' '); uart_puts(dock_tile_name(slot)); uart_putc('\n'); }
    }
    if (arrow) cur_show();
    fb_release();
}
/* 30.22.0: the strip with a window under the dock (dock_under, above). */
int dock_strip_top(void) { return (gui_dock_y0() - MAG_ROOM) * (int)window_scale(); }   /* physical; the lowest a window sits without going under */
int dock_can_under(int h) {   /* a back buffer, the strip's copy, and room behind the picture for the rows of a window h tall that hang off the screen's end */
    int t = dock_strip_top();
    return fb && fb_scan && t > 0 && mag_copy && ((unsigned)fb_h - (unsigned)t) * fb_pitch <= mag_copy_cap
        && ((unsigned long)fb_h + (unsigned long)h * window_scale()) * fb_pitch * 4 <= FB_RAM_MAX;
}
void dock_band_mode(int on) {   /* windows.c has just made the strip wallpaper and windows (on), or wallpaper (off) */
    mag_on = 0; mag_slot = -2; dock_band = 0; hov = hover_slot = -1;
    dock_under = on; dock_under_top = dock_strip_top(); band_dirty = on;
    if (!on) dock_paint();
}
static int tiles_draw(void) {   /* every tile at rest, from the ones magnify keeps (30.28.0: dock_paint too, which decoded every icon again each time an app with no tile opened or closed) */
    int size = DOCK_ICON, y = gui_dock_y0() + DOCK_PAD + size, drawn = 0;
    cal_shown = cal_today();
    for (int i = 0; i < dock_count; i++) {
        unsigned *tile = mag_tile_at(i, size * (int)window_scale());
        if (!tile) { drawn += dock_tile(i, 1); continue; }
        gui_draw_icon_shadow(gui_slot_x(i) + size / 2, y, size); gui_blit_tile(tile, gui_slot_x(i), y - size, size, gui_tray); drawn++;
    }
    return drawn;
}
static void rest_draw(void) {   /* the dock at rest: its tray, tiles, dots and the label */
    gui_draw_dock_tray();
    tiles_draw();
    for (int i = 0; i < dock_count; i++) if (dots_shown >> i & 1) gui_draw_dock_dot(i);
    if (hov < 0 || hov >= dock_count) return;
    if (reader_on) gui_draw_dock_label((int)(fb_w / window_scale()) / 2, gui_dock_y0(), reader_line(hov));
    else gui_draw_dock_label(gui_slot_x(hov) + DOCK_ICON / 2, gui_dock_y0(), dock_tile_label(hov));
}
static unsigned long band_last, hint_until;
void full_hint(void) { hint_until = mag_ms() + 3500; band_dirty = 1; }   /* how to leave full screen, for a moment, where the dock was */
void dock_band_show(void) {
    extern int saver_hold;
    static int in;
    if (!dock_under || !band_dirty || in || saver_hold || off_on || fb_mute) return;
    in = 1; band_dirty = 0;
    int t = dock_under_top, rows = (int)fb_h - t;
    unsigned *keep = fb, *strip = (unsigned *)((unsigned long)mag_copy - (unsigned long)t * fb_pitch * 4);   /* so row t of it is mag_copy's first */
    for (int j = t; j < (int)fb_h; j++) off_copy_row(strip + (unsigned)j * fb_pitch, fb + (unsigned)j * fb_pitch, fb_w);
    if (!login_live && (!desk_full || cur_on || hint_until)) {   /* the login screen has no dock, nor has an app with the whole screen */
        fb = strip; fb_mute++;
        paint_clip(0, t, (int)fb_w, (int)fb_h);
        if (desk_full) { if (hint_until) gui_draw_dock_label((int)(fb_w / window_scale()) / 2, gui_dock_y0() + DOCK_ICON, "Ctrl Cmd F, or a click at the very top, leaves full screen"); }
        else if (mag_on) mag_draw(mag_mx, mag_sl); else rest_draw();
        cur_again();   /* the arrow is under the dock in fb: once more on top */
        paint_unclip();
        fb_mute--; fb = keep;
    }
    fb_copy_src(strip, 0, t, (int)fb_w, rows);
    band_last = mag_ms(); in = 0;
}
void dock_band_tick(void) {
    if (hint_until && mag_ms() > hint_until) { hint_until = 0; band_dirty = 1; }
    if (dock_under && band_dirty && mag_ms() - band_last >= 16) dock_band_show();
}   /* what comes sooner waits for the main loop's next pass */
const unsigned *dock_band_px(void) { return dock_under ? mag_copy : 0; }   /* the strip as it is on the screen (screen_idle.h's dim) */

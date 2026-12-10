/* 18.1.0, the first step of 19 (Any screen): the Pi 4's second HDMI port shows the desktop too, a mirror. The firmware
   counts the monitors it found (mailbox tag 0x00040013, get number of displays); with two, 0x00048013 (set display number)
   points the framebuffer tags that follow at display 1, the same allocation fb_setup makes for display 0 gives it its own
   scanout at the same size (the firmware scales it to that monitor), and display 0 is selected again so nothing later
   lands on the wrong screen. Circle, the bare-metal Pi library, drives two HDMI screens the same way. From then on
   main.c's fb_copy copies every rectangle it presents into this second scanout as well (disp2_copy).
   `screens` in the Terminal says how many the firmware found and whether the second is mirrored. One monitor, an older
   firmware that does not know the tags, or a refused allocation: nothing changes. QEMU's raspi4b reports one display.
   With `gpu present on` the V3D paints the first screen and the CPU still copies into this one (18.11.2; before, the
   mirror froze while the V3D presented).
   19.0.0: Settings, Display, Second screen turns the mirror off (a black second screen) and on again (disp2_mirror_set).
   Check: tools/checks/arm64-display2-check.py, a host harness with a fake firmware of one and of two displays. */
#ifndef DISP2_HOST_TEST
#include "kmain.h"
#endif
#ifndef D2_PTR
#define D2_PTR(a) ((unsigned *)(unsigned long)((a) & 0x3FFFFFFFu))   /* a VideoCore bus address: drop the alias bits, as fb_setup */
#endif

unsigned disp2_n;                  /* monitors the firmware counts, 0 before anyone asked */
unsigned *disp2_fb;                /* the second scanout, 0 while there is none */
unsigned disp2_pitch, disp2_w, disp2_h;
int disp2_mirror = 1;             /* 19.0.0: Settings, Display, Second screen; 0 is Off: no copies, the screen black */

#if defined(PI_BUILD) || defined(DISP2_HOST_TEST)
static int d2_call(const unsigned *m, unsigned words) {
    for (unsigned i = 0; i < words; i++) mbox[i] = m[i];
    return mbox_call();
}
static unsigned d2_count(void) {   /* 1 when the firmware does not answer the tag */
    unsigned m[] = { 7 * 4, 0, 0x00040013u, 4, 0, 0, 0 };
    if (!d2_call(m, 7) || !(mbox[4] & 0x80000000u) || !mbox[5]) return 1;
    return mbox[5];
}
static int d2_select(unsigned d) {
    unsigned m[] = { 7 * 4, 0, 0x00048013u, 4, 0, d, 0 };
    return d2_call(m, 7) && (mbox[4] & 0x80000000u);
}
int disp2_setup(unsigned w, unsigned h, int swap) {   /* desk.c, after fb_setup: 1 when the second screen mirrors the first */
    disp2_n = d2_count();
    if (disp2_n < 2 || disp2_fb) return disp2_fb != 0;
    if (!d2_select(1)) return 0;
    unsigned m[] = { 30 * 4, 0,
        0x48003, 8, 0, w, h,           /* physical size: the first screen's, so one copy fits both */
        0x48004, 8, 0, w, h,           /* virtual size */
        0x48005, 4, 0, 32,             /* depth */
        0x48006, 4, 0, 0,              /* pixel order BGR, as fb_setup asks */
        0x40001, 8, 0, 4096, 0,        /* allocate: answers address and size */
        0x40008, 4, 0, 0,              /* pitch in bytes */
        0 };
    int ok = d2_call(m, 30) && mbox[1] == 0x80000000u && mbox[23] && mbox[28] >= w * 4 && mbox[5] == w && mbox[6] == h
             && (int)(mbox[19] == 1) == swap;   /* the same size and the same red-blue order, or the copy would be wrong */
    unsigned at = mbox[23], pitch = mbox[28] / 4;
    d2_select(0);   /* always back to the first screen: fb_setup's display, and every later framebuffer tag's */
    if (!ok) return 0;
    disp2_fb = D2_PTR(at); disp2_pitch = pitch; disp2_w = w; disp2_h = h;
    return 1;
}
#else
int disp2_setup(unsigned w, unsigned h, int swap) { (void)w; (void)h; (void)swap; disp2_n = 1; return 0; }   /* virt: one ramfb */
#endif

/* main.c's fb_copy, after the first screen: the same rectangle from src (pitch in pixels) into the second scanout, cleaned
   out of the data cache for the HDMI's reads. Clipped to the second screen. */
void disp2_copy(const unsigned *src, unsigned pitch, int x, int y, int w, int h) {
    if (!disp2_fb || !disp2_mirror || x < 0 || y < 0) return;
    if (x + w > (int)disp2_w) w = (int)disp2_w - x;
    if (y + h > (int)disp2_h) h = (int)disp2_h - y;
    for (int j = y; j < y + h; j++) {
        unsigned *d = disp2_fb + (unsigned)j * disp2_pitch + (unsigned)x; const unsigned *s = src + (unsigned)j * pitch + (unsigned)x;
        for (int i = 0; i < w; i++) d[i] = s[i];
#ifndef DISP2_HOST_TEST
        unsigned long a = (unsigned long)d, e = a + (unsigned long)w * 4;
        for (a &= ~63UL; a < e; a += 64) __asm__ volatile ("dc civac, %0" :: "r"(a) : "memory");
#endif
    }
#ifndef DISP2_HOST_TEST
    __asm__ volatile ("dsb sy" ::: "memory");
#endif
}

/* 19.0.0, Settings, Display, Second screen. Off stops the copies and paints the second screen black; Mirror again copies
   the whole first screen across at once (src, pitch: main.c's fb), then every present as before. Saved as second= in
   JT/SETTINGS.TXT by settings.c. With no second screen only the choice changes. */
void disp2_mirror_set(int on, const unsigned *src, unsigned pitch) {
    on = on != 0;
    if (on == disp2_mirror) return;
    disp2_mirror = on;
    if (!disp2_fb) return;
    if (on) { disp2_copy(src, pitch, 0, 0, (int)disp2_w, (int)disp2_h); return; }
    for (unsigned j = 0; j < disp2_h; j++) {
        unsigned *d = disp2_fb + j * disp2_pitch;
        for (unsigned i = 0; i < disp2_w; i++) d[i] = 0;
#ifndef DISP2_HOST_TEST
        unsigned long a = (unsigned long)d, e = a + (unsigned long)disp2_w * 4;
        for (a &= ~63UL; a < e; a += 64) __asm__ volatile ("dc civac, %0" :: "r"(a) : "memory");
#endif
    }
#ifndef DISP2_HOST_TEST
    __asm__ volatile ("dsb sy" ::: "memory");
#endif
}

#ifndef DISP2_HOST_TEST
void disp2_set_mirror(int on) { disp2_mirror_set(on, fb, fb_pitch); }   /* settings.c */
extern void (*cmd_out)(const char *s);
void cmd_dec(unsigned v);
int disp2_command(const char *q, unsigned n) {   /* cmd.c: `screens` */
    if (n != 7 || q[0] != 's' || q[1] != 'c' || q[2] != 'r' || q[3] != 'e' || q[4] != 'e' || q[5] != 'n' || q[6] != 's') return 0;
    cmd_out("screens: "); cmd_dec(disp2_n ? disp2_n : 1); cmd_out(disp2_n > 1 ? " monitors, " : " monitor");
    if (disp2_fb && !disp2_mirror) cmd_out("the second is off (Settings, Display, Second screen)\n");   /* 19.0.0 */
    else if (disp2_fb) { cmd_out("the second mirrors the first at "); cmd_dec(disp2_w); cmd_out("x"); cmd_dec(disp2_h); cmd_out("\n"); }
    else cmd_out(disp2_n > 1 ? "the second would not take a screen\n" : "\n");
    return 1;
}
#endif

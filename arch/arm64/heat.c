/* 13.3.0: how hot the Pi's chip is. `temp` asks the firmware (mailbox tag 0x00030006, get temperature, id 0: thousandths
   of a degree C) and the highest it allows before it slows the chip (0x0003000a, get max temperature), and prints both:
   "temp: 52.1 C, the chip slows down at 85.0 C". A fan on pins 4 and 6 (5V and ground) runs whenever the Pi has power,
   so nothing here drives a fan pin: the official fan's control wire sits on GPIO 14, our UART. Virt has no sensor. */
#ifndef HEAT_HOST_TEST
#include "kmain.h"
#endif

static char hl[64]; static unsigned hn;
static void ha(const char *s) { while (*s && hn < sizeof hl - 1) hl[hn++] = *s++; hl[hn] = 0; }
static void hd(unsigned v) { char t[12]; int i = 0; do t[i++] = (char)('0' + v % 10); while (v /= 10); while (i) { char c[2] = { t[--i], 0 }; ha(c); } }
static void hc(unsigned mc) { hd(mc / 1000); ha("."); hd(mc % 1000 / 100); ha(" C"); }   /* thousandths, shown to a tenth */

#if defined(PI_BUILD) || defined(HEAT_HOST_TEST)
static int heat_tag(unsigned tag, unsigned *mc) {   /* 1 with *mc, 0 refused: the call or the tag's own response bit */
    unsigned m[] = { 8 * 4, 0, tag, 8, 0, 0, 0, 0 };
    for (unsigned i = 0; i < 8; i++) mbox[i] = m[i];
    if (!mbox_call() || !(mbox[4] & 0x80000000u) || !mbox[6]) return 0;
    *mc = mbox[6];
    return 1;
}
/* 15.1.2, full speed. The firmware boots the ARM cores at their idle clock (600 MHz on a Pi 4) and leaves raising it to
   the OS, as Linux's cpufreq does. This kernel never asked, so everything ran at about a third of the chip's speed (the
   board, 2026-12-05: Paddle, the games and Blackcomb's scroll all lagged). heat_full_speed asks for the ARM clock's
   (id 3) maximum, 0x00030004, and sets it, 0x00038002, with turbo allowed; the firmware still slows the chip at the
   limit `temp` names. Returns the rate set in MHz, 0 when the firmware refused (QEMU's virt has no mailbox). */
#define CLK_ARM 3u
static int clk_tag(unsigned tag, unsigned val, unsigned *hz) {   /* 1 with *hz, 0 refused, as heat_tag */
    unsigned m[] = { 9 * 4, 0, tag, 12, 0, CLK_ARM, val, 0, 0 };
    for (unsigned i = 0; i < 9; i++) mbox[i] = m[i];
    if (!mbox_call() || !(mbox[4] & 0x80000000u) || mbox[5] != CLK_ARM || !mbox[6]) return 0;
    *hz = mbox[6];
    return 1;
}
unsigned heat_full_speed(void) {
    unsigned max, set;
    if (!clk_tag(0x00030004u, 0, &max) || !clk_tag(0x00038002u, max, &set)) return 0;
    return set / 1000000u;
}
const char *heat_line(void) {
    unsigned now, max, hz;
    hn = 0;
    if (!heat_tag(0x00030006u, &now)) { ha("temp: the firmware did not say\n"); return hl; }
    ha("temp: "); hc(now);
    if (heat_tag(0x0003000au, &max)) { ha(", the chip slows down at "); hc(max); }
    if (clk_tag(0x00030047u, 0, &hz)) { ha(", cpu "); hd(hz / 1000000u); ha(" MHz"); }   /* 15.1.2: proof of full speed; 15.3.1: the measured
                                                                                                   clock, so a chip the firmware slowed for heat shows it */
    ha("\n");
    return hl;
}
/* 17.1.0, for `board`: 1 when the chip is at least 10 C below the point where the firmware slows it, and running at 90% or
   more of its top clock, so not slowed for heat. A fan on the Pi should keep both true under load. -1 when it cannot tell. */
int heat_ok(void) {
    unsigned now, max, hz, top;
    if (!heat_tag(0x00030006u, &now) || !heat_tag(0x0003000au, &max) || !clk_tag(0x00030047u, 0, &hz) || !clk_tag(0x00030004u, 0, &top)) return -1;
    return now + 10000u < max && hz / 10u >= top / 100u * 9u;
}
#else
int heat_ok(void) { return -1; }
const char *heat_line(void) { (void)hc; return "temp: no sensor on this machine\n"; }
unsigned heat_full_speed(void) { return 0; }
#endif

#ifndef HEAT_HOST_TEST
extern void (*cmd_out)(const char *s);
int heat_command(const char *q, unsigned n) {   /* cmd.c: `temp` */
    if (n != 4 || q[0] != 't' || q[1] != 'e' || q[2] != 'm' || q[3] != 'p') return 0;
    cmd_out(heat_line());
    return 1;
}
#endif

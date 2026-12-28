#!/usr/bin/env python3
"""The USB microphone's ring survives a busy desktop. QEMU has no USB microphone, so this compiles xhci.c's own ring and
audio-event code on the host and drives it with a model of the controller: it takes TRBs by their cycle bits, writes each
packet into its buffer, says "ring overrun" when it finds nothing queued, and waits for the doorbell. The main loop is
stalled past the 120 ms that is queued, forty times, and now and then an interval is missed. Every packet heard must be the
one its event named, and the stream must still be running at the end. Counting an overrun as a finished packet walked the
ring out of step until it overwrote itself and the microphone went quiet for good. Also: a device's configuration
descriptor is read past 256 bytes (a microphone behind a camera or behind playback streams sits further in).
Usage: tools/checks/arm64-usbmic-check.py [xhci.c]   (from the repo root)
"""
import re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
src = Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "arch/arm64/xhci.c").read_text()

def fn(head):   # one function, from its first line to the closing brace in column one
    at = src.rindex("\n" + head) + 1   # the last: a forward declaration comes first
    return src[at:src.index("\n}\n", at) + 3]
def line(head): return src[src.index("\n" + head) + 1:].split("\n", 1)[0]
def block(head, end): at = src.index("\n" + head) + 1; return src[at:src.index(end, at) + len(end)]

defines = "\n".join(re.findall(r"^#define (?:TRB_ISOCH|TRB_LINK|TRB_IOC|TRB_ISP|UAC_TRBS|UAC_FLIGHT)\b.*$", src, re.M))
four = "\nstatic int uac_event(unsigned slot, unsigned dci, unsigned cc, unsigned resid) {" in src   # the code before the fix
c = r'''
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static unsigned lo32(const volatile void *p) { return (unsigned)(unsigned long)p; }
static unsigned hi32(const volatile void *p) { return (unsigned)((unsigned long long)(unsigned long)p >> 32); }
static void *dma_alloc(unsigned long n, unsigned long a) { void *p = 0; if (posix_memalign(&p, a < 16 ? 16 : a, n)) abort(); memset(p, 0, n); return p; }
static void dma_sync(const volatile void *p, unsigned long n) { (void)p; (void)n; }
''' + defines + "\n" + line("struct ring {") + "\n" + fn("static int ring_init_n(") + fn("static unsigned long ring_push(").replace('__asm__ volatile ("dmb sy" ::: "memory");', "__sync_synchronize();") \
    + block("struct uac {", "\n};") + r'''
static struct uac uacs[2];
static unsigned dry, want_seq, heard, wrong;
static void doorbell(unsigned slot, unsigned dci) { (void)slot; (void)dci; dry = 0; }
static void spk_fill(struct uac *u) { (void)u; }
static void mic_feed(struct uac *u, const unsigned char *p, unsigned n) { (void)u; (void)n; unsigned s; memcpy(&s, p, 4); if (s == want_seq) heard++; else wrong++; }
''' + fn("static void uac_push_in(") + fn("static int uac_event(") + r'''
struct ev { unsigned cc, ptr, seq; } q[4096]; static unsigned qr, qw;
static unsigned deq, ccs = 1, seq;
static int hc_frame(int missed) {   /* one millisecond of the controller */
    struct uac *u = &uacs[0];
    if (dry) return 0;
    volatile unsigned *t = u->r.t + deq * 4;
    if (((t[3] >> 10) & 0x3F) == TRB_LINK) {
        if ((t[3] & 1) != ccs) goto empty;
        if (t[3] & 2) ccs ^= 1;
        deq = 0; t = u->r.t;
    }
    if ((t[3] & 1) != ccs) goto empty;
    seq++;
    if (missed) q[qw++ % 4096] = (struct ev){ 23, 0, 0 };   /* Missed Service: the interval passes, no packet */
    else {
        memcpy((void *)(unsigned long)((unsigned long long)t[1] << 32 | t[0]), &seq, 4);
        q[qw++ % 4096] = (struct ev){ 1, lo32(u->r.t) + deq * 16, seq };
    }
    deq++;
    return 1;
empty:
    q[qw++ % 4096] = (struct ev){ 15, 0, 0 };   /* Ring Overrun, once, until the doorbell */
    dry = 1;
    return 0;
}
static void drain(void) {
    while (qr != qw) {
        struct ev e = q[qr++ % 4096]; want_seq = e.seq;
        EVENT(e.cc, e.ptr);
    }
}
int main(void) {
    struct uac *u = &uacs[0];
    assert(ring_init_n(&u->r, UAC_TRBS + 1));
    u->mps = 192; u->stride = 192; u->buf = dma_alloc(192 * UAC_TRBS, 64); u->on = 1; u->slot = 1; u->dci = 3; u->rate = 48000; u->ch = 2;
    for (unsigned i = 0; i < UAC_FLIGHT; i++) uac_push_in(u);
    u->flight = UAC_FLIGHT;
    for (int round = 0; round < 40; round++) {
        for (int i = 0; i < 300; i++) hc_frame(0);                        /* the desktop is busy: nothing is drained */
        drain();
        for (int i = 0; i < 50; i++) { hc_frame(i == 20 && round % 3 == 0); drain(); }
    }
    unsigned before = heard;
    for (int i = 0; i < 500; i++) { hc_frame(0); drain(); }
    printf("heard %u of the last 500 packets, %u wrong buffers in all\n", heard - before, wrong);
    if (heard - before != 500 || wrong) return 1;
    return 0;
}
'''
event = "#define EVENT(cc, ptr) uac_event(1, 3, cc, 0)\n" if four else "#define EVENT(cc, ptr) uac_event(1, 3, cc, 0, ptr)\n"
with tempfile.TemporaryDirectory(prefix="jt-usbmic-") as tmp:
    f = Path(tmp) / "mic.c"
    f.write_text(event + c)
    subprocess.run(["clang", "-Wall", "-fsanitize=address,undefined", str(f), "-o", str(Path(tmp) / "mic")], check=True)
    r = subprocess.run([str(Path(tmp) / "mic")], capture_output=True, text=True, timeout=30)
    print(r.stdout.strip() or r.stderr.strip()[-600:])
    if r.returncode: sys.exit("FAIL: the microphone's ring did not survive a stalled main loop")
if "if (total > 256) total = 256;" in src:
    sys.exit("FAIL: a configuration descriptor is still cut at 256 bytes")
print("PASS: stalled forty times with missed intervals, the microphone's ring still hands over the right packet every millisecond")

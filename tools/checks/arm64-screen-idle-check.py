#!/usr/bin/env python3
"""Idle timing and real Pi mailbox/input routing. QEMU acknowledges blanking but does not hide pixels."""
import json
from pathlib import Path
import socket
import subprocess
import time
from scratch import scratch_dir

ROOT = Path(__file__).resolve().parents[2]
TMP = Path(scratch_dir('screen-idle'))
source = r'''
#include <assert.h>
static unsigned now, calls, last_blank;
static int accepted=1, busy, brick_live, input_ok=1;
__attribute__((unused)) static int input_present(void) { return input_ok; }
static unsigned notice_now(void) { return now; }
static int ask_pending(void) { return busy; }
static int screen_blank(unsigned blank) { calls++; last_blank=blank; return accepted; }
static void uart_puts(const char *s) { (void)s; }
static unsigned naps;
static void nap_ms(unsigned ms) { assert(ms == 20); naps++; }
/* 13.4.0: the Energy Saver's wait, and what its saver draws with */
static unsigned sleep_cs = 30000; unsigned settings_sleep_cs(void) { return sleep_cs; }
int saver_hold; static unsigned A[64], B[64], *fb, *fb_scan, fb_pitch = 8, fb_w = 8, fb_h = 8, flushes; static int text_ok;
static void fb_flush(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; if (!saver_hold) flushes++; }
static unsigned long cal_utc(void) { return 0; }
static void clock_local(unsigned long u, unsigned *a, unsigned *b, unsigned *c, unsigned *d) { (void)u; *a = *b = *c = *d = 0; }
static int sg(int v) { return v; } static unsigned fb_color(unsigned c) { return c; }
static int text_width(int w, const char *s, int p) { (void)w; (void)s; return p; }
static unsigned digits, on_screen, held; static unsigned pool[64];   /* 26.24.0: what the digits leave in each pixel; drawn on the scanout itself or not */
static unsigned long heap_mark(void) { return held; } static void heap_release(unsigned long m) { held = (unsigned)m; }
static void *kmalloc(unsigned n) { assert(!held && n <= sizeof pool); held = 1; for (int i = 0; i < 64; i++) pool[i] = 5; return pool; }
static int text_draw(int w, const char *s, int x, int y, int p, unsigned c, unsigned *f, unsigned pi, int W, int H) { (void)w; (void)s; (void)x; (void)y; (void)p; (void)c;
    if (f == fb_scan) on_screen = 1;
    if (digits) for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) f[(unsigned)j * pi + (unsigned)i] = digits;
    return 0; }
/* 13.24.0 auto lock: someone signed in or not, and the card (9s on the scanout) */
static int signed_in; static unsigned cards, forgets;
void dcache_clean(void *p, unsigned long n) { (void)p; (void)n; }
static int lock_start(void) { return signed_in; }
static void lock_forget(void) { forgets++; }
static void lock_paint(void) { cards++; for (int i = 0; i < 64; i++) B[i] = 9; }
/* 30.22.0: a window under the dock: from this row down the screen shows the strip with the dock on it (4s), not fb */
static int dock_under_top = 6; static unsigned strip_[16], *strip_on; static void dock_band_show(void) {} static const unsigned *dock_band_px(void) { return strip_on; }
#include "screen_idle.h"
int main(void) {
    for (int i = 0; i < 16; i++) strip_[i] = 4;
    fb = A; fb_scan = B; for (int i = 0; i < 64; i++) { A[i] = 8; B[i] = 0; }
    strip_on = strip_; dim_paint(); assert(B[47] == 4 && B[48] == 2 && B[63] == 2);
    strip_on = 0; dim_paint(); assert(B[47] == 4 && B[63] == 4); dim_on = saver_hold = 0; fb = fb_scan = 0;
    screen_activity(); now=29999; screen_tick(); assert(!calls && !screen_asleep);
    now=30000; screen_tick(); assert(calls==1 && last_blank==1 && screen_asleep);
    now=60000; screen_tick(); assert(calls==1);
    accepted=0; screen_activity(); assert(calls==2 && !last_blank && screen_asleep);
    accepted=1; screen_activity(); assert(calls==3 && !screen_asleep);
    now=89999; screen_tick(); assert(calls==3);
    now=90000; accepted=0; screen_tick(); assert(calls==4 && !screen_asleep);
    now=90001; screen_tick(); assert(calls==4);
    now=120000; accepted=1; busy=1; screen_tick(); assert(calls==4);
    now=150000; busy=0; brick_live=1; screen_tick(); assert(calls==4);
    now=179999; brick_live=0; screen_tick(); assert(calls==4);
    now=180000; screen_tick(); assert(calls==5 && screen_asleep);
    now=0xfffffff0u; screen_activity(); assert(calls==6 && !screen_asleep);
    now=0x751fu; screen_tick(); assert(calls==6);
    now=0x7520u; screen_tick(); assert(calls==7 && screen_asleep);
    /* 7.5.3: nothing attached to wake it, so it never sleeps; once something is, a full five minutes count from then */
    screen_activity(); assert(calls==8 && !screen_asleep);
    input_ok=0; now=0x7520u+90000u; screen_tick(); assert(calls==8 && !screen_asleep);
    input_ok=1; now+=29999; screen_tick(); assert(calls==8);
    now+=1; screen_tick(); assert(calls==9 && screen_asleep);
    /* 15.3.1: asleep, and the last wake path goes (a Bluetooth reconnect gave up): it lights again by itself */
    input_ok=0; screen_tick(); assert(calls==10 && !last_blank && !screen_asleep); input_ok=1;
    now+=30000; screen_tick(); assert(calls==11 && screen_asleep); calls=9;
    /* 10.1.0 deep idle: asleep and idle naps every pass; busy, or awake, never */
    screen_nap(0); screen_nap(0); assert(naps==2 && nap_count==2);
    screen_nap(1); assert(naps==2);
    screen_activity(); assert(!screen_asleep); screen_nap(0); assert(naps==2);
    /* 13.4.0 Energy Saver: a back buffer and a separate scanout get the saver first, on the scanout only, then dark */
    fb = A; fb_scan = B; for (int i = 0; i < 64; i++) A[i] = B[i] = 7;
    sleep_cs = 6000; now = 1000000; screen_activity(); unsigned c0 = calls;
    now += 4499; screen_tick(); assert(!dim_on && !saver_hold && B[0] == 7);
    now += 1; screen_tick(); assert(dim_on && saver_hold && B[0] == 3 && A[0] == 7 && calls == c0);   /* 13.9.0 auto dim: half, fb kept */
    unsigned f1 = flushes; screen_activity(); assert(!dim_on && !saver_hold && flushes == f1 + 1);      /* a touch takes it back */
    now += 4500; screen_tick(); assert(dim_on); busy = 1; screen_tick(); assert(!dim_on && !saver_hold); busy = 0;   /* busy undims */
    screen_activity(); now += 4500; screen_tick(); assert(dim_on);
    now += 1499; screen_tick(); assert(dim_on && !saver_on && calls == c0);
    now += 1; screen_tick(); assert(!dim_on && saver_on && saver_hold && calls == c0 && !screen_asleep && B[0] == 0 && A[0] == 7);
    now += SAVER_CS - 1; screen_tick(); assert(saver_on && calls == c0);
    now += 1; screen_tick(); assert(calls == c0 + 1 && screen_asleep);
    unsigned f0 = flushes; screen_activity(); assert(!saver_on && !saver_hold && !screen_asleep && flushes == f0 + 1);
    sleep_cs = 0; now += 10000000; screen_tick(); assert(!saver_on && !screen_asleep);   /* Never */
    /* 26.20.0: the bounce. It never leaves the screen, turns at both edges, and a box too big for the screen stays put */
    { int p = 50, d = 3, hits = 0, lo = 99, hi = 0;
      for (int i = 0; i < 1000; i++) { int was = d; int h = saver_step(&p, &d, 100); assert(p >= 0 && p <= 100 && h == (was != d)); hits += h; if (p < lo) lo = p; if (p > hi) hi = p; }
      assert(lo == 0 && hi == 100 && hits > 25 && hits < 35);
      p = 5; d = 3; for (int i = 0; i < 10; i++) { saver_step(&p, &d, -4); assert(p == 0); } }
    /* 26.24.0: the digits are made in memory and copied over, so the screen never shows them half drawn; the old ones go, the memory comes back */
    text_ok = 1; sv_x = sv_y = 0; sv_dx = sv_dy = 1; sv_oh = 0; for (int i = 0; i < 64; i++) B[i] = 0;
    digits = 9; saver_move(); assert(B[0] == 9 && B[63] == 9 && !on_screen && !held);
    digits = 0; saver_move(); assert(B[0] == 0 && B[63] == 0 && !on_screen && !held); text_ok = 0;
    /* 13.24.0 auto lock: the saver locks when someone is signed in; a wake shows the card, never fb */
    sleep_cs = 6000; signed_in = 1; for (int i = 0; i < 64; i++) A[i] = B[i] = 7;
    now += 100000; screen_activity();
    now += 4500; screen_tick(); assert(dim_on && !lock_on);                                          /* the dim warns, never locks */
    screen_activity(); assert(!dim_on && !saver_hold && !lock_on);
    now += 6000; screen_tick(); assert(saver_on && lock_on && saver_hold);                            /* the saver locks */
    unsigned f2 = flushes, k2 = cards; assert(screen_activity());                                     /* the waking key is swallowed */
    assert(!saver_on && lock_on && saver_hold && flushes == f2 && cards == k2 + 1 && B[0] == 9);    /* and it wakes to the card */
    assert(!screen_activity());                                                                       /* the next key is the password's */
    busy = 1; screen_tick(); busy = 0; input_ok = 0; screen_tick(); input_ok = 1;
    assert(lock_on && saver_hold && flushes == f2 && B[0] == 9);                                     /* busy or unplugged never unlock */
    now += 4500; screen_tick(); assert(!dim_on && B[0] == 9);                                        /* no dim: it would be fb at half */
    unsigned g0 = forgets; now += 1500; screen_tick(); assert(saver_on && forgets == g0 + 1); now += SAVER_CS;   /* the saver wipes a half-typed password */ screen_tick(); assert(screen_asleep);
    assert(screen_activity() && !screen_asleep && lock_on && B[0] == 9 && flushes == f2);           /* dark, then a key: the card */
    lock_on = 0; saver_hold = 0; for (int i = 0; i < 64; i++) A[i] = B[i] = 7;                       /* login_ui.h's lock_done */
    screen_sleep_soon(); now += 100; screen_tick(); assert(screen_asleep && lock_on && B[0] == 9);   /* the menu's Sleep: the card, then dark */
    lock_on = 0; saver_hold = 0; signed_in = 0; screen_activity();
    now += 6000; screen_tick(); assert(saver_on && !lock_on); unsigned f3 = flushes;
    screen_activity(); assert(!saver_hold && flushes == f3 + 1);                                      /* nobody signed in: no lock */
}
'''
header = (ROOT/'arch/arm64/screen_idle.h').read_text()
c, exe = TMP/'idle.c', TMP/'idle'
c.write_text(source)
def host_check(text):
    (TMP/'screen_idle.h').write_text(text)
    subprocess.run(['clang','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(c),'-o',str(exe)],check=True)
    return subprocess.run([str(exe)],stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=10)
assert host_check(header).returncode == 0, 'idle/wake state check failed'
assert host_check(header.replace('screen_asleep = 0;', 'screen_asleep = 1;')).returncode != 0, 'broken-wake control passed'
assert host_check(header.replace(' || !input_present()', '')).returncode != 0, 'sleeps-with-no-input control passed'
assert host_check(header.replace('if (screen_asleep && !input_present() && screen_blank(0))', 'if (0)')).returncode != 0, 'dark-for-good control passed'
assert host_check(header.replace('((i < from ? fb[i] : strip[i - from]) >> 1) & 0x7f7f7f7fu', '(i < from ? fb[i] : strip[i - from])')).returncode != 0, 'no-dim control passed'
assert host_check(header.replace('if (!screen_asleep || busy) return;', '(void)busy; if (!screen_asleep) return;')).returncode != 0, 'naps-while-busy control passed'
bad = header.replace('fb_color(ink[sv_ink]), pic, (unsigned)w, w, hh)', 'fb_color(ink[sv_ink]), fb_scan, fb_pitch, (int)fb_w, (int)fb_h)')
assert bad != header and host_check(bad).returncode != 0, 'saver-draws-on-the-screen control passed'
# 13.24.0 auto lock: each way a locked screen could show the desktop, or not lock at all, must fail
assert host_check(header.replace('if (lock_on) { lock_forget(); return; }', 'if (lock_on) { if (0) lock_forget(); return; }')).returncode != 0, 'keeps-a-half-typed-password control passed'
assert host_check(header.replace('    if (lock_on) { lock_paint(); return; }', '')).returncode != 0, 'wake-shows-the-desktop control passed'
assert host_check(header.replace('&& !lock_on && idle + DIM_CS', '&& idle + DIM_CS')).returncode != 0, 'dim-while-locked control passed'
assert host_check(header.replace('    return woke;', '    return woke && 0;')).returncode != 0, 'wake-key-typed control passed'
assert host_check(header.replace('if (!saver_on) { lock_arm(); ', 'if (!saver_on) { ')).returncode != 0, 'no-lock-at-saver control passed'
assert host_check(header.replace('    lock_arm();\n    if (lock_on && !saver_on)', '    if (lock_on && !saver_on)')).returncode != 0, 'sleep-menu-does-not-lock control passed'
print('PASS: five-minute boundary, activity reset, wrap, active apps, refused requests, broken-wake control, and deep idle naps only asleep and idle',flush=True)
print('PASS: auto lock (13.24.0): the saver and Sleep lock, the dim does not; a wake shows the card and swallows its key; busy, unplugged or idle never show fb',flush=True)
subprocess.run(['make','-s','-C',str(ROOT/'arch/arm64'),'screen-kernel8.img'],check=True)
log, sock = TMP/'uart', TMP/'qmp'
q = subprocess.Popen(['qemu-system-aarch64','-machine','raspi4b','-display','none',
    '-serial','null','-serial','file:'+str(log),'-qmp','unix:'+str(sock)+',server,nowait',
    '-kernel',str(ROOT/'arch/arm64/screen-kernel8.img')],stdout=subprocess.DEVNULL,stderr=subprocess.PIPE)
s = f = None
try:
    deadline = time.monotonic()+45
    while time.monotonic() < deadline:
        out = log.read_text(errors='replace') if log.exists() else ''
        if 'screen: deep idle selftest done' in out or 'screen: deep idle stuck' in out: break
        assert q.poll() is None, 'QEMU exited before the screen test'
        time.sleep(.1)
    else: raise AssertionError('screen selftest timed out: '+out[-600:])
    events = [line for line in out.splitlines() if line.startswith('screen:')]
    # 13.4.0 Energy Saver: the saver comes first, on the scanout, then the HDMI goes dark; a wake takes both back
    cycle = ['screen: saver on','screen: asleep','screen: saver off','screen: awake']
    assert events[:9] == cycle + cycle + ['screen: input selftest done'], events
    # 10.1.0: a second of the loop awake (spinning), then asleep (napping 20 ms a pass), then a key wakes it.
    # The nap waits on the counter, so the asleep count holds even where QEMU's wfe does not halt (10.x on CI).
    import re
    awake = int(re.search(r'screen: (\d+) passes in a second awake', out).group(1))
    asleep = int(re.search(r'screen: (\d+) passes in a second asleep', out).group(1))
    assert asleep <= 55, 'deep idle: %d passes in a second asleep, want about 50 (20 ms naps)' % asleep
    assert awake > 2 * asleep, 'awake (%d) should spin well past asleep (%d)' % (awake, asleep)
    assert 'screen: deep idle selftest done' in out, 'a key did not wake deep idle: ' + out[-400:]
    print('PASS: deep idle: %d loop passes a second awake, %d asleep, and a key wakes it' % (awake, asleep), flush=True)
    assert 'key 42 down' in out and 'key 42 up' in out and 'mouse ' in out, 'wake swallowed input'
    s = socket.socket(socket.AF_UNIX); s.settimeout(10); s.connect(str(sock)); f=s.makefile('rw'); f.readline()
    def command(name, args=None):
        f.write(json.dumps({'execute':name,**({'arguments':args} if args else {})})+'\n'); f.flush()
        while True:
            result=json.loads(f.readline()); assert 'error' not in result, result
            if 'return' in result: return
    command('qmp_capabilities')
    command('screendump',{'filename':str(TMP/'awake.ppm')})
    print('PASS: raspi4b mailbox blank/unblank, keyboard and mouse wake; input continues. Physical HDMI blanking needs the board.',flush=True)
finally:
    if f: f.close()
    if s: s.close()
    q.terminate()
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill(); q.wait()
    q.stderr.close()

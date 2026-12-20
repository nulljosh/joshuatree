#!/usr/bin/env python3
"""8.6.0, the desktop comes first: every app runs in 10 ms slices, so a busy one never holds the core for longer than that.

Boots the ARM64 kernel in QEMU with a card holding BUSY (tools/mkapp.sh), a single-threaded app that computes for a second
or more and only asks the time now and then, never yielding. `sched` in the Terminal resets the longest-turn record, then
`userrun busy` runs it to the end, and `sched` again reads the record:
1. busy finishes with the right sum (being cut off and resumed loses nothing),
2. it was cut off at least 10 times (so it ran long enough for the test to mean something),
3. and no app held the core for more than 60 ms in one turn. Before 8.6.0 a single-threaded app kept the core until it
   yielded or the 3 s watchdog fired, so the pointer and the sound stopped for that long.
4. (8.9.0) quiet, a windowless app that computes for more than 3 s with no call at all, is not stopped: only an app with a
   window is frozen after 3 s; one without (plankc compiling) gets 30 s. Before, a slow CI runner stopped plankc mid-build.
5. (15.12.0) hog, an app with a window that presents a full repaint in a loop and never yields, holds the core no longer
   either, and a key typed meanwhile reaches it. Its time is nearly all inside the kernel, which a slice does not count: Bricks
   on a slow runner kept the desktop from reading a single key.
6. (27.0.0) the app in front goes first: lead, an app with a window that computes without yielding, has two copies of spin
   computing behind it. Over four seconds it gets well over twice the time of either, and both of them still get some.
Discriminating: put app_tick's loop back to one equal turn each and lead gets no more than spin (6). Take the app_park out of JT_SYS_WINDOW_POLL and hog fails (5). Put wd_arm back to 3 s for a lone thread (8.1.0's rule) and busy holds the core for its whole run (3).
Skips (exit 0) when clang's aarch64 target, ld.lld, qemu-system-aarch64 or mtools is missing.
Usage: tools/checks/arm64-sched-check.py   (from the repo root)
"""
import json, os, re, shutil, socket, subprocess, sys, time
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-sched"))

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-900:]))
    if not ok: fails.append(name)

subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=600)
if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)

(tmp / "busy.c").write_text(r"""#include "jtsys.h"
static void say(const char *s) { int n = 0; while (s[n]) n++; jt_syscall(JT_SYS_WRITE, 1, (jt_arg)s, (jt_arg)n); }
static void num(unsigned v) { char b[12]; int n = 11; b[n] = 0; do { b[--n] = '0' + v % 10; v /= 10; } while (v); say(b + n); }
__attribute__((section(".text.start"), used))
void _start(void) {
    unsigned sum = 0;
    for (unsigned i = 0; i < 120000000u; i++) {
        sum += i ^ (i >> 3);
        if (!(i & 0xFFFFF)) jt_syscall(JT_SYS_TIME, 0, 0, 0);   /* a call now and then, never a yield: the watchdog stays quiet */
    }
    say("busy: sum "); num(sum); say("\n");
    jt_exit(0);
}
""")
(tmp / "quiet.c").write_text(r"""#include "jtsys.h"
static void say(const char *s) { int n = 0; while (s[n]) n++; jt_syscall(JT_SYS_WRITE, 1, (jt_arg)s, (jt_arg)n); }
__attribute__((section(".text.start"), used))
void _start(void) {
    volatile unsigned sum = 0;
    for (unsigned i = 0; i < QUIET_N; i++) sum += i;   /* no call at all, for longer than 3 s */
    say(sum == (unsigned)((unsigned long)QUIET_N * (QUIET_N - 1) / 2) ? "quiet: sum ok\n" : "quiet: sum bad\n");
    jt_exit(0);
}
""".replace("QUIET_N", "2400000000u"))
(tmp / "hog.c").write_text(r"""#include "jtsys.h"
static void say(const char *s) { int n = 0; while (s[n]) n++; jt_syscall(JT_SYS_WRITE, 1, (jt_arg)s, (jt_arg)n); }
static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
__attribute__((section(".text.start"), used))
void _start(void) {
    struct jt_window_info win = {0, 0, 0, 0};
    if (jt_window_open(&win) != 0 || !win.pixels) { say("hog: no window\n"); jt_exit(1); }
    say("hog: up\n");
    unsigned t0 = now(), c = 0;
    while (now() - t0 < 400) {   /* four seconds: two far corners change, so the kernel puts the whole window up every time */
        struct jt_event ev;
        c ^= 0x00FFFFFF;
        win.pixels[0] = c; win.pixels[(win.height - 1) * (win.pitch / 4) + win.width - 1] = c;
        if (jt_window_poll(&ev, JT_POLL_PRESENT) == 1 && ev.kind == JT_EV_KEY && ev.a == 'k') say("hog: key k\n");
    }
    say("hog: done\n");
    jt_exit(0);
}
""")
SAY = r"""#include "jtsys.h"
static void say(const char *s) { int n = 0; while (s[n]) n++; jt_syscall(JT_SYS_WRITE, 1, (jt_arg)s, (jt_arg)n); }
static void num(unsigned v) { char b[12]; int n = 11; b[n] = 0; do { b[--n] = '0' + v % 10; v /= 10; } while (v); say(b + n); }
static unsigned now(void) { struct jt_tasks t = {0, 0, 0, 0, 0}; jt_tasks(&t, 0); return t.ticks; }
static void compute(unsigned ticks) { volatile unsigned x = 0; for (unsigned t0 = now(); now() - t0 < ticks;) for (unsigned i = 0; i < 200000; i++) x += i ^ (x >> 3); }
__attribute__((section(".text.start"), used))
"""
(tmp / "spin.c").write_text(SAY + r"""void _start(void) { compute(700); say("spin: done\n"); jt_exit(0); }
""")
(tmp / "lead.c").write_text(SAY + r"""void _start(void) {
    struct jt_window_info win = {0, 0, 0, 0}; struct jt_proc a[8], b[8]; struct jt_event ev;
    if (jt_window_open(&win) != 0 || !win.pixels) { say("lead: no window\n"); jt_exit(1); }
    jt_window_poll(&ev, JT_POLL_PRESENT);
    int p1 = jt_spawn("spin", ""), p2 = jt_spawn("spin", "");
    if (p1 < 0 || p2 < 0) { say("lead: no spin\n"); jt_exit(1); }
    compute(50);   /* all three under way */
    int n = jt_procs(a, 8); compute(400); int m = jt_procs(b, 8);
    char line[200]; int at = 0;   /* one write: a runner put the kernel's own lines between the pieces, and the check read half of it (30.7.0) */
#define PUT(t) do { for (const char *c = (t); *c && at < 190; ) line[at++] = *c++; line[at] = 0; } while (0)
    PUT("lead: shares");
    for (int i = 0; i < m; i++) for (int j = 0; j < n; j++) if (b[i].pid == a[j].pid && b[i].pid) {
        if (b[i].name[0] == 'l' || b[i].name[0] == 's') { char d[12]; int k = 11; unsigned v = b[i].busy_ms - a[j].busy_ms; d[k] = 0; do { d[--k] = '0' + v % 10; v /= 10; } while (v); PUT(" "); PUT(b[i].name); PUT("="); PUT(d + k); }
    }
    PUT("\n"); say(line); jt_exit(0);
}
""")
def busy_sum():   # busy.c's sum, in chunks so it stays a few seconds
    total = 0
    for base in range(0, 120000000, 4000000):
        total += sum(i ^ (i >> 3) for i in range(base, base + 4000000))
    return total & 0xFFFFFFFF
WANT = busy_sum()
for app in ("busy", "quiet", "hog", "spin", "lead"):
    mk = subprocess.run([str(root / "tools/mkapp.sh"), str(tmp / (app + ".c")), str(tmp / (app.upper() + ".APP"))], capture_output=True, text=True, timeout=300)
    if mk.returncode: print(mk.stdout + mk.stderr); print("FAIL: tools/mkapp.sh could not build " + app + ".c"); sys.exit(1)
card = str(tmp / "card.img")
build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)
if mt("mmd", "::JT").returncode or mt("mmd", "::JT/APPS").returncode: print("FAIL: mtools could not make JT/APPS"); sys.exit(1)
for f in ("BUSY.APP", "QUIET.APP", "HOG.APP", "SPIN.APP", "LEAD.APP"):
    if mt("mcopy", "-o", str(tmp / f), "::JT/APPS/" + f).returncode: print("FAIL: mtools could not copy " + f); sys.exit(1)

log, sock = tmp / "uart", tmp / "qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                      "-device", "ramfb", "-device", "virtio-keyboard-device", "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                      "-display", "none", "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def uart(): return log.read_text(errors="replace") if log.exists() else ""
def wait_for(text, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        if text in uart()[after:]: return True
        if q.poll() is not None: return False
        time.sleep(0.1)
    return False
try:
    if not wait_for("M2 input ready", 60): raise SystemExit("FAIL: did not boot: %r" % uart()[-600:])
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, **a):
        f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); f.flush()
        while True:
            rr = json.loads(f.readline())
            if "return" in rr or "error" in rr: return rr
    command("qmp_capabilities")
    QK = {" ": ("spc",), "|": ("shift", "backslash")}
    def key(*k): command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.12)
    def say(t, until, secs=120):
        n = len(uart())
        for ch in t: key(*QK.get(ch, (ch,)))
        key("ret"); wait_for(until, secs, n); time.sleep(0.5)
        return uart()[n:]
    key("f2")
    if not wait_for("terminal open", 10): raise SystemExit("FAIL: F2 did not open the Terminal: %r" % uart()[-300:])
    time.sleep(0.5)
    say("sched", "sched:", 10)
    out = say("userrun busy", "userrun busy: exit", 180)
    m = re.search(r"busy: sum (\d+)", out); c = re.search(r"M3c app busy was cut off (\d+) times", out)
    check("busy finishes with the right sum (%d)" % WANT, m and int(m.group(1)) == WANT and "userrun busy: exit 0" in out, out[-600:])
    cuts = int(c.group(1)) if c else 0
    check("it was cut off at least 10 times (%d)" % cuts, cuts >= 10, out[-600:])
    out = say("sched", "sched:", 10)
    w = re.search(r"the longest turn an app took was (\d+) ms", out)
    check("no app held the core for more than 60 ms in one turn (%s ms)" % (w.group(1) if w else "?"), w and int(w.group(1)) <= 60, out[-400:])
    out = say("userrun quiet", "userrun quiet: exit", 120)
    c = re.search(r"M3c app quiet was cut off (\d+) times", out); qc = int(c.group(1)) if c else 0
    check("quiet, with no window, computes past 3 s with no call (%d slices) and is not stopped" % qc,
          "quiet: sum ok" in out and "userrun quiet: exit 0" in out and qc > 300 and "watchdog" not in out, out[-600:])
    say("sched", "sched:", 10)
    n = len(uart()); say("userrun hog", "hog: up", 30); key("k")
    check("hog, presenting in a loop and never yielding, still gets a key typed meanwhile", wait_for("hog: key k", 2, n), uart()[n:][-600:])
    check("... and runs to its end", wait_for("userrun hog: exit 0", 30, n), uart()[n:][-600:]); time.sleep(0.5)
    out = say("sched", "sched:", 10)
    w = re.search(r"the longest turn an app took was (\d+) ms", out)
    check("... and held the core no more than 100 ms in one turn (%s ms)" % (w.group(1) if w else "?"), w and int(w.group(1)) <= 100, out[-400:])
    n = len(uart()); out = say("userrun lead", "userrun lead: exit", 60)
    ms = {k: [int(v) for w, v in re.findall(r" (lead|spin)=(\d+)", (re.search(r"lead: shares(.*)", out) or [""])[0]) if w == k] for k in ("lead", "spin")}
    check("the app in front, computing, gets over twice the time of either app computing behind it (ms: %s)" % ms,
          len(ms["lead"]) == 1 and len(ms["spin"]) == 2 and ms["lead"][0] > 2 * max(ms["spin"]), out[-600:])
    check("... and neither of those is starved: each got its turns, and both finish", len(ms["spin"]) == 2 and min(ms["spin"]) >= 100 and wait_for("spin: done", 60, n)
          and wait_for("spin: done", 60, uart().index("spin: done", n) + 5), uart()[n:][-600:])
    check("no kernel crash", "KERNEL CRASH" not in uart() and "stopped by a fault" not in uart() and q.poll() is None, uart()[-600:])
finally:
    q.kill(); q.wait()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
if fails: print("FAIL: %d of the scheduler checks" % len(fails)); sys.exit(1)
print("PASS: a busy app that never yields runs in 10 ms slices with the desktop between them, and finishes with the right answer; so does one that only draws")

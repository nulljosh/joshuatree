#!/usr/bin/env python3
"""30.51.0: Comfrey on the Pi (user/comfrey.c): habits, what two substances do together, where to press, and a dose log. No network.

First its checker, compiled here and run on its own: the 39,800 pairs of the 200 substances, both ways round, against Comfrey's own
findInteractions when ../comfrey is beside this repo (tools/gen/comfrey-data.mjs --pairs), and always the pairs in DANGER, which must
be major. Then the file: what is written reads back the same, and a broken one is refused whole. Then headless QEMU on the build whose
clock stands at the end of March 2026: a habit ticked and one added, warfarin with aspirin, a pair with no entry that is never called
safe, a place to press, and a dose logged, warned about, kept over a restart and taken off; and a broken file kept as COMFREY.OLD.
Discriminating: match only names (drop c_warn.who) and DANGER fails; skip COMFREY.OLD and the broken file is lost, which fails.
JT_COMFREY_SHOTS=DIR keeps the pictures."""
import json, os, shutil, socket, subprocess, sys, time
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
W, H, SHOTS = 800, 600, os.environ.get("JT_COMFREY_SHOTS")
DANGER = "warfarin aspirin;warfarin ibuprofen;warfarin naproxen;sertraline mdma;fluoxetine tramadol;paroxetine ayahuasca;sildenafil poppers;alprazolam oxycodone;alcohol heroin;alcohol ghb;lithium ibuprofen;lisinopril potassium;potassium spironolactone;escitalopram st-johns-wort"
GOOD = "comfrey 1\np skincare sleep wake-time\nt 20543 skincare wake-time\nt 20544 sleep\nd 1775000000 50000 mg 3 sertraline oral\nd 1775000100 1 ug 0 lsd oral (with MAOI)\nd 1775000200 10000000 mg 5 gone-from-the-list oral\n"
BAD = ["comfrey 2\n", "comfrey 1", GOOD[:-1], GOOD + "x\n", "comfrey 1\nd 1775000000 0 mg 0 lsd oral\n", "comfrey 1\nd 1775000000 10000001 mg 0 lsd oral\n", "comfrey 1\nd 1775000000 5 mg 6 lsd oral\n", "comfrey 1\nd 99999999999 5 mg 0 lsd oral\n",
       "comfrey 1\nd 1775000000 5 mg 0 " + "x" * 30 + " oral\n", "comfrey 1\nd 1775000000 5 mg 0 lsd " + "y" * 30 + "\n", "comfrey 1\nd 1775000000 5 milligrams 0 lsd oral\n", "comfrey 1\n" + "t 5 sleep\n" * 15, "comfrey 1\n" + "d 1775000000 5 mg 0 lsd oral\n" * 301, "comfrey 1\np " + "z" * 60 + "\n", "comfrey 1\n" + "p\n" * 17000]
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-500:]), flush=True)
    if not ok: fails.append(name)

tmp = scratch_dir("arm64-comfrey")
code = open(os.path.join(root, "user", "comfrey.c")).read(); cut = lambda a, b: code[code.index(a):code.index(b, code.index(a))]
native = '#include <stdio.h>\n#include <string.h>\n#include <stdlib.h>\n#define JT_DATA\n#include "%s"\n' % os.path.join(root, "user", "comfrey_data.h") + cut("#define COUNT(a)", "#define TYPED") + cut("struct found {", "static struct jt_window_info") + """
static int one, two, nt, nd, nf, pn[TRACKS], today, clock_, alen, route, felt; static short plan[TRACKS][C_PLAN]; static struct tick ticks[DAYS]; static struct dose doses[DOSES]; static struct found found[FOUND]; static char file[FILE_MAX], amount[10]; static const char *note;
static const char *give; static int glen, wrote, olds; static char kept[FILE_MAX], old[FILE_MAX];
static int jt_time(int z) { (void)z; return clock_; }
static int jt_readfile(const char *n, void *b, unsigned m) { (void)n; int k = glen < (int)m ? glen : (int)m; memcpy(b, give, (size_t)k); return k; }
static int jt_writefile(const char *n, const void *b, unsigned m) { if (strstr(n, "OLD")) { memcpy(old, b, m); olds = (int)m; } else { memcpy(kept, b, m); wrote = (int)m; } return (int)m; }
static void say(const char *a, int v) { (void)a; (void)v; }
""" + cut("static const char *const months[]", "static void rect(") + cut("static int low(", "static void say(") + cut("/* ---- what two", "/* ---- the screen") + """
int main(int c, char **v) {
  for (int a = 0; a < DRUGS; a++) for (int b = 0; b < DRUGS; b++) if (a != b) { find(a, b); printf("%d %d %d %d %s\\n", a, b, nf, nf ? found[0].bad : -1, nf && found[0].b < 0 ? c_warns[found[0].a].text : ""); }
  for (char *p = strtok(v[1], " ;"); p; p = strtok(0, " ;")) { int a = drug(p), b = drug(strtok(0, " ;")); find(a, b); printf("danger %d %d %d %d\\n", a, b, a < 0 || b < 0 ? -9 : nf ? found[0].bad : -1, nf && found[0].b < 0); }
  static const char *const say_[] = {"5", "0.5", "12.125", "10000", "10000.001", "10001", "0", ".", "1.2.3", "1.2345", "", "0.001"}; for (int i = 0; i < 12; i++) printf("milli %d\\n", milli(say_[i]));
  for (int i = 2; i < c; i++) { note = 0; olds = wrote = 0; give = v[i]; glen = (int)strlen(give); load(); int n = nd; save(); printf("load %d %d %d %d %d\\n", n, nt, size(), olds, wrote == glen && !memcmp(kept, give, (size_t)glen)); }
  start(); clock_ = 1775000000; today = clock_ / 86400; for (int d = 0; d < 40; d++) { today = 20000 + d; tick(3); } printf("days %d %d %d\\n", nt, ticked(3, 20039), ticked(3, 20020));
  strcpy(amount, "5"); for (int i = 0; i < DOSES + 5; i++) log_it(i % DRUGS); for (int i = 0; i < nt; i++) ticks[i].on = ~0ull; save(); give = kept; glen = wrote; static char again[FILE_MAX]; memcpy(again, kept, (size_t)wrote); int was = wrote; load(); int n = nd; save(); printf("full %d %d %d\\n", n, was < FILE_MAX, was == wrote && !memcmp(again, kept, (size_t)was));
  char t[40]; for (int s = 1767225600; s < 2147000000; s += 86399 * 7) { when(t, 0, s); printf("when %d %s\\n", s, t); }
  return 0; }"""
with open(tmp + "/n.c", "w") as o: o.write(native)
b = subprocess.run(["clang", "-w", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-O1", "-o", tmp + "/n", tmp + "/n.c"], capture_output=True, text=True)
if b.returncode: print("FAIL: the checker does not compile on its own\n" + b.stderr[-1500:]); sys.exit(1)
r = subprocess.run([tmp + "/n", DANGER, GOOD, *BAD], capture_output=True, text=True); lines = r.stdout.splitlines(); by = lambda w: [l.split(" ", 1)[1] for l in lines if l.startswith(w + " ")]
check("it runs clean under ASan and UBSan", r.returncode == 0, r.stderr[:900])
pairs = [l.rstrip() for l in lines if l[:1].isdigit()]
if shutil.which("node"):
    gen = os.path.join(root, "tools", "gen", "comfrey-data.mjs"); g = subprocess.run(["node", gen, "--check"], capture_output=True, text=True); check("the tables are Comfrey's own (%s)" % g.stdout.strip()[:40], g.returncode == 0, g.stdout + g.stderr)
    if "PASS" in g.stdout:
        w = [l.rstrip() for l in subprocess.run(["node", gen, "--pairs"], capture_output=True, text=True).stdout.splitlines()]; wrong = [(x, y) for x, y in zip(pairs, w) if x != y]
        check("all 39,800 pairs get Comfrey's answer: how many warnings, how bad, and the worst one", len(pairs) == len(w) == 39800 and not wrong, (len(pairs), len(w), len(wrong), wrong[:3]))
check("every pair is answered", len(pairs) == 39800, len(pairs))
bad = [x for x in by("danger") if x.split()[2:] != ["2", "1"]]; check("the pairs that can kill are major, by a warning about the two of them", len(by("danger")) == len(DANGER.split(";")) and not bad, bad)
check("a dose is read to a thousandth, and nothing over 10000", by("milli") == ["5000", "500", "12125", "10000000", "-1", "-1", "0", "-1", "-1", "-1", "-1", "1"], by("milli"))
loads = [x.split() for x in by("load")]
check("a file reads back as it was written, even a substance no longer in the list", loads[:1] == [["3", "2", "3", "0", "1"]], loads[:1])
check("a broken file is refused whole and kept", len(loads) == 1 + len(BAD) and all(x[:3] == ["0", "0", "6"] and int(x[3]) == min(len(f), 32768) for x, f in zip(loads[1:], BAD)), loads[1:])
check("fourteen days of ticks are kept, the newest ones", by("days") == ["14 1 0"], by("days"))
check("a full log fits its file and says so instead of dropping one", by("full") == ["300 1 1"], by("full"))
bad = [x for x in by("when") if x.split(" ", 1)[1] != time.strftime("%a %b ", time.gmtime(int(x.split()[0]))) + str(time.gmtime(int(x.split()[0])).tm_mday) + time.strftime(", %H:%M", time.gmtime(int(x.split()[0])))]
check("dates to 2038 are the calendar's", len(by("when")) > 600 and not bad, bad[:3])
if fails or os.environ.get("JT_COMFREY_NATIVE"): print(("FAIL: " + "; ".join(fails)) if fails else "PASS (native half only)"); sys.exit(bool(fails))
if subprocess.run(["make", "-s", "-C", arch, "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make feedsfixtest` does not build"); sys.exit(1)
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="COMFREY"): return mt(card, "mtype", "::JT/%s.TXT" % f).stdout
class Pi:
    def __init__(s, name, card, nic):
        s.log, sock = tmp + "/" + name, tmp + "/" + name + ".q"
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", *nic, "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card", "-global", "virtio-mmio.force-legacy=false",
                                "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
                                "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "feedsfix-kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        s.sock, s.f = sock, None
    def out(s): return open(s.log, errors="replace").read() if os.path.exists(s.log) else ""
    def wait(s, text, secs=10, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in s.out()[after:]: return True
            time.sleep(.05)
        return False
    def up(s, *lines):
        if not all(s.wait(l, 60) for l in lines): return False
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(s.sock); s.f = c.makefile("rw"); s.f.readline(); s.cmd("qmp_capabilities"); time.sleep(.5)
        return True
    def cmd(s, c, **a):
        s.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); s.f.flush()
        while True:
            r = json.loads(s.f.readline())
            if "return" in r or "error" in r: return r
    def key(s, k): s.cmd("send-key", keys=[{"type": "qcode", "data": k}], **{"hold-time": 40}); time.sleep(.09)
    def click(s, x, y):
        s.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": x * 32767 // (W - 1)}}, {"type": "abs", "data": {"axis": "y", "value": y * 32767 // (H - 1)}}]); time.sleep(.25)
        for d in (True, False): s.cmd("input-send-event", events=[{"type": "btn", "data": {"down": d, "button": "left"}}])
        time.sleep(.25)
    def type(s, t):
        for ch in t.lower(): s.key({' ': 'spc', '.': 'dot', '-': 'minus'}.get(ch, ch))
    def open(s, name):   # Spotlight; where its log begins
        n = len(s.out()); s.key("f1"); s.wait("spotlight open", 5, n)
        for ch in name: s.key(ch)
        s.key("ret"); return n
    def shot(s, name):
        path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)
        return Image.open(path).convert("RGB")

def run(name, card, look):
    p = Pi(name, card, ["-nic", "none"])
    try:
        if not p.up("M2 input ready", "M1c fb ok"): check("the desktop comes up (%s)" % name, False, p.out()); return
        n = p.open("comfrey"); p.wait("M3c window comfrey first frame", 15, n); time.sleep(.4); look(p, n)
        for _ in range(4): p.key("esc")
        check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app comfrey exit 0", 8) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
        check("nothing personal is in the serial log (%s)" % name, not any(w in p.out()[n:].lower() for w in ("sertraline", "warfarin", "skincare")), p.out()[n:])
    finally: p.q.kill(); p.q.wait()
def says(p, line, after, secs=5): return p.wait("comfrey: " + line + "\n", secs, after)
def first(p, n):
    p.shot("comfrey"); check("it opens on the habits it starts you with", says(p, "done 0", n), p.out()[n:])
    p.key("ret"); ok = says(p, "done 1", n); p.key("down"); p.key("spc"); ok = ok and says(p, "done 2", n); time.sleep(.3); p.shot("comfrey-ticked"); m = len(p.out()); p.key("ret"); ok = ok and says(p, "done 1", m)
    check("a habit is ticked, and unticked", ok and b"t 20543 skincare\n" in kept(a), (kept(a), p.out()[n:]))
    m = len(p.out()); p.key("right"); ok = says(p, "reads 5", m) or "comfrey: reads" in p.out()[m:]; time.sleep(.3); p.shot("comfrey-habit"); p.key("esc"); [p.key("down") for _ in range(6)]; p.key("ret"); time.sleep(.3); p.shot("comfrey-library"); p.key("down"); p.key("spc"); ok = ok and says(p, "plan 7", m); p.key("esc")
    check("a habit is read, and another goes in the plan", ok and b"skin-actives" in kept(a).splitlines()[1], (kept(a), p.out()[m:]))
    m = len(p.out()); p.key("tab"); time.sleep(.3); p.shot("comfrey-check"); p.type("warf"); ok = says(p, "list 1", m); p.key("ret"); time.sleep(.3); p.shot("comfrey-warfarin"); p.type("aspirin"); p.key("ret"); ok = ok and says(p, "worst 2", m); time.sleep(.3); p.shot("comfrey-pair")
    check("warfarin with aspirin is major", ok, p.out()[m:])
    m = len(p.out()); p.type("biotin"); p.key("ret"); ok = says(p, "worst -1", m); time.sleep(.3); p.shot("comfrey-noentry"); check("a pair with no entry says so", ok and "found 0" in p.out()[m:], p.out()[m:]); p.key("esc"); p.key("esc")
    m = len(p.out()); p.key("tab"); time.sleep(.3); p.shot("comfrey-body"); p.type("headache"); ok = says(p, "page 2", m); p.key("ret"); ok = ok and p.wait("comfrey: reads 0\n", 5, m); time.sleep(.3); p.shot("comfrey-headache"); check("a word finds where to press", ok, p.out()[m:])
    m = len(p.out()); p.key("tab"); time.sleep(.3); p.type("sertraline"); p.key("ret"); ok = p.wait("comfrey: form", 5, m); p.type("50"); p.key("down"); p.key("down"); p.key("right"); p.key("ret"); ok = ok and says(p, "doses 1", m)
    p.type("mdma"); p.key("ret"); time.sleep(.4); p.shot("comfrey-form"); p.type("0.5"); p.key("ret"); ok = ok and says(p, "doses 2", m); time.sleep(.3); p.shot("comfrey-doses"); d = [l.split(b" ", 2)[2] for l in kept(a).splitlines() if l[:2] == b"d "]
    check("two doses are logged on the card, with their units", ok and d == [b"50000 mg 1 sertraline oral", b"500 mg 0 mdma oral"], (d, p.out()[m:]))
def again(p, n):
    ok = says(p, "kept 2", n) and says(p, "done 1", n); p.shot("comfrey-again"); check("the ticks, the plan and the doses are there after a restart", ok and b"skin-actives" in kept(a), p.out()[n:])
    for _ in range(3): p.key("tab")
    m = len(p.out()); p.key("backspace"); time.sleep(.5); one = kept(a).count(b"\nd "); p.key("up"); p.key("backspace"); time.sleep(.5); two = kept(a).count(b"\nd "); p.key("backspace"); ok = says(p, "doses 1", m); time.sleep(.3)
    check("a dose goes only when asked twice, and it is the newest", ok and one == two == 2 and b"mdma" not in kept(a) and b"sertraline" in kept(a), (one, two, kept(a)))
def broken(p, n):
    ok = says(p, "could not read 4000", n) and says(p, "done 0", n); p.shot("comfrey-broken"); p.key("ret"); ok = ok and says(p, "done 1", n); time.sleep(.3)
    check("a broken file is kept as COMFREY.OLD and it starts again", ok and mt(b, "mtype", "::JT/COMFREY.OLD").stdout == b"\xff" * 4000 and kept(b).startswith(b"comfrey 1\n"), (kept(b)[:80], p.out()[n:]))
a, b = tmp + "/a.img", tmp + "/b.img"
for x in (a, b): build_card(x, False); mt(x, "mmd", "::JT")   # built, not copied: arm64-bugle-check.py says why
with open(tmp + "/junk", "wb") as o: o.write(b"\xff" * 4000)
mt(b, "mcopy", tmp + "/junk", "::JT/COMFREY.TXT")
run("a", a, first); run("again", a, again); run("b", b, broken)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Comfrey ticks habits, warns as the real app does on every pair, and keeps the doses on the card")

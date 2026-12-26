#!/usr/bin/env python3
"""30.50.0: Talli on the Pi (user/talli.c), the next cheque and what it should be, with no sign-in and no network.

First its dates and its sums, compiled here and run on their own: every day from 2024 to January 2038 (where an int of seconds ends) against Python's calendar, the next payday
and the month it is for on each day, never a guess past the last one published, and what Talli's own household.js gave for CASES
(2026-12-26). With ../talli beside this repo, the tables must also be Talli's own (tools/gen/talli-data.mjs --check).
Then headless QEMU on the build whose clock stands at the end of March 2026: the next payday, a household and a rent set by hand and
kept over a restart, the paydays, a benefit found by a word and opened, and a broken file on the card taken as nothing.
Discriminating: pay the whole rent past the most, or take the payday before today, and the sums fail; keep nothing and the restart fails.
JT_TALLI_SHOTS=DIR keeps the pictures."""
import datetime, json, os, re, shutil, socket, subprocess, sys, time
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
if subprocess.run(["make", "-s", "-C", arch, "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make feedsfixtest` does not build"); sys.exit(1)
W, H, SHOTS = 800, 600, os.environ.get("JT_TALLI_SHOTS")
CASES = "0 0 -1 148350 5200;0 0 20 105850 5200;0 0 600 148350 5200;0 0 950 148350 5200;0 0 2500 148350 5200;1 0 -1 223850 5200;1 0 20 169350 5200;1 0 600 214350 5200;1 0 950 223850 5200;1 0 2500 223850 5200;1 1 -1 243350 5200;1 1 20 184350 5200;1 1 600 224350 5200;1 1 950 243350 5200;1 1 2500 243350 5200;1 3 -1 253350 5200;1 3 20 189350 5200;1 3 600 224350 5200;1 3 950 253350 5200;1 3 2500 253350 5200;1 10 -1 288350 5200;1 10 20 206850 5200;1 10 600 224350 5200;1 10 950 259350 5200;1 10 2500 288350 5200;2 0 -1 266200 10400;2 0 20 211700 10400;2 0 600 256700 10400;2 0 950 266200 10400;2 0 2500 266200 10400;2 1 -1 285700 10400;2 1 20 226700 10400;2 1 600 266700 10400;2 1 950 285700 10400;2 1 2500 285700 10400;2 3 -1 295700 10400;2 3 20 231700 10400;2 3 600 266700 10400;2 3 950 295700 10400;2 3 2500 295700 10400;2 10 -1 330700 10400;2 10 20 249200 10400;2 10 600 266700 10400;2 10 950 301700 10400;2 10 2500 330700 10400;3 1 -1 182850 5200;3 1 20 128350 5200;3 1 600 173350 5200;3 1 950 182850 5200;3 1 2500 182850 5200;3 3 -1 197350 5200;3 3 20 135850 5200;3 3 600 173350 5200;3 3 950 197350 5200;3 3 2500 197350 5200;3 10 -1 232350 5200;3 10 20 153350 5200;3 10 600 173350 5200;3 10 950 208350 5200;3 10 2500 232350 5200"   # household, children, rent, expected, bus
FILES = ["talli 1\n2 10 10000\n", "talli 1\n3 0 -\n", "talli 1\n0 4 12\n", "", "talli 1\n", "talli 1\n4 0 1\n", "talli 1\n1 11 1\n", "talli 1\n1 1 10001\n", "talli 1\n1 1 99999999999\n", "talli 1\n1 1", "talli 2\n1 1 1\n", "talli 1\n1 1 1 and more " + "x" * 90]
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-500:]), flush=True)
    if not ok: fails.append(name)

tmp = scratch_dir("arm64-talli")
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="TALLI"): return mt(card, "mtype", "::JT/%s.TXT" % f).stdout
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
        for ch in t.lower(): s.key(ch)
    def open(s, name):   # Spotlight; where its log begins
        n = len(s.out()); s.key("f1"); s.wait("spotlight open", 5, n)
        for ch in name: s.key(ch)
        s.key("ret"); return n
    def shot(s, name):
        path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)
        return Image.open(path).convert("RGB")


code = open(os.path.join(root, "user", "talli.c")).read(); cut = lambda a, b: code[code.index(a):code.index(b)]
DATA = os.path.join(os.path.abspath(root), "user", "talli_data.h")
native = """#include <stdio.h>
#include <stdlib.h>
#define JT_DATA
#include "%s"
#define DATES ((int)(sizeof t_dates / sizeof t_dates[0]))
""" % DATA + cut("#define KIDS", "#define TYPED") + """
static int clock_, today, type, kids, rent; static int jt_time(int z) { (void)z; return clock_; }
""" + cut("static const char *const months[]", "static void rect(") + cut("static int put(", "static int money(") + cut("/* ---- dates", "static void keep(") + """
static const char *file; static int jt_readfile(const char *n, void *b, unsigned m) { unsigned i = 0; (void)n; for (; file[i] && i < m; i++) ((char *)b)[i] = file[i]; return (int)i; }
static void say(const char *a, int v) { (void)a; (void)v; }
""" + cut("static int whole(", "static int has(") + """
int main(int c, char **v) { (void)c;
  for (int d = 19723; d < 24855; d++) { char t[80]; clock_ = d * 86400 + 43200; today = now(); int i = next(); day(t, 0, today, 1); printf("%d %d %s|%d|%s\\n", d, today, t, i < 0 ? 0 : t_dates[i], i < 0 ? "" : covers(t_dates[i])); }
  for (char *p = v[1]; *p; ) { type = strtol(p, &p, 10); kids = strtol(p, &p, 10); rent = strtol(p, &p, 10); int all = strtol(p, &p, 10), bus = strtol(p, &p, 10); if (*p) p++; struct sum s = work(); printf("sum %d %d %d %d %d %d %d\\n", type, kids, rent, all, bus, s.all, s.bus); }
  for (int i = 2; i < c; i++) { type = kids = 0; rent = -1; file = v[i]; load(); printf("load %d %d %d\\n", type, kids, rent); }
  return 0; }"""
with open(tmp + "/n.c", "w") as o: o.write(native)
b = subprocess.run(["clang", "-w", "-o", tmp + "/n", tmp + "/n.c"], capture_output=True, text=True)
if b.returncode: print("FAIL: the dates and sums do not compile on their own\n" + b.stderr[-800:]); sys.exit(1)
lines = subprocess.run([tmp + "/n", CASES, *FILES], capture_output=True, text=True).stdout.splitlines()
loads = [l[5:] for l in lines if l.startswith("load")]
paid = [int(x) for x in re.search(r"t_dates\[\] = \{([^}]*)\}", open(os.path.join(root, "user", "talli_data.h")).read())[1].split(",")]
def want(d):
    t = datetime.date(1970, 1, 1) + datetime.timedelta(d); k = t.year * 10000 + t.month * 100 + t.day; p = next((x for x in paid if x >= k), 0)
    return "%d %d %s, %s %d, %d|%d|%s" % (d, k, t.strftime("%A"), t.strftime("%B"), t.day, t.year, p, datetime.date(2000, p // 100 % 100 % 12 + 1, 1).strftime("%B") if p else "")
dates = [l for l in lines if l[0].isdigit()]; wrong = [l for l in dates if l != want(int(l.split()[0]))]
check("every day to January 2038, its weekday, the next payday and its month, and none past the last published", len(dates) == 5132 and not wrong, wrong[:2])
sums = [l.split()[1:] for l in lines if l.startswith("sum")]; bad = [x for x in sums if x[3] != x[5] or x[4] != x[6]]
check("what it should be is what Talli works out", len(sums) == len(CASES.split(";")) > 40 and not bad, bad[:4])
check("a file on the card is taken whole or not at all", loads == ["2 10 10000", "3 1 -1", "0 0 12"] + ["0 0 -1"] * 9, loads)
check("the paydays are in order and in 2026 or later", paid == sorted(set(paid)) and paid[0] > 20260000 and len(paid) >= 12, paid)
if shutil.which("node"):
    g = subprocess.run(["node", os.path.join(root, "tools", "gen", "talli-data.mjs"), "--check"], capture_output=True, text=True); check("the tables are Talli's own (%s)" % g.stdout.strip()[:40], g.returncode == 0, g.stdout + g.stderr)

def run(name, card, look):
    p = Pi(name, card, ["-nic", "none"])
    try:
        if not p.up("M2 input ready", "M1c fb ok"): check("the desktop comes up (%s)" % name, False, p.out()); return
        n = p.open("talli"); p.wait("M3c window talli first frame", 15, n); time.sleep(.4); look(p, n)
        p.key("esc"); p.key("esc"); p.key("esc"); check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app talli exit 0", 8) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()
def first(p, n):
    p.shot("talli"); check("it opens on the next payday", "talli: next 20260422\n" in p.out()[n:], p.out()[n:])
    p.key("right"); p.key("down"); p.key("right"); p.key("right"); ok = p.wait("talli: expects 248350\n", 5, n); p.key("down"); p.type("900"); ok = ok and p.wait("talli: expects 248350\n", 5, n); time.sleep(.4); p.shot("talli-rent")
    check("a couple with two children and a rent past the most is kept on the card", ok and kept(a) == b"talli 1\n1 2 900\n", (kept(a), p.out()[n:]))
    p.key("backspace"); p.key("backspace"); ok = p.wait("talli: expects 186850\n", 5, n); p.type("60"); check("the rent is typed and rubbed out", ok and kept(a) == b"talli 1\n1 2 960\n", (kept(a), p.out()[n:]))
    p.key("tab"); time.sleep(.3); x = p.shot("talli-days"); p.key("down"); time.sleep(.3); check("the paydays are listed and scroll", "talli: page 1\n" in p.out()[n:] and x.tobytes() != p.shot("talli-days2").tobytes())
    m = len(p.out()); p.key("tab"); ok = p.wait("talli: benefits 40\n", 5, m); time.sleep(.3); p.shot("talli-benefits"); p.type("ferries"); ok = ok and p.wait("talli: benefits 1\n", 5, m); p.key("ret"); ok = ok and p.wait("talli: opens Half price on BC Ferries\n", 5, m); time.sleep(.3); p.shot("talli-ferries")
    check("a word finds a benefit and Enter opens it", ok, p.out()[m:]); p.key("esc"); p.key("esc"); m = len(p.out()); p.key("ret"); time.sleep(.3); x = p.shot("talli-pwd"); [p.key("down") for _ in range(40)]; time.sleep(.3); y = p.shot("talli-pwd-end"); [p.key("up") for _ in range(41)]; time.sleep(.3)
    check("a long one scrolls to its end and back", "talli: opens PWD designation\n" in p.out()[m:] and x.tobytes() != y.tobytes() and p.shot("talli-pwd-top").tobytes() == x.tobytes(), p.out()[m:])
def again(p, n): p.shot("talli-again"); check("the household and the rent are there after a restart", "talli: kept 248350\n" in p.out()[n:], p.out()[n:])
def broken(p, n): check("a broken file is nothing", "talli: kept" not in p.out()[n:] and "talli: next 20260422\n" in p.out()[n:], p.out()[n:])
a, b = tmp + "/a.img", tmp + "/b.img"
for x in (a, b): build_card(x, False); mt(x, "mmd", "::JT")   # built, not copied: arm64-bugle-check.py says why
with open(tmp + "/junk", "wb") as o: o.write(b"\xff" * 4000)
mt(b, "mcopy", tmp + "/junk", "::JT/TALLI.TXT")
run("a", a, first); run("again", a, again); run("b", b, broken)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Talli says when the next cheque lands and what it should be, as Talli does, and keeps the household on the card")

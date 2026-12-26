#!/usr/bin/env python3
"""30.47.0: Cartons on the Pi (user/cartons.c), UPS packages, through http_get.

The feedsfix build fetches from this script's own server on the host. Headless QEMUs, each on a card of its own:
  A, a network and an empty card: a number typed in small letters is added and kept at once; the server says "wait" twice, as UPS is
     slow, and the app asks again by itself, then shows the days left; a word that is no number and one already there add nothing; a
     number UPS cannot find says so; one that has come says Delivered; Enter opens one, Delete asks first, Esc keeps it, Enter removes it.
  B, A's card and no network: the packages are there with what UPS last said.
  C, a card with a broken file and a server with hostile answers: only whole rows and real numbers count, twelve at most, and a long
     answer is cut to its room; D, answers that are not ours change nothing.
Discriminating: drop load()'s BOXES cap or field()'s cap and C crashes; let Delete remove at once and A fails.
JT_CARTONS_SHOTS=DIR keeps the pictures."""
import json, os, re, shutil, socket, subprocess, sys, threading, time
import http.server
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
if subprocess.run(["make", "-s", "-C", arch, "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make feedsfixtest` does not build"); sys.exit(1)
W, H, SHOTS = 800, 600, os.environ.get("JT_CARTONS_SHOTS")
UTC = int(re.search(r'^FEEDS_UTC\s*\??=\s*(\d+)', open(os.path.join(arch, "Makefile")).read(), re.M)[1]); DAY = (UTC - 25200) // 86400   # the build's fixed clock, on the Pi's wall
GOOD, LOST, DONE = "1Z999AA10123456784", "1Z999AA10000000001", "1Z999AA10000000002"
STEPS = "p 2|Label Created\np 2|We Have Your Package\np 1|On the Way\np 0|Out for Delivery\np 0|Delivery\n"
SAYS = {GOOD: "s 0|%d|Friday, April 3|On the Way|Louisville, KY, United States|UPS Ground|VANCOUVER CA\n%s" % (DAY + 3, STEPS), LOST: "none\n",
        DONE: "s 1|%d|Monday, March 30|Delivered|Burnaby, BC|UPS Standard|\n" % (DAY - 1)}
LIAR = "1Z999DD10123456784"; waits, asked, answer = {GOOD: 2}, [], {}   # answer: by the number's first seven letters, for C and D
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        n = self.path[len("/api/cartons?n="):] if self.path.startswith("/api/cartons?n=") else ""
        body = b""
        if n:
            if n[:7] in answer: body = answer[n[:7]]
            else: asked.append(n)
            if body: pass
            elif waits.get(n): waits[n] -= 1; body = b"have 1\nwait\n"
            elif n in SAYS: body = ("have 1\n" + SAYS[n]).encode()
        try:
            self.send_response(200 if body else 404); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body)
        except OSError: pass
    def log_message(self, *a): pass
try: server = http.server.ThreadingHTTPServer(("127.0.0.1", 18471), Server)
except OSError: print("FAIL: port 18471 is taken"); sys.exit(1)
threading.Thread(target=server.serve_forever, daemon=True).start()
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-500:]), flush=True)
    if not ok: fails.append(name)

tmp = scratch_dir("arm64-cartons")
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card): return mt(card, "mtype", "::JT/CARTONS.TXT").stdout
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

NET = ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"]
def run(name, card, nic, look):
    p = Pi(name, card, nic)
    try:
        if not p.up("M2 input ready", "net dhcp " if nic is NET else "M1c fb ok"): check("the desktop comes up (%s)" % name, False, p.out()); return
        look(p, p.open("cartons")); p.key("esc"); p.key("esc"); check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app cartons exit 0", 8) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()

def rows(card): return [l for l in kept(card).decode("latin-1").split("\n") if l.startswith("n ")]
def add(p, n):
    m = len(p.out()); p.type(n); p.key("ret"); return m
def boxes(p, n):
    p.wait("M3c window cartons first frame", 15, n); time.sleep(.3); m = add(p, GOOD)
    ok = p.wait("cartons: adds %s0\n" % GOOD, 5, m); time.sleep(.3); p.shot("cartons-asking")
    check("a number typed in small letters is added, and is on the card before UPS answers", ok and "cartons: read" not in p.out() and rows(a) == ["n %s|0" % GOOD], (rows(a), p.out()[m:]))
    ok = p.wait("cartons: read On the Way%d\n" % (DAY + 3), 14, m); check("UPS is slow: it asks again by itself until there is an answer", ok and asked == [GOOD] * 3, (asked, p.out()[m:])); time.sleep(.3)
    m = add(p, "hello"); time.sleep(.3); p.shot("cartons-word"); p.key("esc"); add(p, GOOD); time.sleep(.3)
    check("a word that is no number and one already there add nothing", "cartons: adds" not in p.out()[m:], p.out()[m:])
    m = add(p, LOST); ok = p.wait("cartons: UPS can't find this number yet.1\n", 8, m); m = add(p, DONE); ok2 = p.wait("cartons: read Delivered", 8, m); time.sleep(.4); p.shot("cartons")
    check("one UPS cannot find says so, and one that has come is Delivered", ok and ok2, p.out()[m:])
    m = len(p.out()); p.key("up"); p.key("up"); p.key("ret"); ok = p.wait("cartons: shows %s0\n" % GOOD, 5, m); time.sleep(.4); im = p.shot("cartons-open")
    seen = {im.getpixel((x, y)) for x in range(W) for y in range(60, 500)}; check("Enter opens it, with the steps so far filled in", ok and {(0x8A, 0x53, 0x20), (0xE0, 0xD8, 0xCE)} <= seen, p.out()[m:])
    p.key("right"); m = len(p.out()); p.key("delete"); time.sleep(.3); p.shot("cartons-sure"); p.key("esc"); time.sleep(.3); ok = "cartons: removes" not in p.out() and len(rows(a)) == 3
    p.key("delete"); p.key("ret"); gone = p.wait("cartons: removes %s1\n" % LOST, 5, m); time.sleep(.5)
    check("Delete asks first: Esc keeps it, Enter removes it", ok and gone and [r.split("|")[0][2:] for r in rows(a)] == [GOOD, DONE], (ok, rows(a)))
def last(p, n):
    ok = p.wait("cartons: kept 2\n", 15, n) and p.wait("M3c window cartons first frame", 5, n); time.sleep(1); quiet = "cartons: fetch" not in p.out()[n:]; p.shot("cartons-offline")
    check("with no network the packages are there, and what UPS said minutes ago is not asked again", ok and quiet, p.out()[n:])
    was = kept(a); p.key("down"); p.key("ret"); m = len(p.out()); p.key("r"); ok = p.wait("cartons: No network.1\n", 8, m); time.sleep(.4); p.shot("cartons-again"); p.key("esc")
    check("R asks again; with no network it says so and keeps what it had", ok and kept(a) == was, p.out()[m:])
def hostile(p, n):
    ok = p.wait("cartons: kept 12\n", 15, n) and p.wait("cartons: read ", 15, n); time.sleep(.5); p.shot("cartons-flood"); m = len(p.out()); p.key("ret"); ok2 = p.wait("cartons: shows ", 5, m); time.sleep(.4); p.shot("cartons-flood-open"); p.key("esc"); time.sleep(.2)
    m = add(p, GOOD); time.sleep(.3); p.shot("cartons-full"); check("of a broken file twelve real numbers count, a long answer is cut, and a thirteenth is refused", ok and ok2 and "cartons: adds" not in p.out()[m:], p.out()[n:]); p.key("esc")
def liar(p, n):
    ok = p.wait("cartons: kept 1\n", 15, n) and p.wait("cartons: UPS did not answer.0\n", 20, n); time.sleep(.4); p.shot("cartons-liar")
    check("an answer that is not ours is no answer", ok and "cartons: read" not in p.out()[n:], p.out()[n:])

a, c, d = (os.path.join(tmp, x + ".img") for x in "acd"); 
for card in (a, c, d): build_card(card, False); mt(card, "mmd", "::JT")   # built, not copied: arm64-bugle-check.py says why
long = "x" * 160
bad = "cartons 1\ns 0|5|early|bird||||\nn 2Z999AA10123456784|0\nn 1Z|0\nn 1Z999AA1012345678499|0\nn 1Z999AA10!23456784|0\n" + "".join("n 1Z999CC1%010d|0\ns 0|7|%s|%s|%s|%s|%s\n%s" % (i, long, long, long, long, long, "p 1|%s\n" % long * 12) for i in range(3)) + "".join("n 1Z999CC2%010d|0\n" % (i % 30) for i in range(60)) + "n 1Z99"
old = "cartons 1\nn %s|1700000001\n%s" % (LIAR, SAYS[GOOD])
for card, text in ((c, bad), (d, old)):
    open(tmp + "/f", "w").write(text)
    if mt(card, "mcopy", tmp + "/f", "::JT/CARTONS.TXT").returncode: print("FAIL: mtools could not write the check card"); sys.exit(1)
answer["1Z999DD"] = b"<html>s 0|5|a|b|c|d|e\n"
answer["1Z999CC"] = ("have 1\ns 0|99999|%s|%s\x01\xff|%s|%s|%s\n" % ((long[:300],) * 5) + "p 1|%s\n" % long[:60] * 6 + "p 9|x\n").encode("latin-1")
for pair in ((("a", a, NET, boxes), ("c", c, NET, hostile)), (("b", a, ["-nic", "none"], last), ("d", d, NET, liar))):   # two machines at a time
    ts = [threading.Thread(target=run, args=x) for x in pair]; [t.start() for t in ts]; [t.join() for t in ts]
check("and what was kept stays", kept(d).decode() == old, kept(d))
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Cartons keeps its packages on the Pi, waits for UPS, and takes only whole answers")

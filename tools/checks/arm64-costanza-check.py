#!/usr/bin/env python3
"""30.48.0: Co-Stanza on the Pi (user/costanza.c), the poems, through http_get.

The feedsfix build fetches from this script's own server on the host. Headless QEMUs, each on a card of its own:
  A, a network and an empty card: the poems come in one fetch and are kept byte for byte; Enter reads one with its blank lines and
     indents kept, a long one scrolls down and back; s saves it, whole, on the card; typed words find a poem by a line in it and p by
     its poet; h asks first, Esc keeps it, Enter hides it.
  B, A's card and no network: the last poems are there without the hidden one, and the saved one; s again takes it out.
  C, a card with three broken files and a server with hostile rows: only whole poems count, fifty at most, and saving the longest
     until there is no room says so and loses none; D, a reply that is not ours leaves the kept poems alone.
Discriminating: drop parse()'s POEMS cap, or its length for a poet, and C crashes; let h hide at once and A fails.
JT_COSTANZA_SHOTS=DIR keeps the pictures; JT_COSTANZA_REAL=FILE serves a real answer to A."""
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
W, H, SHOTS, REAL = 800, 600, os.environ.get("JT_COSTANZA_SHOTS"), os.environ.get("JT_COSTANZA_REAL")
def poem(i, title, pen, body): return "n %08x|Dec %d, 2026|%s|%s\n" % (i, i % 28 + 1, pen, title) + "".join("l %s\n" % x for x in body.split("\n"))
LONG = "\n\n".join("Stanza %d opens on the quay\n    and steps in a little\nthen runs on past the edge of the page until it has to turn and go on under itself" % i for i in range(9))
POEMS = ("have 1\n" + poem(1, "The Quay", "Ann Reed", LONG) + poem(2, "Small", "Bo", "One line about a zebra") + "".join(poem(i, "Poem %d" % i, "Cy", "Line %d\n\nend" % i) for i in range(3, 9))).encode()
FLOOD = ("have 1\nl nobody's line\nn 0000|x|y|z\nl short id\nn zzzzzzzz|x|y|z\nl bad id\nn 00000001|x|y\nl no title\nn 00000001|x||z\nl no poet\nn 00000001|x|y|z\nno lines\nn 00000001|x|" + "y" * 3000 + "|z\nl endless poet\n"
         + "".join("n %08x|Dec 1, 2026|%s|%s\n" % (i, "p" * 90, "t" * 300) + "l %s\x01\xff\n" % ("w" * 440 if i % 2 else "a b " * 130) for i in range(16, 76)) + "n 000000ff|Dec").encode("latin-1")
assert 50000 < len(FLOOD) < 65000   # more than fifty poems, and a reply the Pi takes whole
LIAR = b"<html>n 00000001|x|y|z\nl no\n"
asked, answer = [], [open(REAL, "rb").read() if REAL else POEMS]
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        mine = self.path == "/api/costanza"
        if mine: asked.append(1)
        body = answer[0] if mine else b""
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

tmp = scratch_dir("arm64-costanza")
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="COSTANZA"): return mt(card, "mtype", "::JT/%s.TXT" % f).stdout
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
        look(p, p.open("costanza")); p.key("esc"); p.key("esc"); p.key("esc"); check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app costanza exit 0", 8) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()

def poems(p, n):
    ok = p.wait("M3c window costanza first frame", 15, n) and p.wait("costanza: poems ", 20, n); time.sleep(.4); p.shot("costanza"); t = p.out()[n:]
    if REAL:
        for i in range(4): p.key("ret"); time.sleep(.4); p.shot("costanza-real%d" % i); p.key("esc"); p.key("down")
        return
    check("the poems come in one fetch and are on the card byte for byte", ok and "costanza: poems 8\n" in t and t.count("costanza: fetch") == 1 and kept(a) == POEMS, (asked, t))
    p.key("ret"); ok = p.wait("costanza: reads The Quay\n", 5, n); time.sleep(.4); x = p.shot("costanza-poem"); [p.key("down") for _ in range(3)]; time.sleep(.4); y = p.shot("costanza-down"); [p.key("up") for _ in range(4)]; time.sleep(.4); z = p.shot("costanza-up")
    check("Enter reads one, and a long one scrolls down and back", ok and x.tobytes() != y.tobytes() and x.tobytes() == z.tobytes(), p.out()[n:])
    m = len(p.out()); p.key("s"); ok = p.wait("costanza: saves 1\n", 5, m); time.sleep(.4); p.shot("costanza-saved")
    check("s saves it on the card, every line of it", ok and kept(a, "POEMS").decode() == "have 1\n" + poem(1, "The Quay", "Ann Reed", LONG), kept(a, "POEMS")[-200:])
    p.key("esc"); m = len(p.out()); p.type("zebra"); ok = p.wait("costanza: list 1\n", 5, m); p.key("ret"); ok = ok and p.wait("costanza: reads Small\n", 5, m); time.sleep(.3); p.shot("costanza-small")
    check("words find a poem by a line in it", ok, p.out()[m:])
    p.key("esc"); p.key("esc"); [p.key("down") for _ in range(4)]; m = len(p.out()); p.key("ret"); p.key("p"); ok = p.wait("costanza: reads Poem 5\n", 5, m) and p.wait("costanza: list 6\n", 5, m); time.sleep(.3); p.shot("costanza-poet")
    check("p is more by the same poet", ok, p.out()[m:]); p.key("ret"); m = len(p.out()); p.key("h"); time.sleep(.3); p.shot("costanza-sure"); p.key("esc"); time.sleep(.3); ok = "costanza: hides" not in p.out()
    p.key("h"); p.key("ret"); hid = p.wait("costanza: hides 1\n", 5, m); time.sleep(.4)
    check("h asks first: Esc keeps it, Enter hides it", ok and hid and kept(a, "POEMHIDE") == b"00000003\n", (ok, kept(a, "POEMHIDE")))
def last(p, n):
    ok = p.wait("costanza: has saved 1\n", 15, n) and p.wait("costanza: kept 8\n", 5, n) and p.wait("costanza: fetch -19\n", 15, n); time.sleep(.4); p.shot("costanza-offline"); m = len(p.out())
    p.type("cy"); check("with no network the last poems are there, without the hidden one", ok and p.wait("costanza: list 5\n", 5, m), p.out()[n:]); p.key("esc")
    m = len(p.out()); p.key("tab"); ok = p.wait("costanza: list 1\n", 5, m); time.sleep(.3); p.shot("costanza-saves"); p.key("ret"); ok = ok and p.wait("costanza: reads The Quay\n", 5, m); p.key("s"); ok = ok and p.wait("costanza: saves 0\n", 5, m); time.sleep(.4); p.shot("costanza-none")
    check("Tab is the saved ones, and s again takes one out", ok and kept(a, "POEMS") == b"have 1\n", p.out()[m:])
def hostile(p, n):
    ok = p.wait("costanza: poems ", 20, n); time.sleep(.5); p.shot("costanza-flood"); t = p.out()[n:]
    check("broken files are no poems, and of a flood fifty whole ones count", ok and "costanza: poems 50\n" in t and "costanza: kept" not in t and "costanza: has saved" not in t, t)
    m = len(p.out()); p.key("ret"); time.sleep(.4); p.shot("costanza-flood-poem"); p.key("s"); p.wait("costanza: saves 1\n", 5, m)
    for i in range(2, 5): p.key("right"); p.key("s"); ok = ok and p.wait("costanza: saves %d\n" % i, 5, m)
    check("the longest ones save whole", ok and kept(c, "POEMS").count(b"\nn ") == 4, len(kept(c, "POEMS")))
def liar(p, n):
    ok = p.wait("costanza: kept 8\n", 15, n) and p.wait("costanza: fetch %d\n" % len(LIAR), 20, n); time.sleep(.5); p.shot("costanza-liar"); m = len(p.out()); p.key("down"); p.key("ret")
    check("a reply that is not ours is no poems, and the kept ones still read", ok and p.wait("costanza: reads Small\n", 5, m) and "costanza: poems" not in p.out()[n:], p.out()[n:])
def full(p, n):
    ok = p.wait("costanza: has saved 50\n", 15, n) and p.wait("costanza: poems 8\n", 20, n); m = len(p.out()); p.key("ret"); p.key("s"); time.sleep(.6); p.shot("costanza-full")
    check("a fifty-first is refused and none is lost", ok and "costanza: saves" not in p.out()[m:] and kept(e, "POEMS").decode() == FIFTY, p.out()[n:])

a, c, d, e = (os.path.join(tmp, x + ".img") for x in "acde"); FIFTY = "have 1\n" + "".join(poem(i, "Old %d" % i, "Di", "x") for i in range(100, 150))
def card(path, **files):   # built, not copied: arm64-bugle-check.py says why
    build_card(path, False); mt(path, "mmd", "::JT")
    for f, text in files.items():
        with open(path + f, "wb") as o: o.write(text)
        if mt(path, "mcopy", path + f, "::JT/%s.TXT" % f).returncode: print("FAIL: mtools could not write the check card"); sys.exit(1)
card(a)
def pair(*jobs): ts = [threading.Thread(target=run, args=x) for x in jobs]; [t.start() for t in ts]; [t.join() for t in ts]   # two machines at a time
if REAL: run("a", a, NET, poems)
else:
    card(c, COSTANZA=b"have 1\nn 0000\xff" + b"\xff" * 3000, POEMS=b"l " * 900, POEMHIDE=b"q" * 5000); card(d, COSTANZA=POEMS); card(e, POEMS=FIFTY.encode())
    pair(("a", a, NET, poems), ("e", e, NET, full)); asked.clear()
    answer[0] = FLOOD; pair(("b", a, ["-nic", "none"], last), ("c", c, NET, hostile))
    answer[0] = LIAR; run("d", d, NET, liar); check("and what was kept stays", kept(d) == POEMS, len(kept(d)))
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Co-Stanza reads the poems on the Pi as they were set, keeps, saves and hides them, and takes only whole ones")

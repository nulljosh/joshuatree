#!/usr/bin/env python3
"""30.45.0: Elah on the Pi (user/elah.c), a Bible fetched once in pieces and read off the card after that.

The feedsfix build fetches from this script's own server on the host, which has a made-up Bible of the right shape (66 books,
1189 chapters) with the real files' awkward letters in it. Headless QEMUs, each on a card of its own:
  A, a network and an empty card: it offers the nine; Enter fetches the first, the pieces asked for in order; the file on the card
     is the server's, byte for byte; it opens at 1 Samuel 17; "john 3:16-18", "ps 23", a book by itself, the next chapter and a
     chapter that is not there; words are found and Enter goes to the verse; a Bible that keeps coming cut short stops after
     three tries; one with a book missing is refused and not left on the card; Esc stops one half way.
  B, A's card and no network: it opens where A left off, and one it does not have says there is no network.
  C, a card whose Bible is cut off half way: it is not opened, not kept, and nothing crashes.
Discriminating: drop load()'s count of the books and A's short one opens; drop fetch()'s length test and the cut one is kept.
JT_ELAH_SHOTS=DIR keeps the pictures; JT_ELAH_REAL=FILE serves the real app's kjv.json as the first."""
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
W, H, SHOTS, STEP = 800, 600, os.environ.get("JT_ELAH_SHOTS"), 60000
SHAPE = [50,40,27,36,34,24,21,4,31,24,22,25,29,36,10,13,10,42,150,31,12,8,66,52,5,48,12,14,3,9,1,4,7,3,3,3,2,14,4,28,16,24,21,28,16,16,13,6,6,4,4,5,3,6,4,3,1,13,5,5,3,5,1,1,1,22]
NAMES = {0: "Genesis", 8: "1 Samuel", 18: "Psalms", 42: "John", 64: "Jude", 65: "Revelation"}
assert len(SHAPE) == 66 and sum(SHAPE) == 1189
def bible():
    out = []
    for b, n in enumerate(SHAPE):
        nm = NAMES.get(b, "Made up %s" % chr(65 + b % 26) + chr(65 + b // 26))
        out.append({"name": nm, "chapters": [["Verse %d of %s %d \u2014 it \u201cruns on\u201d for long enough to need a second line, \u00e6on after \u00e6on, on a window this wide." % (v + 1, nm, c + 1) for v in range(20 if nm == "John" else 6)] for c in range(n)]})
    out[42]["chapters"][2][15] = "For God so loved the Zebra, once."; out[0]["chapters"][0][1] = ""; out[65]["chapters"][21][5] = "The last zebra \\ of \"all\"."
    return out
whole = bible(); KJV = json.dumps(whole, ensure_ascii=False, separators=(",", ":")).encode()
FILES = {"kjv": open(os.environ["JT_ELAH_REAL"], "rb").read() if os.environ.get("JT_ELAH_REAL") else KJV, "bsb": KJV, "asv": json.dumps(whole[:65]).encode(), "nheb": KJV}
asked = []
drawn = []   # the engravings asked for
def _plate():
    if os.environ.get("JT_ELAH_PLATE"): return open(os.environ["JT_ELAH_PLATE"], "rb").read()
    import io; from PIL import Image; b = io.BytesIO(); Image.linear_gradient("L").resize((380, 480)).save(b, "JPEG"); return b.getvalue()
PLATE = _plate()
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.startswith("/api/elah/plate?id="):
            drawn.append(self.path[-3:]); self.send_response(200); self.send_header("Content-Type", "image/jpeg"); self.send_header("Content-Length", str(len(PLATE))); self.end_headers(); self.wfile.write(PLATE); return
        asked.append(self.path); m = re.fullmatch(r"/api/elah\?v=(\w+)&o=(\d+)", self.path); f = FILES.get(m[1]) if m else None; body = b""
        if f:
            o = int(m[2]); body = b"size %d\n" % len(f) + f[o:o + STEP]
            if m[1] == "bsb" and o: body = body[:-9]   # cut short, every time
            if m[1] == "nheb": time.sleep(.4)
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

tmp = scratch_dir("arm64-elah")
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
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
    def open(s, name):   # Spotlight; where its log begins
        n = len(s.out()); s.key("f1"); s.wait("spotlight open", 5, n)
        for ch in name: s.key(ch)
        s.key("ret"); return n
    def shot(s, name):
        path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)
        return Image.open(path).convert("RGB")

KEYS = {":": ("shift", "semicolon"), "-": ("minus",), " ": ("spc",)}
def say(p, words):   # typed in the box, then Enter; what the app logged
    m = len(p.out())
    for ch in words:
        k = KEYS.get(ch, (ch,)); p.cmd("send-key", keys=[{"type": "qcode", "data": q} for q in k], **{"hold-time": 40}); time.sleep(.2 if len(k) > 1 else .09)
    time.sleep(.2); p.key("ret"); return m

def with_network(card):
    p = Pi("a", card, ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"])
    try:
        if not p.up("M2 input ready", "net dhcp "): check("the desktop and its network come up", False, p.out()); return
        n = p.open("elah"); ok = p.wait("elah: none here yet", 15, n) and p.wait("M3c window elah first frame", 10, n); time.sleep(.4); p.shot("elah-shelf")
        check("Spotlight opens it, and with none on the card it fetches nothing until asked", ok and not asked, (asked, p.out()[n:]))
        p.key("ret"); ok = p.wait("elah: at 1 Samuel 17\n", 90, n); time.sleep(.5); p.shot("elah"); size = len(FILES["kjv"])
        check("Enter fetches the first in order, each piece once, and opens it at 1 Samuel 17", ok and asked == ["/api/elah?v=kjv&o=%d" % o for o in range(0, size, STEP)], (asked[-3:], p.out()[n:]))
        m = len(p.out()); p.key("ret"); ok = p.wait("elah: engraving ", 20, m); time.sleep(.6); p.shot("elah-engraving")
        check("Enter on a chapter with an engraving fetches it and shows it, and Esc brings the words back", ok and len(drawn) == 1 and "elah: no engraving" not in p.out()[m:], (drawn, p.out()[m:]))
        p.key("esc"); time.sleep(.4)
        for words, line in (("john 3:16-18", "at John 3:16-18"), ("ps 23", "at Psalms 23"), ("revelation", "at Revelation 1"), ("jude 5", "at Jude 1:5"), ("1 sam 17:4", "at 1 Samuel 17:4"), ("john 3:16", "at John 3:16")):
            m = say(p, words); check("%r goes there" % words, p.wait("elah: %s\n" % line, 5, m), p.out()[m:])
        time.sleep(.4); p.shot("elah-verse")
        m = len(p.out()); p.key("right"); check("Right is the next chapter", p.wait("elah: at John 4\n", 5, m), p.out()[m:])
        m = say(p, "john 99"); time.sleep(.8); check("a chapter that is not there goes nowhere", "elah: at" not in p.out()[m:] and "found" not in p.out()[m:], p.out()[m:]); p.shot("elah-nochapter")
        if not os.environ.get("JT_ELAH_REAL"):
            m = say(p, "zebra"); ok = p.wait("elah: found 2\n", 10, m); time.sleep(.4); p.shot("elah-find"); p.key("down"); p.key("ret")
            check("words are found whatever their capitals, and Enter on the second goes to its verse", ok and p.wait("elah: at Revelation 22:6\n", 5, m), p.out()[m:]); time.sleep(.3); p.shot("elah-last")
        else:
            m = say(p, "smooth stones"); p.wait("elah: found", 10, m); time.sleep(.4); p.shot("elah-find"); p.key("ret"); time.sleep(.4); p.shot("elah-found")
        m = say(p, "no such words"); check("words that are nowhere say so", p.wait("elah: found 0\n", 10, m), p.out()[m:]); time.sleep(.3); p.shot("elah-none")
        p.key("esc"); m = say(p, "ps 150"); p.wait("elah: at Psalms 150\n", 5, m)
        m = len(p.out()); p.key("tab"); p.key("down"); time.sleep(.3); p.key("ret"); ok = p.wait("elah: stopped", 30, m); time.sleep(.3); p.shot("elah-cut")
        check("one that keeps coming cut short stops after three tries, and is not kept", ok and p.out()[m:].count("piece failed") == 3 and "elah: kept" not in p.out()[m:], p.out()[m:])
        m = len(p.out()); p.key("down"); time.sleep(.3); p.key("ret"); ok = p.wait("elah: stopped", 60, m)
        check("one with a book missing is refused", ok and "elah: not whole" in p.out()[m:] and "elah: at" not in p.out()[m:], p.out()[m:])
        m = len(p.out()); p.key("down"); time.sleep(.3); p.key("ret"); time.sleep(1.2); p.shot("elah-getting"); p.key("esc"); ok = p.wait("elah: stopped", 10, m); k = len(asked); time.sleep(1.2)
        check("Esc stops one half way", ok and len(asked) == k and "elah: kept" not in p.out()[m:], (asked[-3:], p.out()[m:]))
        m = len(p.out()); [p.key("up") for _ in range(3)]; time.sleep(.3); p.key("ret"); ok = p.wait("elah: at Psalms 150\n", 10, m); p.key("esc")
        check("the first is still there, opened off the card with nothing fetched, and Esc closes it", ok and len(asked) == k and p.wait("M3c app elah exit 0", 5, m), p.out()[m:])
        check("nothing crashed", "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()
    got = mt(card, "mtype", "::JT/ELAH/KJV.TXT").stdout; ls = mt(card, "mdir", "-b", "::JT/ELAH").stdout.decode()
    check("the card holds the server's file byte for byte, and neither bad one", got == FILES["kjv"] and "BSB" not in ls and "ASV" not in ls and "NHEB" not in ls, (len(got), ls))

def alone(name, card, look):
    p = Pi(name, card, ["-nic", "none"])
    try:
        if not p.up("M2 input ready", "M1c fb ok"): check("the desktop comes up with no network", False, p.out()); return
        look(p, p.open("elah")); check("nothing crashed (%s)" % name, "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()
def offline(p, n):
    ok = p.wait("elah: at Psalms 150\n", 15, n); time.sleep(.4); p.shot("elah-offline")
    check("with no network it opens where it was left", ok, p.out()[n:]); m = len(p.out()); p.key("tab"); p.key("down"); time.sleep(.2); p.key("ret")
    check("and a Bible it does not have needs one", p.wait("elah: stopped", 10, m), p.out()[m:]); time.sleep(.3); p.shot("elah-nonet")
def damaged(p, n):
    check("a Bible cut off on the card is not opened", p.wait("elah: none here yet", 15, n) and "elah: not whole" in p.out()[n:] and "elah: at" not in p.out()[n:], p.out()[n:])

a, c = os.path.join(tmp, "a.img"), os.path.join(tmp, "c.img"); build_card(a, False); build_card(c, False)   # built, not copied: arm64-bugle-check.py says why
open(tmp + "/half", "wb").write(KJV[:len(KJV) // 2]); mt(c, "mmd", "::JT"); mt(c, "mmd", "::JT/ELAH")
if mt(c, "mcopy", tmp + "/half", "::JT/ELAH/KJV.TXT").returncode: print("FAIL: mtools could not write the check card"); sys.exit(1)
t = threading.Thread(target=alone, args=("c", c, damaged)); t.start(); with_network(a); t.join()
check("and not kept", b"KJV" not in mt(c, "mdir", "-b", "::JT/ELAH").stdout, mt(c, "mdir", "-b", "::JT/ELAH").stdout)
alone("b", a, offline)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Elah fetches a Bible once, reads and searches it off the card, and refuses one that is not whole")

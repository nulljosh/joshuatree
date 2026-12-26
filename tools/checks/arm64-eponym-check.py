#!/usr/bin/env python3
"""30.42.0: Eponym on the Pi (user/eponym.c), a word's meanings and where it came from, through http_get.

The feedsfix build fetches from this script's own server on the host. Two QEMUs run side by side, headless:
  A, with a network: Spotlight opens it; its window is up before the first word arrives; it opens on "word"; "ice-cream" typed
     over it asks for exactly that, letter for letter; meanings are drawn on the left and origins on the right; Down scrolls a
     long entry and Up brings it back, pixel for pixel; a word with no entry says so and draws none of the last one; a hostile
     reply (too many rows, no ends, control bytes, no "have 1") leaves it standing; an empty click does not close it, Esc does.
  B, with none: it says there is no network (-19) and Enter does not hang it.
Discriminating: drop the DEFS or FROM cap in parse() and the hostile reply crashes it or counts past 8 and 10; leave note at 0
on a failed look and the last word stays up. JT_EPONYM_SHOTS=DIR keeps the pictures."""
import json, os, re, shutil, socket, subprocess, sys, threading, time
import http.server
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
if subprocess.run(["make", "-s", "-C", arch, "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make feedsfixtest` does not build"); sys.exit(1)
W, H, SHOTS = 800, 600, os.environ.get("JT_EPONYM_SHOTS")
WATER = "have 1\nword ice-cream\n" + "".join("d Noun|Meaning %d, a clear liquid that is present naturally as rain, and found in rivers, lakes and seas, and so on.\n" % i for i in range(3)) + "".join("d Verb|Meaning %d, to wet or supply with water; to moisten; to overflow with water; to irrigate the fields.\n" % i for i in range(3)) + \
        "o Middle English|water|inherited\no Old English|waeter|inherited\no Proto-West Germanic|*watar|inherited\no Proto-Germanic|*wator|inherited\no Proto-Indo-European|*wodr|inherited\n"
PAGES = {"word": "have 1\nword word\nd Noun|The smallest unit of language.\no Old English|word|inherited\n", "ice-cream": WATER, "zzz": "have 0\n",
         "flood": "have 1\nword flood\n" + "d Noun|x\n" * 60 + "o Latin|y|derived\n" * 60 + "d no end", "junk": "have 1\nword " + "\x01\xff" * 900, "liar": "<html>d Noun|x\n"}
asked = []
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        asked.append(self.path); body = PAGES.get(self.path.partition("?w=")[2], "").encode("latin-1")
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

tmp = scratch_dir("arm64-eponym")
class Pi:
    def __init__(s, name, nic):
        s.log, sock = tmp + "/" + name, tmp + "/" + name + ".q"
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", *nic, "-global", "virtio-mmio.force-legacy=false",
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

def with_network():
    p = Pi("a", ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"])
    try:
        if not p.up("M2 input ready", "net dhcp "): check("the desktop and its network come up", False, p.out()); return
        n = p.open("eponym")
        ok = p.wait("M3c window eponym first frame", 10, n) and p.wait("eponym: origins 1", 15, n); t = p.out()[n:]
        check("Spotlight opens it, its window first, then the word it opens on", ok and t.index("first frame") < t.index("eponym: fetch") and asked == ["/api/eponym?w=word"], (asked, t))
        w = re.search(r"M3c window eponym (\d+)x(\d+) at (\d+),(\d+)", p.out()[n:]); ww, wh, wx, wy = (int(v) for v in w.groups()) if w else (1, 1, 0, 0)
        box = (wx, wy, wx + ww, wy + wh); time.sleep(.3); p.shot("eponym-word")
        def look(word, line):
            m = len(p.out())
            for ch in word: p.key("minus" if ch == "-" else ch)
            p.key("ret"); ok = p.wait("eponym: origins", 15, m); time.sleep(.5); return ok and line in p.out()[m:]
        got = look("ice-cream", "eponym: meanings 6\neponym: origins 5\n"); im = p.shot("eponym").crop(box)
        blue = [x for x in range(ww) for y in range(50, wh - 40) if im.getpixel((x, y)) == (0x00, 0x62, 0xCC)]
        check("a typed word is asked for letter for letter, its six meanings and five origins come", got and asked[-1] == "/api/eponym?w=ice-cream", (asked, p.out()[-300:]))
        check("the origins are drawn on the right", len(blue) > 40 and min(blue) > ww // 2, (len(blue), min(blue or [0]), ww))
        p.key("down"); p.key("down"); time.sleep(.4); down = p.shot("eponym-down").crop(box); p.key("up"); p.key("up"); time.sleep(.4); up = p.shot("eponym-up").crop(box)
        check("Down scrolls the meanings and Up brings them back", down.tobytes() != im.tobytes() and up.tobytes() == im.tobytes())
        got = look("zzz", "eponym: meanings 0\neponym: origins 0\n"); im = p.shot("eponym-none").crop(box)
        check("a word with no entry says so and shows nothing of the last one", got and all(im.getpixel((x, y)) == (0xFA, 0xF8, 0xF6) for x in range(20, ww - 20, 3) for y in range(90, wh - 40, 3)))
        check("a flood of rows stops at eight meanings and ten origins", look("flood", "eponym: meanings 8\neponym: origins 10\n"), p.out()[-300:]); p.shot("eponym-flood")
        check("control bytes with no line end are no word", look("junk", "eponym: meanings 0\n"), p.out()[-300:])
        check("a reply that is not ours is no word", look("liar", "eponym: meanings 0\n"), p.out()[-300:])
        p.click(wx + ww - 12, wy + wh - 60); open_yet = "eponym: closed" not in p.out()[n:]; p.key("esc")
        check("an empty click leaves it open and Esc closes it", open_yet and p.wait("M3c app eponym exit 0", 5, n), p.out()[-300:])
        check("nothing crashed", "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()

def without():
    p = Pi("b", ["-nic", "none"])
    try:
        if not p.up("M2 input ready", "M1c fb ok"): check("the desktop comes up with no network", False, p.out()); return
        n = p.open("eponym"); ok = p.wait("eponym: fetch -19", 10, n); time.sleep(.3); p.shot("eponym-offline"); m = len(p.out()); p.key("ret")
        again = p.wait("eponym: fetch -19", 5, m); p.key("esc")
        check("with no network it says so, twice if asked twice, and closes", ok and again and p.wait("M3c app eponym exit 0", 5, n), p.out()[n:])
    finally: p.q.kill(); p.q.wait()

b = threading.Thread(target=without); b.start(); with_network(); b.join()
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Eponym looks a word up on the Pi, shows its meanings and where it came from, and says when it cannot")

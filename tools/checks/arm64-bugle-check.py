#!/usr/bin/env python3
"""30.46.0: Bugle on the Pi (user/bugle.c), the news in one list, through http_get.

The feedsfix build fetches from this script's own server on the host. Headless QEMUs, each on a card of its own:
  A, a network and an empty card: Spotlight opens it, window first, then one fetch; the list comes and is kept on the card byte for
     byte; Enter reads the first story, Right the next; Tab goes to Blindspots and shows only those; typed words find a story by a
     headline another newsroom gave it, and Esc brings the list back; the coverage bar has its three colours.
  B, A's card and no network: the last news is there, and it says so.
  C, a card with a broken file and a server with hostile rows (no ends, too many, forged counts, control bytes): only whole rows
     count, 60 at most, 6 others a story, and nothing crashes; then D, one that is not ours leaves the kept news alone.
Discriminating: drop parse()'s ng cap, or its length for a newsroom, and C crashes; keep the reply before parsing and D's junk is on the card.
JT_BUGLE_SHOTS=DIR keeps the pictures; JT_BUGLE_REAL=FILE serves a real answer to A."""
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
W, H, SHOTS, REAL = 800, 600, os.environ.get("JT_BUGLE_SHOTS"), os.environ.get("JT_BUGLE_REAL")
AT = int(re.search(r'^FEEDS_UTC\s*\??=\s*(\d+)', open(os.path.join(arch, "Makefile")).read(), re.M)[1]) - 200   # the build's fixed clock, and an answer 200 seconds old
NEWS = ("have 1\nat %d\n" % AT + "t 3|1|1|1|%d|BBC|Ferry sinks off Harbour Island, crew rescued|All twelve are safe. " % (AT - 3600) + "The sea was calm by the morning and the boats came home. " * 12 + "\na NPR|Zebra crew saved\na Fox News|Ferry sinks\n"
        "t 2|2|0|0|%d|NPR|Only one side has this|Words.\n" % (AT - 7300) + "".join("s 1|0|0|0|%d|Wired|Story number %d of the day|Text %d.\n" % (AT - 9000 - i, i, i) for i in range(20))).encode()
FLOOD = ("have 1\nat %d\n" % AT + "s 1|2|3\ns x|0|0|0|1|A|b|c\ns 99999999999|0|0|0|1|A|b|c\ns 1|0|0|0|1||no newsroom|c\ns 9|9|0|0|9|" + "y" * 20000 + "|endless newsroom|t\na early|bird\n" + "s 9|999|0|999|5|N|h\x01\xff|t\n" * 90 + "a o|p\n" * 40 + "s 1|0|0|0|1|cut").encode("latin-1")
FLOOD2 = FLOOD.replace(b"s 9|999", b"a x|y\n" * 9 + b"s 9|999", 3)
answer = [open(REAL, "rb").read() if REAL else NEWS]; asked = []
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        mine = self.path == "/api/bugle"
        if mine: asked.append(self.path)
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
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-1500:]), flush=True)
    if not ok: fails.append(name)

tmp = scratch_dir("arm64-bugle")
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card): return mt(card, "mtype", "::JT/BUGLE.TXT").stdout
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

NET = ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"]
def run(name, card, nic, look):
    p = Pi(name, card, nic)
    try:
        if not p.up("M2 input ready", "net dhcp " if nic is NET else "M1c fb ok"): check("the desktop comes up (%s)" % name, False, p.out()); return
        look(p, p.open("bugle")); p.key("esc"); p.key("esc"); check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app bugle exit 0", 8) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()

def news(p, n):
    ok = p.wait("M3c window bugle first frame", 15, n) and p.wait("bugle: stories ", 20, n); t = p.out()[n:]; time.sleep(.4); im = p.shot("bugle")
    check("its window comes first, then the news, asked for once", ok and t.index("first frame") < t.index("bugle: fetch") and len(asked) == 1, (asked, t))
    if REAL:
        p.key("ret"); time.sleep(.5); p.shot("bugle-story"); p.key("esc"); p.key("tab"); time.sleep(.4); p.shot("bugle-blind"); [p.key("tab") for _ in range(4)]; return
    seen = {im.getpixel((x, y)) for x in range(W) for y in range(60, 500)}
    check("22 stories, and the bar shows left, center and right", "bugle: stories 22\n" in t and {(0, 0x64, 0xD0), (0x8A, 0x87, 0x82), (0xC6, 0x28, 0x28)} <= seen, t[-300:])
    check("it works out how far this Pi's wall clock is from UTC", "bugle: zone %d\n" % 25200 in t, t[-300:])
    m = len(p.out()); p.key("ret"); ok = p.wait("bugle: reads Ferry sinks off Harbour Island, crew rescued\n", 5, m); time.sleep(.4); a = p.shot("bugle-story"); p.key("down"); p.key("down"); time.sleep(.4); b = p.shot("bugle-down"); p.key("up"); p.key("up"); time.sleep(.4); c = p.shot("bugle-up")
    check("Enter reads it, and a long one scrolls down and back", ok and a.tobytes() != b.tobytes() and a.tobytes() == c.tobytes(), p.out()[m:])
    m = len(p.out()); p.key("right"); check("Right is the next story", p.wait("bugle: reads Only one side has this\n", 5, m), p.out()[m:])
    p.key("esc"); m = len(p.out()); p.key("tab"); ok = p.wait("bugle: list 1\n", 5, m); time.sleep(.3); p.shot("bugle-blind"); p.key("ret")
    check("Tab is Blindspots, with the one only a side has", ok and p.wait("bugle: reads Only one side has this\n", 5, m), p.out()[m:])
    p.key("esc"); m = len(p.out()); [p.key("tab") for _ in range(4)]; ok = p.wait("bugle: list 22\n", 5, m); m = len(p.out())
    for ch in "zebra": p.key(ch)
    p.wait("bugle: list 1\n", 5, m); time.sleep(.3); p.shot("bugle-find"); p.key("ret")
    check("typed words find a story by what another newsroom called it", ok and p.wait("bugle: reads Ferry sinks off", 5, m), p.out()[m:]); p.key("esc"); p.key("esc"); time.sleep(.3); p.shot("bugle-back")
    check("Esc brings the list back and does not close it", "bugle: closed" not in p.out()[n:])
def last(p, n):
    ok = p.wait("bugle: kept ", 15, n) and p.wait("bugle: fetch -19\n", 15, n); time.sleep(.4); p.shot("bugle-offline"); m = len(p.out()); p.key("ret")
    check("with no network the last news is there to read", ok and p.wait("bugle: reads ", 5, m), p.out()[n:])
def hostile(p, n):
    ok = p.wait("bugle: stories ", 20, n); time.sleep(.4); now = kept(c)
    check("the news takes the broken file's place on the card", now == FLOOD2 and "bugle: saved %d\n" % len(FLOOD2) in p.out(), "%d bytes on the card\n%s\n%s" % (len(now), mt(c, "mdir", "-a", "::JT").stdout.decode("latin-1"), "\n".join(l for l in p.out().split("\n") if "sd " in l or "fat" in l or "bugle" in l or "svc 40" in l))); p.shot("bugle-flood"); m = len(p.out()); p.key("ret"); time.sleep(.4); p.shot("bugle-flood-story")
    check("a broken file is no news, and of a flood only sixty whole rows count", ok and "bugle: kept" not in p.out()[n:] and "bugle: stories 60\n" in p.out()[n:], p.out()[n:]); p.key("esc")
def liar(p, n):
    ok = p.wait("bugle: kept 60\n", 15, n) and p.wait("bugle: fetch 2", 20, n); time.sleep(.5); p.shot("bugle-liar")
    check("a reply that is not ours is not news", ok and "bugle: stories" not in p.out()[n:], p.out()[n:])

a, c = os.path.join(tmp, "a.img"), os.path.join(tmp, "c.img"); 
for card in (a, c): build_card(card, False); mt(card, "mmd", "::JT")   # each built, not copied: on Linux a copy of a 4 GB sparse card writes all 4 GB, and the disk then stalls past virtio.c's 2 s (2026-12-26)
open(tmp + "/bad", "wb").write(b"have 1\nat 12x\n" + b"\xff" * 3000)
if mt(c, "mcopy", tmp + "/bad", "::JT/BUGLE.TXT").returncode: print("FAIL: mtools could not write the check card"); sys.exit(1)
run("a", a, NET, news); check("the card holds the answer byte for byte", kept(a) == answer[0], len(kept(a)))
if not REAL:
    t = threading.Thread(target=run, args=("b", a, ["-nic", "none"], last)); t.start()
    answer[0] = FLOOD2; run("c", c, NET, hostile); t.join(); was = kept(c)
    answer[0] = b"<html>s 1|0|0|0|1|A|b|c\n"; run("d", c, NET, liar); check("and what was kept stays", was == FLOOD2 and kept(c) == was, len(kept(c)))
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Bugle reads the news on the Pi, keeps the last of it, and takes only whole rows")

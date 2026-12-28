#!/usr/bin/env python3
"""30.41.0: our own apps on the Pi, and the network call they wait on (JT_SYS_HTTP_GET, arch/arm64/app_net.h).

Epiphany, Scrounger, Patois, Kernel, Melete, Fieldbook, Airwell, Portfolio and Contacts were in the PC build only. The feedsfix
build fetches from this script's own server on the host. Two QEMUs run side by side, headless:
  A, with a network:
  - each app opens from Spotlight by the name it shows, draws, and closes on Esc with exit 0; the five that fetch show the
    server's rows ("live"), not their samples;
  - the server holds Epiphany's first reply for 4 s: Spotlight opens and closes meanwhile, so the desktop never waits on a fetch;
  - Epiphany's red dot is clicked while a reply is held: it ends, and the next app gets its own reply, not Epiphany's;
  - a click on an empty part of Scrounger's window leaves it open; its p key tries paths and buffers the call must refuse, and
    none of them reaches the server; a reply of 500 comes back as -500.
  B, with none: Epiphany is told -19 at once and shows its samples; Airwell's clock counts though the Pi's never was set.
Discriminating: answer -ENOSYS for 387 in main.c and no app is ever live; wait inside app_http instead of parking and Spotlight
opens only after the reply. JT_OURAPPS_SHOTS=DIR keeps a picture of each app."""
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
W, H, SHOTS = 800, 600, os.environ.get("JT_OURAPPS_SHOTS")
QUOTES = "".join("%s %d %d\n" % (s, 20000 + i * 100, 19900) for i, s in enumerate("AAPL MSFT GOOGL AMZN TSLA NVDA META NFLX AMD DIS".split()))
PAGES = {
    "/api/quotes": QUOTES, "/api/mood": "have 1\nmood 71\n", "/api/quakes": "have 1\nnear Testville\nq 45 120 33 A fixture place\n", "/api/wxalerts": "have 1\nnear Testville\nsrc ec\nw 3 A fixture warning\n",
    "/api/trend": "have 1\nspy 74023 73704\nside SSO\nsince 9 1\nsso 6379 6287\nbil 9132 9128\nc 76399 76964 77483\nm 73000 73100 73200\n",
    "/api/deals": "Testville\n5|$25|Delta|A fixture guitar\n4|$10|Surrey|A fixture lamp\n",
    "/api/lexly": "2\nspanish|Spanish|languages\nchess|Chess|games\n",
    "/api/books": "2\n1|438|131k+ ratings||A Fixture Book|Ann Author|What it says.\n2|400|9k+ ratings||Another One|Bo Writer|More of it.\n",
    "/api/hikko": "2\n9|General|A fixture idea|What the idea is.|How it would start.\n4|Tools|A second idea|What that one is.|How that one would.\n",
}
asked, hold, broken, release = [], set(), set(), threading.Event()
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        asked.append(self.path)
        if self.path in hold: release.wait(4)
        body = PAGES.get(self.path, "").encode(); code = 500 if self.path in broken else 200 if body else 404
        try:
            self.send_response(code); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(body)))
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

tmp = scratch_dir("arm64-ourapps")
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
        hold.add("/api/quotes")
        n = p.open("epiphany")
        ok = p.wait("M3c window epiphany first frame", 10, n)
        end = time.time() + 5
        while "/api/quotes" not in asked and time.time() < end: time.sleep(.05)
        m = len(p.out()); p.key("f1"); busy = p.wait("spotlight open", 2, m); p.key("esc"); p.wait("spotlight close", 2, m)
        early = "epiphany: fetch" not in p.out()[n:]
        check("Epiphany opens from Spotlight, and Spotlight answers while the server still holds its reply", ok and busy and early, p.out()[n:])
        hold.clear(); release.set()
        p.wait("epiphany: warnings 1 near Testville", 20, n)
        t = p.out()[n:]
        check("its prices, trend, mood, earthquakes and warnings all come", "epiphany: fetch %d\n" % len(QUOTES) in t and "epiphany: live 1" in t and
              all("epiphany: %s fetch " % w in t for w in ("trend", "mood")) and "epiphany: quakes 1 near" in t and "epiphany: warnings 1 near" in t and "fetch -" not in t, t)
        w = re.search(r"M3c window epiphany (\d+)x(\d+) at (\d+),(\d+)", t); ww, wh, wx, wy = (int(v) for v in w.groups()) if w else (0, 0, 0, 0)
        time.sleep(.5); im = p.shot("epiphany"); above = {im.getpixel((x, wy + wh - 56 - d)) for x in range(wx + 30, wx + 200) for d in (1, 2)}
        check("nothing in the watchlist runs into the command bar", above == {(0xFA, 0xF8, 0xF6)}, above)
        p.key("4"); time.sleep(.4); im = p.shot("epiphany-situation"); red = sum(im.getpixel((x, y)) == (0xB5, 0x16, 0x16) for x in range(wx + 30, wx + 44) for y in range(wy + 60, wy + wh - 60))
        check("the Situation tab shows the warning, its red mark on screen, in a window the Pi opens", red >= 100, red); p.key("esc")
        check("and Esc closes it", p.wait("M3c app epiphany exit 0", 5, n), p.out()[n:])
        # ended while its reply is held
        release.clear(); hold.add("/api/quotes"); asked.clear()
        n = p.open("epiphany"); p.wait("M3c window epiphany first frame", 10, n)
        end = time.time() + 5
        while "/api/quotes" not in asked and time.time() < end: time.sleep(.05)
        w = re.search(r"M3c window epiphany \d+x\d+ at (\d+),(\d+)", p.out()[n:])
        if w: p.click(int(w[1]) - 8 + 24, int(w[2]) - 32 + 16)
        ended = bool(w) and p.wait("M3c app epiphany ", 3, n) and p.wait(", ran ", 3, n)
        n = p.open("kernel"); p.wait("M3c window kernel first frame", 10, n); hold.clear(); release.set()
        check("its red dot ends it mid-fetch, and the next app gets its own reply", ended and p.wait("bookrank: live 2", 15, n), p.out()[n - 600:])
        p.shot("kernel"); p.key("esc"); p.wait("M3c app kernel exit 0", 5, n)
        for name, live in (("scrounger", "curbfind: live 2"), ("patois", "tonchi: courses 2"), ("melete", "hikko: live 2")):
            n = p.open(name)
            ok = p.wait("M3c window %s first frame" % name, 10, n) and p.wait(live, 15, n)
            time.sleep(.3); p.shot(name)
            if name == "scrounger":
                w = re.search(r"M3c window scrounger (\d+)x(\d+) at (\d+),(\d+)", p.out()[n:]).groups(); w = [int(v) for v in w]
                p.click(w[2] + w[0] - 12, w[3] + w[1] - 12); time.sleep(.3)
                check("a click on an empty part of Scrounger leaves it open", "curbfind: closed" not in p.out()[n:], p.out()[n:])
                asked.clear(); p.key("p"); p.wait("curbfind: probe untouched", 10, n); t = p.out()[n:]
                want = {"relative": -22, "crlf": -22, "space": -22, "empty": -22, "long": -22, "kbuf": -14, "nullbuf": -14, "kpath": -14, "untouched": 1}
                got = {k: int(v) for k, v in re.findall(r"curbfind: probe (\w+) (-?\d+)", t)}
                check("bad paths and buffers are refused before the network", got == want and not asked, (got, asked))
            p.key("esc")
            check("%s opens, shows the server's rows and closes" % name.capitalize(), ok and p.wait("M3c app %s exit 0" % name, 5, n), p.out()[n:])
        broken.add("/api/deals"); n = p.open("scrounger")
        check("a server error comes back as its number, and the samples stay", p.wait("curbfind: fetch -500", 15, n) and p.wait("curbfind: samples", 3, n), p.out()[n:]); p.key("esc")
        p.wait("M3c app scrounger exit 0", 5, n)
        for name, line in (("fieldbook", "fieldbook: ring-3 window"), ("portfolio", "portfolio: ring-3 window"), ("contacts", "contacts: loaded")):
            n = p.open(name); ok = p.wait(line, 10, n) and p.wait("M3c window %s first frame" % name, 10, n)
            p.key("down"); time.sleep(.3); p.shot(name); p.key("esc")
            check("%s opens and closes" % name.capitalize(), ok and p.wait("M3c app %s exit 0" % name, 5, n), p.out()[n:])
        check("nothing crashed", "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()

def without():
    p = Pi("b", ["-nic", "none"])
    try:
        if not p.up("M2 input ready", "M1c fb ok"): check("the desktop comes up with no network", False, p.out()); return
        n = p.open("epiphany")
        check("with no network Epiphany is told so at once and keeps its samples", p.wait("epiphany: fetch -19", 10, n) and p.wait("epiphany: offline 0", 3, n), p.out()[n:])
        p.key("esc"); p.wait("M3c app epiphany exit 0", 5, n)
        n = p.open("airwell"); ok = p.wait("M3c window airwell first frame", 10, n); time.sleep(.3); p.key("g"); guided = p.wait("windgate: guided Body scan", 5, n); p.key("spc")   # the sitting's line draws on the Pi too
        begun = p.wait("windgate: running at", 5, n); t0 = time.time()
        turned = p.wait("phase hold", 9, n) or p.wait("round 0 at 4000", 1, n); took = time.time() - t0
        time.sleep(.3); p.shot("airwell"); p.key("esc")
        check("Airwell opens, breathes on time with no clock set, and closes (%.1f s)" % took, ok and begun and turned and guided and 3 < took < 7 and p.wait("M3c app airwell exit 0", 5, n), p.out()[n:])
        check("nothing crashed with no network", "KERNEL CRASH" not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()

b = threading.Thread(target=without); b.start(); with_network(); b.join()
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: nine of our apps run on the Pi, the five that fetch are live, and the desktop never waits on one")

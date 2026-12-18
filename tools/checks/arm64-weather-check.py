#!/usr/bin/env python3
"""ARM64 Weather: the dock tile and Spotlight open user/weather_pi.c in a window at EL0, and it draws the city, the
temperature large, a condition glyph, high and low and a row of five day cards (headless QEMU, own private scratch).

7.6.0: no sample data. Opening Weather makes the kernel fetch the reading (arch/arm64/feeds.c) and serve WEATHER.TXT
from RAM. Here the feedsfix build fetches it from this script's own server on the host (a fixture, test only) through
QEMU's user network, on the virt machine with ramfb and virtio keyboard and tablet. Through QMP it:
  - clicks the Weather tile (slot 8): the kernel says "weather: live reading fetched", the scheduler starts weather
    ("M3c app weather starts"), its window opens, and it says "weather: 1 saved, days 5" and "weather: temp 18 code 0";
  - samples the framebuffer against weather_pi.c's own layout: white ink for the large temperature, the yellow sun (the
    fixture is clear), five card-coloured day cards in a row with the sky between them, and ink inside each;
  - presses Esc: "weather: closed", "M3c app weather exit 0", and the wallpaper is back where the window stood;
  - opens it again from Spotlight (F1, "weat", Enter) and closes it with its red dot.
Then the normal kernel with no network: Weather opens with no reading and says so, nothing made up.
No KERNEL CRASH, no load failure. Skips (exit 0) when clang's aarch64 target, ld.lld or qemu-system-aarch64 is missing.
Set JT_WEATHER_SHOT=path.ppm to keep the screendump of the open window.
Usage: tools/checks/arm64-weather-check.py   (from the repo root)
"""
import json, os, re, shutil, socket, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
if subprocess.run(["make", "-s", "-C", arch, "kernel8.elf", "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make kernel8.elf feedsfixtest` does not build"); sys.exit(1)
import http.server, threading
FIXTURE = b"city Testville\nhave 1\ntemp 18\ncode 0\nd 0 0 21 12\nd 1 2 19 11\nd 2 3 17 10\nd 3 61 15 9\nd 4 71 3 -2\n"   # test data only
PARIS = FIXTURE.replace(b"city Testville", b"city Paris").replace(b"temp 18\ncode 0", b"temp 9\ncode 61")   # 26.24.0: what ?city=paris answers
gets = []
class Fixture(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        gets.append(self.path); body = PARIS if self.path.endswith("?city=paris") else FIXTURE
        self.send_response(200); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
try: server = http.server.HTTPServer(("127.0.0.1", 18471), Fixture)
except OSError: print("FAIL: port 18471 is taken"); sys.exit(1)
threading.Thread(target=server.serve_forever, daemon=True).start()
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-400:]))
    if not ok: fails.append(name)

W, H = 800, 600
icon = max(16, min(H * 7 // 100, (min(740, W - 40) - 2 * 10 - 15 * 6) // 16))
dock_x0, dock_y0 = (W - (16 * icon + 15 * 6 + 2 * 10)) // 2, H - icon - 2 * 10 - 24
def slot_centre(slot): return dock_x0 + 10 + slot * (icon + 6) + icon // 2, dock_y0 + 10 + icon // 2
BG, CARD, ACCENT, RED = (0x3d, 0x7f, 0xd6), (0x56, 0x8f, 0xdd), (0xff, 0xc9, 0x3c), (0xff, 0x5f, 0x57)   # 13.21.0: sky, card, sun

tmp = scratch_dir("arm64-weather")
log, sock = tmp + "/uart", tmp + "/qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                      "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                      "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb",
                      "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
                      "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock,
                      "-kernel", os.path.join(arch, "feedsfix-kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def uart(): return open(log, errors="replace").read() if os.path.exists(log) else ""
def wait_for(text, secs=6.0, after=0):
    end = time.time() + secs
    while time.time() < end:
        if text in uart()[after:]: return True
        time.sleep(0.05)
    return False
try:
    if not (wait_for("M2 input ready", 40) and wait_for("net dhcp ", 30)):
        fails.append(f"the desktop did not boot, got {uart()[-600:]!r}"); raise SystemExit
    s_ = socket.socket(socket.AF_UNIX); s_.settimeout(20); s_.connect(sock); f = s_.makefile("rw"); f.readline()
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    cmd("qmp_capabilities")
    time.sleep(0.5)
    def shot(keep=None):
        path = tmp + "/shot%d.ppm" % time.monotonic_ns()
        cmd("screendump", filename=path)
        for _ in range(30):
            if os.path.exists(path) and os.path.getsize(path) >= W * H * 3: break
            time.sleep(0.1)
        if keep: shutil.copy(path, keep)
        parts = open(path, "rb").read().split(b"\n", 3)
        return int(parts[1].split()[0]), parts[3]
    def px(img, x, y): i = (y * img[0] + x) * 3; return tuple(img[1][i:i + 3])
    def region(img, x, y, w, h): return [px(img, i, j) for j in range(y, y + h) for i in range(x, x + w)]
    def key(*qcodes): cmd("send-key", keys=[{"type": "qcode", "data": k} for k in qcodes], **{"hold-time": 50}); time.sleep(0.15)
    def click(x, y):
        ax, ay = x * 32767 // (W - 1), y * 32767 // (H - 1)
        cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": ax}}, {"type": "abs", "data": {"axis": "y", "value": ay}}])
        time.sleep(0.3)
        cmd("input-send-event", events=[{"type": "btn", "data": {"down": True, "button": "left"}}])
        cmd("input-send-event", events=[{"type": "btn", "data": {"down": False, "button": "left"}}])
        time.sleep(0.3)

    base = shot()
    # ---- Weather from the dock ----
    n0 = len(uart())
    click(*slot_centre(11))
    ok = wait_for("M3c window weather first frame", 8, n0)
    out = uart()[n0:]
    check("the Weather tile starts user/weather_pi.c under the scheduler, not the old 'not on ARM yet' line",
          ok and "M3c app weather starts" in out and "not on ARM yet" not in out, out[-500:])
    check("the kernel fetched the reading and the app drew it: 5 days, 18 degrees, code 0",
          "weather: live reading fetched\n" in out and "weather: 1 saved, days 5\n" in out and "weather: temp 18 code 0\n" in out, out[-300:])
    m = re.search(r"M3c window weather (\d+)x(\d+) at (\d+),(\d+)\n", out)
    if not m: fails.append("no 'M3c window weather WxH at X,Y' line"); raise SystemExit
    vw, vh, cx0, cy0 = map(int, m.groups())
    fx, fy, fw, fh = cx0 - 8, cy0 - 32, vw + 16, vh + 40
    time.sleep(0.5)
    a = shot(os.environ.get("JT_WEATHER_SHOT"))
    check("the window wears the house frame: its red dot, inside the screen", px(a, fx + 19, fy + 16) == RED and fx + fw <= W and fy + fh <= dock_y0, (fx, fy, fw, fh))
    check("the page is the blue sky", px(a, cx0 + 4, cy0 + 4) == BG, px(a, cx0 + 4, cy0 + 4))
    ink = sum(1 for c in region(a, cx0 + 18, cy0 + 40, 110, 60) if min(c) > 0xd0)   # white on the sky
    check("the temperature is drawn large at the top left (%d ink pixels)" % ink, ink > 400, ink)
    sun = sum(1 for c in region(a, cx0 + vw - 20 - 52 - 40, cy0 + 82 - 40, 80, 80) if c == ACCENT)
    check("the clear-sky glyph is the yellow sun (%d accent pixels)" % sun, sun > 300, sun)
    pad, gap, n = 20, 10, 5
    ch = min(140, max(100, vh - 166)); cardtop = vh - 16 - ch; cw = (vw - 2 * pad - (n - 1) * gap) // n
    cards, gaps, inked = 0, 0, 0
    for i in range(n):
        x = pad + i * (cw + gap)
        if px(a, cx0 + x + 3, cy0 + cardtop + ch // 2) == CARD: cards += 1
        if i and px(a, cx0 + x - gap // 2, cy0 + cardtop + ch // 2) == BG: gaps += 1
        if sum(1 for c in region(a, cx0 + x + 6, cy0 + cardtop + 6, cw - 12, ch - 12) if c != CARD) > 120: inked += 1
    check("five day cards sit in a row with the page between them, and each has its day, glyph and temperatures",
          cards == 5 and gaps == 4 and inked == 5, (cards, gaps, inked))
    # ---- Esc closes it ----
    n = len(uart()); key("esc")
    check("Esc closes Weather and the app exits 0", wait_for("M3c app weather exit 0", 4, n) and "weather: closed\n" in uart()[n:], uart()[n:][-300:])
    time.sleep(0.5)
    b = shot()
    top = (fx, fy, fw, 100 - fy - 2)   # the window's part above the Console (which starts at y 100)
    check("the wallpaper is back pixel for pixel where the window stood above the Console", top[3] > 4 and region(b, *top) == region(base, *top) and region(a, *top) != region(base, *top))
    # ---- Spotlight opens it too, the red dot closes it ----
    n = len(uart()); key("f1"); wait_for("spotlight open", 3, n)
    for k in "weat": key(k)
    key("ret")
    check("Spotlight finds Weather and Enter opens its window", wait_for("M3c window weather first frame", 8, n), uart()[n:][-300:])
    check("15.7.1: the second open keeps the fresh reading, no second fetch (each fetch blocks the Pi for its TLS handshake)",
          "weather: reading still fresh, kept" in uart()[n:] and len(gets) == 1, (gets, uart()[n:][-300:]))
    n = len(uart()); time.sleep(0.5); click(fx + 19, fy + 16)
    check("its red dot closes it: the app exits 0", wait_for("M3c app weather exit 0", 6, n), uart()[n:][-300:])
    # ---- 15.12.0: Samantha answers from the same reading, the clock and the app list, and sends none of it (samlocal.h) ----
    KEYS = {" ": "spc", "'": "apostrophe", "?": ("shift", "slash"), "%": ("shift", "5")}
    def ask(text, want, secs=8):
        n = len(uart())
        for c in text: k = KEYS.get(c, c); key(*(k if isinstance(k, tuple) else (k,)))
        key("ret"); ok = wait_for(want, secs, n); time.sleep(0.4)
        return ok, uart()[n:]
    n = len(uart()); click(*slot_centre(13)); time.sleep(1)
    for text, want in (("sam sam whats the weather", "sam: 18 degrees and clear in Testville. High 21, low 12."),
                       ("sam what's the weather tomorrow?", "sam: Tomorrow: partly cloudy in Testville. High 19, low 11."),
                       ("sam what time is it", "sam: 4:33 PM"), ("sam what day is it", "sam: Tuesday, March 31."), ("sam what is 17% of 240", "sam: 40.8"),
                       ("echo hello", "\nhello\n"), ("sam open the calculator", "sam: OK.")):
        ok, out = ask(text, want)
        ok = ok or want in " ".join(out.split())   # a long answer wraps
        check("%r is answered on the Pi" % text, ok and "agent: step" not in out and "samantha:" not in out, out[-400:])
        if text.endswith("weather") and os.environ.get("JT_SAM_SHOT"): shot(os.environ["JT_SAM_SHOT"])
    key("esc"); time.sleep(0.5)
    ok, out = ask("sam whats the weather in paris", "sam: 9 degrees and")   # 26.24.0: a town is asked for by name, from the same place
    check("the weather somewhere else is fetched by the town's name and answered on the Pi", ok and "in Paris." in " ".join(out.split()) and gets[-1].endswith("?city=paris") and "agent: step" not in out, (gets, out[-400:]))
    ok, out = ask("sam what time is it in tokyo", "agent: step 1")
    check("the time somewhere else is still a question for the service", ok or "samantha:" in out, out[-400:])
    u = uart()
    for bad in ("KERNEL CRASH", "M3c load FAIL", "oom"):
        check("%r never printed" % bad, bad not in u)
except SystemExit:
    pass
finally:
    q.kill(); q.wait()
# ---- no network: no reading, and it says so ----
log = tmp + "/uart2"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-nic", "none",
                      "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb",
                      "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
                      "-serial", "file:" + log, "-qmp", "unix:%s2,server,nowait" % sock,
                      "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    if wait_for("M2 input ready", 40):
        s_ = socket.socket(socket.AF_UNIX); s_.settimeout(20); s_.connect(sock + "2"); f = s_.makefile("rw"); f.readline()
        cmd("qmp_capabilities")
        n = len(uart()); click(*slot_centre(11))
        ok = wait_for("M3c window weather first frame", 8, n)
        check("with no network Weather opens with no reading and says so, nothing made up",
              ok and "weather: no network, no reading\n" in uart()[n:] and "weather: 0 saved, days 0\n" in uart()[n:], uart()[n:][-300:])
        if os.environ.get("JT_WEATHER_EMPTY_SHOT"): time.sleep(0.5); shot(os.environ["JT_WEATHER_EMPTY_SHOT"])
    else: check("the no-network desktop boots", False, uart()[-300:])
finally:
    q.kill(); q.wait(); server.shutdown()
if fails:
    for msg in fails: print("FAIL: " + msg)
    sys.exit(1)
print("PASS: the Weather tile and Spotlight open the Pi Weather window: the temperature, a sun glyph and five day cards are drawn "
      "from a fetched reading, Esc and the red dot close it, and with no network it shows no reading")

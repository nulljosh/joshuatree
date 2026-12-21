#!/usr/bin/env python3
"""Four things only a 1080p screen shows (26.20.0; the other desktop checks run at 800x600).
  1. The dock's label never outlives the Launchpad. Its card reaches down into the label's rows, so a press just above a
     small dock saved half of "Apps" under the card and put it back on close (the board, 2026-12-13). The screen after is
     the screen before, and a pass over the dock leaves the open card's lower edge alone.
  2. Blackcomb opens wide enough for a page (its well over 1500 pixels), and a page's 16 px text is drawn at 24 pixels,
     the interface's own size, not 32: a box 400 CSS px wide is 600 pixels on screen. A menu in a flexbox is one row, a
     float stands at the right, and a click at the place a link is drawn follows it. Closing it gives the Terminal back
     its own window.
  3. The green dot on Vancouver Vice, whose frames are slow here, so the window grows while the game is still drawing: its
     text goes into the buffer it has, not one of the new size. It took the kernel with it on 2026-12-18 (30.17.0).
  4. Open apps with no tile (30.25.0): Vancouver Vice has one before the Trash, with its light, while it is open; Snake
     opened after it stands beside it; a click on Vice's tile brings it to the front; when both have closed the dock is
     the very pixels it was. At 800x600 there is no room for one more, so the other desktop checks never see it.
Discriminating: without dock_hover(-1) in dock_activate_go (windows.c) 1 fails; with br_zoom2 (browser_ui.h) returning
2 * s the box is 800 pixels; with app_cw for app_bw in app_text (appwin.c) 3 is a KERNEL CRASH;
without guests_tick in dock_dots_tick (crash.c) 4 fails, and with own + n left alone there the Trash is lost. Skips without clang, ld.lld or QEMU. Usage: tools/checks/arm64-1080-check.py"""
import http.server, json, os, re, shutil, socket, subprocess, sys, threading, time
from pathlib import Path
from scratch import scratch_dir
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
ROOT = Path(__file__).resolve().parents[2]; A = str(ROOT / "arch/arm64"); TMP = Path(scratch_dir("arm64-1080"))
PAGE = b"""<!DOCTYPE html><title>Wide</title><style>body{margin:0;font-family:sans-serif}nav{display:flex;gap:20px;background:#00ff00;height:40px}
.b{width:400px;height:30px;background:#ff0000}.f{float:right;width:100px;height:60px;background:#0000ff}</style>
<nav><a href=/one>One</a><a href=/two>Two</a></nav><div class=f></div><div class=b></div><p>Words beside the box."""
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        b = PAGE if self.path == "/" else b"<title>Second</title><p>second page " + self.path.encode()
        self.send_response(200); self.send_header("Content-Type", "text/html"); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def log_message(self, *a): pass
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H); port = srv.server_address[1]; threading.Thread(target=srv.serve_forever, daemon=True).start()
subprocess.run(["make", "-s", "-C", A, "clean"], check=True, capture_output=True)
if subprocess.run(["make", "-s", "-C", A, "MAINFLAGS=-DFB_BOOT_W=1920 -DFB_BOOT_H=1080 -DDOCK_PCT_BOOT=5", "kernel8.elf"], capture_output=True).returncode: print("FAIL: the 1080p build"); sys.exit(1)
log, sock = TMP / "uart", TMP / "qmp"
for p in (log, sock):
    if p.exists(): p.unlink()
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "512", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
    "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
    "-serial", "file:" + str(log), "-qmp", "unix:" + str(sock) + ",server,nowait", "-kernel", A + "/kernel8.elf"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
uart = lambda: log.read_text(errors="replace") if log.exists() else ""
fails = []; W, H_ = 1920, 1080
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-600:]), flush=True)
    if not ok: fails.append(name)
def wait(t, secs, n=0):
    t0 = time.time()
    while time.time() - t0 < secs:
        if t in uart()[n:]: return True
        time.sleep(.05)
    return False
QK = {":": ("shift", "semicolon"), "/": ("slash",), ".": ("dot",)}
try:
    if not wait("M2 input ready", 90) or not wait("net dhcp ", 30): raise SystemExit("FAIL: no boot: " + uart()[-500:])
    time.sleep(1); s = socket.socket(socket.AF_UNIX); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    cmd("qmp_capabilities")
    def key(*k): cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k], **{"hold-time": 40}); time.sleep(.1)
    def typ(t):
        for c in t: key(*QK.get(c, (c,)))
    def move(x, y): cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": x * 32767 // (W - 1)}}, {"type": "abs", "data": {"axis": "y", "value": y * 32767 // (H_ - 1)}}]); time.sleep(.4)
    def click(x, y):
        move(x, y)
        for d in (True, False): cmd("input-send-event", events=[{"type": "btn", "data": {"button": "left", "down": d}}]); time.sleep(.1)
        time.sleep(.8)
    def shot(name):
        p = TMP / (name + ".ppm"); cmd("screendump", filename=str(p)); time.sleep(.6); b = p.read_bytes().split(b"\n", 3); assert b[1] == b"1920 1080", b[1]; return b[3]
    icon = max(16, min(540 * 5 // 100, (740 - 20 - 90) // 16)); y0 = 540 - icon - 44; x0 = (960 - (16 * icon + 110)) // 2; ax = x0 + 10 + (icon + 6) + icon // 2   # gui_dock's own sums
    rows = lambda im, a, b: im[a * 2 * W * 3:b * 2 * W * 3]
    move(120, 600); base = shot("base"); n = len(uart())
    click(ax * 2, (y0 - 12) * 2); move(120, 600)
    check("a press just above the dock opens the Launchpad", "launchpad" in uart()[n:].lower(), uart()[n:][-300:])
    card = shot("card"); move((ax + 5 * (icon + 6)) * 2, (y0 + 20) * 2); move(120, 600)
    check("a pass over the dock leaves the open card's lower edge alone", rows(card, y0 - 46, y0 - 9) == rows(shot("card2"), y0 - 46, y0 - 9))
    key("esc"); time.sleep(1); a, b = rows(base, y0 - 46, y0 - 9), rows(shot("after"), y0 - 46, y0 - 9)
    left = sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3]); check("no half label is left over the dock (%d pixels)" % left, left == 0)

    key("f2"); time.sleep(1); term = shot("term")
    key("f1"); wait("spotlight open", 5); typ("blackcomb"); n = len(uart()); key("ret"); wait("browser open", 10, n); time.sleep(.5)
    key("ctrl", "l"); typ("http://10.0.2.2:%d/" % port); n = len(uart()); key("ret"); wait("browser: web page at", 15, n); time.sleep(1.5)
    m = re.search(r"browser: web page at (\d+),(\d+) (\d+)x(\d+)", uart()[n:]); check("the page is drawn", bool(m), uart()[n:][-500:])
    if m:
        bx, by, bw, bh = map(int, m.groups()); check("its well is wide (%d pixels)" % bw, bw > 1500, m.group(0))
        im = shot("page"); px = lambda x, y: im[(y * W + x) * 3:(y * W + x) * 3 + 3]
        red = [x for x in range(bx, bx + bw) if px(x, by + 75) == b"\xff\0\0"]; blue = [x for x in range(bx, bx + bw) if px(x, by + 75) == b"\0\0\xff"]
        check("400 CSS px are 600 pixels (%d)" % len(red), abs(len(red) - 600) <= 2)
        check("the float is at the right edge", len(blue) in range(148, 153) and blue[-1] >= bx + bw - 3, (blue[:1], blue[-1:], bx + bw))
        l = re.findall(r"browser: shows link \d+ at (\d+),(\d+)", uart()[n:]); check("two links on one line", len(l) >= 2 and l[0][1] == l[1][1], (l, uart()[n:][-500:]))
        if len(l) >= 2:
            n = len(uart()); click(int(l[1][0]), int(l[1][1])); check("a click where the second is drawn follows it", wait("second page /two", 10, n) or "/two" in uart()[n:], uart()[n:][-400:])
    n = len(uart()); key("esc")
    if not wait("browser closed", 3, n): key("esc"); wait("browser closed", 5, n)   # the first only let go of the address bar
    time.sleep(1); move(120, 600); back = shot("back")
    if os.environ.get("JT_1080_SHOTS"): [shutil.copy(TMP / (k + ".ppm"), os.environ["JT_1080_SHOTS"]) for k in ("term", "page", "back")]
    d = sum(1 for i in range(60 * W * 3, (y0 - 50) * 2 * W * 3, 3) if term[i:i + 3] != back[i:i + 3]); check("closing it gives the Terminal its window back (%d pixels differ)" % d, d < 4000)

    dots = lambda n: (re.findall(r"dock dots ([01]+)", uart()[n:]) or [""])[-1]
    tile = lambda i, k: ((960 - (k * icon + (k - 1) * 6 + 20)) + 20 + 2 * i * (icon + 6) + icon, (y0 + 10) * 2 + icon)   # the middle of tile i of k
    blank = shot("dock16"); n4 = len(uart())
    key("f1"); wait("spotlight open", 5); typ("vice"); n = len(uart()); key("ret")
    check("Vancouver Vice opens", wait("M3c window vice first frame", 120, n), uart()[n:][-400:]); m = re.search(r"M3c window vice \d+x\d+ at (\d+),(\d+)", uart()[n:])
    if m:
        spots = [((int(m.group(1)) + 60) * 2, (int(m.group(2)) - 16) * 2), (W // 2, 0)]   # 30.22.0: the dot takes the whole screen, a press on the top row gives it back
        for i in range(4):
            n = len(uart()); click(*spots[i & 1]); z = wait("full screen o" + "nf"[i & 1], 10, n)
            if not z or not wait("M3c window vice redrawn", 60, n): break
        check("the whole screen, twice there and back while it draws", bool(z) and i == 3 and "M3c window vice redrawn" in uart()[n:], uart()[n:][-500:])
        check("Vice has a tile before the Trash, with its light", "dock guests: Vancouver Vice\n" in uart()[n4:] and len(dots(n4)) == 17 and dots(n4)[15:] == "10", (dots(n4), uart()[n4:][-300:]))
        n = len(uart()); key("f1"); wait("spotlight open", 5); typ("snake"); key("ret")
        check("Snake's stands beside it", wait("dock guests: Vancouver Vice, Snake\n", 20, n) and wait("M3c window snake first frame", 20, n) and dots(n)[15:] == "110", (dots(n), uart()[n:][-300:]))
        sx, sy = map(int, re.findall(r"M3c window snake \d+x\d+ at (\d+),(\d+)", uart()[n:])[0]); genie = lambda n: re.search(r"app \w+ snake, genie [0-9]", uart()[n:])
        n = len(uart()); click((sx + 38) * 2, (sy - 16) * 2); time.sleep(1); n2 = len(uart()); click(*tile(16, 18)); time.sleep(1)
        check("the yellow dot puts Snake into its tile, and a click there brings it back (no frames needed: this build is short of memory for them)", bool(genie(n)) and bool(genie(n2)), "".join(l for l in uart()[n:].splitlines(1) if " svc " not in l))
        n = len(uart()); click(*tile(15, 18)); check("a click on Vice's tile brings it to the front", "M1d hover 15 Vancouver Vice" in uart()[n:] and wait("focus app", 10, n), uart()[n:][-300:])
        move(120, 600); n = len(uart()); key("esc"); check("it closes and Snake's moves up", wait("dock guests: Snake\n", 20, n), uart()[n:][-300:])
        n = len(uart()); key("esc"); check("Snake closes and none is left", wait("dock guests: none\n", 20, n), uart()[n:][-300:]); time.sleep(1.5)
        a, b = rows(blank, y0 - 46, 540), rows(shot("dock-after"), y0 - 46, 540); left = sum(1 for i in range(0, len(a), 3) if a[i:i + 3] != b[i:i + 3])
        check("the dock is the very pixels it was (%d differ)" % left, left == 0)
    check("no crash", "KERNEL CRASH" not in uart(), uart()[-400:])
finally:
    q.kill(); q.wait(); subprocess.run(["make", "-s", "-C", A, "clean"], capture_output=True)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: at 1080p no dock label outlives the Launchpad, and Blackcomb opens wide with page text at the interface's size, rows, floats and clicks in place; a game whose window grows while it draws keeps its text in its own buffer; open apps with no tile stand in the dock with their light until they close")

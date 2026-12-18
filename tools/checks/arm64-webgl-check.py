#!/usr/bin/env python3
"""26.23.0: Blackcomb keeps a page that draws in 3D running. qjs (user/qjs_pi.c) stays up at EL0 with the page's scripts, draws
its WebGL canvases in C (user/webgl.c) into its own window buffer, and JT_SYS_PAGE carries frames out and the mouse in.

Boots the virt build with four cores, a card, a keyboard, a tablet and a network card and serves tools/web/gl. Then:
  1. spin.html, one triangle turned by the clock with no library: `web: the page stays up`, the canvas is different a second
     later and the page around it is not.
  2. A drag over it reaches the page's pointer listeners: the triangle goes green and the line under it says how far.
     The wheel over it goes to the page, which asked for it.
  3. knot.html, three.js itself (r128, landing/three.min.js): it is up, turns, and a drag turns it too.
  4. 26.24.0: wait.html is spin.html with a picture the server holds back for 12 s: the triangle goes on turning while the
     network is busy, as it must while Samantha thinks (browser_tick, nettask_doing). It stood still before.
  5. Another address ends the running page (`left its page`) and draws as ever; so does closing the window.
  --shots DIR keeps the pictures. Discriminating: make user/qjs_pi.c's stay() return at once and nothing moves after the
  first picture. What the pictures hold is checked on the host against Chrome's by webgl-host-check.py. Skips (exit 0) when
  clang's aarch64 target, ld.lld, qemu-system-aarch64, mtools or PIL is missing.
"""
import http.server, json, re, shutil, socket, subprocess, sys, threading, time
from pathlib import Path

root = Path(__file__).resolve().parents[2]
arch, pages = root / "arch/arm64", root / "tools/web/gl"
sys.path.insert(0, str(root / "tools/checks"))
try:
    from PIL import Image, ImageChops
    from scratch import scratch_dir
    from sdcard import build_card
except ImportError:
    print("SKIP: PIL is not installed"); sys.exit(0)
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, mtools or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = Path(scratch_dir("webgl"))
shots = Path(sys.argv[sys.argv.index("--shots") + 1]) if "--shots" in sys.argv else tmp

slow_asked, slow_sent = threading.Event(), threading.Event()
class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path == "/slow.png": slow_asked.set(); time.sleep(12); slow_sent.set()
        p = pages / Path(self.path).name
        if not p.is_file(): p = root / "landing" / p.name   # knot.html and three.min.js are live on the site too (26.25.0): one copy, landing/
        body = b"" if self.path == "/empty.html" else b"<html><body><h1>An ordinary page</h1></body></html>" if self.path == "/plain.html" else (pages / "spin.html").read_bytes().replace(b"</p>", b'</p><img src="/slow.png" width="20" height="20">', 1) if self.path == "/wait.html" else p.read_bytes() if p.is_file() else None
        self.send_response(200 if body is not None else 404)
        body = body if body is not None else b"missing"
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
port = server.server_address[1]
threading.Thread(target=server.serve_forever, daemon=True).start()

fails = []
def check(name, ok, detail=""):
    print(flush=True, *[("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[:600])])
    if not ok: fails.append(name)

log, sock = tmp / "uart", tmp / "qmp"
q = f = s = None
try:
    if "--keep" not in sys.argv: subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
    r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=900)
    if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
    card = str(tmp / "card.img"); build_card(card, False)
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-smp", "4", "-m", "256",
                          "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb",
                          "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                          "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                          "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
                          "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % sock,
                          "-kernel", str(arch / "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    def uart(): return log.read_text(errors="replace") if log.exists() else ""
    def wait_for(text, secs, count=1):
        end = time.time() + secs
        while time.time() < end:
            if uart().count(text) >= count: return True
            if q.poll() is not None: return False
            time.sleep(0.1)
        return False
    if not wait_for("M2 input ready", 40): print("FAIL: did not boot", uart()[-600:]); sys.exit(1)
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, args=None):
        f.write(json.dumps({"execute": name, **({"arguments": args} if args else {})}) + "\n"); f.flush()
        while True:
            reply = json.loads(f.readline())
            if "error" in reply: raise SystemExit("FAIL: QMP " + repr(reply))
            if "return" in reply: return reply["return"]
    def key(*names, hold=50):
        command("send-key", {"keys": [{"type": "qcode", "data": k} for k in names], "hold-time": hold}); time.sleep(hold / 1000 + 0.1)
    QCODE = {":": ("shift", "semicolon"), "/": ("slash",), ".": ("dot",), "-": ("minus",), " ": ("spc",), "@": ("shift", "2"), "?": ("shift", "slash"), "=": ("equal",)}
    def type_text(text):
        for ch in text: key(*QCODE.get(ch, ("shift", ch.lower()) if ch.isupper() else (ch,)))
    def shot(name):
        path = tmp / (name + ".ppm"); command("screendump", {"filename": str(path)})
        return Image.open(path).convert("RGB")
    def move(x, y):
        command("input-send-event", {"events": [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 800)}},
                                                {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 600)}}]}); time.sleep(0.2)
    def button(down, b="left"): command("input-send-event", {"events": [{"type": "btn", "data": {"button": b, "down": down}}]}); time.sleep(0.2)
    def click(x, y): move(x, y); button(True); button(False)
    def drag(x, y, dx, dy):
        move(x, y); button(True)
        for i in range(1, 6): move(x + dx * i / 5, y + dy * i / 5)
        button(False)
    def go(page):
        laid = uart().count("web: laid out at "); key("ctrl", "l"); type_text("http://10.0.2.2:%d/%s" % (port, page)); key("ret")
        return laid
    def well():
        m = re.findall(r"browser: web page at (\d+),(\d+) (\d+)x(\d+)", uart())
        return tuple(map(int, m[-1])) if m else None
    command("qmp_capabilities")
    check("DHCP leased an address", wait_for("net dhcp 10.0.2.15 gw 10.0.2.2", 30), uart()[-300:])
    key("f1")
    for k in "browser": key(k)
    key("ret")
    check("Spotlight opens the Browser", wait_for("browser open", 10), uart()[-400:])
    click(150 + 68, 100 + 16)   # the zoom dot: the window fills the screen
    wait_for("window fill", 10); time.sleep(0.5)
    def differ(a, b, box): return sum(1 for p in ImageChops.difference(a.crop(box), b.crop(box)).convert("L").get_flattened_data() if p > 12)
    def color(im, box, want): return sum(1 for p in im.crop(box).get_flattened_data() if all(abs(a - b) < 14 for a, b in zip(p, want)))

    go("empty.html")   # 26.24.0: a first page with nothing in it crashed the kernel (web_go read a tree that was never made)
    check("an empty first page is only an empty page", wait_for("browser: page 0 lines", 30) and not wait_for("KERNEL CRASH", 2), uart()[-500:])
    go("spin.html")
    up = wait_for("web: the page stays up", 60); time.sleep(1.5); w = well()
    check("spin: the page stays up after its first picture", up and w is not None, uart()[-900:])
    if up and w:
        box = (w[0] + 20, w[1] + 20, w[0] + 340, w[1] + 220); under = (w[0], w[1] + 225, w[0] + w[2], w[1] + 300)
        a = shot("spin-1"); time.sleep(1.0); b = shot("spin-2"); blue = color(b, box, (0, 97, 204))
        check("spin: the triangle has turned a second later (%d px changed), and the text below has not" % differ(a, b, box), differ(a, b, box) > 500 and differ(a, b, under) == 0, (differ(a, b, box), differ(a, b, under)))
        check("spin: it is the page's blue on the page's navy", blue > 5000 and color(b, box, (15, 23, 43)) > 5000, (blue, color(b, box, (15, 23, 43))))
        drag(box[0] + 100, box[1] + 100, 80, 10)
        check("spin: a drag reached the page, 80 px across", wait_for("Dragged 80", 15), uart()[-500:])
        time.sleep(1.5); c = shot("spin-3")
        check("spin: the page's listener turned it green, and its new line of text is drawn", color(c, box, (26, 179, 77)) > 5000 and differ(b, c, under) > 100, (color(c, box, (26, 179, 77)), differ(b, c, under)))
        move(box[0] + 100, box[1] + 100); button(True, "wheel-down"); button(False, "wheel-down")
        check("spin: the wheel over it is the page's", wait_for("Wheel 1", 15), uart()[-300:])
    ended = uart().count("left its page"); go("knot.html")
    check("leaving: the next address ends the page that was running", wait_for("left its page", 30, count=ended + 1), uart()[-500:])
    ups = uart().count("web: the page stays up")
    up = wait_for("web: the page stays up", 120, count=max(2, ups)); time.sleep(4.0); w = well()
    check("knot: three.js is up", up and w is not None, uart()[-900:])
    if up and w:
        box = (w[0], w[1], w[0] + w[2], w[1] + w[3] - 2)
        a = shot("knot-1"); time.sleep(3.0); b = shot("knot-2")
        check("knot: it turns (%d px changed)" % differ(a, b, box), differ(a, b, box) > 2000, differ(a, b, box))
        drag(box[0] + w[2] // 2, box[1] + w[3] // 2, 120, 40)
        check("knot: a drag reached three.js's page", wait_for("knot dragged", 30), uart()[-500:])
        time.sleep(2); shot("knot-3")
    ups = uart().count("web: the page stays up"); go("wait.html")
    if wait_for("web: the page stays up", 60, count=ups + 1) and slow_asked.wait(20):
        time.sleep(1.5); w = well(); box = (w[0] + 20, w[1] + 20, w[0] + 340, w[1] + 220)
        a = shot("wait-1"); time.sleep(1.0); b = shot("wait-2")
        check("wait: the triangle turns while a picture is still on its way", differ(a, b, box) > 500 and not slow_sent.is_set(), (differ(a, b, box), slow_sent.is_set()))
    else: check("wait: the page came up and asked for its picture", False, uart()[-500:])
    ended = uart().count("left its page"); laid = go("plain.html")
    check("leaving: an ordinary page after it draws as ever", wait_for("left its page", 30, count=ended + 1) and wait_for("web: laid out at ", 30, count=laid + 1), uart()[-500:])
    print("  " + "; ".join(l for l in uart().splitlines() if "50 frames" in l))
finally:
    for c in (f, s):
        try: c and c.close()
        except Exception: pass
    if q:
        q.kill(); q.wait()
    server.shutdown()
    if "--shots" in sys.argv:
        shots.mkdir(parents=True, exist_ok=True); (shots / "uart.txt").write_text(log.read_text(errors="replace") if log.exists() else "")
        for p in tmp.glob("*.ppm"): Image.open(p).save(shots / (p.stem + ".png"))
if fails: print("FAIL: %d of the live 3D checks failed: %s" % (len(fails), "; ".join(fails))); sys.exit(1)
print("PASS: a page that draws in 3D goes on running in Blackcomb: its canvas moves, the mouse and the wheel reach it, three.js runs, and leaving the page ends it")

#!/usr/bin/env python3
"""Inline images in Blackcomb (6.14.0): a page's PNG and JPEG are fetched, decoded, scaled to fit and drawn in place.

A stub server on the host serves a page with a line of text, a 120x80 PNG (red, a blue band across its middle), an
800x600 baseline JPEG (green) and an image that is not there. Spotlight opens Blackcomb, Alt+R turns on Reader (the text view; 26.0.0 draws pages with the engine) and the address bar loads it:
  - the UART says "browser: image 1 120x80", "browser: image 2 400x300" (scaled down to fit, aspect kept) and
    "browser: image 3 failed";
  - the window logs where it drew each image, and a screendump there shows red with the blue band 40 px down, and green;
  - a progressive JPEG (6.46.0, 200x150) loads as "browser: image 4 200x150";
  - the server saw all four image requests after the page;
  - a second page with a WebP and seventy small PNGs, each written twice, loads the first 64 pictures (26.26.0; sixteen from
    6.86.0), never asks for the 65th, and asks for none twice.
  - a 1920 x 1080 WebP, our own landing page's, loads (28.1.0: it is shrunk as it is decoded, with the reply's 6 MiB buffer given back first).
Discriminating: drop load_images() from show() in browser.c and nothing is logged or drawn; set IMG_MAX back to 16
and the 64th image never loads.
Skips (exit 0) when clang's aarch64 target, ld.lld, qemu-system-aarch64 or PIL is missing.
Usage: tools/checks/arm64-images-check.py   (from the repo root)
"""
import http.server, io, json, re, shutil, socket, subprocess, sys, threading, time
from pathlib import Path

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
sys.path.insert(0, str(Path(__file__).resolve().parent))
try:
    from PIL import Image, ImageDraw
    from scratch import scratch_dir
except ImportError:
    print("SKIP: PIL is not installed"); sys.exit(0)
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-images"))

png = Image.new("RGB", (120, 80), (220, 30, 30))
png.paste((30, 60, 220), (0, 36, 120, 44))
b = io.BytesIO(); png.save(b, "PNG"); PNG = b.getvalue()
b = io.BytesIO(); Image.new("RGB", (800, 600), (40, 170, 60)).save(b, "JPEG", quality=90); JPG = b.getvalue()
b = io.BytesIO(); Image.new("RGB", (200, 150), (200, 120, 40)).save(b, "JPEG", quality=85, progressive=True); PJPG = b.getvalue()   # 6.46.0
PAGE = (b"<html><head><title>Pictures</title></head><body><p>Pictures follow.</p>"
        b"<img src=/red.png alt=red><img src='pic.jpg'><img src=\"/missing.png\"><img src=/prog.jpg><p>After the pictures.</p></body></html>")
b = io.BytesIO(); Image.new("RGB", (24, 16), (200, 200, 40)).save(b, "PNG"); DOT = b.getvalue()
MANY = b"<html><body><p>Seventy small pictures, each twice, after a big WebP.</p><img src=/leaf.webp>" + b"".join(b"<img src=/d%d.png><img src=/d%d.png>" % (k, k) for k in range(1, 71)) + b"<p>After them.</p></body></html>"
LEAF = Image.new("RGBA", (320, 320), (0, 0, 0, 0)); ImageDraw.Draw(LEAF).ellipse((20, 20, 300, 300), fill=(40, 170, 60, 255)); _b = io.BytesIO(); LEAF.save(_b, "WEBP", quality=80); LEAF = _b.getvalue()
FILES = {"/pics": (PAGE, "text/html"), "/red.png": (PNG, "image/png"), "/pic.jpg": (JPG, "image/jpeg"), "/prog.jpg": (PJPG, "image/jpeg"), "/many": (MANY, "text/html")}
FILES.update({"/d%d.png" % k: (DOT, "image/png") for k in range(1, 71)}); FILES["/leaf.webp"] = (LEAF, "image/webp")
FILES["/wide"] = (b"<html><body><p>One wide picture.</p><img src=/wide.webp></body></html>", "text/html"); FILES["/wide.webp"] = ((root / "landing/hero/desktop.webp").read_bytes(), "image/webp")   # 1920 x 1080, our own page's
seen = []
class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        seen.append(self.path)
        body, kind = FILES.get(self.path, (b"no", "text/plain"))
        self.send_response(200 if self.path in FILES else 404); self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
port = server.server_address[1]
threading.Thread(target=server.serve_forever, daemon=True).start()

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-500:]))
    if not ok: fails.append(name)

log, sock = tmp / "uart", tmp / "qmp"
q = None
try:
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
    r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=600)
    if r.returncode: print(r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                          "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb",
                          "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                          "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
                          "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % sock,
                          "-kernel", str(arch / "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    def uart(): return log.read_text(errors="replace") if log.exists() else ""
    def wait_for(text, secs, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in uart()[after:]: return True
            time.sleep(0.1)
        return False
    if not wait_for("M2 input ready", 40): raise SystemExit("FAIL: did not boot: %r" % uart()[-600:])
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, args=None):
        f.write(json.dumps({"execute": name, **({"arguments": args} if args else {})}) + "\n"); f.flush()
        while True:
            reply = json.loads(f.readline())
            if "error" in reply: raise SystemExit("FAIL: QMP " + repr(reply))
            if "return" in reply: return reply["return"]
    def key(*names):
        command("send-key", {"keys": [{"type": "qcode", "data": k} for k in names], "hold-time": 50}); time.sleep(0.15)
    QCODE = {":": ("shift", "semicolon"), "/": ("slash",), ".": ("dot",)}
    def type_text(text):
        for ch in text: key(*QCODE.get(ch, (ch,)))
    command("qmp_capabilities")
    check("DHCP leased an address", wait_for("net dhcp 10.0.2.15 gw 10.0.2.2", 30), uart()[-300:])
    key("f1"); type_text("blackcomb"); key("ret")
    check("Spotlight opens Blackcomb", wait_for("browser open", 10), uart()[-400:])
    # 26.0.0: the engine draws pages (arm64-web-check.py); this check holds the text view, Reader, which Alt+R turns on
    key("alt", "r")
    check("Alt+R turns Reader on", wait_for("browser: reader on", 10), uart()[-300:])
    n = len(uart())
    type_text("http://10.0.2.2:%d/pics" % port); key("ret")
    check("the PNG loads at its own size", wait_for("browser: image 1 120x80", 40, n), uart()[n:][-500:])
    check("the JPEG loads scaled down to fit, aspect kept", wait_for("browser: image 2 400x300", 30, n), uart()[n:][-500:])
    check("a missing image says it failed", wait_for("browser: image 3 failed", 30, n), uart()[n:][-500:])
    check("a progressive JPEG loads too (6.46.0)", wait_for("browser: image 4 200x150", 30, n), uart()[n:][-500:])
    check("the server saw the page, then each image", seen[-5:] == ["/pics", "/red.png", "/pic.jpg", "/missing.png", "/prog.jpg"], seen)
    check("the window drew both images", wait_for("browser: shows image 2 at", 10, n), uart()[n:][-500:])
    time.sleep(0.5)
    out = uart()[n:]
    at = {int(m.group(1)): (int(m.group(2)), int(m.group(3))) for m in re.finditer(r"browser: shows image (\d) at (\d+),(\d+)", out)}
    command("screendump", {"filename": str(tmp / "pics.ppm")})
    img = Image.open(tmp / "pics.ppm").convert("RGB")
    img.crop((150, 100, 650, 450)).save(tmp / "pics-window.png")
    def near(p, c, tol=40): return all(abs(p[i] - c[i]) <= tol for i in range(3))
    if 1 in at:
        x, y = at[1]
        check("image 1 is red where it was drawn, blue 40 px down", near(img.getpixel((x + 10, y + 10)), (220, 30, 30)) and near(img.getpixel((x + 10, y + 40)), (30, 60, 220)),
              (img.getpixel((x + 10, y + 10)), img.getpixel((x + 10, y + 40))))
    else: check("image 1's place was logged", False, out[-400:])
    if 2 in at:
        x, y = at[2]
        check("image 2 is green where it was drawn", near(img.getpixel((x + 20, y + 10)), (40, 170, 60)), img.getpixel((x + 20, y + 10)))
    else: check("image 2's place was logged", False, out[-400:])
    key("ctrl", "l"); n = len(uart())
    type_text("http://10.0.2.2:%d/many" % port); key("ret")
    ok = wait_for("browser: image 64 24x16", 90, n); time.sleep(1.0)
    check("a page's first 64 pictures load (26.26.0), and no more", ok and "browser: image 65" not in uart()[n:] and "/d64.png" not in seen, uart()[n:][-500:])
    check("the same picture twice is fetched once", seen.count("/d5.png") == 1, seen[-70:])
    m = re.search(r"browser: image 1 (\d+)x(\d+)", uart()[n:]); check("a WebP is decoded, and kept small enough to leave the others room", m and m[1] == m[2] and 140 < int(m[1]) <= 173, m and m[0])
    key("ctrl", "l"); n = len(uart())
    type_text("http://10.0.2.2:%d/wide" % port); key("ret")
    check("a 1920 x 1080 WebP fits in memory (28.1.0)", wait_for("browser: image 1 400x225", 60, n), uart()[n:][-500:])
finally:
    if q: q.kill(); q.wait()
    server.shutdown()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: Blackcomb fetches a page's PNG and JPEG after its text, scales them to fit, draws them in place, and says so when one is missing")

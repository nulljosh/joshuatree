#!/usr/bin/env python3
"""Film three.js in Blackcomb for the landing: landing/knot.html, opened in the Pi build (QEMU virt), one whole turn of the
knot to landing/clips/app-blackcomb.mp4, and its first frame to landing/shots/app-blackcomb.webp.

An emulated Pi is slower than the board, so the film is made frame by frame: the served copy turns the knot one step for each
turn of the wheel, and a frame is kept once its picture has settled. FRAMES steps are one full turn, so the clip loops
without a seam. The address in the bar is the page's real one: QEMU's network is laid out so that the site's own address is this
machine, where the page is served from landing/. Needs Pillow, ffmpeg and port 80.
Usage: tools/film/knot.py [FRAMES]
"""
import http.server, json, os, re, shutil, socket, subprocess, sys, threading, time
from pathlib import Path
from PIL import Image, ImageChops
root = Path(__file__).resolve().parents[2]; arch = root / "arch/arm64"
sys.path.insert(0, str(root / "tools/checks"))
from scratch import scratch_dir
from sdcard import build_card
HOST, FPS, OUT = "joshuatree.jaybulb.com", 20, (984, 462)
FRAMES = int(sys.argv[1]) if len(sys.argv) > 1 else 150
tmp = Path(scratch_dir("film-knot"))
ip = sorted(socket.gethostbyname_ex(HOST)[2])[int(os.environ.get("KNOT_IP", "0"))]; net = ip.rsplit(".", 1)[0]
html = (root / "landing/knot.html").read_text()
turn = "const t = clock.getElapsedTime(); knot.rotation.set(t * .4, spin + t * .7, 0);"
assert turn in html, "landing/knot.html turns the knot another way now"
html = html.replace(turn, "const a = step / %d * 2 * Math.PI; knot.rotation.set(.5 + .35 * Math.sin(a), a, 0);" % FRAMES).replace("let held", 'let step = 0; addEventListener("wheel", () => { step++; }); let held', 1)
asked = threading.Event()
class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        page = {"/knot.html": ("text/html", html.encode()), "/three.min.js": ("text/javascript", (root / "landing/three.min.js").read_bytes())}.get(self.path) if self.client_address[0] in ("127.0.0.1", self.connection.getsockname()[0]) else None   # this machine only, though port 80 is open to the room
        self.send_response(200 if page else 404); kind, body = page or ("text/plain", b"")
        if self.path == "/knot.html": asked.set()
        self.send_header("Content-Type", kind); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
server = http.server.HTTPServer(("", 80), Handler); threading.Thread(target=server.serve_forever, daemon=True).start()

if subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True).returncode: sys.exit("FAIL: arch/arm64 does not build")
card, log, sock = str(tmp / "card.img"), tmp / "uart", tmp / "qmp"; build_card(card, False)
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-smp", "4", "-m", "256",
                      "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb", "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                      "-netdev", f"user,id=n,net={net}.0/24,host={ip},dns={net}.3,dhcpstart={net}.15", "-device", "virtio-net-device,netdev=n",
                      "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
                      "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def uart(): return log.read_text(errors="replace") if log.exists() else ""
def wait_for(text, secs):
    end = time.time() + secs
    while time.time() < end and q.poll() is None:
        if text in uart(): return
        time.sleep(0.1)
    sys.exit(f"FAIL: no {text!r}: " + uart()[-500:])
try:
    wait_for("M2 input ready", 60); time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, **a):
        f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "error" in r: sys.exit("FAIL: QMP " + repr(r))
            if "return" in r: return
    command("qmp_capabilities")
    def key(*names): command("send-key", keys=[{"type": "qcode", "data": k} for k in names]); time.sleep(0.15)
    def move(x, y): command("input-send-event", events=[{"type": "abs", "data": {"axis": a, "value": int(v * 32767 / m)}} for a, v, m in (("x", x, 800), ("y", y, 600))]); time.sleep(0.2)
    def button(b, wait=0.1):
        for down in (True, False): command("input-send-event", events=[{"type": "btn", "data": {"button": b, "down": down}}]); time.sleep(wait)
    def shot(): command("screendump", filename=str(tmp / "f.ppm")); return Image.open(tmp / "f.ppm").convert("RGB")
    wait_for("net dhcp ", 30); key("f1")
    for k in "browser": key(k)
    key("ret"); wait_for("browser open", 15); move(150 + 68, 100 + 16); button("left"); wait_for("window fill", 10); time.sleep(0.5)
    for go in range(2):
        key("ctrl", "l")
        for ch in f"http://{HOST}/knot.html": key(*{":": ("shift", "semicolon"), "/": ("slash",), ".": ("dot",)}.get(ch, (ch,)))
        key("ret")
        if asked.wait(15): break
    else:   # the site has two addresses and the Pi took the other one: again, as that one
        if "KNOT_IP" not in os.environ: q.kill(); q.wait(); server.server_close(); os.execve(sys.executable, [sys.executable, *sys.argv], {**os.environ, "KNOT_IP": "1"})
        sys.exit("FAIL: the Pi never asked here: " + " | ".join(l for l in uart().splitlines() if not l.startswith("key "))[-900:])
    wait_for("web: the page stays up", 180); time.sleep(6)
    x, y, w, h = map(int, re.findall(r"browser: web page at (\d+),(\d+) (\d+)x(\d+)", uart())[-1])
    move(x + w - 6, y + h - 6)   # the wheel is the page's; the pointer sits low in the corner, below the crop
    top = 36; crop = (0, top, 800, top + round(800 * OUT[1] / OUT[0])); well = (x, y, x + w, min(y + h, crop[3]))
    same = lambda a, b: ImageChops.difference(a.crop(well), b.crop(well)).getbbox() is None
    def settled():
        a = shot()
        while True:
            time.sleep(0.15); b = shot()
            if same(a, b): return b
            a = b
    time.sleep(1); frames = [settled()]
    for n in range(1, FRAMES):
        button("wheel-down", 0.02); end = time.time() + 20
        while same(frames[-1], shot()):
            if time.time() > end: sys.exit("FAIL: step %d never showed" % n)
            time.sleep(0.05)
        frames.append(settled())
    button("wheel-down", 0.02); time.sleep(2); last = settled()
    print("a full turn ends where it began:", same(frames[0], last))
finally:
    q.kill(); q.wait()
frames[0].save(tmp / "whole.png"); print("whole first frame:", tmp / "whole.png")
pics = [p.crop(crop).resize(OUT, Image.LANCZOS) for p in frames]
pics[0].save(root / "landing/shots/app-blackcomb.webp", quality=88)
enc = subprocess.Popen(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "%dx%d" % OUT, "-r", str(FPS), "-i", "-", "-c:v", "libx264", "-preset", "slow", "-crf", "26",
                        "-pix_fmt", "yuv420p", "-movflags", "+faststart", "-an", str(root / "landing/clips/app-blackcomb.mp4")], stdin=subprocess.PIPE)
for p in pics: enc.stdin.write(p.tobytes())
enc.stdin.close(); sys.exit(enc.wait())

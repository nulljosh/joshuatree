#!/usr/bin/env python3
"""The book's pictures. First the system: one headless boot of the Pi's desktop at 1920x1080 (QEMU virt, the Pi's own wallpaper,
clock at 9:41 AM, a fixed weather reading), driven by the keyboard, one full PNG per scene into the folder given. Run it
again when the desktop changes, so the book never shows an old dock.

Scenes: desktop, launchpad, notes, windows (Weather and Notes), files, weather, terminal, samantha (questions the Pi
answers itself, samlocal.h), about, and pc64 (the x86-64 desktop, from its own kernel at 1024x768).
Then the pictures made from them: the cover, a wide plate for each chapter (landing/book/art) and the figures
(docs/book/shots, and landing/book/img as the page shows them).
Usage: python3 tools/gen/book-shots.py OUTDIR            (both; needs clang, ld.lld, qemu-system-aarch64, qemu-system-x86_64, Pillow)
       python3 tools/gen/book-shots.py --plates OUTDIR   (only the second half, from shots already there)
"""
import http.server, json, os, shutil, socket, subprocess, sys, tempfile, threading, time, types
from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
sys.path[:0] = [os.path.join(ROOT, "tools", d) for d in ("checks", "gen")]   # gen: bookink, when tools/film loads this file
from sdcard import build_card
from bookink import ink

ARCH, W, H = os.path.join(ROOT, "arch", "arm64"), 1920, 1080
SHOT_UTC = 1796143260   # 9:41 AM in Vancouver, 1 December 2026, as tools/gen/readme-shots.py
READING = b"city Vancouver, BC\nhave 1\ntemp 13\ncode 2\nd 2 2 15 8\nd 3 0 16 9\nd 4 3 13 7\nd 5 61 12 7\nd 6 2 14 8\nd 0 3 11 6\nd 1 61 10 5\nd 2 0 9 2\nd 3 71 4 -1\nd 4 2 7 1\n" \
          b"isday 1\nfeels 12\nwind 11\nh 9 2 12 1\nh 10 2 13 1\nh 11 0 14 1\nh 12 0 15 1\nh 13 2 15 1\nh 14 2 14 1\nh 15 3 13 1\nh 16 3 12 1\nh 17 61 11 0\nh 18 61 10 0\nh 19 3 9 0\nh 20 2 9 0\n"   # d WEEKDAY SKY HIGH LOW; 1 December 2026 is a Tuesday
KEYS = {" ": ["spc"], "'": ["apostrophe"], ".": ["dot"], ",": ["comma"], "*": ["shift", "8"], "?": ["shift", "slash"], "\n": ["ret"], "-": ["minus"], "~": ["shift", "grave_accent"], "/": ["slash"]}

class Reading(http.server.BaseHTTPRequestHandler):
    quotes = READING   # tools/film/hero.py puts the day's real ones here, for Stocks
    def do_GET(self):
        body = self.quotes if self.path.startswith("/api/stocks") else READING
        self.send_response(200); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass

def main(out, film=None, prep=None, net="", mem=512, kernel="kernel8.elf"):   # film: tools/film/shoot.py's and hero.py's scenes, played on the same desktop instead of the book's; prep(card) puts files on the card first, net is more of QEMU's network line, None for no network card at all
    os.makedirs(out, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="jt-book-shots-")
    log, sock, card = tmp + "/uart", tmp + "/qmp", tmp + "/card.img"
    build_card(card, False)
    if prep: prep(card)
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 18471), Reading)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    keep = os.environ.get("JT_KEEP")   # one film build after another, the same flags: no clean between them
    if not keep: subprocess.run(["make", "-s", "-C", ARCH, "clean"], capture_output=True)
    q = None
    try:
        # the feedsfix build with its Calendar tile on the clock's own day, so the dock and the menu bar agree
        subprocess.run(["make", "-s", "-C", ARCH, kernel, "KFLAGS=-DPARK_WALL -DSHOT_UTC=%dUL -DCAL_TEST_UTC=%dUL -DFEEDS_TEST_PORT=18471 "
                        "-DFB_BOOT_W=%d -DFB_BOOT_H=%d -DHEAP_SIZE=40UL*1024*1024" % (SHOT_UTC, SHOT_UTC, W, H)], check=True)
        q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-smp", "4", "-m", str(mem),
                              *(["-nic", "none"] if net is None else ["-netdev", "user,id=n" + net, "-device", "virtio-net-device,netdev=n"]), "-global", "virtio-mmio.force-legacy=false",
                              "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card", "-device", "ramfb",
                              "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
                              "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock,
                              "-kernel", os.path.join(ARCH, kernel)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        def uart(): return open(log, errors="replace").read() if os.path.exists(log) else ""
        def wait_for(text, secs, after=0):
            end = time.time() + secs
            while time.time() < end:
                if text in uart()[after:]: return True
                time.sleep(0.05)
            return False
        if not (wait_for("M2 input ready", 90) and (net is None or wait_for("net dhcp ", 30))): sys.exit("book-shots: the desktop did not boot\n" + uart()[-1500:])
        s = socket.socket(socket.AF_UNIX); s.settimeout(90); s.connect(sock); f = s.makefile("rw"); f.readline()
        def cmd(c, **a):
            f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
            while True:
                r = json.loads(f.readline())
                if "return" in r or "error" in r: return r
        cmd("qmp_capabilities"); time.sleep(1)
        def point(x, y):
            cmd("input-send-event", events=[{"type": "abs", "data": {"axis": a, "value": v * 32767 // (m - 1)}} for a, v, m in (("x", x, W), ("y", y, H))]); time.sleep(0.4)
        def click(x, y):
            point(x, y)
            for down in (True, False): cmd("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": "left"}}]); time.sleep(0.1)
            time.sleep(0.4); point(W - 1, H - 1)
        def drag(x, y, dx, dy):
            point(x, y); cmd("input-send-event", events=[{"type": "btn", "data": {"down": True, "button": "left"}}]); time.sleep(0.3)
            for i in range(1, 9): point(x + dx * i // 8, y + dy * i // 8)
            cmd("input-send-event", events=[{"type": "btn", "data": {"down": False, "button": "left"}}]); time.sleep(0.8)
        def centre(): drag(1384, 108, -424, 0)   # the first app's window opens at the right, 864 to 1904: to the middle, for the wide plates. The next one opens where it was left
        def keys(*k, wait=0.5): cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(wait)
        def text(t):
            for ch in t: keys(*(KEYS.get(ch) or (["shift", ch.lower()] if ch.isupper() else [ch])), wait=0.13)
        def shot(name):
            point(W - 1, H - 1); time.sleep(1.2)
            p = "%s/%s.ppm" % (tmp, name); cmd("screendump", filename=p)
            for _ in range(50):
                if os.path.exists(p) and os.path.getsize(p) >= W * H * 3: break
                time.sleep(0.1)
            Image.open(p).convert("RGB").save("%s/%s.png" % (out, name), optimize=True); print("shot", name, flush=True)
        def open_app(name):
            keys("meta_l", "spc", wait=0.8); text(name); time.sleep(0.5); keys("ret", wait=3)
        def close(): keys("meta_l", "w", wait=1.2)
        def run(line, secs=2.5): text(line + "\n"); time.sleep(secs)

        n = len(uart()); click(558, 212)   # the boot Console's red dot at 1080p
        if not wait_for("console closed", 5, n): shot("stuck"); sys.exit("book-shots: the boot Console did not close")
        if film: return film(types.SimpleNamespace(**locals()))
        shot("desktop")
        open_app("weather"); time.sleep(3); centre(); shot("weather"); close()
        keys("f2", wait=2)                       # some files for the Finder to show
        for line in ("mkdir DOCS", "mkdir MUSIC", "write ROUTE.TXT West gate, then Cottonwood.", "write BUDGET.TXT Gas 120, food 90, camp 40.",
                     "write PACKING.TXT Tent, stove, water, map."): run(line, 1.5)
        run("ls JT"); run("cat JT/PACKING.TXT"); run("cores"); shot("terminal")
        keys("f3", wait=2)                       # the second Terminal, empty
        run("sam what time is it", 4); run("sam what's the weather like", 6); run("sam what is 17*24", 4); shot("samantha"); close()
        open_app("files"); shot("files"); close()
        open_app("notes"); text("n"); time.sleep(3)   # n is New Note
        text("Packing list\nTent, two sleeping bags, a stove.\nWater for three days.\nThe map. No signal past Cottonwood.\n"); time.sleep(3)
        shot("notes")
        drag(960, 108, -376, 60); open_app("weather"); time.sleep(3); shot("windows"); close(); close()
        click(60, 26); shot("treemenu"); keys("ret", wait=2); shot("about"); keys("esc", wait=1)
        click(315 + 86, 975); time.sleep(1.5); shot("launchpad")
        if "KERNEL CRASH" in uart(): sys.exit("book-shots: the kernel crashed\n" + uart()[-1500:])
    finally:
        if q: q.kill(); q.wait()
        if os.path.exists(log): shutil.copy(log, os.path.join(out, "uart.txt"))
        server.shutdown()
        if not keep: subprocess.run(["make", "-s", "-C", ARCH, "clean"], capture_output=True)   # these objects must not outlive this: the checks read blue
        shutil.rmtree(tmp, ignore_errors=True)

def pc64(out):
    arch = os.path.join(ROOT, "arch", "x86_64")
    subprocess.run(["make", "-s", "-C", arch], check=True)
    tmp = tempfile.mkdtemp(prefix="jt-book-pc64-"); log, sock, p = tmp + "/ser", tmp + "/qmp", tmp + "/s.ppm"
    q = subprocess.Popen(["qemu-system-x86_64", "-kernel", os.path.join(arch, "kernel64.bin"), "-smp", "4", "-m", "256", "-display", "none", "-no-reboot",
                          "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        end = time.time() + 90
        while time.time() < end and not (os.path.exists(log) and "JT64 desk up" in open(log, errors="replace").read()): time.sleep(0.2)
        time.sleep(3)
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(sock); f = c.makefile("rw"); f.readline()
        for m in ({"execute": "qmp_capabilities"}, {"execute": "screendump", "arguments": {"filename": p}}): f.write(json.dumps(m) + "\n"); f.flush(); f.readline()
        time.sleep(1.5); Image.open(p).convert("RGB").save(out + "/pc64.png", optimize=True); print("shot pc64", flush=True)
    finally:
        q.kill(); q.wait(); shutil.rmtree(tmp, ignore_errors=True)

PLATE = (1520, 560)   # 19:7, book.css .plate
# scene: the crop's top left corner and its width at the plate's shape
CROPS = {"desktop": (200, 500, 1520), "launchpad": (275, 75, 1370), "files": (340, 70, 1240), "weather": (0, 70, 1920), "about": (200, 225, 1520),
         "terminal": (400, 150, 1120), "notes": (340, 70, 1240), "pc64": (0, 391, 1024)}
FIGURES = {"windows": (0, 0, 1920, 1080), "samantha": (440, 140, 1480, 600)}   # her answers, large enough to read in print
def plates(shots):
    art, fig, img = (os.path.join(ROOT, d) for d in ("landing/book/art", "docs/book/shots", "landing/book/img"))
    for d in (art, fig, img): os.makedirs(d, exist_ok=True)
    def save(im, path, **how): ink(im, path, **{"gamma": 1.4, **how}); print("made", os.path.relpath(path, ROOT), im.size)   # darker mid tones, so white labels read
    for name, (x, y, w) in CROPS.items():
        im = Image.open("%s/%s.png" % (shots, name)).convert("RGB"); h = w * PLATE[1] // PLATE[0]
        save(im.crop((x, y, x + w, y + h)).resize(PLATE, Image.LANCZOS), "%s/%s.png" % (art, name))
    dunes = Image.open(os.path.join(ROOT, "art/wallpaper/dunes.jpg")).convert("RGB")                  # 3840x2160, the tree at the right
    save(dunes.crop((1920, 900, 3840, 900 + 1920 * 7 // 19)).resize(PLATE, Image.LANCZOS), art + "/dunes.png", gamma=1)
    save(dunes.crop((2205, 0, 3840, 2160)).resize((1400, 1850), Image.LANCZOS), art + "/cover-print.png", gamma=1.9, line=(44, 92, 150))   # 7 x 9.25 in at 200 dpi
    save(Image.open(shots + "/desktop.png"), art + "/cover.png")
    save(Image.open(os.path.join(ROOT, "docs/hardware/nimbus-family.jpg")).crop((250, 80, 1500, 80 + 1250 * 7 // 19)).resize(PLATE, Image.LANCZOS), art + "/nimbus.png", gamma=1)
    for name, box in FIGURES.items():
        im = Image.open("%s/%s.png" % (shots, name)).convert("RGB").crop(box); im.save("%s/%s.png" % (fig, name), optimize=True); save(im, "%s/%s.png" % (img, name))

if __name__ == "__main__":
    if sys.argv[1] != "--plates": main(sys.argv[1]); pc64(sys.argv[1])
    plates(sys.argv[-1])

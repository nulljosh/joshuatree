#!/usr/bin/env python3
"""A page loads beside the desktop (26.19.0, arch/arm64/nettask.c). On the board a page load held the whole machine from
Enter to the last byte. Here Blackcomb opens a page whose server waits 6 seconds, and meanwhile:
  1. the pointer moves and F1 opens Spotlight, where the keys typed show; Esc closes it and Blackcomb is still loading;
  2. the page then arrives by itself, drawn, and no turn of the load held the main loop for half a second;
  3. a second address typed during a slow load stops the first: the second page shows, the first never does;
  4. Esc during a slow load closes the window at once, and a command that needs the network right after works (`browse` in
     the Terminal), so the stopped load let go of the connection.
A page with a style sheet, a script's worth of text and two pictures comes last, to run the load's own nested fetches.

Discriminating: make br_run call br_body and br_done straight away (as before) and 1 fails: nothing answers for 6 seconds.
Skips without clang, ld.lld or QEMU. Usage: tools/checks/arm64-browser-async-check.py"""
import http.server, json, os, re, shutil, socket, struct, subprocess, sys, threading, time, zlib
from pathlib import Path
from scratch import scratch_dir
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
ROOT = Path(__file__).resolve().parents[2]; TMP = Path(scratch_dir("arm64-browser-async"))
def png(w, h, c):
    raw = b"".join(b"\0" + bytes(c) * w for _ in range(h)); k = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return b"\x89PNG\r\n\x1a\n" + k(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + k(b"IDAT", zlib.compress(raw)) + k(b"IEND", b"")
PAGES = {"/slow": b"<title>Slow page</title><h1>Slow page</h1><p>It took its time.", "/never": b"<title>Never</title><h1>Never shown</h1>",
         "/quick": b"<title>Quick page</title><h1>Quick page</h1>", "/term": b"<title>Term page</title><p>terminal words",
         "/rich": b"<title>Rich</title><link rel=stylesheet href=/s.css><h1>Rich page</h1>" + b"<p>words and more words</p>" * 300 + b"<img src=/a.png><img src=/b.png>",
         "/s.css": b"h1{color:#0000ff}", "/a.png": png(40, 30, (255, 0, 0)), "/b.png": png(50, 30, (0, 160, 0))}
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path in ("/slow", "/never"): time.sleep(6)
        elif self.path in ("/s.css", "/a.png", "/b.png"): time.sleep(.4)
        b = PAGES.get(self.path, b"")
        try:
            self.send_response(200); self.send_header("Content-Type", "image/png" if self.path.endswith("png") else "text/css" if self.path.endswith("css") else "text/html")
            self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
        except OSError: pass
    def log_message(self, *a): pass
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H); port = srv.server_address[1]; threading.Thread(target=srv.serve_forever, daemon=True).start()
subprocess.run(["make", "-s", "-C", str(ROOT / "arch/arm64"), "kernel8.elf"], check=True, stderr=subprocess.DEVNULL)
log, sock = TMP / "uart", TMP / "qmp"
for p in (log, sock):
    if p.exists(): p.unlink()
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
    "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
    "-serial", "file:" + str(log), "-qmp", "unix:" + str(sock) + ",server,nowait", "-kernel", str(ROOT / "arch/arm64/kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
uart = lambda: log.read_text(errors="replace") if log.exists() else ""
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-700:]), flush=True)
    if not ok: fails.append(name)
def wait(t, secs, n=0):
    t0 = time.time()
    while time.time() - t0 < secs:
        if t in uart()[n:]: return True
        time.sleep(.05)
    return False
QK = {":": ("shift", "semicolon"), "/": ("slash",), ".": ("dot",), " ": ("spc",)}
try:
    if not wait("M2 input ready", 60) or not wait("net dhcp ", 30): raise SystemExit("FAIL: no boot: " + uart()[-500:])
    time.sleep(1); s = socket.socket(socket.AF_UNIX); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    cmd("qmp_capabilities")
    def key(*k): cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k], **{"hold-time": 40}); time.sleep(.09)
    def typ(t):
        for c in t: key(*QK.get(c, (c,)))
    def move(x, y): cmd("input-send-event", events=[{"type": "abs", "data": {"axis": a, "value": v}} for a, v in (("x", x), ("y", y))])
    def go(path): key("ctrl", "l"); typ("http://10.0.2.2:%d%s" % (port, path)); n = len(uart()); key("ret"); wait("browser: load", 5, n); return n
    key("f1"); wait("spotlight open", 5); typ("blackcomb"); key("ret"); check("Blackcomb opens", wait("browser open", 10), uart()[-300:]); time.sleep(.3)

    n = go("/slow"); time.sleep(1); m = len(uart()); t0 = time.time()
    move(9000, 9000); time.sleep(.2); move(12000, 12000)
    check("the pointer moves while the page loads", wait("mouse ", 2, m), uart()[m:][-300:])
    key("f1"); check("Spotlight opens while the page loads", wait("spotlight open", 2, m), uart()[m:][-300:])
    typ("not"); check("and takes the keys", wait("spotlight: not", 2, m), uart()[m:][-300:])
    key("esc"); check("and closes", wait("spotlight close", 2, m), uart()[m:][-300:])
    check("all of it before the page came", "browser: page" not in uart()[n:] and time.time() - t0 < 5, uart()[n:][-300:])
    check("then the page arrives by itself", wait("browser: page", 12, n) and "Slow page" in uart()[n:], uart()[n:][-500:])
    wait("nettask: done", 3, n); turns = [int(x) for x in re.findall(r"nettask: done, longest turn (\d+) ms", uart()[n:])]
    check("no turn of it held the desktop for half a second %r" % turns, turns and max(turns) < 500, turns)

    n = go("/never"); time.sleep(1); go("/quick")
    check("a second address stops the first load and shows", wait("Quick page", 4, n), uart()[n:][-500:])
    time.sleep(6); check("and the first never shows", "Never" not in uart()[n:].replace("/never", ""), uart()[n:][-500:])

    n = go("/rich"); check("a page with a sheet and pictures loads", wait("browser: image 2 50x30", 15, n) and "web: sheet 1 fetched" in uart()[n:], uart()[n:][-600:])
    time.sleep(.5); shot = TMP / "rich.ppm"; cmd("screendump", filename=str(shot)); time.sleep(.5)
    keep = os.environ.get("JT_ASYNC_SHOT")
    if keep: shutil.copy(shot, keep)
    px = shot.read_bytes().split(b"\n", 3)[3]; blue = sum(1 for i in range(0, len(px) - 2, 3) if px[i:i + 3] == b"\0\0\xff")
    check("and its heading is in the sheet's blue (%d pixels)" % blue, blue > 60, blue)

    n = go("/slow"); time.sleep(1); t0 = time.time(); key("esc"); 
    check("Esc during a load closes the window at once", wait("browser closed", 2, n), uart()[n:][-300:])
    n = len(uart()); key("f2"); wait("terminal open", 5, n); typ("browse http://10.0.2.2:%d/term" % port); key("ret")
    check("and the Terminal has the network straight after", wait("terminal words", 10, n), uart()[n:][-500:])
    check("no crash, nothing out of memory", "KERNEL CRASH" not in uart() and "out of memory" not in uart(), uart()[-500:])
finally:
    q.kill(); q.wait()
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: a page loads beside the desktop: the pointer, Spotlight and the keys answer meanwhile, a new address or Esc stops it, and the network is free after")

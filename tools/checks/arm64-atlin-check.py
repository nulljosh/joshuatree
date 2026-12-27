#!/usr/bin/env python3
"""30.55.0: Atlin on the Pi (user/atlin.c): homes to rent or buy in a city. Its server half is worker-atlin-check.mjs.

The feedsfix build fetches from this script's own server on the host. Headless QEMU: a city's homes come, one is read and saved,
another city is searched by typing, and the saved home is there after a restart with no network. A hostile reply shows nothing and
breaks nothing, and a file it cannot read is kept as ATLIN.OLD.
Discriminating: skip the save and the restart finds nothing; skip ATLIN.OLD and the broken file is lost. JT_ATLIN_SHOTS=DIR keeps the pictures."""
import http.server, json, os, shutil, socket, subprocess, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
W, H, SHOTS = 800, 600, os.environ.get("JT_ATLIN_SHOTS")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-500:]), flush=True)
    if not ok: fails.append(name)
tmp = scratch_dir("arm64-atlin")
if subprocess.run(["make", "-s", "-C", arch, "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make feedsfixtest` does not build"); sys.exit(1)
def row(price, title, i, beds=2, deal=0): return "n %d|CAD|%d|800|%d|4|condo|Craigslist|%s|Langley|%s\n" % (price, beds, deal, title, i)
GOOD = ("have 1\n" + row(1500, "Bright corner suite", "cl-1", deal=25) + row(2000, "Two bed by the park", "cl-2") + row(2500, "New build", "cl-3", deal=-25)).encode()
HOSTILE = ("have 1\n" + "n " + "9" * 40 + "|CAD|1|1|1|1|a|b|c|d|e\n" + "n 5|CAD\n" + "n -3|CAD|1|1|1|1|a|b|c|d|e\n" + "x" * 3000 + "\n" + "|" * 500 + "\n" + "n 7|CAD|1|1|1|1|a|b|" + "t" * 300 + "|d|e\n").encode() + b"\xff\x01n 1|"
answer, asked = [GOOD], []
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        mine = self.path.startswith("/api/atlin?"); body = answer[0] if mine else b""
        if mine: asked.append(self.path)
        try:
            self.send_response(200 if body else 404); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body)
        except OSError: pass
    def log_message(self, *a): pass
try: server = http.server.ThreadingHTTPServer(("127.0.0.1", 18471), Server)
except OSError: print("FAIL: port 18471 is taken"); sys.exit(1)
threading.Thread(target=server.serve_forever, daemon=True).start()

def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="ATLIN.TXT"): return mt(card, "mtype", "::JT/" + f).stdout
class Pi:
    def __init__(s, name, card, nic):
        s.log, s.sock, s.f = tmp + "/" + name, tmp + "/" + name + ".q", None
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", *nic, "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                                "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
                                "-qmp", "unix:%s,server,nowait" % s.sock, "-kernel", os.path.join(arch, "feedsfix-kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    def out(s): return open(s.log, errors="replace").read() if os.path.exists(s.log) else ""
    def wait(s, text, secs=10, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in s.out()[after:]: return True
            time.sleep(.05)
        return False
    def cmd(s, c, **a):
        s.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); s.f.flush()
        while True:
            r = json.loads(s.f.readline())
            if "return" in r or "error" in r: return r
    def key(s, k): s.cmd("send-key", keys=[{"type": "qcode", "data": k}], **{"hold-time": 40}); time.sleep(.09)
    def shot(s, name):
        path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)
NET = ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"]
def says(p, line, after, secs=15): return p.wait("atlin: " + line + "\n", secs, after)
def run(name, card, nic, look):
    p = Pi(name, card, nic)
    try:
        if not (p.wait("M2 input ready", 60) and p.wait("M1c fb ok", 60)): check("the desktop comes up (%s)" % name, False, p.out()); return
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(p.sock); p.f = c.makefile("rw"); p.f.readline(); p.cmd("qmp_capabilities"); time.sleep(.5)
        n = len(p.out()); p.key("f1"); p.wait("spotlight open", 5, n)
        for ch in "atlin": p.key(ch)
        p.key("ret"); p.wait("M3c window atlin first frame", 15, n); look(p, n)
        for _ in range(3): p.key("esc")
        check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app atlin exit 0", 8) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()
def first(p, n):
    ok = says(p, "homes 3", n, 30); time.sleep(.4); p.shot("atlin")
    check("Langley's homes to rent come", ok and asked and asked[-1] == "/api/atlin?at=49.1042,-122.6604&cc=CA&city=Langley&mode=rent", (asked, p.out()[n:]))
    m = len(p.out()); p.key("ret"); ok = says(p, "opens 0", m); time.sleep(.3); p.shot("atlin-home"); p.key("spc"); ok = ok and says(p, "saved 1", m); p.key("esc"); time.sleep(.3)
    check("one is read and saved whole, with the place", ok and kept(a) == b"atlin 1\nc Langley\nr " + row(1500, "Bright corner suite", "cl-1", deal=25).encode(), (kept(a), p.out()[m:]))
    m = len(p.out()); p.key("c")
    for ch in "kel": p.key(ch)
    time.sleep(.3); p.shot("atlin-places"); p.key("ret"); ok = says(p, "homes 3", m, 30)
    check("a typed word finds Kelowna and searches there", ok and "city=Kelowna&mode=rent" in asked[-1] and kept(a).startswith(b"atlin 1\nc Kelowna\n"), (asked[-1:], p.out()[m:]))
    m = len(p.out()); p.key("tab"); ok = says(p, "homes 3", m, 30); m2 = len(p.out()); p.key("tab"); ok = ok and says(p, "page 2", m2); time.sleep(.3); p.shot("atlin-saved")
    check("Buy asks for homes for sale, and Saved has the one kept", ok and "mode=sale" in asked[-1], (asked[-1:], p.out()[m:]))
def again(p, n):
    ok = says(p, "kept 1", n); p.shot("atlin-offline"); m = len(p.out()); p.key("tab"); p.key("tab"); ok = ok and says(p, "page 2", m); p.key("ret"); ok = ok and says(p, "opens 0", m); p.key("spc"); ok = ok and says(p, "saved 0", m); time.sleep(.3)
    check("the saved home is there with no network, and comes off", ok and kept(a) == b"atlin 1\nc Kelowna\n", (kept(a), p.out()[n:]))
def hostile(p, n):
    ok = p.wait("atlin: fetch ", 30, n); time.sleep(.5); p.shot("atlin-hostile"); p.key("ret"); p.key("spc"); time.sleep(.5)
    check("a hostile reply lists nothing and saves nothing", ok and "atlin: homes" not in p.out()[n:] and b"\nr " not in kept(c), (kept(c), p.out()[n:]))
def broken(p, n):
    ok = says(p, "could not read 4000", n) and says(p, "kept 0", n); time.sleep(.3); p.shot("atlin-broken")
    check("a broken file is kept as ATLIN.OLD and it starts again", ok and kept(b, "ATLIN.OLD") == b"\xff" * 4000, p.out()[n:])
a, b, c = (tmp + "/%s.img" % x for x in "abc")
for x in (a, b, c): build_card(x, False); mt(x, "mmd", "::JT")   # built, not copied: arm64-bugle-check.py says why
open(tmp + "/junk", "wb").write(b"\xff" * 4000); mt(b, "mcopy", tmp + "/junk", "::JT/ATLIN.TXT")
run("a", a, NET, first); run("again", a, ["-nic", "none"], again); run("b", b, ["-nic", "none"], broken)
answer[0] = HOSTILE; run("c", c, NET, hostile)
server.shutdown()
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Atlin lists a city's homes, keeps the ones saved, and reads them offline")

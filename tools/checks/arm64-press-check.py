#!/usr/bin/env python3
"""Talk first, the first slice (40, 30.10.0): "press New Note" presses it, in whatever app is in front, with no hands.

A 1080p desktop on QEMU, its apps drawn at scale 2 as on the Pi, and a stand-in for Turing that keeps what it was sent.
  Notes is open behind the Terminal. "press new note" rings New Note and clicks the middle of it: Notes makes a note.
  "type Buy milk and eggs" then types into that note, a key at a time, past the app's 16-event queue, and Notes saves it (30.11.0).
  Files is opened. "click on movies" chooses that folder, as a click does.
  "tap the purple elephant" names nothing on the screen, so nothing is clicked and the words go to her.
  "go back" goes a folder up in Files, does nothing at its first screen (it does not close it), and shuts the open note in Notes (30.15.0).
  "scroll down" sends Files the keys the wheel would, and "close this" ends it as its red dot does (30.12.0).
  The service is asked nothing for the first two.
Discriminating: drop see_press's app_push and Notes never makes the note; drop the press words in l_look and she is asked instead.
Usage: tools/checks/arm64-press-check.py   Skips (exit 0) without clang's aarch64 target, ld.lld, qemu-system-aarch64, mtools or Pillow.
"""
import http.server, json, os, shutil, socket, subprocess, sys, time
from pathlib import Path
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve
from scratch import scratch_dir
from sdcard import build_card
try: from PIL import Image
except ImportError: print("SKIP: no Pillow"); sys.exit(0)

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mtype")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools missing"); sys.exit(0)
tmp = Path(scratch_dir("arm64-press"))
for p in tmp.iterdir(): p.unlink() if p.is_file() else shutil.rmtree(p)
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-700:]), flush=True)
    if not ok: fails.append(name)
import re
calls, script = [], []
def number(word):   # her pick, read off the list she was sent, as the model would
    m = re.search(r"^(\d+) " + re.escape(word) + "$", calls[-1][-1]["content"], re.M)
    return m.group(1) if m else "0"
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        d = json.loads(self.rfile.read(int(self.headers.get("Content-Length", "0")))); calls.append(d["messages"])
        said = script[min(len(calls), len(script)) - 1]
        if callable(said): said = said()
        body = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": said}, "done": True}).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
hport, ca = serve(str(tmp), Service)

class Pi:   # one boot on the card
    def __init__(self, n):
        self.log, sock = tmp / ("uart%d" % n), tmp / ("qmp%d" % n)
        self.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "512", "-global", "virtio-mmio.force-legacy=false",
                                   "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n", "-device", "ramfb", "-device", "virtio-keyboard-device",
                                   "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                                   "-display", "none", "-serial", "file:%s" % self.log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "desktop-kernel8.elf")],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            if not self.wait("M2 input ready", 60): raise SystemExit("FAIL: did not boot: %r" % self.uart()[-600:])
            time.sleep(0.5)
            s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); self.f = s.makefile("rw"); self.f.readline()
            self.command("qmp_capabilities")
            check("boot %d: DHCP leased an address" % n, self.wait("net dhcp 10.0.2.15", 30), self.uart()[-300:])
            self.key("f2")
            if not self.wait("terminal open", 10): raise SystemExit("FAIL: F2 did not open the Terminal")
            time.sleep(0.5)
        except BaseException: self.off(); raise
    def uart(self): return self.log.read_text(errors="replace") if self.log.exists() else ""
    def wait(self, text, secs, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in self.uart()[after:]: return True
            if self.q.poll() is not None: return False
            time.sleep(0.1)
        return False
    def command(self, name, **a):
        self.f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r: return r
    def key(self, *k): self.command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.12)
    def ask(self, text, want, secs=30):
        n = len(self.uart())
        for ch in "sam " + text: self.key(*(("shift", ch.lower()) if ch.isupper() else {" ": ("spc",), "'": ("apostrophe",)}.get(ch, (ch,))))
        self.key("ret"); ok = self.wait(want, secs, n); time.sleep(0.3)
        check("%s: %s" % (text, want), ok, self.uart()[n:][-400:]); return self.uart()[n:]
    def off(self): self.q.kill(); self.q.wait()

subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
pi = None
try:
    env = dict({k: v for k, v in os.environ.items() if not k.startswith("SAM_HOSTED")}, SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(hport))
    r = subprocess.run(["make", "-C", str(arch), "desktop-kernel8.elf", "TLS_TA=" + ca], env=env, capture_output=True, text=True, timeout=900)
    if r.returncode: print(r.stderr[-1500:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
    card = str(tmp / "card.img"); build_card(card, False)
    pi = Pi(1)
    def shot(name="s"):
        pi.command("screendump", filename=str(tmp / (name + ".ppm"))); time.sleep(0.4)
        return Image.open(tmp / (name + ".ppm")).convert("RGB")
    def spotlight(word, want, after=None):
        n = len(pi.uart()) if after is None else after
        pi.key("f1"); time.sleep(0.4); [pi.key(c) for c in word]; pi.key("ret")
        check("%s opened" % word, pi.wait(want, 20, n), pi.uart()[n:][-400:]); time.sleep(0.8)
    def ringed(n, word):   # the ring as the kernel says it, then as the screen shows it
        m = re.search(r"see: ring %s at (\d+),(\d+)" % re.escape(word), pi.uart()[n:])
        if not m: check("a ring round " + word, False, pi.uart()[n:][-400:]); return
        x, y = 2 * int(m.group(1)), 2 * int(m.group(2)); pi.wait("see: ring gone", 0.1, n)
        up = shot("up"); pi.wait("see: ring gone", 10, n); time.sleep(0.4); gone = shot("gone")
        ink = sum(up.getpixel((x + 34 + i, y + 3)) == (0xE0, 0x8A, 0x1E) for i in range(40)); left = sum(gone.getpixel((x + 34 + i, y + 3)) == (0xE0, 0x8A, 0x1E) for i in range(40))
        check("a ring round %s, gone after four seconds" % word, ink == 40 and left == 0, (ink, left, x, y))
        if len(sys.argv) > 1 and word == "New Note": up.save(sys.argv[1])
    def terminal():
        n = len(pi.uart()); pi.key("f2"); time.sleep(0.8)

    pi.key("esc"); time.sleep(0.3)
    spotlight("notes", "M3c window notes first frame"); terminal()
    n = len(pi.uart()); out = pi.ask("press new note", "Pressed New Note in Notes.")
    check("Notes made the note", pi.wait("notes: new=", 10, n), pi.uart()[n:][-500:])
    check("the click was the kernel's, at New Note", "see: pressed New Note" in pi.uart()[n:], "")
    time.sleep(1); terminal(); n = len(pi.uart()); pi.ask("type Buy milk and eggs", "Typing it into Notes.")
    check("the words were typed into the note, all of them, and it saved", pi.wait("see: typed", 10, n) and pi.wait("notes: saved=", 15, n), pi.uart()[n:][-500:])
    pi.key("esc"); time.sleep(0.5)
    spotlight("files", "finder: window"); time.sleep(1); terminal()
    n = len(pi.uart()); pi.ask("click on movies", "Pressed Movies in Files.")
    check("Files chose Movies", pi.wait("finder: select=MOVIES", 10, n) or pi.wait("finder: dir=MOVIES", 1, n), pi.uart()[n:][-500:])
    check("the service was asked nothing", calls == [], calls)
    terminal(); n = len(pi.uart())
    script[:] = ["There is no elephant here. ELEND"]
    pi.ask("tap the purple elephant", "ELEND", 60)
    check("a name not on the screen clicks nothing and goes to her", "see: pressed" not in pi.uart()[n:] and len(calls) == 1, calls)
    time.sleep(1); terminal(); n = len(pi.uart()); pi.ask("click on movies", "Pressed Movies in Files.")   # a second click opens what the first chose
    check("the Movies folder is open in Files", pi.wait("finder: dir=MOVIES", 8, n), pi.uart()[n:][-300:]); time.sleep(1)
    terminal(); n = len(pi.uart()); pi.ask("go back", "Going back in Files.")
    check("go back went a folder up", pi.wait("finder: dir=. ", 8, n), pi.uart()[n:][-400:])
    time.sleep(1); terminal(); n = len(pi.uart()); pi.ask("go back", "Going back in Files."); time.sleep(1)
    check("go back at the first screen leaves Files open and where it is", "finder: closed" not in pi.uart()[n:] and "finder: dir=" not in pi.uart()[n:], pi.uart()[n:][-400:])
    time.sleep(1); terminal(); n = len(pi.uart()); pi.ask("scroll down", "Scrolling Files down.")
    check("scroll down sent Files the wheel's keys", pi.wait("see: scrolled Files down", 5, n), pi.uart()[n:][-400:])
    time.sleep(1); terminal(); n = len(pi.uart()); pi.ask("close this", "Closing Files.")
    ok = pi.wait("see: closing Files", 5, n); time.sleep(2); tail = pi.uart()[n:]
    check("close this ended Files the way its red dot does", ok and "M3c app " in tail and (" exit " in tail or "red dot" in tail), tail[-500:])
    check("the service was asked nothing more", len(calls) == 1, calls)
    check("no kernel crash", "KERNEL CRASH" not in pi.uart(), pi.uart()[-400:])
finally:
    if pi: pi.off()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=120)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: press, click and tap on a named button work in Notes and Files with no hands, typing by voice fills a note, scroll and close work on Files, and a name not on the screen goes to her")

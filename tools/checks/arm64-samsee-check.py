#!/usr/bin/env python3
"""Samantha sees the screen (33's gate): on a known screen she names the open app and the button to press.

A 1080p desktop on QEMU, its apps drawn at scale 2 as on the Pi, and a stand-in for Turing that keeps what it was sent.
  Notes is open behind the Terminal. "what's on my screen" names it and reads its buttons; "which button makes a new note" answers New
     Note and puts a ring round it: the pixels there change, come back after four seconds, and the app was never sent a click. The
     service is asked nothing for either.
  Asked in other words, she sends [[screen]]: the list comes back with the app's name and numbered words, she answers [[show N]] for
     the search field, and the ring goes round that. A number that is not on the list is refused.
  While she thinks, Settings is opened: the next [[screen]] is of Settings, its sections and all.
  Nothing of the screen is sent unless she asked to look.
Discriminating: drop app_text's see_note and Notes "shows no words"; drop see_show's ring_draw and the pixels never change.
Usage: tools/checks/arm64-samsee-check.py [SHOT.png]   Skips (exit 0) without clang's aarch64 target, ld.lld, qemu-system-aarch64, mtools or Pillow.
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
tmp = Path(scratch_dir("arm64-samsee"))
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
        white = sum(up.getpixel((x + 30 + i, y)) == (255, 255, 255) for i in range(40)); moved = sum(up.getpixel((x + 30 + i, y + 4)) != gone.getpixel((x + 30 + i, y + 4)) for i in range(40))
        check("a ring round %s, gone after four seconds" % word, white == 40 and moved > 30, (white, moved, x, y))
        if len(sys.argv) > 1 and word == "New Note": up.save(sys.argv[1])
    def terminal():
        n = len(pi.uart()); pi.key("f2"); time.sleep(0.8)

    pi.key("esc"); time.sleep(0.3)
    spotlight("notes", "M3c window notes first frame"); terminal()
    n = len(pi.uart()); out = pi.ask("what is on my screen", "Notes is open. It says:")
    check("its buttons are read out", "New Note" in re.sub(r"\s+", " ", out) and "New Folder" in re.sub(r"\s+", " ", out), out[-500:])
    n = len(pi.uart()); pi.ask("which button makes a new note", "In Notes, press New Note."); ringed(n, "New Note")
    check("the service was asked nothing", calls == [], calls)

    terminal(); n = len(pi.uart())
    script[:] = ["Let me look.\n[[screen]]", lambda: "Type in the search box.\n[[show %s]]" % number("/ Search"), "It is at the top. LOOKEND"]
    pi.ask("help me find an old note in here", "LOOKEND", 60); ringed(n, "/ Search")
    seen = calls[1][-1]["content"] if len(calls) > 1 else ""
    check("she was sent the app's name and its words, numbered", "The front window is Notes. On it, as number and words:\n1 " in seen and re.search(r"^\d+ New Note$", seen, re.M), seen)
    check("and nothing of the screen before she asked", calls and "New Folder" not in json.dumps(calls[0]), calls[:1])
    check("she is told of both actions", calls and "[[screen]] reads" in calls[0][0]["content"] and "[[show N]]" in calls[0][0]["content"], "")

    del calls[:]; terminal()
    def settings():   # opened while she thinks
        spotlight("settings", "settings open"); return "Let me look.\n[[screen]]"
    script[:] = [settings, "[[show 999]]", "That is Settings. SETEND"]
    pi.ask("help me with this please", "SETEND", 90)
    seen = calls[1][-1]["content"] if len(calls) > 1 else ""
    check("Settings is seen too", "The front window is Settings." in seen and "Bluetooth" in seen and "Language" in seen, seen)
    check("a number that is not there is refused", len(calls) > 2 and "no such number" in calls[2][-1]["content"], calls[-1:])
    check("no app was sent a click", "M3c event click" not in pi.uart(), "")
    check("no kernel crash", "KERNEL CRASH" not in pi.uart(), pi.uart()[-400:])
finally:
    if pi: pi.off()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=120)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: on a known screen she names the open app and the button to press, and puts a ring round it")

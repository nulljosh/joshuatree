#!/usr/bin/env python3
"""The Pi set up by talking (35's gate, 30.8.0): twelve spoken changes survive a restart.

One card, two boots on QEMU, and a stand-in for Turing that must hear none of it.
  boot 1: the theme, wallpaper, accent, glass, dock, magnifier, screen saver, pointer, scrolling, alerts, volume and language are each
     changed in plain words. What is said back comes with the UART's own line for that setting. "undo that" puts the last one back.
     Then her own [[set]]: a real one is done, one that names no setting is refused. SETTINGS.TXT and LANG.TXT hold the choices.
  boot 2: each one is asked for and is still what it was told to be, and the desktop is drawn dark.
Discriminating: drop settings_say's set_saved and boot 2 is the old desktop; drop settings_load's focus line and the alerts come back.
Usage: tools/checks/arm64-samset-check.py [SHOT.png]   Skips (exit 0) without clang's aarch64 target, ld.lld, qemu-system-aarch64 or mtools.
"""
import http.server, json, os, shutil, socket, subprocess, sys, time
from pathlib import Path
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mtype")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools missing"); sys.exit(0)
tmp = Path(scratch_dir("arm64-samset"))
for p in tmp.iterdir(): p.unlink() if p.is_file() else shutil.rmtree(p)
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-700:]), flush=True)
    if not ok: fails.append(name)
calls, script = [], []
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        d = json.loads(self.rfile.read(int(self.headers.get("Content-Length", "0")))); calls.append(d["messages"])
        body = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": script[min(len(calls), len(script)) - 1]}, "done": True}).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
hport, ca = serve(str(tmp), Service)

class Pi:   # one boot on the card
    def __init__(self, n):
        self.log, sock = tmp / ("uart%d" % n), tmp / ("qmp%d" % n)
        self.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                                   "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n", "-device", "ramfb", "-device", "virtio-keyboard-device",
                                   "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                                   "-display", "none", "-serial", "file:%s" % self.log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "kernel8.elf")],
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
    r = subprocess.run(["make", "-C", str(arch), "kernel8.elf", "TLS_TA=" + ca], env=env, capture_output=True, text=True, timeout=900)
    if r.returncode: print(r.stderr[-1500:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
    card = str(tmp / "card.img"); build_card(card, False)
    def on_card(name): return subprocess.run(["mtype", "-i", f"{card}@@{PART * 512}", "::JT/" + name], capture_output=True, env=dict(os.environ, MTOOLS_SKIP_CHECK="1")).stdout.replace(b"\r", b"").decode()
    def bar(p, path):   # the middle of the menu bar, and the whole screen kept when a picture is wanted
        p.command("screendump", filename=str(tmp / "s.ppm")); time.sleep(1)
        from PIL import Image
        im = Image.open(str(tmp / "s.ppm")).convert("RGB"); im.save(path); return sum(im.getpixel((im.width // 2, 4)))

    SAID = [("switch to dark mode", "The theme is Dark now.", "settings theme 1 Dark", "what is my theme", "The theme is Dark."),
            ("set my wallpaper to Studio", "The wallpaper is Studio now.", "settings wall 5 Studio", "what is my wallpaper", "The wallpaper is Studio."),
            ("make the accent purple", "The accent is Purple now.", "settings accent 1 Purple", "what is my accent", "The accent is Purple."),
            ("make the glass frosted", "The glass is Frosted now.", "settings glass 3 Frosted", "what is the glass", "The glass is Frosted."),
            ("make the dock bigger", "from the next restart.", "settings dock ", "what is the dock size", "The dock is "),
            ("make the dock zoom small", "The dock's magnifier is Small now.", "settings magnify 1 Small", "what is the dock zoom", "The dock's magnifier is Small."),
            ("start the screen saver after 10 minutes", "The screen saver is after 10 minutes now.", "settings sleep 3 10 minutes", "what is the screen saver", "The screen saver is after 10 minutes."),
            ("make the pointer faster", "The pointer is Fast now.", "settings speed 4 Fast", "what is the pointer speed", "The pointer is Fast."),
            ("turn on natural scrolling", "The scrolling is natural now.", "settings natural 1", "what is the scrolling", "The scrolling is natural."),
            ("stop the alerts", "Focus is on: no alerts until you turn it off.", "settings focus 1 on", "what is focus", "Focus is on."),
            ("set the language to Spanish", "The language is Spanish now.", "settings lang 1 Spanish", "what is the language", "The language is Spanish.")]
    pi = Pi(1); light = bar(pi, str(tmp / "light.png"))
    for say, want, line, _, _ in SAID:
        out = pi.ask(say, want); check("  and it was done: " + line, line in out, out[-300:])
    pi.ask("volume 30", "Volume 30.")
    pi.ask("make the accent green", "The accent is Green now."); out = pi.ask("undo that", "The accent is Purple now."); check("undo puts the last one back", "settings accent 1 Purple" in out, out[-300:])
    pi.ask("change the theme", "Which one? Light, Dark, Auto, Midnight")
    check("the service heard none of that", calls == [], calls)
    script[:] = ["Dimming the glass.\n[[set glass tinted]]\n[[set everything off]]", "OK. SETEND"]
    out = pi.ask("the top bar is hard to read", "SETEND", 60)
    check("her own change is done, and one that is no setting is refused", "settings glass 4 Tinted" in out and "set: The glass is Tinted now." in out and "set: that is not a setting with that value" in out, out[-600:])
    pi.ask("make the glass frosted", "The glass is Frosted now."); time.sleep(1)
    dark = bar(pi, str(tmp / "dark.png")); check("the desktop went dark at once", light - dark > 150, (light, dark)); pi.off(); pi = None
    text = on_card("SETTINGS.TXT"); dock = int(text.partition("dock=")[2].partition("\n")[0] or 0)
    check("the card holds the choices", all(w in text for w in ("volume=30\n", "wall=5\n", "zoom=1\n", "glass=3\n", "sleep=3\n", "accent=1\n", "theme=1\n", "mouse=4\n", "natural=1\n", "focus=1\n")) and on_card("LANG.TXT") == "lang=es\n", (text, on_card("LANG.TXT")))

    del calls[:]; pi = Pi(2)
    for say, _, _, q_, still in SAID: pi.ask(q_, still + ("%d%%." % dock if "dock size" in q_ else ""))
    check("and the volume", "settings loaded volume 30 wall 5" in pi.uart(), pi.uart()[:200])
    again = bar(pi, sys.argv[1] if len(sys.argv) > 1 else str(tmp / "again.png")); check("the desktop comes back dark", light - again > 150, (light, again))
    pi.ask("turn the alerts on", "Alerts show again."); check("the service heard none of it", calls == [], calls)
    time.sleep(1); check("no kernel crash", "KERNEL CRASH" not in pi.uart(), pi.uart()[-500:]); pi.off(); pi = None
    check("alerts back on is on the card too", "focus=" not in on_card("SETTINGS.TXT"), on_card("SETTINGS.TXT"))
finally:
    if pi: pi.off()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=120)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: twelve settings changed by talking are still that way after a restart, and the card holds them")

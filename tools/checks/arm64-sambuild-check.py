#!/usr/bin/env python3
"""Samantha's apps built on the Pi (6.94.0), by the plankc the image carries (16.2.0, make PLANKC_APP=, as release.yml builds it).

A stand-in for Turing (turing_stub.py) answers /api/chat from a script. The card has no plankc and no runtime, as a card that
only ever ran `update`. Anything else asked of the stand-in answers 500 and counts.
  1. "sam make me an app called sun": her first answer has a mistake. The Pi writes JT/SUN.PK, runs plankc on it, which
     fails and leaves its reason in JT/APPS/SUN.ERR; those words go back to her as the next turn. Her fixed answer builds
     on the Pi ("app: built sun on the Pi, opened it") and the app runs to its line.
  2. Nothing was asked to build off the Pi.
  3. "sam hello there" with an answer that still says [[app moon]]: refused, she was not asked for an app.
  4. Her program is not printed, only what she says, and a bare "Done." after the work is not printed either.
  5. "sam take a note Buy milk" and "sam remind me to call Sam" are kept with no service: after QEMU stops the card holds
     NOTES/NOTES/N0000001.TXT and the line in REMINDER.TXT, above the done one that was there. "sam open sun" opens her app again.
After QEMU stops the card holds JT/SUN.PK, JT/APPS/SUN.APP and the runtime the image put there.
Discriminating: drop app_build_here's call and nothing builds sun, so it never opens.
Skips (exit 0) without clang's aarch64 target, ld.lld, qemu-system-aarch64, mtools, uv or Plank (PLANK=, as plankapp.sh).
"""
import http.server, json, os, shutil, socket, subprocess, sys, threading, time, urllib.parse
from pathlib import Path
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
plank = Path(os.environ.get("PLANK", Path.home() / "Documents/Code/plank/plank.py"))
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mtype", "uv")) or not plank.exists():
    print("SKIP: clang, ld.lld, qemu-system-aarch64, mtools, uv or Plank (%s) missing" % plank); sys.exit(0)

tmp = Path(scratch_dir("arm64-sambuild"))
for p in tmp.iterdir(): p.unlink() if p.is_file() else shutil.rmtree(p)
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-700:]), flush=True)
    if not ok: fails.append(name)

BROKEN = "fn main() {\n  print(nope)\n}\n"
GOOD = 'fn main() {\n  print("sun: made by samantha")\n}\n'
calls, builds, script = [], [], []
class Service(http.server.BaseHTTPRequestHandler):   # Turing's /api/chat, Ollama's shape; prompt: the newest turn
    def do_POST(self):
        raw = self.rfile.read(int(self.headers.get("Content-Length", "0")))
        if self.path != "/api/chat":
            builds.append(self.path); status, body, ctype = 500, b"nothing builds here", "text/plain"
        else:
            d = json.loads(raw); d["prompt"] = d.get("messages", [{}])[-1].get("content", ""); calls.append(d)
            text = script[min(len(calls), len(script)) - 1]
            status, ctype = 200, "application/json"
            body = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": text}, "done": True}).encode()
        self.send_response(status); self.send_header("Content-Type", ctype); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
hport, ca = serve(str(tmp), Service)

subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
q = None
try:
    env = dict({k: v for k, v in os.environ.items() if not k.startswith("SAM_HOSTED")},
               SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(hport))
    r = subprocess.run([str(root / "tools/plankapp.sh"), "--plankc", str(root / "user/plankc/plankc.pk"), str(tmp / "PLANKC.APP")], capture_output=True, text=True, timeout=900)
    if r.returncode: print((r.stdout + r.stderr)[-1500:]); print("FAIL: plankc does not build into PLANKC.APP"); sys.exit(1)
    r = subprocess.run(["make", "-C", str(arch), "TLS_TA=" + ca, "PLANKC_APP=" + str(tmp / "PLANKC.APP")], env=env, capture_output=True, text=True, timeout=600)
    if r.returncode: print(r.stderr[-1500:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
    card = str(tmp / "card.img"); build_card(card, False)
    MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *map(str, a[1:])], capture_output=True, env=MT)
    (tmp / "REMINDER.TXT").write_text("0 pay rent\n1 buy eggs\n")
    mt("mmd", "::JT"); mt("mcopy", "-o", tmp / "REMINDER.TXT", "::JT/REMINDER.TXT")
    (tmp / "EVENTS.TXT").write_text("2026-12-18|Ferry\n2026-12-20|Hike\n"); mt("mcopy", "-o", tmp / "EVENTS.TXT", "::JT/EVENTS.TXT")
    log, sock = tmp / "uart", tmp / "qmp"
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                          "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n", "-device", "ramfb", "-device", "virtio-keyboard-device",
                          "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                          "-display", "none", "-serial", "file:%s" % log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "kernel8.elf")],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    def uart(): return log.read_text(errors="replace") if log.exists() else ""
    def wait_for(text, secs, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in uart()[after:]: return True
            if q.poll() is not None: return False
            time.sleep(0.1)
        return False
    if not wait_for("M2 input ready", 60): raise SystemExit("FAIL: did not boot: %r" % uart()[-600:])
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, **a):
        f.write(json.dumps({"execute": name, "arguments": a}) + "\n"); f.flush()
        while True:
            rr = json.loads(f.readline())
            if "return" in rr or "error" in rr: return rr
    command("qmp_capabilities")
    def key(*k): command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.12)
    def ask(text):
        for ch in text: key(*(["shift", ch.lower()] if ch.isupper() else ["spc" if ch == " " else ch]))
        key("ret")
    check("DHCP leased an address", wait_for("net dhcp 10.0.2.15", 30), uart()[-300:])
    key("f2")
    if not wait_for("terminal open", 10): raise SystemExit("FAIL: F2 did not open the Terminal")
    time.sleep(0.5)

    script[:] = ["Here is your app.\n```plank\n" + BROKEN + "```\n[[app sun]]",
                 "Fixed it.\n```plank\n" + GOOD + "```\n[[app sun]]",
                 "Done."]
    n = len(uart()); ask("sam make me an app called sun")
    wait_for("sam: Fixed it.", 600, n); wait_for("agent: step 3", 300, n); time.sleep(3)
    out = uart()[n:]
    check("her first program was built on the Pi and did not build", "app: building sun on the Pi" in out and "app: it did not build on the Pi" in out, out[-800:])
    check("plankc's words went back to her as the next turn", len(calls) >= 2 and "nope" in calls[1]["prompt"] and "app:" in calls[1]["prompt"], [c["prompt"][:300] for c in calls[1:2]])
    check("her fixed program built on the Pi and opened", "app: built sun on the Pi, opened it" in out, out[-800:])
    check("the app plankc built on the Pi ran", "sun: made by samantha" in out and "M3c app sun exit 0" in out, out[-800:])
    check("her third turn heard it was built and opened", len(calls) == 3 and "built and opened" in calls[2]["prompt"], [c["prompt"][:200] for c in calls[2:]])
    check("her program is not printed, her words are, and no bare Done.", "print(nope)" not in out and "```" not in out and "sam: Here is your app." in out and "sam: Done." not in out, out[-800:])
    check("nothing off the Pi was asked to build", builds == [], builds)
    del calls[:]; script[:] = ["Sure.\n```plank\n" + GOOD + "```\n[[app moon]]", "OK. SECONDWORD"]
    n = len(uart()); ask("sam hello there"); wait_for("SECONDWORD", 120, n); time.sleep(1); out = uart()[n:]
    check("an app nobody asked for is refused and nothing is built", "app: you did not ask for an app, not built" in out and "app: building" not in out, out[-500:])
    del calls[:]
    for q_, want in (("sam take a note Buy milk", "sam: It's in Notes."), ("sam remind me to call Sam", "sam: It's in Reminders."), ("sam could you open sun please", "sam: OK.")):
        n = len(uart()); ask(q_); check(q_ + ": " + want, wait_for(want, 30, n), uart()[n:][-300:])
    her_app = wait_for("M3c app sun exit 0", 30, n)
    for q_, want in (("sam add dentist to my calendar on january 8 2027", "sam: It's in Calendar, Friday, January 8."), ("sam schedule pack bags for december 18 2026", "sam: It's in Calendar, Friday, December 18."),
                     ("sam take netflix off my stocks", "sam: NFLX is out of Stocks."), ("sam add shopify to my stocks", "sam: SHOP is in Stocks."), ("sam add uber to my stocks", "sam: Stocks holds eight.")):
        n = len(uart()); ask(q_); check(q_ + ": " + want, wait_for(want, 30, n), uart()[n:][-300:])
    check("her app opened again and the service heard none of these", her_app and calls == [], calls)
    n = len(uart()); ask("sam set a timer for 2 seconds")
    check("a timer rings in the menu bar", wait_for("sam: Timer set for 2 seconds.", 30, n) and wait_for("notice: Time is up", 30, n) and calls == [], uart()[n:][-300:])
    script[:] = ["Both done.\n[[event february 14 2027 | Dinner]]\n[[watch NFLX]]\n[[event 2027-02-30 Never]]\n[[event 2027-03-01 Rent]]", "OK. THIRDWORD"]
    n = len(uart()); ask("sam plan my valentines day"); wait_for("THIRDWORD", 120, n)
    check("her own [[event]] and [[watch]] run, and a day that is not one is refused", "event: It's in Calendar, Sunday, February 14." in uart()[n:] and "watch: Stocks holds eight." in uart()[n:]
          and "event: it needs a day and a name" in uart()[n:] and "event: It's in Calendar, Monday, March 1." in uart()[n:], uart()[n:][-600:])
    check("no kernel crash", "KERNEL CRASH" not in uart(), uart()[-600:])
    q.kill(); q.wait(); q = None
    check("the note is a note", mt("mtype", "::JT/NOTES/NOTES/N0000001.TXT").stdout.strip() == b"Buy milk", mt("mtype", "::JT/NOTES/NOTES/N0000001.TXT").stdout)
    check("the reminder sits above the done one", mt("mtype", "::JT/REMINDER.TXT").stdout.replace(b"\r", b"") == b"0 pay rent\n0 call Sam\n1 buy eggs\n", mt("mtype", "::JT/REMINDER.TXT").stdout)
    check("Calendar's file has the new days, and the second thing on a day joins the first", mt("mtype", "::JT/EVENTS.TXT").stdout.replace(b"\r", b"")
          == b"2026-12-18|Ferry, pack bags\n2026-12-20|Hike\n2027-01-08|dentist\n2027-02-14|Dinner\n2027-03-01|Rent\n", mt("mtype", "::JT/EVENTS.TXT").stdout)
    check("Stocks' file is the list she changed", mt("mtype", "::JT/WATCH.TXT").stdout.split() == b"AAPL MSFT GOOGL AMZN TSLA NVDA META SHOP".split(), mt("mtype", "::JT/WATCH.TXT").stdout)
    check("the image put its runtime on the card", mt("mtype", "::JT/PLANKC/RT.PK").stdout.replace(b"\r", b"") == (root / "user/plankc/rt.pk").read_bytes().replace(b"\r", b""))
    check("the card holds her code, JT/SUN.PK, and JT/APPS/SUN.APP", mt("mtype", "::JT/SUN.PK").returncode == 0 and mt("mtype", "::JT/APPS/SUN.APP").returncode == 0)
finally:
    if q: q.kill(); q.wait()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=120)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: Samantha's app is built on the Pi by plankc, with no Mac: its errors go back to her, the fixed one opens and runs")

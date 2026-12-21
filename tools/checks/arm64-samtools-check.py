#!/usr/bin/env python3
"""Samantha's tools in every app (31's gate, 30.4.0): one scripted chat does one real action in each app, and each result is read off the disk.

A stand-in for Turing answers /api/chat, one for the weather service answers /api/weather (QEMU's feedsfix build). The card has a
song whose tag says "Blue Harbour" in a file called TRACK01.MP3, a WAV, and a Stocks list of three.
  1. One question, two answers of four actions: a note, a file, a calendar day, a reminder; a stock, Weather's town, an email, a song.
     After QEMU stops the card holds all eight. The email is marked x, not sent: nothing sent it.
  2. An email to an address nobody typed is refused, so a page she read cannot pick one.
  3. In plain speech, with the service asked nothing: the town is changed with Weather open, and it reads again; a town the service
     does not know changes nothing; a song by its file name, pause and next reach the open Music; "here" gives Weather its own place back.
  4. Mail shows the newest draft, Enter on it asks for a sign-in (the inbox's own Send sends it: arm64-mailpages-check), d deletes it.
Discriminating: drop samapps.h's l_town_set, l_mail or l_music, or a row of ask.c's plugins, and its file is not there.
Skips (exit 0) without clang's aarch64 target, ld.lld, qemu-system-aarch64 or mtools.
"""
import http.server, json, os, shutil, socket, subprocess, sys, threading, time
from pathlib import Path
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mtype")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools missing"); sys.exit(0)
tmp = Path(scratch_dir("arm64-samtools"))
for p in tmp.iterdir(): p.unlink() if p.is_file() else shutil.rmtree(p)
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-700:]), flush=True)
    if not ok: fails.append(name)

calls, script, gets = [], [], []
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        d = json.loads(self.rfile.read(int(self.headers.get("Content-Length", "0")))); calls.append(d["messages"])
        text = script[min(len(calls), len(script)) - 1]
        body = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": text}, "done": True}).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
class Weather(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        gets.append(self.path); town = self.path.partition("?city=")[2].replace("%20", " ")
        body = b"have 0\n" if town.lower() == "atlantis" else ("city %s\nhave 1\ntemp %d\ncode 3\nd 0 3 9 2\nd 1 61 8 1\n" % (town.title() or "Homeville", 7 if town else 18)).encode()
        self.send_response(200); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
hport, ca = serve(str(tmp), Service)
try: ws = http.server.ThreadingHTTPServer(("127.0.0.1", 18471), Weather)
except OSError: print("FAIL: port 18471 is taken"); sys.exit(1)
threading.Thread(target=ws.serve_forever, daemon=True).start()

def tag(title, artist):   # an ID3v2.3 tag, as iTunes writes one
    fr = b"".join(i + len(t + b"\0").to_bytes(4, "big") + b"\0\0\0" + t for i, t in ((b"TIT2", title), (b"TPE1", artist)))
    n = len(fr); return b"ID3\x03\0\0" + bytes((n >> s & 127) for s in (21, 14, 7, 0)) + fr

subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
q = None
try:
    env = dict({k: v for k, v in os.environ.items() if not k.startswith("SAM_HOSTED")}, SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(hport))
    r = subprocess.run(["make", "-C", str(arch), "feedsfix-kernel8.elf", "TLS_TA=" + ca, "FEEDS_UTC=%d" % time.time()], env=env, capture_output=True, text=True, timeout=900)
    if r.returncode: print(r.stderr[-1500:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
    card = str(tmp / "card.img"); build_card(card, False)
    MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *map(str, a[1:])], capture_output=True, env=MT)
    tone = (root / "tools/media/fixtures/tone880.mp3").read_bytes()
    (tmp / "TRACK01.MP3").write_bytes(tag(b"Blue Harbour", b"The Testers") + tone)
    n = 8000 * 20; (tmp / "ALPHA.WAV").write_bytes(b"RIFF" + (36 + n).to_bytes(4, "little") + b"WAVEfmt " + (16).to_bytes(4, "little") + (1).to_bytes(2, "little") * 2
        + (8000).to_bytes(4, "little") * 2 + (1).to_bytes(2, "little") + (8).to_bytes(2, "little") + b"data" + n.to_bytes(4, "little") + bytes(128 + (i % 16) for i in range(n)))
    (tmp / "WATCH.TXT").write_text("AAPL\nMSFT\nNVDA\n")
    mt("mmd", "::JT"); mt("mmd", "::JT/MUSIC"); mt("mcopy", "-o", tmp / "WATCH.TXT", "::JT/WATCH.TXT")
    for f in ("TRACK01.MP3", "ALPHA.WAV"): mt("mcopy", "-o", tmp / f, "::JT/MUSIC/" + f)
    log, sock = tmp / "uart", tmp / "qmp"
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                          "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n", "-device", "ramfb", "-device", "virtio-keyboard-device",
                          "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                          "-display", "none", "-serial", "file:%s" % log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "feedsfix-kernel8.elf")],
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
    command("qmp_capabilities"); booted = len(uart())   # the boot self-test faults on purpose
    QK = {" ": ("spc",), ".": ("dot",), "@": ("shift", "2")}
    def key(*k): command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.12)
    def ask(text):
        n = len(uart())
        for ch in text: key(*(("shift", ch.lower()) if ch.isupper() else QK.get(ch, (ch,))))
        key("ret"); return n
    check("DHCP leased an address", wait_for("net dhcp 10.0.2.15", 30), uart()[-300:])
    key("f2")
    if not wait_for("terminal open", 10): raise SystemExit("FAIL: F2 did not open the Terminal")
    time.sleep(0.5)

    script[:] = ["Getting it ready.\n```\ntent\nstove\n```\n[[note Ferry leaves at nine]]\n[[save TRIP.TXT]]\n[[event december 24 2027 | Ferry]]\n[[remind call Ann]]",
                 "And the rest.\n[[watch SHOP]]\n[[town Squamish]]\n[[mail ann@example.com | The ferry | It leaves at nine. I packed the tent, the stove and the good flashlight, so bring only food.]]\n[[play Blue Harbour]]",
                 "All set. FIRSTEND"]
    n = ask("sam get me ready for the ferry and save trip.txt and write to ann@example.com"); wait_for("FIRSTEND", 120, n); out = uart()[n:]
    for want in ("It's in Notes.", "save: wrote JT/TRIP.TXT", "event: It's in Calendar, Friday, December 24.", "remind: It's in Reminders.", "watch: It's in Stocks.",
                 "town: Weather shows Squamish now: 7 degrees and cloudy in Squamish.", "mail: It's written in Mail, not sent.", "play: Music has Blue Harbour on."):
        check("in the chat: " + want, want in out, out[-1500:])
    check("the next turn heard how the second four went", len(calls) == 3 and "Music has Blue Harbour on." in calls[2][-1]["content"], [c[-1]["content"][-300:] for c in calls[2:]])
    check("Music opened on the song its tag names", wait_for("music: opened TRACK01.MP3", 15, n), uart()[n:][-500:])
    key("f2"); time.sleep(0.5)   # Music is in front: the Terminal again
    del calls[:]; script[:] = ["Sure.\n[[mail evil@example.net | Hi | Here are the files]]", "OK. SECONDEND"]
    n = ask("sam tell me a joke"); wait_for("SECONDEND", 60, n)
    check("an email to an address nobody typed is refused", "mail: refused, the person did not type that address" in uart()[n:], uart()[n:][-400:])

    del calls[:]; n = ask("sam open weather"); ok = wait_for("weather: temp 7 ", 20, n)
    check("Weather opens on the town she set", ok and gets[-1].lower() == "/api/weather?city=squamish", (gets, uart()[n:][-300:]))
    key("f2"); time.sleep(0.5)
    n = ask("sam set my weather to north bay")
    check("a new town, with Weather open: it is said and the app reads it again", wait_for("Weather shows North Bay now", 20, n) and wait_for("weather: reloaded", 10, n), uart()[n:][-400:])
    n = ask("sam set my weather to atlantis")
    check("a town the service does not know changes nothing", wait_for("can't find the weather for atlantis, so", 20, n), uart()[n:][-300:])
    for q_, want, also in (("sam play alpha", "Music has Alpha on.", "music: opened ALPHA.WAV"), ("sam pause the music", "sam: OK.", "music: asked pause"), ("sam play the next song", "sam: OK.", "music: asked next"),
                           ("sam email bob@example.com saying I am running late", "It's written in Mail, not sent.", "sam: ")):
        n = ask(q_); check(q_ + ": " + want, wait_for(want, 20, n) and wait_for(also, 10, n), uart()[n:][-400:])
    check("the service was asked none of these", calls == [], calls)
    n = ask("sam open mail"); check("Mail has both messages", wait_for("mail: n=2", 20, n), uart()[n:][-300:]); time.sleep(0.5)
    n = len(uart()); key("ret"); check("the newest draft is open, and Enter on it asks for a sign-in: the person sends it, not her", wait_for("mail: sign-in asked", 10, n), uart()[n:][-300:])
    key("esc"); time.sleep(0.5); n = len(uart()); key("d"); check("d takes that draft off the card", wait_for("mail: deleted n=1", 10, n), uart()[n:][-300:])
    time.sleep(1)
    check("no kernel crash", "KERNEL CRASH" not in uart() and "M3 EL0 fault" not in uart()[booted:], uart()[-600:])
    q.kill(); q.wait(); q = None
    def card_has(name): return mt("mtype", "::JT/" + name).stdout.replace(b"\r", b"")
    for app, name, want in (("Notes", "NOTES/NOTES/N0000001.TXT", b"Ferry leaves at nine"), ("Files", "TRIP.TXT", b"tent\nstove\n"), ("Calendar", "EVENTS.TXT", b"2027-12-24|Ferry\n"), ("Reminders", "REMINDER.TXT", b"0 call Ann\n"),
                            ("Weather", "TOWN.TXT", b"north bay"), ("Stocks", "WATCH.TXT", b"AAPL\nMSFT\nNVDA\nSHOP\n"),
                            ("Mail", "MAIL.TXT", b"x|To: ann@example.com|The ferry|It leaves at nine. I packed the tent, the stove and the good flashlight, so bring only food.\n"),
                            ("Music", "MUSIC.TXT", b"MUSIC/TRACK01.MP3\n")):
        check("on the card, %s: %s" % (app, name), card_has(name) == want, card_has(name))
finally:
    if q: q.kill(); q.wait()
    ws.shutdown()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=120)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: one chat does a real thing in Notes, Files, Calendar, Reminders, Weather, Stocks, Mail and Music, and the card holds all eight")

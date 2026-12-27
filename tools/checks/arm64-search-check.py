#!/usr/bin/env python3
"""One search box (36's gate, 30.9.0): a fixed set of queries each finds the right thing first, and Enter opens it.

A card with a note, a song, a text file, a picture, a contact list and the Pi's own files. Spotlight (F1) is typed into, and its
first row is read off the UART: an app by its name, a note by its first line, a song by its tag, a file by its name, a person,
something the Pi does when the words are a request, and Ask Samantha for a question. The Pi's own files (MEMORY.TXT, SETTINGS.TXT)
are never offered. Then Enter on each opens the right thing: the note in Notes, the song in Music, the file in Files, the person's
number in the menu bar, the request done, with the service asked nothing.
Discriminating: drop the reorder in keys.c and "art" finds Cartons, which only holds those letters, before ART.TXT; drop fi_ours and "memory"
offers MEMORY.TXT.
Usage: tools/checks/arm64-search-check.py [SHOT.png]   Skips (exit 0) without clang's aarch64 target, ld.lld, qemu-system-aarch64 or mtools.
"""
import http.server, json, os, re, shutil, socket, subprocess, sys, time
from pathlib import Path
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve
from scratch import scratch_dir
from sdcard import PART, build_card

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mtype")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools missing"); sys.exit(0)
tmp = Path(scratch_dir("arm64-search"))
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
    MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *map(str, a[1:])], capture_output=True, env=MT)
    def tag(title, artist):
        fr = b"".join(i + len(t + b"\0").to_bytes(4, "big") + b"\0\0\0" + t for i, t in ((b"TIT2", title), (b"TPE1", artist)))
        n = len(fr); return b"ID3\x03\0\0" + bytes((n >> s & 127) for s in (21, 14, 7, 0)) + fr
    files = {"NOTES/NOTES/N0000001.TXT": b"Ferry leaves at nine\nbring the tent\n", "MUSIC/TRACK01.MP3": tag(b"Blue Harbour", b"The Testers") + (root / "tools/media/fixtures/tone880.mp3").read_bytes(),
             "ART.TXT": b"tent\nstove\n", "PICTURES/BEACH.JPG": b"\xff\xd8\xff\xd9", "CONTACTS.TXT": b"Ann Lee|(604) 555-0142|ann@example.com\nBob Stone||bob@example.com\n",
             "MEMORY.TXT": b"my memory test fact\n", "SETTINGS.TXT": b"volume=70\n"}
    for d in ("::JT", "::JT/NOTES", "::JT/NOTES/NOTES", "::JT/MUSIC", "::JT/PICTURES"): mt("mmd", d)
    for name, data in files.items():
        (tmp / "f").write_bytes(data); mt("mcopy", "-o", tmp / "f", "::JT/" + name)
    QK = {" ": "spc", ".": "dot"}
    def find(p, text):
        n = len(p.uart()); p.key("f1"); p.wait("spotlight open", 10, n)
        for ch in text: p.key(("shift", ch.lower()) if ch.isupper() else (QK.get(ch, ch),))
        p.wait("spotlight: %s " % text, 10, n); time.sleep(0.3)
        got = re.findall(r"spotlight first: ([^\n]*)", p.uart()[n:]); return got[-1] if got else ""
    def key(p, *k): p.command("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(0.12)
    Pi.key = lambda self, *k: key(self, *(k[0] if len(k) == 1 and isinstance(k[0], tuple) else k))
    WANT = [("calc", "app Calculator"), ("notes", "app Notes"), ("settings", "app Settings"), ("ferry", "Note Ferry leaves at nine"), ("blue har", "Song Blue Harbour"),
            ("art", "File ART.TXT"), ("beach", "File BEACH.JPG"), ("ann", "Person Ann Lee"), ("stone", "Person Bob Stone"), ("dark mode", "do dark mode"),
            ("remind me to call Ann", "do remind me to call Ann"), ("what is a quasar", "ask what is a quasar"), ("memory", "ask memory")]
    pi = Pi(1)
    for q_, want in WANT:
        got = find(pi, q_); check("%r finds %s first" % (q_, want), got == want, got); pi.key("esc"); time.sleep(0.4)
    check("the Pi's own files are never offered", "spotlight first: File MEMORY" not in pi.uart() and "SETTINGS.TXT" not in "".join(re.findall(r"spotlight first: [^\n]*", pi.uart())), "")
    for q_, opened in (("ferry", "notes: opened=N0000001.TXT"), ("blue har", "music: opened TRACK01.MP3"), ("art", "finder: shows=ART.TXT"), ("ann", "notice: Ann Lee: (604) 555-0142, ann@example.com"), ("dark mode", "settings theme 1 Dark")):
        find(pi, q_); n = len(pi.uart()); pi.key("ret"); check("Enter on %r: %s" % (q_, opened), pi.wait(opened, 20, n), pi.uart()[n:][-400:]); time.sleep(1); pi.key("esc"); time.sleep(0.5)
    if len(sys.argv) > 1:
        find(pi, "a"); pi.command("screendump", filename=str(tmp / "s.ppm")); time.sleep(1)
        from PIL import Image; Image.open(str(tmp / "s.ppm")).save(sys.argv[1]); pi.key("esc")
    check("the service was asked nothing", calls == [], calls)
    time.sleep(1); check("no kernel crash", "KERNEL CRASH" not in pi.uart(), pi.uart()[-500:]); pi.off(); pi = None
finally:
    if pi: pi.off()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=120)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: one box finds apps, notes, songs, files, people and requests, the right thing first for each query, and Enter opens it")

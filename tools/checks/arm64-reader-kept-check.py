#!/usr/bin/env python3
"""30.20.0, the screen reader keeps her voice: a line the service has voiced once is kept on the card and said from there.

Joshua heard a voice made on the Pi itself and said no ("super robotic. You should be using 11 labs"), so with no Wi-Fi the
reader says what she has said before, in her own voice, or the caption stands. A stand-in for Turing (turing_stub.py, over
TLS) serves /api/speak with a clip whose length and tone follow the words. Three boots on one card:
1. with a network. Cmd+F5 and two arrows: each new line is asked for once and kept (JT/VOICE/<the words' hash>.PCM: a head,
   the words, the samples). Back on Files, the clip comes from the card and the service is not asked. The service then says
   429: a kept line is still spoken, a new one is not, and nothing is kept for it.
2. with no network card at all. Files and Apps are spoken from the card, every sample; Blackcomb, never voiced, is not.
3. with a network, after Files' file was given other words and Apps' file was cut short: neither is played (the service,
   saying 429, is asked instead). Then the whole dock is walked: the check card's folder holds 14 files, so it fills, is
   emptied once and learns again, and the last line is spoken from the card.
4. 30.64.0: a card with the reader left on: all sixteen dock lines are fetched ahead and kept. One reply dies halfway and
   one fetch is stopped for a line the arrows want: neither half is kept, and both lines are fetched again.
Discriminating: drop `voice_keeps = 1` from reader_speak (ask.c) and nothing is kept; drop the words' comparison from
kept_play and the file with other words is played; drop the second fat_replace_file from kept_save and the walk stops keeping.
Skips where clang, ld.lld, openssl, mtools or qemu is missing.
Usage: tools/checks/arm64-reader-kept-check.py   (from the repo root)
"""
import http.server, json, math, os, re, shutil, socket, struct, subprocess, sys, tempfile, threading, time, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve
from sdcard import PART, build_card

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "openssl", "qemu-system-aarch64", "mcopy", "mtype", "mdir")):
    print("SKIP: clang, ld.lld, openssl, mtools or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = tempfile.mkdtemp()
card = tmp + "/card.img"; build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env=MT)
mt("mmd", "::JT")
fails = []
def check(what, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + what + ("" if ok or not detail else " :: " + str(detail)[-500:]))
    if not ok: fails.append(what)

def clip(text):   # her "voice" for these words: a tone, its length and pitch the words' own
    c = zlib.crc32(text.encode())
    return b"".join(int(15000 * math.sin(i / (3 + c % 7))).to_bytes(2, "little", signed=True) for i in range(3200 + (c >> 8) % 200 * 16))   # 30.24.0: signed 16-bit
def samples(text): return len(clip(text)) // 2
def name_of(text):   # ask.c kept_name: FNV-1a, with her voice's number
    h = 2166136261 ^ 2
    for b in text.encode(): h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return "%08X.PCM" % h
spoke, refuse = [], [False]
# boot 4: the first reply for tile 3 dies halfway though it named its length; the first for tile 5 names none and stalls halfway
flaky, broke, stalled = [False], set(), threading.Event()
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        raw = self.rfile.read(int(self.headers.get("Content-Length", "0")))
        if self.path == "/api/speak":
            text = json.loads(raw)["text"]; spoke.append(text)
            st, ct, body = (429, "text/plain", b"busy") if refuse[0] else (200, "application/octet-stream", clip(text))
        else: st, ct, body = 404, "text/plain", b"no"
        tile = re.search(r" (3|5) of 16\.", text) if flaky[0] and self.path == "/api/speak" else None
        if tile and tile.group(1) not in broke:
            broke.add(tile.group(1))
            self.send_response(200); self.send_header("Content-Type", ct)
            if tile.group(1) == "3": self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body[:len(body) // 2]); self.wfile.flush()
            if tile.group(1) == "5": stalled.set(); time.sleep(20)   # far longer than the arrows take, on a slow runner too
            return
        self.send_response(st); self.send_header("Content-Type", ct); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
hport, ca = serve(tmp, Service)

class Boot:
    def __init__(self, net):
        self.log, sock = tmp + "/uart", tmp + "/qmp"
        if os.path.exists(self.log): os.unlink(self.log)
        nic = ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"] if net else ["-nic", "none"]
        self.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                                   "-global", "virtio-mmio.force-legacy=false", *nic, "-device", "ramfb", "-device", "virtio-keyboard-device",
                                   "-drive", "if=none,id=card,format=raw,file=" + card, "-device", "virtio-blk-device,drive=card",
                                   "-display", "none", "-serial", "file:" + self.log, "-qmp", "unix:%s,server,nowait" % sock,
                                   "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if not self.wait_for("M2 input ready", 60): self.close(); raise SystemExit("FAIL: did not boot: %r" % self.uart()[-600:])
        if net and not self.wait_for("net dhcp 10.0.2.15", 20): check("DHCP leased an address", False, self.uart()[-300:])
        time.sleep(3.0)   # any boot notice has gone
        self.s = socket.socket(socket.AF_UNIX); self.s.settimeout(20); self.s.connect(sock); self.f = self.s.makefile("rw")
        self.f.readline(); self.cmd("qmp_capabilities")
    def uart(self): return open(self.log, errors="replace").read() if os.path.exists(self.log) else ""
    def wait_for(self, text, secs, count=1):
        end = time.time() + secs
        while time.time() < end:
            if self.uart().count(text) >= count: return True
            if self.q.poll() is not None: return False
            time.sleep(0.1)
        return False
    def cmd(self, c, **a):
        self.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r: return r
    def key(self, *qcodes):
        self.cmd("send-key", keys=[{"type": "qcode", "data": k} for k in qcodes]); time.sleep(0.15)
    def arrow(self, k, then, secs=20):
        """One arrow, the focus rests and is spoken, then the line `then` ("kept as", "from the card", "said 429", or None
        for nothing at all). What the UART said from the arrow on."""
        n = len(self.uart()); spoken = self.uart().count("reader speak "); had = self.uart().count("voice: " + then) if then else 0
        self.key(k); self.wait_for("reader speak ", 10, spoken + 1)
        if then: self.wait_for("voice: " + then, secs, had + 1); time.sleep(0.8)
        else: time.sleep(2.5)
        return self.uart()[n:]
    def close(self): self.q.kill(); self.q.wait()
def kept(): return [l.rsplit("/", 1)[-1] for l in mt("mdir", "-b", "::JT/VOICE").stdout.decode(errors="replace").split() if l.upper().endswith(".PCM")]
def said(out, what): m = re.search(r"voice: (\d+) samples " + what, out); return int(m.group(1)) if m else -1
def queued(out): m = re.search(r"voice: queued (\d+) samples", out); return int(m.group(1)) if m else -1

b = None
try:
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # make does not see the service change
    env = dict(os.environ, SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(hport), READER_AHEAD="3600")   # no learning ahead until boot 4
    r = subprocess.run(["make", "-C", arch, "TLS_TA=" + ca], env=env, capture_output=True, text=True, timeout=600)
    if r.returncode: print("FAIL: arch/arm64 does not build:\n" + r.stdout[-2000:] + r.stderr[-2000:]); sys.exit(1)

    # 1. with a network: asked once, kept, then from the card
    b = Boot(True)
    b.key("meta_l", "f5"); b.wait_for("reader on", 5); b.wait_for("voice: kept as", 30); time.sleep(0.8)
    check("turning it on is spoken by the service and kept", len(spoke) == 1 and "voice: kept as " + name_of(spoke[0]) in b.uart(), (spoke, b.uart()[-300:]))
    out = b.arrow("right", "kept as")
    FILES = "Files, app, 1 of 16. Press Return to open."
    check("Files is asked for once and kept under its words' name", spoke[1:] == [FILES] and "voice: kept as " + name_of(FILES) in out and said(out, "at 16000 Hz") == samples(FILES), (spoke, out[-300:]))
    out = b.arrow("right", "kept as"); APPS = spoke[-1]
    check("so is Apps", len(spoke) == 3 and APPS.startswith("Apps, app, 2 of 16.") and "voice: kept as " + name_of(APPS) in out, (spoke, out[-300:]))
    out = b.arrow("left", "from the card")
    check("back on Files her clip comes from the card, every sample, and the service is not asked", len(spoke) == 3 and said(out, "from the card") == samples(FILES) == queued(out), (spoke, out[-300:]))
    raw = mt("mtype", "::JT/VOICE/" + name_of(FILES)).stdout
    head = struct.pack("<4sHHI", b"JTV1", 2, len(FILES), samples(FILES))
    check("the file is a head, the words and the samples the service sent", raw == head + FILES.encode() + clip(FILES), (len(raw), raw[:60]))
    refuse[0] = True
    out = b.arrow("right", "from the card")
    check("the service saying 429 does not matter to a kept line", len(spoke) == 3 and said(out, "from the card") == samples(APPS), (spoke, out[-300:]))
    out = b.arrow("right", "10.0.2.2 said 429"); BLACK = spoke[-1]
    check("a new line is asked for, refused, not spoken and not kept", len(spoke) == 4 and "voice: 10.0.2.2 said 429" in out and "samples" not in out and "voice: kept" not in out and len(kept()) == 3, (spoke, out[-300:], kept()))
    check("no kernel crash", "KERNEL CRASH" not in b.uart() and b.q.poll() is None, b.uart()[-400:])
    b.close(); b = None

    # 2. no network card: what she has said before, from the card
    n = len(spoke); b = Boot(False)
    check("the reader comes up on, with no network", "reader loaded on" in b.uart() and "net dhcp" not in b.uart(), b.uart()[-300:])
    out = b.arrow("right", "from the card")
    check("with no network Files is spoken from the card, every sample", said(out, "from the card") == samples(FILES) == queued(out), out[-300:])
    out = b.arrow("right", "from the card")
    check("and Apps", said(out, "from the card") == samples(APPS) == queued(out), out[-300:])
    out = b.arrow("right", None)
    check("a line never voiced is not spoken: the caption stands", "reader speak Blackcomb" in out and "voice:" not in out and len(spoke) == n, out[-300:])
    check("no kernel crash offline", "KERNEL CRASH" not in b.uart() and b.q.poll() is None, b.uart()[-400:])
    b.close(); b = None

    # 3. files that are not this line's are not played; a full folder starts again
    other = "Xiles, app, 1 of 16. Press Return to open."; assert len(other) == len(FILES)
    open(tmp + "/f", "wb").write(struct.pack("<4sHHI", b"JTV1", 2, len(other), samples(FILES)) + other.encode() + clip(FILES))
    whole = mt("mtype", "::JT/VOICE/" + name_of(APPS)).stdout; open(tmp + "/a", "wb").write(whole[:len(whole) - 500])
    for src, text in (("f", FILES), ("a", APPS)): mt("mcopy", "-o", tmp + "/" + src, "::JT/VOICE/" + name_of(text))
    n = len(spoke); b = Boot(True)
    out = b.arrow("right", "10.0.2.2 said 429")
    check("a file with other words under Files' name is not played", spoke[n:] == [FILES] and "from the card" not in out and "samples" not in out, (spoke[n:], out[-300:]))
    out = b.arrow("right", "10.0.2.2 said 429")
    check("nor one cut short", spoke[n + 1:] == [APPS] and "from the card" not in out and "samples" not in out, (spoke[n:], out[-300:]))
    refuse[0] = False
    b.arrow("left", "kept as"); n = len(spoke); last = ""
    for tile in range(2, 17): last = b.arrow("right", "kept as")
    LAST = spoke[-1]
    check("the whole dock was asked for, line by line", len(spoke) - n == 15 and " 16 of 16." in LAST, spoke[n:])
    names = kept()
    check("the folder filled, was emptied once and learned again (%d files now)" % len(names), b.uart().count("voice: the kept lines were full, and start again") == 1 and 0 < len(names) <= 14 and name_of(LAST) in names, (names, b.uart().count("were full")))
    b.arrow("left", "from the card"); n = len(spoke)
    out = b.arrow("right", "from the card")
    check("the last line is hers from the card", len(spoke) == n and said(out, "from the card") == samples(LAST) == queued(out), (spoke[n:], out[-300:]))
    check("no kernel crash at the end", "KERNEL CRASH" not in b.uart() and b.q.poll() is None, b.uart()[-400:])
    b.close(); b = None

    # 4. 30.64.0: the reader learns the dock ahead, with no key pressed
    os.unlink(card); build_card(card, False); mt("mmd", "::JT")
    open(tmp + "/r", "w").write("1"); mt("mcopy", tmp + "/r", "::JT/READER.TXT")
    env["READER_AHEAD"] = "2"
    r = subprocess.run(["make", "-C", arch, "TLS_TA=" + ca], env=env, capture_output=True, text=True, timeout=600)
    if r.returncode: print("FAIL: arch/arm64 does not build:\n" + r.stdout[-2000:] + r.stderr[-2000:]); sys.exit(1)
    flaky[0] = True; n = len(spoke); b = Boot(True)
    def whole(tile):   # that tile's file, read as soon as it is kept (the folder is emptied later): head, words, every sample
        end = time.time() + 90
        while time.time() < end:
            t = next((t for t in spoke[n:] if " %d of 16." % tile in t), None)
            if t and "voice: kept as " + name_of(t) in b.uart():
                return mt("mtype", "::JT/VOICE/" + name_of(t)).stdout == struct.pack("<4sHHI", b"JTV1", 2, len(t), samples(t)) + t.encode() + clip(t)
            time.sleep(0.3)
        return False
    check("a reply that dies halfway is not kept: the line is asked for again and kept whole", whole(3) and "3" in broke, (spoke[n:], b.uart()[-300:]))
    check("a fetch is under way for tile 5", stalled.wait(60), spoke[n:])
    time.sleep(1.0)
    for i in range(10): b.key("right")   # rests on tile 10, which the card lacks: the reader wants the network now
    check("a fetch stopped for somebody else is not kept either: the line is asked for again and kept whole", whole(5), (spoke[n:], b.uart()[-300:]))
    end = time.time() + 120
    while time.time() < end and b.uart().count("voice: kept as ") < 16: time.sleep(0.5)
    time.sleep(5); learned = spoke[n:]
    times = {i: sum(" %d of 16." % i in t for t in learned) for i in range(1, 17)}
    check("every dock line is fetched ahead, the two broken ones twice and the rest once", times == {i: 2 if i in (3, 5) else 1 for i in range(1, 17)}, (times, learned))
    check("and sixteen are kept", b.uart().count("voice: kept as ") == 16 and name_of(next(t for t in learned if " 16 of 16." in t)) in kept(), (kept(), b.uart()[-300:]))
    check("no kernel crash while learning", "KERNEL CRASH" not in b.uart() and b.q.poll() is None, b.uart()[-400:])
finally:
    if b: b.close()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # the next check builds for the real service
    shutil.rmtree(tmp, ignore_errors=True)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: the screen reader keeps each line her voice has said on the card, says it from there with no network and past a refusal, never plays a file that is not that line's, and a full folder starts again")

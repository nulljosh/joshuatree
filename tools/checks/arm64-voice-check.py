#!/usr/bin/env python3
"""ARM64 voice: Samantha's [[say TEXT]] is spoken on the Pi. A stand-in for Turing (turing_stub.py, over TLS) answers
`sam hi` with "[[say hello there]]" and serves /api/speak (0.4 s of a tone, 8-bit 16 kHz PCM); the Terminal must print the
caption, ask for {"text":"hello there","format":"pcm16"} with no Authorization, report "voice: 6400 samples at 16000 Hz"
and queue every sample into the app sound ring ("voice: queued 6400 samples"; virt has no PWM, audio.c drains into
nothing). The chat view's mouth moves with the clip. Then /api/speak says 429 and the caption stands alone.
Skips where clang, ld.lld, openssl or qemu is missing.
Usage: tools/checks/arm64-voice-check.py   (from the repo root)
"""
import http.server, json, math, re, os, shutil, socket, subprocess, sys, tempfile, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve
from sdcard import PART, build_card

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "openssl", "qemu-system-aarch64", "mcopy")):
    print("SKIP: clang, ld.lld, openssl, mtools or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = tempfile.mkdtemp()
sys.path.insert(0, os.path.join(root, "tools", "media"))
from musicfix import wav
SONG = 14                                            # seconds of 16-bit stereo, 28.0.0's own format
card = tmp + "/card.img"; build_card(card, False); open(tmp + "/SONG.WAV", "wb").write(wav(2, 16, 44100, SONG, (440, 660)))
for c in (["mmd", "::JT"], ["mmd", "::JT/MUSIC"], ["mcopy", tmp + "/SONG.WAV", "::JT/MUSIC/SONG.WAV"]):
    subprocess.run([c[0], "-i", "%s@@%d" % (card, PART * 512), *c[1:]], env=dict(os.environ, MTOOLS_SKIP_CHECK="1"), capture_output=True)
fails = []
def check(what, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + what + ("" if ok or not detail else " :: " + str(detail)))
    if not ok: fails.append(what)
CLIP = b"".join(int(15000 * math.sin(i / 5)).to_bytes(2, "little", signed=True) for i in range(6400))   # 30.24.0: signed 16-bit, as the service's pcm16
spoke, calls, refuse = [], [], [False]
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        raw = self.rfile.read(int(self.headers.get("Content-Length", "0"))); st, ct = 200, "application/json"
        if self.path == "/api/speak":
            spoke.append((self.headers.get("Authorization"), json.loads(raw)))
            st, ct, body = (429, "text/plain", b"busy") if refuse[0] else (200, "application/octet-stream", CLIP)
        else:   # the first turn speaks, the result turn ends the loop
            calls.append(self.path)
            text = "Sure.\n[[say hello there]]" if len(calls) % 2 else "Done."
            body = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": text}, "done": True}).encode()
        self.send_response(st); self.send_header("Content-Type", ct); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
hport, ca = serve(tmp, Service)

class Boot:
    def __init__(self):
        self.log, sock = tmp + "/uart", tmp + "/qmp"
        self.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                                   "-global", "virtio-mmio.force-legacy=false", "-netdev", "user,id=n", "-device",
                                   "virtio-net-device,netdev=n", "-device", "ramfb", "-device", "virtio-keyboard-device",
                                   "-drive", "if=none,id=card,format=raw,file=" + card, "-device", "virtio-blk-device,drive=card",
                                   "-display", "none", "-serial", "file:" + self.log, "-qmp", "unix:%s,server,nowait" % sock,
                                   "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if not self.wait_for("M2 input ready", 30): raise SystemExit("FAIL: did not boot: %r" % self.uart()[-600:])
        time.sleep(0.5)
        self.s = socket.socket(socket.AF_UNIX); self.s.settimeout(20); self.s.connect(sock); self.f = self.s.makefile("rw")
        self.f.readline(); self.cmd("qmp_capabilities")
        n = self.uart().count("terminal open"); self.key("f2")
        if not self.wait_for("terminal open", 10, n + 1): raise SystemExit("FAIL: F2 did not open the Terminal: %r" % self.uart()[-300:])
        time.sleep(0.4)
    def uart(self): return open(self.log, errors="replace").read() if os.path.exists(self.log) else ""
    def wait_for(self, text, secs, count=1):
        end = time.time() + secs
        while time.time() < end:
            if self.uart().count(text) >= count: return True
            time.sleep(0.1)
        return False
    def cmd(self, c, **a):
        self.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r: return r
    def key(self, *qcodes):
        self.cmd("send-key", keys=[{"type": "qcode", "data": k} for k in qcodes]); time.sleep(0.12)
    def ask(self, text):
        for ch in text: self.key("spc" if ch == " " else ch)
        self.key("ret")
    def close(self): self.q.kill(); self.q.wait()

try:
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # make does not see the service change
    env = dict(os.environ, SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(hport))
    r = subprocess.run(["make", "-C", arch, "TLS_TA=" + ca], env=env, capture_output=True, text=True, timeout=300)
    if r.returncode: print("FAIL: arch/arm64 does not build:\n" + r.stdout[-2000:] + r.stderr[-2000:]); sys.exit(1)
    b = Boot()
    if not b.wait_for("net dhcp 10.0.2.15", 20): check("DHCP leased an address", False, b.uart()[-300:])
    b.ask("sam hi")
    b.wait_for("voice: queued", 60); time.sleep(1)
    out = b.uart()
    check("the caption is printed", "say: hello there" in out, out[-500:])
    check("the service was asked for the text as pcm16 (30.24.0: eight bits crackled), no Authorization", spoke == [(None, {"text": "hello there", "format": "pcm16"})], repr(spoke))
    check("the clip's size is reported", "voice: 6400 samples at 16000 Hz" in out, out[-500:])
    check("every sample reached the sound ring", "voice: queued 6400 samples" in out, out[-500:])
    # the chat view: the face above the rows, the mouth moving with the clip
    b.ask("sam"); b.wait_for("face: on", 10); time.sleep(0.5)
    for ch in "hi": b.key(ch)
    b.key("ret")
    b.wait_for("voice: queued", 60, 2); time.sleep(2)
    outf = b.uart()[len(out):]
    mouths = sorted(set(int(m) for m in re.findall(r"face: mouth=(\d+)", outf)))
    check("the chat view drew the face", "face: on" in outf, outf[-300:])
    check("the mouth moved with her voice", len(mouths) >= 2 and max(mouths) > 0, repr(mouths) + outf[-300:])
    b.key("esc"); time.sleep(0.5)
    # 28.0.0: over a song. She waits for the second or so Music has queued, speaks alone, and the song goes on from there
    n = len(b.uart()); b.key("f1"); time.sleep(0.5)
    for ch in "music": b.key(ch)
    b.key("ret"); b.wait_for("music: library", 20); time.sleep(1); b.key("spc"); time.sleep(2)
    said = b.uart().count("voice: queued"); b.key("f2"); time.sleep(0.5)
    b.ask("sam hi"); b.wait_for("voice: queued", 60, said + 1); over = b.uart()[n:]
    b.wait_for("music: ended", SONG + 30); time.sleep(1.5); song = b.uart()[n:]
    streams = [(int(f), int(hz)) for f, hz in re.findall(r"audio: app stream (\d+) frames at (\d+) Hz", song)]
    check("she speaks while a song plays, not after it", "voice: queued 6400 samples" in over and "music: ended" not in over, song[-500:])
    check("her clip has the sound to itself, between two parts of the song", len(streams) > 2 and (6400, 16000) in streams[1:-1], streams)
    check("the song loses and repeats nothing", sum(f for f, hz in streams if hz == 44100) == SONG * 44100, streams)
    out = b.uart()
    refuse[0] = True
    b.ask("sam again")
    b.wait_for("voice: 10.0.2.2 said 429", 60); time.sleep(0.5)
    out2 = b.uart()[len(out):]
    check("a refusal leaves the caption and says so", "say: hello there" in out2 and "voice: 10.0.2.2 said 429" in out2 and "voice: queued" not in out2, out2[-400:])
    b.close()
finally:
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # no stand-in service left for the next build
    shutil.rmtree(tmp, ignore_errors=True)
if fails:
    print("FAIL: %d of the voice checks failed" % len(fails)); sys.exit(1)
print("PASS: [[say TEXT]] is fetched from the service's /api/speak and queued into the Pi's sound ring, between two parts of a song that is playing; a refusal leaves the caption")

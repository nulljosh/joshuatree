#!/usr/bin/env python3
"""ARM64 voice mode: double-tap Space and hold the second tap to talk to Samantha, release to send. The heartest kernel on QEMU virt (no
microphone: a tone stands in). QMP holds the key down: the UART must say "voice: listening" and "mic mark on", the
release must say "voice: released", "mic mark off", post whole 16-bit samples to /api/stt on a stand-in for Turing
(turing_stub.py, over TLS) with no Authorization and print "you: tell me a joke", which reaches its /api/chat as the
question; with /api/stt refusing (500) the Terminal says so and nothing is asked. The two taps leave no spaces: a line typed around the hold comes out
as "hi" alone. A quick double tap without the hold stays two spaces. Skips where clang, ld.lld, openssl or qemu is missing.
Usage: tools/checks/arm64-voicemode-check.py   (from the repo root)
"""
import http.server, json, os, shutil, socket, subprocess, sys, tempfile, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "openssl", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld, openssl or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = tempfile.mkdtemp()
fails = []
def check(what, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + what + ("" if ok or not detail else " :: " + detail))
    if not ok: fails.append(what)

calls, heard, refuse = [], [], [False]
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        raw = self.rfile.read(int(self.headers.get("Content-Length", "0"))); st, ct = 200, "text/plain"
        if self.path == "/api/stt":
            heard.append((self.headers.get("Authorization"), len(raw)))
            st, body = (500, b"busy") if refuse[0] else (400, b"bad body") if len(raw) % 2 or len(raw) < 8000 else (200, b"tell me a joke")
        else:
            calls.append((self.path, json.loads(raw)["messages"][-1]["content"])); ct = "application/json"
            body = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": "Here is one. DONEWORD"}, "done": True}).encode()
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
                                   "-display", "none", "-serial", "file:" + self.log, "-qmp", "unix:%s,server,nowait" % sock,
                                   "-kernel", os.path.join(arch, "hear-kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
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
    r = subprocess.run(["make", "-C", arch, "heartest", "TLS_TA=" + ca], env=env, capture_output=True, text=True, timeout=300)
    if r.returncode: print("FAIL: arch/arm64 `make heartest` does not build:\n" + r.stdout[-2000:] + r.stderr[-2000:]); sys.exit(1)
    b = Boot()
    def space(down): b.cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": "spc"}}}])
    if not b.wait_for("net dhcp 10.0.2.15", 20): check("DHCP leased an address", False, b.uart()[-300:])
    # a quick double tap is two spaces
    for ch in "ab": b.key(ch)
    space(True); time.sleep(0.05); space(False); time.sleep(0.1); space(True); time.sleep(0.05); space(False); time.sleep(0.1)
    b.key("c"); b.key("ret"); time.sleep(0.5)
    out = b.uart()
    check("a quick double tap stays two spaces", "% ab  c" in out, out[-300:])
    # tap, then hold: listening; release: sent
    for ch in "hi": b.key(ch)
    space(True); time.sleep(0.05); space(False); time.sleep(0.1)
    space(True)
    listening = b.wait_for("voice: listening", 5)
    time.sleep(0.8)
    out2 = b.uart()
    space(False)
    b.wait_for("DONEWORD", 60); time.sleep(1)
    out3 = b.uart()
    check("holding Space starts listening", listening and "mic mark on" in out2, out2[-300:])
    check("the level bar is drawn while held", "listening [" in out2 and "release to send" in out2, out2[-300:])
    check("the release sends the samples to the service, no Authorization", "voice: released" in out3 and len(heard) == 1 and heard[0][0] is None and heard[0][1] >= 8000, repr(heard) + out3[-300:])
    check("the words came back and reached sam", "you: tell me a joke" in out3 and calls == [("/api/chat", "tell me a joke")], repr(calls) + out3[-300:])
    check("the mic mark went away", "mic mark off" in out3, out3[-300:])
    b.key("ret"); time.sleep(0.5)
    out4 = b.uart()
    check("the taps left no spaces on the line", "% hi\n" in out4 and "% hi " not in out4, out4[-300:])
    # the service refusing: reported, and sam is not asked
    refuse[0] = True; del calls[:]; del heard[:]
    space(True); time.sleep(0.05); space(False); time.sleep(0.1)
    space(True); b.wait_for("voice: listening", 5, 2); time.sleep(0.6); space(False)
    b.wait_for("hear: no words", 30); time.sleep(0.5)
    out5 = b.uart()[len(out4):]
    check("a refusal is reported and sam is not asked", "hear: 10.0.2.2 said 500" in out5 and "hear: no words" in out5 and len(heard) == 1 and not calls, out5[-300:])
    b.close()
finally:
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # no stand-in service left for the next build
    shutil.rmtree(tmp, ignore_errors=True)
if fails:
    print("FAIL: %d of the voice mode checks failed" % len(fails)); sys.exit(1)
print("PASS: double-tap and hold Space listens with a mic mark and a level bar, the release sends the words to sam, a refusal stops there, and the taps leave no spaces")

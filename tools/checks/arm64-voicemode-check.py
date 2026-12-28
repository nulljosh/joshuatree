#!/usr/bin/env python3
"""ARM64 voice mode: double-tap Space and hold the second tap to talk to Samantha, release to send. The heartest kernel on QEMU virt (no
microphone: a tone stands in). QMP holds the key down: the UART must say "voice: listening" and "mic mark on", the
release must say "voice: released", "mic mark off", post whole 16-bit samples to /api/stt on a stand-in for Turing
(turing_stub.py, over TLS) with no Authorization and print "you: tell me a joke", which reaches its /api/chat as the
question; with /api/stt refusing (500) the Terminal says so and nothing is asked. The two taps leave no spaces: a line typed around the hold comes out
as "hi" alone. 30.19.0: a question she heard is answered out loud (/api/speak gets the whole answer once, and every sample is queued), a
typed one is not until `/voice on`; 30.29.2: in her window too it is double-tap and hold (Joshua), and it hushes her in the middle of a clip.
30.20.1: the words service is slow, as on the board's Wi-Fi: a key pressed while it has the recording is taken at once, the bottom row says
it is being sent, and Esc gives it up with nothing asked. Until then the desktop stood still from the release to the words.
30.61.1: the words so far are on the UART while Space is still held, the release asks her only once with all of it, and Restart
is confirmed with her window open.
Discriminating: hear_net called in one go from vm_poll and the key waits for the service. talk_begin never told the question was heard, or the hush left out, and a named case fails. A quick double tap without the hold stays two spaces. Skips where clang, ld.lld, openssl or qemu is missing.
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

calls, heard, spoke, refuse, slow, busy = [], [], [], [False], [0], [False]
words = []                 # what /api/stt says next
CLIP = b"".join(((i // 8 % 2) * 15000).to_bytes(2, "little", signed=True) for i in range(16000 * 12))   # twelve seconds, so there is time to talk over her
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        raw = self.rfile.read(int(self.headers.get("Content-Length", "0"))); st, ct = 200, "text/plain"
        if self.path == "/api/stt":
            heard.append((self.headers.get("Authorization"), len(raw)))
            if slow[0]: busy[0] = True; time.sleep(slow[0]); busy[0] = False
            st, body = (500, b"busy") if refuse[0] else (400, b"bad body") if len(raw) % 2 or len(raw) < 8000 else (200, words.pop(0) if words else b"tell me a joke")
        elif self.path == "/api/speak": spoke.append(json.loads(raw)); ct, body = "application/octet-stream", CLIP
        else:
            calls.append((self.path, json.loads(raw)["messages"][-1]["content"])); ct = "application/json"
            body = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": "Here is one. DONEWORD"}, "done": True}).encode()
        try:
            self.send_response(st); self.send_header("Content-Type", ct); self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body)
        except OSError: pass                              # she gave up on it (Esc)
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
    check("she says the answer out loud, all of it in one clip", b.wait_for("voice: 192000 samples", 20) and spoke == [{"text": "Here is one. DONEWORD", "format": "pcm16"}], repr(spoke))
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
    # 30.20.1: a slow words service does not hold the desktop
    def said():
        k = b.uart().count("voice: listening"); space(True); time.sleep(0.05); space(False); time.sleep(0.1)
        space(True); b.wait_for("voice: listening", 5, k + 1); time.sleep(0.6); space(False)
        end = time.time() + 20
        while not heard and time.time() < end: time.sleep(0.05)
    refuse[0] = False; slow[0] = 4; del calls[:]; del heard[:]; del spoke[:]; n, d = len(b.uart()), b.uart().count("DONEWORD")
    said(); b.key("shift"); time.sleep(0.4); mid, still = b.uart()[n:], busy[0]
    b.wait_for("DONEWORD", 60, d + 1); time.sleep(1); out6a = b.uart()[n:]
    check("a key is taken while the words service still has the recording", still and "key 42 down" in mid and "voice: sending" in mid, mid[-300:])
    check("and the words still reach her", "you: tell me a joke" in out6a and calls == [("/api/chat", "tell me a joke")], repr(calls) + out6a[-300:])
    del calls[:]; del heard[:]; n = len(b.uart())
    said(); b.key("esc"); time.sleep(0.5); gone = b.uart()[n:]
    while busy[0]: time.sleep(0.1)
    time.sleep(1.5); slow[0] = 0
    check("Esc gives it up, and nothing is asked", "hear: stopped" in gone and not calls and "you: " not in b.uart()[n:], repr(calls) + b.uart()[n:][-300:])
    # words while the key is still down
    del calls[:]; del heard[:]; n, k = len(b.uart()), b.uart().count("voice: listening"); d = b.uart().count("DONEWORD")
    space(True); time.sleep(0.05); space(False); time.sleep(0.1); space(True); b.wait_for("voice: listening", 5, k + 1)
    live = b.wait_for("voice: so far: tell me a joke", 12); held = b.uart()[n:]; space(False); b.wait_for("DONEWORD", 60, d + 1); time.sleep(2)
    check("the words show while Space is still held", live and "voice: released" not in held, held[-300:])
    check("and only the whole of it is asked", len(calls) == 1 and len(heard) >= 2, repr((calls, heard)))
    # released while a pass is still with the service: given up, and all of it is sent
    slow[0] = 4; del calls[:]; del heard[:]; n, k, d = len(b.uart()), b.uart().count("voice: listening"), b.uart().count("DONEWORD")
    space(True); time.sleep(0.05); space(False); time.sleep(0.1); space(True); b.wait_for("voice: listening", 5, k + 1)
    end = time.time() + 12
    while not busy[0] and time.time() < end: time.sleep(0.05)
    under_way = busy[0]; space(False); b.wait_for("DONEWORD", 60, d + 1); time.sleep(2); slow[0] = 0
    check("released with a pass under way, all of it is still asked, once", under_way and "you: tell me a joke" in b.uart()[n:] and len(calls) == 1 and len(heard) == 2, repr((under_way, calls, heard)) + b.uart()[n:][-300:])
    # a typed question is answered in writing, until she is told to talk
    refuse[0] = False; del spoke[:]; del calls[:]; n = b.uart().count("DONEWORD"); b.ask("sam hello"); b.wait_for("DONEWORD", 30, n + 1); time.sleep(2)
    check("a typed question is not answered out loud", len(calls) == 1 and not spoke, repr((calls, spoke)))
    b.ask("sam"); b.wait_for("face: on", 10); time.sleep(0.5)
    b.key("slash"); b.ask("voice on"); time.sleep(0.5); b.wait_for("voice: 192000 samples", 20, 2)
    check("/voice on says so, out loud", [x["text"] for x in spoke] == ["I'll answer out loud."], repr(spoke))
    n = b.uart().count("DONEWORD"); b.ask("hello again"); b.wait_for("DONEWORD", 30, n + 1); b.wait_for("voice: 192000 samples", 20, 3); time.sleep(1.5)
    check("then a typed question is, and the new question hushed her", [x["text"] for x in spoke][1:] == ["Here is one. DONEWORD"] and b.uart().count("voice: hushed") >= 1, repr(spoke) + b.uart()[-300:])
    n = len(b.uart()); b.key("ctrl", "alt", "delete"); time.sleep(0.8); asked = b.uart()[n:]; b.key("ret"); time.sleep(0.8); sure = b.uart()[n:]
    check("Restart is offered and confirmed with her window open", "Restart? Unsaved" in asked and "power: restart" in sure and "Wait for Samantha" not in sure, sure[-300:])
    n, k = len(b.uart()), b.uart().count("voice: listening"); space(True); time.sleep(0.05); space(False); time.sleep(0.1); space(True); on = b.wait_for("voice: listening", 5, k + 1); time.sleep(0.6); mid = b.uart()[n:]; space(False)
    check("in her window double-tap and hold listens, and it hushes her", on and "voice: hushed" in mid, mid[-300:])
    n = len(b.uart()); b.wait_for("voice: 192000 samples", 40, 4); time.sleep(1); out6 = b.uart()[n:]
    lips = [int(v) for v in __import__("re").findall(r"face: mouth=(\d+)", out6)]
    check("she answers that one, and her mouth moves with it", "you: tell me a joke" in out6 and len(spoke) == 3 and max(lips or [0]) >= 50, repr((spoke, lips)) + out6[-300:])
    b.key("esc"); time.sleep(0.5); out7 = b.uart()[n:]
    check("Esc hushes her and leaves", "voice: hushed" in out7 and "tui| closed" in out7, out7[-300:])
    n, k = len(b.uart()), b.uart().count("voice: 192000 samples"); b.ask("sam hello"); b.wait_for("voice: 192000 samples", 20, k + 1); time.sleep(1.5)
    b.key("meta_l", "w"); time.sleep(0.8); out8 = b.uart()[n:]
    check("closing the window hushes her too", len(spoke) == 4 and "terminal closed" in out8 and "voice: hushed" in out8, out8[-300:])
    # 30.65.0: F5 held is the talk key over whatever is in front, with her window closed
    def f5(down): b.cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": "f5"}}}])
    def say(text):   # one hold of F5 with these words at the other end: what the UART said from the press on
        words[:] = [text.encode()]; n = len(b.uart()); k = b.uart().count("voice: listening")
        f5(True); b.wait_for("voice: listening", 5, k + 1); time.sleep(0.8); f5(False)
        b.wait_for("you: " + text, 30); time.sleep(2.5)
        return b.uart()[n:]
    n, k = len(b.uart()), b.uart().count("voice: listening"); b.key("f5"); time.sleep(1)
    check("a tap of F5 does not listen", b.uart().count("voice: listening") == k and "key 63 down" in b.uart()[n:], b.uart()[n:][-300:])
    del calls[:]
    out9 = say("open notes")
    check("held with nothing open, F5 hears, and Notes opens", "voice: listening" in out9 and "you: open notes" in out9 and not calls, repr(calls) + out9[-400:])
    out10 = say("close this")
    check("with Notes in front F5 still hears, and closes it by voice", "you: close this" in out10 and "see: closing Notes" in out10, out10[-400:])
    b.close()
finally:
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # no stand-in service left for the next build
    shutil.rmtree(tmp, ignore_errors=True)
if fails:
    print("FAIL: %d of the voice mode checks failed" % len(fails)); sys.exit(1)
print("PASS: double-tap and hold Space listens with a mic mark and a level bar, the release sends the words to sam, a refusal stops there, and the taps leave no spaces; what she heard she answers out loud, a typed question only after /voice on, and a hold, Esc or closing her window hushes her; F5 held talks over an app in front")

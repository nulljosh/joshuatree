#!/usr/bin/env python3
"""15.5.0, v16 step 2 (arch/arm64/ask.c hear_direct): voice mode's samples go to the service `sam` asks, over the Pi's own
HTTPS, before the Mac's stt.py. The heartest kernel on QEMU virt (a tone stands in for the microphone), built naming a
service (SAM_HOSTED_HOST=10.0.2.2, a throwaway CA as TLS_TA) and with a relay token for the fallback.
  1. Hold Space, release: one POST /api/stt to the service with whole 16-bit samples and no Authorization, "you: open
     notes", then `sam` asks the same service /api/chat. The relay and its words service are never asked. The old
     ask.c (relay only) fails this.
  2. The service's /api/stt says 500: "hear: 10.0.2.2 said 500", "hear: trying the relay", and the relay's words win.
  3. 15.6.0, v16 step 3: `sam hi` gets [[say hello there]]; the Pi asks the service's /api/speak for {"text":"hello
     there","format":"pcm8"} and queues its 8-bit 16 kHz clip ("voice: 6400 samples at 16000 Hz"), the relay never asked.
  4. /api/speak says 429: "voice: 10.0.2.2 said 429" and the relay's /api/tts is asked instead.
Skips (exit 0) when clang, ld.lld, openssl or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-hear-direct-check.py   (from the repo root)
"""
import http.server, json, math, os, shutil, socket, ssl, subprocess, sys, tempfile, threading, time

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "openssl")):
    print("SKIP: clang, ld.lld, openssl or qemu-system-aarch64 not installed"); sys.exit(0)
fails = []
def check(what, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + what + ("" if ok or not detail else " :: " + str(detail)[-400:]), flush=True)
    if not ok: fails.append(what)

tmp = tempfile.mkdtemp(prefix="jt-hear-direct-")
def sh(*a): subprocess.run(a, cwd=tmp, check=True, capture_output=True)
sh("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "365", "-subj", "/CN=hear check CA",
   "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign,cRLSign", "-keyout", "ca.key", "-out", "ca.pem")
open(tmp + "/server.ext", "w").write("basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\n"
                                     "extendedKeyUsage=serverAuth\nsubjectAltName=DNS:10.0.2.2,IP:10.0.2.2\n")
sh("openssl", "req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=10.0.2.2", "-keyout", "s.key", "-out", "s.csr")
sh("openssl", "x509", "-req", "-in", "s.csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial", "-days", "30",
   "-sha256", "-extfile", "server.ext", "-out", "s.pem")

seen, mode, chat = [], {"stt": 200, "speak": 200}, []
class Service(http.server.BaseHTTPRequestHandler):   # Turing: /api/stt (raw PCM in, words out) and /api/chat
    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", "0")))
        seen.append((self.path, self.headers.get("Authorization"), len(body)))
        if self.path == "/api/speak":
            st, typ = mode["speak"], "application/octet-stream"
            spoke.append(json.loads(body)); out = bytes(128 + int(60 * math.sin(i / 5)) for i in range(6400))
        elif self.path == "/api/stt":
            st, out, typ = mode["stt"], b"open notes", "text/plain"
            if len(body) % 2 or len(body) < 8000: st, out = 400, b"bad body"
        else:
            st, typ = 200, "application/json"
            out = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": chat.pop(0) if chat else "Opening Notes. DONEWORD"}, "done": True}).encode()
        self.send_response(st); self.send_header("Content-Type", typ); self.send_header("Content-Length", str(len(out)))
        self.end_headers(); self.wfile.write(out)
    def log_message(self, *a): pass
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Service)
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(tmp + "/s.pem", tmp + "/s.key")
srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
threading.Thread(target=srv.serve_forever, daemon=True).start()

relay_calls, relay_heard, spoke = [], [], []
TOKEN = "hear-direct-check-token-0123456789"
class Relay(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        relay_calls.append((self.path, self.rfile.read(int(self.headers.get("Content-Length", "0")))))
        out = b"S 12345678-1234-1234-1234-123456789abc\nThe relay answered. DONEWORD"
        self.send_response(200); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(out)))
        self.send_header("Connection", "close"); self.end_headers(); self.wfile.write(out)
    def log_message(self, *a): pass
class Words(http.server.BaseHTTPRequestHandler):   # stt.py, the relay's port plus one
    def do_POST(self):
        relay_heard.append(len(self.rfile.read(int(self.headers.get("Content-Length", "0")))))
        out = b"relay words"
        self.send_response(200); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(out)))
        self.send_header("Connection", "close"); self.end_headers(); self.wfile.write(out)
    def log_message(self, *a): pass
def free_pair():
    for p in range(21000, 60000, 11):
        try:
            with socket.socket() as a, socket.socket() as b:
                a.bind(("127.0.0.1", p)); b.bind(("127.0.0.1", p + 1)); return p
        except OSError: continue
    sys.exit("no free port pair")
port = free_pair()
servers = [http.server.HTTPServer(("127.0.0.1", port), Relay), http.server.HTTPServer(("127.0.0.1", port + 1), Words)]
for s in servers: threading.Thread(target=s.serve_forever, daemon=True).start()
open(tmp + "/token", "w").write(TOKEN)

subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # make does not see the flags change
env = dict({k: v for k, v in os.environ.items() if not k.startswith(("CLAUDE_RELAY", "SAM_HOSTED", "JT_WIFI"))},
           SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(srv.server_address[1]),
           CLAUDE_RELAY_HOST="10.0.2.2", CLAUDE_RELAY_PORT=str(port), CLAUDE_RELAY_TOKEN_FILE=tmp + "/token")
r = subprocess.run(["make", "-C", arch, "heartest", "TLS_TA=" + tmp + "/ca.pem"], env=env, capture_output=True, text=True, timeout=600)
if r.returncode: print("FAIL: `make heartest` does not build:\n" + r.stdout[-1500:] + r.stderr[-1500:]); sys.exit(1)

log, sock = tmp + "/uart", tmp + "/qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                      "-global", "virtio-mmio.force-legacy=false", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                      "-device", "ramfb", "-device", "virtio-keyboard-device", "-display", "none", "-serial", "file:" + log,
                      "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "hear-kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
uart = lambda: open(log, errors="replace").read() if os.path.exists(log) else ""
def wait_for(text, secs, count=1):
    end = time.time() + secs
    while time.time() < end:
        if uart().count(text) >= count: return True
        time.sleep(0.1)
    return False
try:
    if not wait_for("M2 input ready", 60): print("FAIL: did not boot: %r" % uart()[-600:]); sys.exit(1)
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(20); s.connect(sock); f = s.makefile("rw"); f.readline()
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    cmd("qmp_capabilities")
    cmd("send-key", keys=[{"type": "qcode", "data": "f2"}]); wait_for("terminal open", 10); time.sleep(0.4)
    wait_for("net dhcp 10.0.2.15", 20)
    def space(down): cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": "spc"}}}])
    def talk(n):
        space(True); time.sleep(0.05); space(False); time.sleep(0.1); space(True)
        wait_for("voice: listening", 5, n); time.sleep(0.8); space(False)
        return wait_for("DONEWORD", 90, n)

    # 1: the service hears, and sam asks it
    done = talk(1); time.sleep(0.5); out = uart()
    stt = [x for x in seen if x[0] == "/api/stt"]
    check("the samples go to the service's /api/stt over HTTPS, whole 16-bit, no Authorization",
          "hear: asking 10.0.2.2" in out and len(stt) == 1 and stt[0][1] is None and stt[0][2] % 2 == 0 and stt[0][2] >= 8000, (seen, out[-300:]))
    check("the words come back and sam asks the same service", done and "you: open notes" in out and any(x[0] == "/api/chat" for x in seen), out[-300:])
    check("the relay and its words service are never asked", not relay_calls and not relay_heard, (relay_calls, relay_heard))

    # 2: the service refuses; the relay's words service answers
    mode["stt"] = 500; n0 = len(seen)
    done = talk(2); time.sleep(0.5); out = uart()
    check("a refusal is reported and the relay's words win",
          "hear: 10.0.2.2 said 500" in out and "hear: trying the relay" in out and relay_heard and "you: relay words" in out, out[-400:])

    def typed(t):
        for ch in t: cmd("send-key", keys=[{"type": "qcode", "data": "spc" if ch == " " else ch}]); time.sleep(0.1)
        cmd("send-key", keys=[{"type": "qcode", "data": "ret"}])
    # 3: [[say]] is spoken from the service's /api/speak
    del relay_calls[:]; chat[:] = ["Sure.\n[[say hello there]]", "Done."]
    n0 = uart().count("voice: queued"); typed("sam hi")
    wait_for("voice: queued", 60, n0 + 1); time.sleep(0.5); out = uart()
    check("[[say]] asks the service's /api/speak for pcm8 and queues its 16 kHz clip",
          spoke and spoke[-1] == {"text": "hello there", "format": "pcm8"} and "voice: 6400 samples at 16000 Hz" in out
          and "voice: queued 6400 samples" in out, (spoke, out[-300:]))
    check("the relay's /api/tts is never asked", not [c for c in relay_calls if c[0] == "/api/tts"], relay_calls)
    # 4: the service refuses the voice; the relay's /api/tts is asked
    mode["speak"] = 429; chat[:] = ["Sure.\n[[say hello there]]", "Done."]
    n0 = uart().count("say: hello there"); typed("sam hi")
    wait_for("say: hello there", 60, n0 + 1); time.sleep(3); out = uart()
    check("a refused voice is reported and the relay's /api/tts is asked",
          "voice: 10.0.2.2 said 429" in out and [c for c in relay_calls if c[0] == "/api/tts"], (relay_calls, out[-300:]))
finally:
    q.kill(); q.wait()
    for x in servers + [srv]: x.shutdown()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # no hosted-service objects left for the next build
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: voice mode hears and [[say]] speaks through the service over the Pi's own HTTPS (no relay), and each falls back to the relay when the service refuses")

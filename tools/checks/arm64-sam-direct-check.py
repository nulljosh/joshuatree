#!/usr/bin/env python3
"""Samantha with no Mac (14.1, arch/arm64/ask.c direct_post, samdirect.h): `sam` asks the AI service straight from the Pi
over its own HTTPS, in the chat shape Turing's servers take, and the Mac relay is only a fallback.

A stub of the service runs here over TLS (a throwaway CA passed as TLS_TA, a cert for 10.0.2.2), speaking both of
Turing's shapes: Ollama's on /api/chat (turing.jaybulb.com) and OpenAI's on /v1/chat/completions (Turing's serve.py, what
relay.py --turing calls). A fake relay (plain HTTP, the QEMU relay path) counts every call. Headless QEMU, keys through
QMP, the answers read off the UART.
  1. A dev build that names the service (SAM_HOSTED_HOST=10.0.2.2) and also has a relay token:
     a. `sam blink the light`: one POST /api/chat with Samantha's system text (it names [[note TEXT]] and [[led blink]]),
        the question last, no Authorization. Her answer ends with [[note hello from turing]] and [[led blink]]; the Pi
        runs both ("pi: hello from turing", "pi: no green light on QEMU") and sends the results back as step 2 with the
        whole conversation; her "Done." prints. The relay is never asked.
     b. a follow-up carries the history: system, the four turns before it, the new question.
     c. the service answers 500: "samantha: 10.0.2.2 said 500", "samantha: trying the relay", and the relay's answer.
     d. the next question goes to the service again with every turn before the failed one, and not the failed one.
  2. The mutation, the old relay path (ask_relay_steps calls post() alone): 1a must fail, so the check can tell.
  3. A build that names no service and has no token, with JT/SAMANTHA.TXT on the card (url= .../v1/chat/completions on
     the stub's port, token=): the Pi asks that path with "Authorization: Bearer TOKEN", reads OpenAI's reply shape,
     and never prints the token. Needs mtools; skipped (with a line) without them.
  4. A card whose SAMANTHA.TXT does not parse (an http:// url): `sam` says so, asks nobody, and never prints the file.
Skips (exit 0) when clang's aarch64 target, ld.lld, openssl or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-sam-direct-check.py   (from the repo root)
"""
import http.server, json, os, re, shutil, socket, ssl, subprocess, sys, tempfile, threading, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "openssl")):
    print("SKIP: clang, ld.lld, openssl or qemu-system-aarch64 not installed"); sys.exit(0)

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + (("  (" + str(detail)[-400:] + ")") if detail and not ok else ""), flush=True)
    if not ok: fails.append(name)
    return ok

tmp = tempfile.mkdtemp(prefix="jt-arm-direct-")
def sh(*args): subprocess.run(args, cwd=tmp, check=True, capture_output=True)
sh("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "365", "-subj", "/CN=direct check CA",
   "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign,cRLSign", "-keyout", "ca.key", "-out", "ca.pem")
open(tmp + "/server.ext", "w").write("basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\n"
                                     "extendedKeyUsage=serverAuth\nsubjectAltName=DNS:10.0.2.2,IP:10.0.2.2\n")
sh("openssl", "req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=10.0.2.2", "-keyout", "s.key", "-out", "s.csr")
sh("openssl", "x509", "-req", "-in", "s.csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial", "-days", "30",
   "-sha256", "-extfile", "server.ext", "-out", "s.pem")

# ---- the service stub: Turing's two chat shapes, scripted answers, every request kept ----
seen, script, mode, conns = [], [], {"status": 200}, [0]
class Service(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"   # 15.8.0: keeps the connection when the kernel asks (Connection: keep-alive), as Cloudflare does
    def setup(self): conns[0] += 1; super().setup()   # one per TLS connection, so one per handshake
    def do_POST(self):
        if mode.get("close"): self.close_connection = True; mode["close"] = False   # this reply, then the connection goes
        body = self.rfile.read(int(self.headers.get("Content-Length", "0")))
        seen.append((self.path, dict(self.headers), body.decode("utf-8", "replace")))
        text = script.pop(0) if script else "Nothing scripted."
        if self.path == "/v1/chat/completions":   # serve.py: OpenAI's shape, json.dumps' spaces and \u escapes
            out = json.dumps({"id": "x", "object": "chat.completion", "choices": [{"index": 0, "message": {"role": "assistant", "content": text}}]})
        else:                                     # the Worker: Ollama's shape, compact
            out = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": text}, "done": True}, separators=(",", ":"))
        out = out.encode()
        self.send_response(mode["status"]); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(out)))
        self.end_headers(); self.wfile.write(out)
    def log_message(self, *a): pass
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Service)
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(tmp + "/s.pem", tmp + "/s.key")
srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
threading.Thread(target=srv.serve_forever, daemon=True).start()
hport = srv.server_address[1]

# ---- the fake relay: the old path, counted ----
RELAY_TOKEN = "arm-direct-check-relay-token-0123456789"
relay_calls = []
class Relay(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        relay_calls.append(self.rfile.read(int(self.headers.get("Content-Length", "0"))))
        out = b"S 12345678-1234-1234-1234-123456789abc\nM Claude Haiku 5.5\nThe relay answered."
        self.send_response(200); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(out)))
        self.send_header("Connection", "close"); self.end_headers(); self.wfile.write(out)
    def log_message(self, *a): pass
relay = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Relay)
threading.Thread(target=relay.serve_forever, daemon=True).start()
token_file = tmp + "/relay-token"
open(token_file, "w").write(RELAY_TOKEN + "\n")

def build(service, relay_token):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("CLAUDE_RELAY", "SAM_HOSTED", "JT_WIFI"))}
    if service: env.update(SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(hport))
    if relay_token: env.update(CLAUDE_RELAY_HOST="10.0.2.2", CLAUDE_RELAY_PORT=str(relay.server_address[1]), CLAUDE_RELAY_TOKEN_FILE=token_file)
    else: env.update(CLAUDE_RELAY_TOKEN_FILE=tmp + "/no-such-token")
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
    r = subprocess.run(["make", "-C", arch, "kernel8.elf", "TLS_TA=" + tmp + "/ca.pem"], env=env, capture_output=True, text=True, timeout=600)
    if r.returncode: print("FAIL: arch/arm64 does not build:\n" + r.stdout[-2000:] + r.stderr[-2000:]); sys.exit(1)

class Boot:
    def __init__(self, name, card=None):
        self.log, sock = "%s/%s.uart" % (tmp, name), "%s/%s.qmp" % (tmp, name)
        drive = ["-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card"] if card else []
        self.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                                   "-global", "virtio-mmio.force-legacy=false", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                                   "-device", "ramfb", "-device", "virtio-keyboard-device", *drive, "-display", "none", "-serial", "file:" + self.log,
                                   "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "kernel8.elf")],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.watchdog = threading.Timer(240, self.q.kill); self.watchdog.daemon = True; self.watchdog.start()
        if not self.wait_for("M2 input ready", 60): self.close(); raise SystemExit("FAIL: %s did not boot: %r" % (name, self.uart()[-600:]))
        self.wait_for("net dhcp", 30); time.sleep(0.5)
        self.s = socket.socket(socket.AF_UNIX); self.s.settimeout(20); self.s.connect(sock); self.f = self.s.makefile("rw")
        self.f.readline(); self.cmd("qmp_capabilities")
        self.cmd("send-key", keys=[{"type": "qcode", "data": "f2"}])
        if not self.wait_for("terminal open", 10): raise SystemExit("FAIL: F2 did not open the Terminal: %r" % self.uart()[-300:])
        time.sleep(0.3)
    def uart(self): return open(self.log, errors="replace").read() if os.path.exists(self.log) else ""
    def wait_for(self, pattern, secs, since=0):
        end = time.time() + secs
        while time.time() < end:
            if re.search(pattern, self.uart()[since:]): return True
            time.sleep(0.1)
        return False
    def cmd(self, c, **a):
        self.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r: return r
    def ask(self, text):
        mark = len(self.uart())
        for ch in text: self.cmd("send-key", keys=[{"type": "qcode", "data": "spc" if ch == " " else ch}]); time.sleep(0.12)
        self.cmd("send-key", keys=[{"type": "qcode", "data": "ret"}])
        return mark
    def close(self): self.watchdog.cancel(); self.q.kill(); self.q.wait()

def msgs_of(req):
    try: return json.loads(req[2]).get("messages", [])
    except ValueError: return []

def act_turn(b, label=""):
    """1a: the question, her actions run on the Pi, the results back as step 2, her last word. True when all of it held."""
    del seen[:]; del relay_calls[:]
    script[:] = ["On it.\n[[note hello from turing]]\n[[led blink]]", "Done."]
    m = b.ask("sam blink the light"); b.wait_for(r"sam: Done\.|did not answer|said \d+|relay answered|no answer in", 90, m); time.sleep(0.5)
    out = b.uart()[m:]
    first = msgs_of(seen[0]) if seen else []
    ok = check(label + "one POST /api/chat to the service with Samantha's system text and the question last, no Authorization",
               len(seen) >= 1 and seen[0][0] == "/api/chat" and first and first[0].get("role") == "system"
               and "[[led blink]]" in first[0].get("content", "") and "[[note TEXT]]" in first[0].get("content", "")
               and first[-1] == {"role": "user", "content": "blink the light"} and "Authorization" not in seen[0][1], (seen[:1], out[-300:]))
    ok &= check(label + "her answer prints and both actions run on the Pi",
                "samantha: asking 10.0.2.2" in out and "sam: On it." in out and "pi: hello from turing" in out
                and "pi: no green light on QEMU" in out and "agent: step 2" in out, out[-500:])
    second = msgs_of(seen[1]) if len(seen) > 1 else []
    ok &= check(label + "step 2 sends the whole conversation with what the actions printed",
                [x.get("role") for x in second] == ["system", "user", "assistant", "user"]
                and "[[note hello from turing]]" in second[2].get("content", "")
                and "note hello from turing" in second[3].get("content", "") and "no light on QEMU" in second[3].get("content", ""), second[1:])
    ok &= check(label + "her last word prints and the relay is never asked", "sam: Done." in out and not relay_calls, (out[-300:], len(relay_calls)))
    return ok

try:
    # ---- 1. the service, with a relay token on the card as well ----
    build(service=True, relay_token=True)
    b = Boot("direct")
    try:
        act_turn(b)
        script[:] = ["Again, yes."]; n = len(seen); mode["close"] = True   # the service closes after this answer
        m = b.ask("sam and again"); b.wait_for(r"sam: Again|did not answer|said \d+", 60, m); out = b.uart()[m:]
        follow = msgs_of(seen[n]) if len(seen) > n else []
        check("a follow-up carries the history: system, the four turns before it, the new question",
              [x.get("role") for x in follow] == ["system", "user", "assistant", "user", "assistant", "user"]
              and follow[1]["content"] == "blink the light" and follow[4]["content"] == "Done." and follow[5]["content"] == "and again"
              and "sam: Again, yes." in out, (follow[1:], out[-200:]))
        check("15.8.0: the question, its action step and the follow-up share one TLS connection, one handshake",
              conns[0] == 1 and "tls: kept connection reused" in b.uart(), conns[0])
        mode["status"] = 500; script[:] = ["busy", "busy"]; del relay_calls[:]
        m = b.ask("sam hello"); b.wait_for(r"relay answered|no answer", 60, m); time.sleep(0.3); out = b.uart()[m:]
        check("a 500 from the service: it says so, then the relay answers as the fallback",
              "samantha: 10.0.2.2 said 500" in out and "samantha: trying the relay" in out and "sam: The relay answered." in out
              and len(relay_calls) == 1, out[-400:])
        check("15.8.0: a kept connection the service had closed is tried, then the question goes on a new one",
              conns[0] == 2 and out.count("tls: kept connection reused") == 1, (conns[0], out[-300:]))
        mode["status"] = 200; script[:] = ["Still here."]; n = len(seen)
        m = b.ask("sam still there"); b.wait_for(r"sam: Still here|did not answer|said \d+", 60, m); out = b.uart()[m:]
        after = msgs_of(seen[n]) if len(seen) > n else []
        check("after a failed question the service still has the conversation, without the failed question",
              [x.get("content") for x in after][1:2] == ["blink the light"] and after[-2:-1] == [{"role": "assistant", "content": "Again, yes."}]
              and after[-1] == {"role": "user", "content": "still there"} and not any(x.get("content") == "hello" for x in after)
              and "sam: Still here." in out, ([x.get("content", "")[:20] for x in after], out[-200:]))
        check("no fault", "KERNEL CRASH" not in b.uart(), b.uart()[-300:])
    finally: b.close()

    # ---- 2. the mutation: the old relay path. 1a must fail. ----
    src = os.path.join(arch, "ask.c"); orig = open(src).read()
    line = "int got = direct ? direct_post(sv, prompt, plen, reply, &ans) : post(prompt, plen, reply, &ans);"
    if orig.count(line) != 1: check("the mutation finds the direct_post call to cut", False, "ask_relay_steps changed; update the mutation")
    else:
        try:
            open(src, "w").write(orig.replace(line, "int got = post(prompt, plen, reply, &ans);"))
            build(service=True, relay_token=True)
        finally:
            open(src, "w").write(orig)
        b = Boot("mutant")
        try:
            before = len(fails)
            print("  (the mutation, the relay path alone: the next checks must fail)", flush=True)
            survived = act_turn(b, "MUTANT: ")
            del fails[before:]
            check("the mutation (the old relay path) is caught", not survived)
        finally: b.close()

    # ---- 3. the service named by the card's JT/SAMANTHA.TXT, with its token ----
    if not all(shutil.which(t) for t in ("mmd", "mcopy")):
        print("  SKIP: the card's SAMANTHA.TXT (no mtools)")
    else:
        from sdcard import PART, build_card
        TOKEN = "direct-check-service-token-0123456789"
        card = tmp + "/card.img"; build_card(card, False)
        conf = tmp + "/SAMANTHA.TXT"
        open(conf, "w").write("url=https://10.0.2.2:%d/v1/chat/completions\ntoken=%s\n" % (hport, TOKEN))
        MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
        for a in (["mmd", "::JT"], ["mcopy", conf, "::JT/SAMANTHA.TXT"]):
            subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env=MT, check=True)
        build(service=False, relay_token=False)
        b = Boot("card", card)
        try:
            del seen[:]; script[:] = ["It’s fine.\nYes."]
            m = b.ask("sam hello there"); b.wait_for(r"sam: It's fine|did not answer|said \d+|no token", 60, m); out = b.uart()
            req = seen[-1] if seen else ("", {}, "")
            check("the card's service: its path, its token as the bearer", req[0] == "/v1/chat/completions"
                  and req[1].get("Authorization") == "Bearer " + TOKEN and msgs_of(req)[-1].get("content") == "hello there", (req[0], list(req[1])))
            check("OpenAI's reply shape reads, the curly quote as ASCII", "sam: It's fine." in out and "Yes." in out, out[-300:])
            check("the token never reaches the screen or the UART", TOKEN not in out)
        finally: b.close()

        # ---- 4. a SAMANTHA.TXT that does not parse ----
        bad_card = tmp + "/bad.img"; build_card(bad_card, False)
        open(conf, "w").write("url=http://10.0.2.2:%d/api/chat\ntoken=%s\n" % (hport, TOKEN))
        for a in (["mmd", "::JT"], ["mcopy", "-o", conf, "::JT/SAMANTHA.TXT"]):
            subprocess.run([a[0], "-i", "%s@@%d" % (bad_card, PART * 512), *a[1:]], capture_output=True, env=MT, check=True)
        b = Boot("badcard", bad_card)
        try:
            del seen[:]
            m = b.ask("sam hello"); b.wait_for(r"no token|did not answer", 30, m); time.sleep(0.5); out = b.uart()
            check("a SAMANTHA.TXT that does not parse is said, nobody is asked, the file never shows",
                  "samantha: JT/SAMANTHA.TXT is not well formed, not used" in out[m:] and not seen and TOKEN not in out
                  and "http://10.0.2.2" not in out, out[m:][-300:])
        finally: b.close()
finally:
    srv.shutdown(); relay.shutdown()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
    shutil.rmtree(tmp, ignore_errors=True)
for m in fails: print("FAIL: " + m)
if fails: sys.exit(1)
print("PASS: `sam` asks the service from the Pi itself, runs her actions, keeps the conversation, falls back to the relay only when the service fails, and the old relay path is caught")

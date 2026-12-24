#!/usr/bin/env python3
"""Samantha on the Pi (14.1, arch/arm64/ask.c direct_post, samdirect.h): `sam` asks the AI service straight from the Pi
over its own HTTPS, in the chat shape Turing's servers take.

A stub of the service runs here over TLS (a throwaway CA passed as TLS_TA, a cert for 10.0.2.2), speaking both of
Turing's shapes: Ollama's on /api/chat (turing.jaybulb.com) and OpenAI's on /v1/chat/completions (Turing's serve.py).
Headless QEMU, keys through QMP, the answers read off the UART.
  1. A dev build that names the service (SAM_HOSTED_HOST=10.0.2.2):
     a. `sam blink the light`: one POST /api/chat with Samantha's system text (it names [[note TEXT]] and [[led blink]]),
        the question last, no Authorization. Her answer ends with [[note hello from turing]] and [[led blink]]; the Pi
        runs both ("pi: hello from turing", "pi: no green light on QEMU") and sends the results back as step 2 with the
        whole conversation; her "All done." prints.
     b. a follow-up carries the history: system, the four turns before it, the new question.
     c. the service answers 500: "samantha: 10.0.2.2 said 500", and nobody else is asked.
     d. the next question goes to the service again with every turn before the failed one, and not the failed one.
  2. A build that names no service, with JT/SAMANTHA.TXT on the card (url= .../v1/chat/completions on
     the stub's port, token=, model=): the Pi asks that path for that model with "Authorization: Bearer TOKEN", reads OpenAI's reply shape,
     and never prints the token. Needs mtools; skipped (with a line) without them.
  3. A card whose SAMANTHA.TXT does not parse (an http:// url): `sam` says so, asks nobody, and never prints the file.
  4. 30.35.0: a card that names a service, in a build that has a hosted one: P in Settings, Samantha turns to the hosted one,
     which gets neither the card's token nor the conversation so far, and it is still picked after a restart.
  5. 30.38.0: a card that names two services: P goes through both and the hosted one, and the second gets its own token and
     model, not the first one's conversation.
Skips (exit 0) when clang's aarch64 target, ld.lld, openssl or qemu-system-aarch64 is missing.
--live (18.2.1, live-smoke.yml, daily): instead of the stub, the Pi's own path to the real Turing: a build that names
turing.jaybulb.com:443 with only the public roots, real DNS and HTTPS through QEMU's network, `sam` asked the capital
of France. Her answer must print and say Paris, so a change on Turing's side that the Pi cannot read (the reply shape, the path, TLS)
turns the next morning's run red. Here a missing tool fails instead of skipping: a smoke test that skips proves nothing.
Usage: tools/checks/arm64-sam-direct-check.py [--live]   (from the repo root)
"""
import http.server, json, os, re, shutil, socket, ssl, subprocess, sys, tempfile, threading, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/arm64")
LIVE = "--live" in sys.argv[1:]
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "openssl")):
    print(("FAIL" if LIVE else "SKIP") + ": clang, ld.lld, openssl or qemu-system-aarch64 not installed"); sys.exit(1 if LIVE else 0)

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + (("  (" + str(detail)[-400:] + ")") if detail and not ok else ""), flush=True)
    if not ok: fails.append(name)
    return ok

tmp = tempfile.mkdtemp(prefix="jt-arm-direct-")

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
hport, ca = serve(tmp, Service)

def build(service, host="10.0.2.2", port=None, extra_ca=True):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("SAM_HOSTED", "JT_WIFI"))}
    if service: env.update(SAM_HOSTED_HOST=host, SAM_HOSTED_PORT=str(port or hport))
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
    r = subprocess.run(["make", "-C", arch, "kernel8.elf"] + (["TLS_TA=" + ca] if extra_ca else []), env=env, capture_output=True, text=True, timeout=600)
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
    del seen[:]
    script[:] = ["On it.\n[[note hello from turing]]\n[[led blink]]", "All done."]
    m = b.ask("sam blink the light"); b.wait_for(r"sam: All done\.|did not answer|said \d+|no answer in", 90, m); time.sleep(0.5)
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
    ok &= check(label + "her last word prints", "sam: All done." in out, out[-300:])
    return ok

if LIVE:   # ---- --live: the real Turing, by the Pi's own path, the public roots alone ----
    try:
        build(service=True, host="turing.jaybulb.com", port=443, extra_ca=False)
        b = Boot("live")
        try:
            # 27.0.0: a question only she can answer. It was "what is 2 plus 2" until 26.24.0 taught the Pi sums in words:
            # it said 4 by itself, Turing was never asked, and this went red. The question ends with her timing line.
            m = b.ask("sam what is the capital city of france")
            b.wait_for(r"(?m)^sam: \d+(\.\d+)?s \(find|did not answer|said \d+|no network", 150, m); time.sleep(2); out = b.uart()[m:]
            check("live: the Pi asks the real turing.jaybulb.com over its own HTTPS, and her answer, Paris, comes back",
                  "samantha: asking turing.jaybulb.com" in out and re.search(r"(?mi)^sam: .*\bparis\b", out)
                  and not re.search(r"did not answer|said \d+|no network", out), out[-900:])
        finally: b.close()
    finally:
        subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
        shutil.rmtree(tmp, ignore_errors=True)
    for m in fails: print("FAIL: " + m)
    if fails: sys.exit(1)
    print("PASS: the Pi's own path reaches the real Turing: DNS, HTTPS on the public roots, /api/chat, and her answer (Paris) prints")
    sys.exit(0)

try:
    # ---- 1. the service the build names ----
    build(service=True)
    b = Boot("direct")
    try:
        act_turn(b)
        script[:] = ["Again, yes."]; n = len(seen); mode["close"] = True   # the service closes after this answer
        time.sleep(6)   # 21.2.0: idle past 5 s, so the kept connection is probed before it is used
        m = b.ask("sam and again"); b.wait_for(r"sam: Again|did not answer|said \d+", 60, m); out = b.uart()[m:]
        follow = msgs_of(seen[n]) if len(seen) > n else []
        check("a follow-up carries the history: system, the four turns before it, the new question",
              [x.get("role") for x in follow] == ["system", "user", "assistant", "user", "assistant", "user"]
              and follow[1]["content"] == "blink the light" and follow[4]["content"] == "All done." and follow[5]["content"] == "and again"
              and "sam: Again, yes." in out, (follow[1:], out[-200:]))
        check("15.8.0: the question, its action step and the follow-up share one TLS connection, one handshake",
              conns[0] == 1 and "tls: kept connection reused" in b.uart(), conns[0])
        check("21.2.0: after 6 s idle the kept connection is probed, the service answers, and it is used",
              "tcp: keep-alive answered" in out and "tls: kept connection reused" in out, out[-300:])
        mode["status"] = 500; script[:] = ["busy", "busy"]; n = len(seen)
        m = b.ask("sam hello"); b.wait_for(r"said 500|no answer", 60, m); time.sleep(0.3); out = b.uart()[m:]
        check("a 500 from the service: it says so and asks once",
              "samantha: 10.0.2.2 said 500" in out and "busy" not in out and len(seen) == n + 1, (len(seen) - n, out[-400:]))
        check("21.2.0: a kept connection the service had closed is seen as gone (keep-alive) and the question goes on a new one",
              conns[0] == 2 and "tls: kept connection gone" in out and "tls: kept connection reused" not in out, (conns[0], out[-300:]))
        mode["status"] = 200; script[:] = ["Still here."]; n = len(seen)
        m = b.ask("sam still there"); b.wait_for(r"sam: Still here|did not answer|said \d+", 60, m); out = b.uart()[m:]
        after = msgs_of(seen[n]) if len(seen) > n else []
        check("after a failed question the service still has the conversation, without the failed question",
              [x.get("content") for x in after][1:2] == ["blink the light"] and after[-2:-1] == [{"role": "assistant", "content": "Again, yes."}]
              and after[-1] == {"role": "user", "content": "still there"} and not any(x.get("content") == "hello" for x in after)
              and "sam: Still here." in out, ([x.get("content", "")[:20] for x in after], out[-200:]))
        check("no fault", "KERNEL CRASH" not in b.uart(), b.uart()[-300:])
    finally: b.close()

    # ---- 2. the service named by the card's JT/SAMANTHA.TXT, with its token ----
    if not all(shutil.which(t) for t in ("mmd", "mcopy")):
        print("  SKIP: the card's SAMANTHA.TXT (no mtools)")
    else:
        from sdcard import PART, build_card
        TOKEN = "direct-check-service-token-0123456789"
        card = tmp + "/card.img"; build_card(card, False)
        conf = tmp + "/SAMANTHA.TXT"
        open(conf, "w").write("url=https://10.0.2.2:%d/v1/chat/completions\ntoken=%s\nmodel=maker/chat-1\n" % (hport, TOKEN))
        MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
        for a in (["mmd", "::JT"], ["mcopy", conf, "::JT/SAMANTHA.TXT"]):
            subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env=MT, check=True)
        build(service=False)
        b = Boot("card", card)
        try:
            del seen[:]; script[:] = ["It’s fine.\nYes."]
            m = b.ask("sam hello there"); b.wait_for(r"sam: It's fine|did not answer|said \d+|no service", 60, m); out = b.uart()
            req = seen[-1] if seen else ("", {}, "")
            check("the card's service: its path, its token as the bearer", req[0] == "/v1/chat/completions"
                  and req[1].get("Authorization") == "Bearer " + TOKEN and msgs_of(req)[-1].get("content") == "hello there", (req[0], list(req[1])))
            check("30.32.0: the card's model= is the model asked for", '"model":"maker/chat-1"' in req[2], req[2][:200])
            check("OpenAI's reply shape reads, the curly quote as ASCII", "sam: It's fine." in out and "Yes." in out, out[-300:])
            check("the token never reaches the screen or the UART", TOKEN not in out)
        finally: b.close()

        # ---- 3. a SAMANTHA.TXT that does not parse ----
        bad_card = tmp + "/bad.img"; build_card(bad_card, False)
        open(conf, "w").write("url=http://10.0.2.2:%d/api/chat\ntoken=%s\n" % (hport, TOKEN))
        for a in (["mmd", "::JT"], ["mcopy", "-o", conf, "::JT/SAMANTHA.TXT"]):
            subprocess.run([a[0], "-i", "%s@@%d" % (bad_card, PART * 512), *a[1:]], capture_output=True, env=MT, check=True)
        b = Boot("badcard", bad_card)
        try:
            del seen[:]
            m = b.ask("sam hello"); b.wait_for(r"no service|did not answer", 30, m); time.sleep(0.5); out = b.uart()
            check("a SAMANTHA.TXT that does not parse is said, nobody is asked, the file never shows",
                  "samantha: JT/SAMANTHA.TXT is not well formed, not used" in out[m:] and not seen and TOKEN not in out
                  and "http://10.0.2.2" not in out, out[m:][-300:])
        finally: b.close()

        # ---- 4. the picker in Settings, Samantha: the card's service or the hosted one ----
        build(service=True)
        b = Boot("pick", card)
        try:
            del seen[:]; script[:] = ["From the card."]
            m = b.ask("sam hello there"); b.wait_for(r"sam: From the card|did not answer|said \d+|no service", 60, m)
            check("30.35.0: a card that names a service is asked first", len(seen) == 1 and seen[0][0] == "/v1/chat/completions", [r[0] for r in seen])
            m = len(b.uart()); b.cmd("send-key", keys=[{"type": "qcode", "data": "f1"}]); time.sleep(0.12)
            b.ask("settings"); b.wait_for("settings open", 10, m)
            for _ in range(12):   # down to Samantha, the last section
                if "settings section 10 Samantha" in b.uart()[m:]: break
                b.cmd("send-key", keys=[{"type": "qcode", "data": "down"}]); time.sleep(0.3)
            b.cmd("send-key", keys=[{"type": "qcode", "data": "p"}])
            check("30.35.0: P in Settings, Samantha picks the hosted one and saves it",
                  b.wait_for(r"settings sam asks Samantha\n(?s:.*)settings saved", 10, m), b.uart()[m:][-300:])
            b.cmd("send-key", keys=[{"type": "qcode", "data": "esc"}]); time.sleep(0.5)
            b.cmd("send-key", keys=[{"type": "qcode", "data": "f2"}]); time.sleep(0.8)
            del seen[:]; script[:] = ["From the host."]
            m = b.ask("sam and again"); b.wait_for(r"sam: From the host|did not answer|said \d+|no service", 60, m)
            req = seen[0] if seen else ("", {}, "")
            check("30.35.0: then the hosted one is asked, without the card's token, model or the conversation the other had",
                  req[0] == "/api/chat" and "Authorization" not in req[1] and '"model":"samantha"' in req[2]
                  and [x.get("role") for x in msgs_of(req)] == ["system", "user"] and "hello there" not in req[2], (req[0], list(req[1]), msgs_of(req)[1:]))
            check("the token never reaches the UART there either", TOKEN not in b.uart())
            time.sleep(1)
        finally: b.close()
        b = Boot("picked", card)
        try:
            del seen[:]; script[:] = ["Still the host."]
            m = b.ask("sam and again"); b.wait_for(r"sam: Still the host|did not answer|said \d+|no service", 60, m)
            check("30.35.0: the pick survives a restart", len(seen) == 1 and seen[0][0] == "/api/chat", [r[0] for r in seen])
        finally: b.close()

        # ---- 5. a card that names two services: P goes on to the second, then to the hosted one ----
        TOKEN2 = "direct-check-second-token-9876543210"
        two_card = tmp + "/two.img"; build_card(two_card, False)
        open(conf, "w").write("url=https://10.0.2.2:%d/v1/chat/completions\ntoken=%s\nmodel=maker/chat-1\nnext\n"
                              "url=https://10.0.2.2:%d/v1/chat/completions\ntoken=%s\nmodel=maker/chat-2\n" % (hport, TOKEN, hport, TOKEN2))
        for a in (["mmd", "::JT"], ["mcopy", "-o", conf, "::JT/SAMANTHA.TXT"]):
            subprocess.run([a[0], "-i", "%s@@%d" % (two_card, PART * 512), *a[1:]], capture_output=True, env=MT, check=True)
        b = Boot("two", two_card)
        try:
            del seen[:]; script[:] = ["From the first."]
            m = b.ask("sam hello there"); b.wait_for(r"sam: From the first|did not answer|said \d+|no service", 60, m)
            check("30.38.0: a card that names two services asks its first", len(seen) == 1 and '"model":"maker/chat-1"' in seen[0][2], [r[2][:80] for r in seen])
            m = len(b.uart()); b.cmd("send-key", keys=[{"type": "qcode", "data": "f1"}]); time.sleep(0.12)
            b.ask("settings"); b.wait_for("settings open", 10, m)
            for _ in range(12):   # down to Samantha, the last section
                if "settings section 10 Samantha" in b.uart()[m:]: break
                b.cmd("send-key", keys=[{"type": "qcode", "data": "down"}]); time.sleep(0.3)
            for name in ("maker/chat-2", "Samantha", "maker/chat-1", "maker/chat-2"):
                n = len(b.uart()); b.cmd("send-key", keys=[{"type": "qcode", "data": "p"}])
                check("30.38.0: P goes on to " + name, b.wait_for(r"settings sam asks %s\n(?s:.*)settings saved" % name, 10, n), b.uart()[n:][-300:])
            b.cmd("send-key", keys=[{"type": "qcode", "data": "esc"}]); time.sleep(0.5)
            b.cmd("send-key", keys=[{"type": "qcode", "data": "f2"}]); time.sleep(0.8)
            del seen[:]; script[:] = ["From the second."]
            m = b.ask("sam and again"); b.wait_for(r"sam: From the second|did not answer|said \d+|no service", 60, m)
            req = seen[0] if seen else ("", {}, "")
            check("30.38.0: the second is asked with its own token and model, without the conversation the first had",
                  req[1].get("Authorization") == "Bearer " + TOKEN2 and '"model":"maker/chat-2"' in req[2] and "hello there" not in req[2], (req[0], list(req[1]), msgs_of(req)[1:]))
            check("neither token reaches the UART", TOKEN not in b.uart() and TOKEN2 not in b.uart())
        finally: b.close()
finally:
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
    shutil.rmtree(tmp, ignore_errors=True)
for m in fails: print("FAIL: " + m)
if fails: sys.exit(1)
print("PASS: `sam` asks the service from the Pi itself, runs her actions and keeps the conversation, and a card can name another service")

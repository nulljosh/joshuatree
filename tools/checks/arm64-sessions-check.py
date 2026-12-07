#!/usr/bin/env python3
"""The ARM Terminal's two F3 sessions and Samantha's slash commands, against a stand-in for Turing (turing_stub.py, TLS).

One QEMU boot; the stand-in keeps every request body and answers ANSWER1, ANSWER2... Typed at the Terminal, in order:
  1. /status before a question, /help, /bogus and /model (gone in 16.0.0) answer on the Pi and send nothing.
  2. `sam hi there` sends the question last; /status then says the service answered and one step was used.
  3. A second question carries the first and its answer; after /clear the next one starts a new conversation.
  4. F3 opens session 2 with a conversation of its own; back in session 1 the old one carries on. Unfinished typing stays
     with its session, clearing one leaves the other alone, and F3 does not move a request that is still running.
Headless; python subprocess timeouts throughout. Skips where clang, lld, openssl or qemu-system-aarch64 is missing.
"""
import http.server, json, os, shutil, socket, subprocess, sys, tempfile, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "openssl", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld, openssl or qemu-system-aarch64 not installed"); sys.exit(0)

tmp = tempfile.mkdtemp(prefix="jt-arm-sessions-")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + (("  (" + detail + ")") if detail and not ok else ""))
    if not ok: fails.append(name)

calls = []
holding = threading.Event()
release = threading.Event()
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        d = json.loads(self.rfile.read(int(self.headers.get("Content-Length", "0")))); calls.append([m["content"] for m in d["messages"][1:]])
        k = len(calls)
        if calls[-1][-1] == "hold": holding.set(); release.wait(10)
        body = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": "ANSWER%d" % k}, "done": True}).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
hport, ca = serve(tmp, Service)

class Boot:
    def __init__(self, name):
        self.log, sock = "%s/%s.uart" % (tmp, name), "%s/%s.qmp" % (tmp, name)
        self.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                                   "-global", "virtio-mmio.force-legacy=false", "-netdev", "user,id=n", "-device",
                                   "virtio-net-device,netdev=n", "-device", "ramfb", "-device", "virtio-keyboard-device",
                                   "-display", "none", "-serial", "file:" + self.log, "-qmp", "unix:%s,server,nowait" % sock,
                                   "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if not self.wait_for("M2 input ready", 30): raise SystemExit("FAIL: %s did not boot: %r" % (name, self.uart()[-600:]))
        time.sleep(0.5)
        self.s = socket.socket(socket.AF_UNIX); self.s.settimeout(20); self.s.connect(sock); self.f = self.s.makefile("rw")
        self.f.readline(); self.cmd("qmp_capabilities")
        n = self.uart().count("terminal open"); self.key("f2")   # the Terminal takes the typing; the Console is logs (docs/GUIDE.md)
        if not self.wait_for("terminal open", 10, n + 1): raise SystemExit("FAIL: F1 did not open the Terminal: %r" % self.uart()[-300:])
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
        for ch in text: self.key({" ": "spc", "/": "slash"}.get(ch, ch))
        self.key("ret")
    def close(self): self.q.kill(); self.q.wait()

def say(b, text, expect, secs=30):
    """Type one line, wait until `expect` shows up after it on the UART, return what the UART gained."""
    before = len(b.uart()); b.ask(text)
    ok = b.wait_for(expect, secs) if expect not in b.uart()[:before] else b.wait_for(expect, secs, b.uart()[:before].count(expect) + 1)
    time.sleep(0.6)
    return b.uart()[before:] if ok else "TIMEOUT " + b.uart()[before:]

try:
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # make does not see the service change
    env = dict(os.environ, SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(hport))
    r = subprocess.run(["make", "-C", arch, "TLS_TA=" + ca], env=env, capture_output=True, text=True, timeout=600)
    if r.returncode: print("FAIL: arch/arm64 does not build:\n" + r.stdout[-2000:] + r.stderr[-2000:]); sys.exit(1)
    b = Boot("model")
    try:
        if not b.wait_for("net dhcp 10.0.2.15", 20): check("DHCP leased an address", False, b.uart()[-300:])

        out = say(b, "/status", "steps used"); check("/status names the service, not tried yet", "status: service 10.0.2.2, not tried yet" in out and "steps used 0" in out, out[-400:])
        out = say(b, "/help", "/clear  new conversation"); check("/help lists the commands", "/status  the service, steps" in out, out[-400:])
        for gone in ("/bogus", "/model"):
            out = say(b, gone, "unknown command"); check(gone + " is refused in one line", "unknown command, try /help" in out, out[-300:])
        check("none of those were sent", not calls, repr(calls))

        say(b, "sam hi there", "ANSWER1")
        check("the question goes out as typed", calls == [["hi there"]], repr(calls))
        out = say(b, "/status", "steps used")
        check("/status says the service answered and one step was used", "status: last answer Samantha\n" in out and "10.0.2.2, answered last time" in out and "steps used 1" in out, out[-400:])
        say(b, "sam second", "ANSWER2")
        check("the conversation carries over", calls[1:] == [["hi there", "ANSWER1", "second"]], repr(calls[1:]))
        say(b, "/clear", "clear: new conversation"); say(b, "sam third", "ANSWER3")
        check("/clear starts a new conversation", calls[2:] == [["third"]], repr(calls[2:]))
        b.key("f3"); check("F3 opens session 2", b.wait_for("terminal session 2", 10))
        out = say(b, "/status", "steps used")
        check("session 2 starts fresh", "not tried yet" in out and "steps used 0" in out, out[-400:])
        say(b, "sam fourth", "ANSWER4")
        check("session 2 has its own conversation", calls[3:] == [["fourth"]], repr(calls[3:]))
        n1 = b.uart().count("terminal session 1"); b.key("f3"); check("F3 returns to session 1", b.wait_for("terminal session 1", 10, n1 + 1))
        say(b, "sam fifth", "ANSWER5")
        check("session 1 keeps its conversation", calls[4:] == [["third", "ANSWER3", "fifth"]], repr(calls[4:]))
        # A partially typed command belongs to the session where it began.
        for ch in "sam saved": b.key("spc" if ch == " " else ch)
        b.key("f3"); say(b, "/clear", "clear: new conversation")
        b.key("f3"); b.key("ret")
        check("unfinished text survives switching", b.wait_for("ANSWER6", 30) and len(calls) == 6 and calls[5][-1] == "saved", repr(calls[5:]))
        time.sleep(0.6); out = say(b, "/status", "steps used")
        check("clearing session 2 leaves session 1 alone", "steps used 3" in out and calls[5][0] == "third", out[-400:])
        before = b.uart().count("terminal session 2")
        b.ask("sam hold"); check("a slow request reaches the service", holding.wait(10))
        b.key("f3"); time.sleep(0.4)
        check("F3 cannot move a running request", b.uart().count("terminal session 2") == before)
        release.set(); check("the request finishes in its original session", b.wait_for("ANSWER7", 30))
    finally:
        b.close()
finally:
    release.set()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True, timeout=120)
    shutil.rmtree(tmp, ignore_errors=True)
if fails:
    print("FAIL: %d of the session checks failed" % len(fails)); sys.exit(1)
print("PASS: two F3 sessions keep their own conversation and typing, a running request stays put, and /status /help /clear run on the Pi")

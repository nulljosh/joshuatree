#!/usr/bin/env python3
"""`sam` answers fast: sums on the Pi, a 30 second limit, and a line that says where the time went.

One QEMU boot against a stand-in for Turing (turing_stub.py, over TLS):
  1. `sam 10+10` prints `sam: 20` with nothing sent (no request, no agent step); so do a bracketed power sum and
     "what is 1.5+1.5"; a sentence that merely contains digits still goes to the service.
  2. A real question prints the answer and one `sam: N.Ns (find a, tls b, wait c)` line on the UART, and its system text
     asks for one or two sentences.
  3. The service takes a question and never answers: `sam: no answer in 30s (10.0.2.2)` lands within the budget, it was
     asked once, the timing line follows and the prompt is free again (`sam 7*6` prints 42, no "still thinking").
Discriminating: send sums to the service and step 1 fails; leave ASK_TICKS at 180 s and the timeout line never comes.
Skips (exit 0) when clang's aarch64 target, ld.lld, openssl or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-samfast-check.py   (from the repo root)
"""
import http.server, json, os, re, shutil, socket, subprocess, sys, tempfile, threading, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "openssl")):
    print("SKIP: clang, ld.lld, openssl or qemu-system-aarch64 not installed"); sys.exit(0)

ANSWER = "found you on the line"
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + (("  (" + detail[-400:] + ")") if detail and not ok else ""), flush=True)
    if not ok: fails.append(name)

tmp = tempfile.mkdtemp(prefix="jt-arm-samfast-")
calls, stall_done = [], threading.Event()
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        msgs = json.loads(self.rfile.read(int(self.headers.get("Content-Length", "0"))))["messages"]; calls.append(msgs)
        if msgs[-1]["content"] == "stuck question": stall_done.wait(90); self.close_connection = True; return
        body = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": ANSWER}, "done": True}).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
hport, ca = serve(tmp, Service)

class Boot:
    def __init__(self, name):
        self.log, sock = "%s/%s.uart" % (tmp, name), "%s/%s.qmp" % (tmp, name)
        self.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                                   "-global", "virtio-mmio.force-legacy=false", "-netdev", "user,id=n",
                                   "-device", "virtio-net-device,netdev=n", "-device", "ramfb",
                                   "-device", "virtio-keyboard-device", "-display", "none", "-serial", "file:" + self.log,
                                   "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "kernel8.elf")],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if not self.wait_for("M2 input ready", 30): raise SystemExit("FAIL: %s did not boot: %r" % (name, self.uart()[-600:]))
        time.sleep(0.5)
        self.s = socket.socket(socket.AF_UNIX); self.s.settimeout(20); self.s.connect(sock); self.f = self.s.makefile("rw")
        self.f.readline(); self.cmd("qmp_capabilities")
        n = self.uart().count("terminal open"); self.key("f2")
        if not self.wait_for("terminal open", 10, n + 1): raise SystemExit("FAIL: F2 did not open the Terminal")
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
    SHIFT = {"+": ("shift", "equal"), "*": ("shift", "8"), "^": ("shift", "6"), "(": ("shift", "9"), ")": ("shift", "0"), "?": ("shift", "slash"),
             "-": ("minus",), "/": ("slash",), ".": ("dot",), " ": ("spc",)}
    def type(self, text):
        for ch in text: self.key(*self.SHIFT.get(ch, (ch,)))
        self.key("ret")
    def line(self, text, until, secs=60):   # types `sam TEXT`, waits for `until` to show after it; returns what printed since
        mark = len(self.uart()); self.type("sam " + text)
        end = time.time() + secs
        while time.time() < end and until not in self.uart()[mark:]: time.sleep(0.1)
        time.sleep(0.8)
        return self.uart()[mark:]
    def close(self): self.q.kill(); self.q.wait()

TIMING = re.compile(r"sam: \d+\.\ds \(find \d+\.\d, tls \d+\.\d, wait \d+\.\d\)")
try:
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True, timeout=120)   # make does not see the service change
    env = dict(os.environ, SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(hport))
    r = subprocess.run(["make", "-C", arch, "TLS_TA=" + ca], env=env, capture_output=True, text=True, timeout=600)
    if r.returncode: print("FAIL: arch/arm64 does not build:\n" + r.stdout[-2000:] + r.stderr[-2000:]); sys.exit(1)
    b = Boot("one")
    try:
        check("DHCP leased an address", b.wait_for("net dhcp 10.0.2.15 gw 10.0.2.2", 20), b.uart()[-300:])
        # 1. sums stay on the Pi
        for text, want in (("10+10", "sam: 20\n"), ('"2*(3+4)^2"', "sam: 98\n"), ("what is 1.5+1.5?", "sam: 3\n")):
            out = b.line(text, want, 15)
            check("sam %s prints %s on the Pi" % (text, want.strip()), want in out and "thinking" not in out, out[-200:])
        check("... with nothing sent", not calls and "agent: step" not in b.uart(), repr(calls))
        # 2. a real question
        out = b.line("hello there 2 friends", ANSWER)
        check("a sentence with digits goes to the service and is answered", ANSWER in out and len(calls) == 1, out[-300:])
        check("the timing line prints once", len(TIMING.findall(out)) == 1, out[-300:])
        check("the request asked for one or two sentences", bool(calls) and "one or two sentences" in calls[0][0]["content"], repr(calls)[-300:])
        # 3. a service that never answers
        t0 = time.time(); mark = len(b.uart())
        b.type("sam stuck question")
        ok = b.wait_for("sam: no answer in 30s (10.0.2.2)", 60)
        took = time.time() - t0
        time.sleep(0.8); out = b.uart()[mark:]
        check("a stalled service ends with sam: no answer in 30s (10.0.2.2)", ok, out[-300:])
        check("... inside the budget (30 s plus connect time)", ok and 25 < took < 45, "%.1fs" % took)
        check("... asked once, never twice", len(calls) == 2, repr(len(calls)))
        check("... and the timing line follows", bool(TIMING.search(out)), out[-300:])
        out = b.line("7*6", "sam: 42\n", 15)
        check("the prompt is free again: sam 7*6 prints 42 and not still thinking", "sam: 42\n" in out and "still thinking" not in out, out[-200:])
    finally:
        b.close()
finally:
    stall_done.set()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True, timeout=120)
    shutil.rmtree(tmp, ignore_errors=True)
if fails:
    print("FAIL: %d of the samfast checks failed" % len(fails)); sys.exit(1)
print("PASS: sums run on the Pi, a stalled service ends at 30 seconds, and every question prints where its time went")

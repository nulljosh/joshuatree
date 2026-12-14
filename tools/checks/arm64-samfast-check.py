#!/usr/bin/env python3
"""`sam` answers fast: sums on the Pi, a 30 second limit, and a line that says where the time went.

One QEMU boot against a stand-in for Turing (turing_stub.py, over TLS):
  1. `sam 10+10` prints `sam: 20` with nothing sent (no request, no agent step); so do a bracketed power sum and
     "what is 1.5+1.5"; a sentence that merely contains digits still goes to the service.
  2. A real question prints the answer and one `sam: N.Ns (find a, tls b, wait c)` line on the UART, and its system text
     asks for one or two sentences.
  3. The service takes a question and never answers: `sam: no answer in 30s (10.0.2.2)` lands within the budget, it was
     asked once, the timing line follows and the prompt is free again (`sam 7*6` prints 42, no "still thinking").
  4. 26.21.0, a card with ann and bob: ann asks, signs out before the answer, bob signs in. The answer never shows and
     bob's own question works.
Discriminating: send sums to the service and step 1 fails; leave ASK_TICKS at 180 s and the timeout line never comes; leave sam_drop out of
ask_forget and bob reads ann's answer.
Skips (exit 0) when clang's aarch64 target, ld.lld, openssl or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-samfast-check.py   (from the repo root)
"""
import hashlib, http.server, json, os, re, shutil, socket, subprocess, sys, tempfile, threading, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve
from sdcard import PART, build_card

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
calls, stall_done, late = [], threading.Event(), threading.Event()
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        msgs = json.loads(self.rfile.read(int(self.headers.get("Content-Length", "0"))))["messages"]; calls.append(msgs)
        if msgs[-1]["content"] == "stuck question": stall_done.wait(90); self.close_connection = True; return
        if msgs[-1]["content"] == "late question": late.wait(90)
        body = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": "only for ann" if late.is_set() else ANSWER}, "done": True}).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
hport, ca = serve(tmp, Service)

class Boot:
    def __init__(self, name, card=None):
        self.log, sock = "%s/%s.uart" % (tmp, name), "%s/%s.qmp" % (tmp, name)
        self.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                                   "-global", "virtio-mmio.force-legacy=false", "-netdev", "user,id=n",
                                   "-device", "virtio-net-device,netdev=n", "-device", "ramfb",
                                   "-device", "virtio-keyboard-device", "-display", "none", "-serial", "file:" + self.log,
                                   "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "kernel8.elf")]
                                  + (["-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card"] if card else []),
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if not self.wait_for("M2 input ready", 30): raise SystemExit("FAIL: %s did not boot: %r" % (name, self.uart()[-600:]))
        time.sleep(0.5)
        self.s = socket.socket(socket.AF_UNIX); self.s.settimeout(20); self.s.connect(sock); self.f = self.s.makefile("rw")
        self.f.readline(); self.cmd("qmp_capabilities")
        if card: self.sign_in("ann", "hunter22")
        self.terminal(name)
    def sign_in(self, who, pw):
        n = self.uart().count("login: desktop up")
        for t in (who, pw): self.type(t)
        if not self.wait_for("login: desktop up", 60, n + 1): raise SystemExit("FAIL: %s did not sign in: %r" % (who, self.uart()[-400:]))
        time.sleep(0.5)
    def terminal(self, name):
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
        for text, want in (("10+10", "sam: 20\n"), ('"2*(3+4)^2"', "sam: 98\n"), ("what is 1.5+1.5?", "sam: 3\n"), ("nine plus ten", "sam: 19\n")):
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
        time.sleep(4); b.type("echo awake"); time.sleep(3)
        seen = b.uart()[mark:]; after = seen.split("stuck question")[-1]
        check("26.21.0: the desktop runs while she thinks: a command typed meanwhile answers before she does",
              "\nawake" in after and "no answer in 30s" not in seen, seen[-300:])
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
    # 4. a sign-out while she thinks: the answer is nobody's
    if not (shutil.which("mmd") and shutil.which("mcopy")): print("  skip: the sign-out case wants mtools")
    else:
        card, mt = os.path.join(tmp, "card.img"), dict(os.environ, MTOOLS_SKIP_CHECK="1"); build_card(card, False)
        with open(os.path.join(tmp, "users"), "w") as f:
            for who, pw in (("ann", "hunter22"), ("bob", "bobpass44")):
                f.write("%s:p2:1000:%s:%s\n" % (who, (who * 8)[:16].encode().hex(), hashlib.pbkdf2_hmac("sha256", pw.encode(), (who * 8)[:16].encode(), 1000, 32).hex()))
        for a in (["mmd", "::JT"], ["mcopy", os.path.join(tmp, "users"), "::JT/USERS.TXT"]): subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512)] + a[1:], env=mt, capture_output=True)
        b = Boot("two", card)
        try:
            check("ann's Pi is on the network", b.wait_for("net dhcp 10.0.2.15 gw 10.0.2.2", 20), b.uart()[-300:])
            n = len(calls); b.type("sam late question")
            end = time.time() + 20
            while time.time() < end and len(calls) == n: time.sleep(0.1)
            check("ann's question is with the service", len(calls) == n + 1, b.uart()[-300:])
            b.type("logout")
            check("signing out drops it", b.wait_for("sam: dropped, signed out", 10) and b.wait_for("login: screen up", 10, 2), b.uart()[-400:])
            b.sign_in("bob", "bobpass44"); mark = len(b.uart()); late.set(); b.terminal("bob"); time.sleep(4)
            check("the answer never reaches bob", "only for ann" not in b.uart() and not TIMING.search(b.uart()[mark:]), b.uart()[mark:])
            out = b.line("hello", "only for ann", 30)
            check("bob's own question is answered, with nothing of ann's in it", "only for ann" in out and len(calls[-1]) == 2 and calls[-1][-1]["content"] == "hello", repr(calls[-1])[-300:])
        finally:
            b.close()
finally:
    stall_done.set(); late.set()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True, timeout=120)
    shutil.rmtree(tmp, ignore_errors=True)
if fails:
    print("FAIL: %d of the samfast checks failed" % len(fails)); sys.exit(1)
print("PASS: sums run on the Pi, a stalled service ends at 30 seconds, and every question prints where its time went")

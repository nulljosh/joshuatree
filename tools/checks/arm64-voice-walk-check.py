#!/usr/bin/env python3
"""ARM64, 40's gate: every app is opened and closed by spoken commands alone. F5 held is the talk key (30.65.0); /api/stt on a
stand-in for Turing says "open X", then "close this". An app passes when the close names it, and Samantha's service is never
asked: the Pi does both itself. The names come from the kernel's own tables, so a new app is walked the day it lands.
Discriminating: drop the kernel windows from see_close (samsee.h) and Settings, Clock, Brick, Blackcomb and Calculator fail.
Skips where clang, ld.lld, openssl or qemu is missing. Usage: tools/checks/arm64-voice-walk-check.py [App ...]
"""
import http.server, json, os, re, shutil, socket, subprocess, sys, tempfile, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from turing_stub import serve

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "openssl", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld, openssl or qemu-system-aarch64 not installed"); sys.exit(0)

def names(path, var):
    body = re.search(var + r"\[[^\]]*\] = \{([^}]*)\}", open(os.path.join(arch, path)).read()).group(1)
    return re.findall(r'"([^"]*)"', body)
titled = {"Finder": "Files"}   # the window's own title, where it is not the name said
called = {"Hamurabi": "Hamurapi", "Vice": "Vancouver Vice", "Hohohorde": "Ho Ho Horde", "Lantern": "Lantern Jack"}   # keys.c spot_name
# The dock less the Launchpad, the Terminal and Samantha (hers is the window voice lives in) and the Trash (a place in Finder)
apps = [a for a in names("crash.c", "dock_names") if a not in ("Apps", "Files", "Terminal", "Samantha", "Trash")]
apps += ["Finder", "Clock", "Brick", "Music", "Blackcomb", "Books", "Calculator"] + [called.get(a, a) for a in names("windows.c", "game_names")]
if sys.argv[1:]: apps = sys.argv[1:]

tmp = tempfile.mkdtemp()
words, asked = [], []
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        raw = self.rfile.read(int(self.headers.get("Content-Length", "0"))); ct = "text/plain"
        if self.path == "/api/stt": body = words[0] if words else b""
        elif self.path == "/api/speak": ct, body = "application/octet-stream", bytes(3200)   # a tenth of a second of quiet
        else: asked.append(json.loads(raw)["messages"][-1]["content"]); ct, body = "application/json", b'{"message":{"role":"assistant","content":"no"},"done":true}'
        try:
            self.send_response(200); self.send_header("Content-Type", ct); self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body)
        except OSError: pass
    def log_message(self, *a): pass
hport, ca = serve(tmp, Service)

log, sock = tmp + "/uart", tmp + "/qmp"
def uart(): return open(log, errors="replace").read() if os.path.exists(log) else ""
def wait_for(found, secs):
    end = time.time() + secs
    while time.time() < end:
        if found(): return True
        time.sleep(0.1)
    return False

q = None
try:
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # make does not see the service change
    env = dict(os.environ, SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(hport))
    r = subprocess.run(["make", "-C", arch, "heartest", "TLS_TA=" + ca], env=env, capture_output=True, text=True, timeout=300)
    if r.returncode: print("FAIL: arch/arm64 `make heartest` does not build:\n" + r.stdout[-2000:] + r.stderr[-2000:]); sys.exit(1)
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                          "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n", "-device", "ramfb", "-device", "virtio-keyboard-device",
                          "-display", "none", "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock,
                          "-kernel", os.path.join(arch, "hear-kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if not wait_for(lambda: "M2 input ready" in uart() and "net dhcp 10.0.2.15" in uart(), 40): raise SystemExit("FAIL: did not boot: %r" % uart()[-600:])
    s = socket.socket(socket.AF_UNIX); s.settimeout(20); s.connect(sock); f = s.makefile("rw"); f.readline()
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
        while "return" not in (r := json.loads(f.readline())) and "error" not in r: pass
        if "error" in r: raise SystemExit("FAIL: QEMU refused %s: %r" % (c, r))
    cmd("qmp_capabilities")
    def f5(down): cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": "f5"}}}])
    def say(text):   # one hold of F5 with these words at the other end; what the UART said from then on
        words[:] = [text.encode()]; n = len(uart())
        for _ in range(20):   # a hold while her last answer is still on its way does nothing, so hold again
            f5(True)
            if wait_for(lambda: "voice: listening" in uart()[n:], 1.5): break
            f5(False); time.sleep(0.5)
        time.sleep(0.6); f5(False)
        wait_for(lambda: "you: " + text in uart()[n:], 20); time.sleep(1.2)
        return uart()[n:]
    bad = []
    for app in apps:
        n = len(asked)
        opened = say("open " + app.lower()); shut = say("close this")
        ok = len(asked) == n and re.search(r"see: closing %s|%s closed|Closing %s\." % (titled.get(app, app), app.lower(), app), shut, re.I)
        print(("  ok: " if ok else "  FAIL: ") + app + ("" if ok else " :: " + (opened[-250:] + " || " + shut[-250:]).replace("\n", " | ")), flush=True)
        if not ok: bad.append(app)
    if bad: print("FAIL: not driven by voice alone: " + ", ".join(bad)); sys.exit(1)
    print("PASS: all %d apps open and close by spoken commands, none asking Samantha's service" % len(apps))
finally:
    if q: q.kill(); q.wait()

#!/usr/bin/env python3
"""A long article keeps its styles on the Pi (2026-12-19, Joshua: Wikipedia came with no styles).

A page the size of a long Wikipedia article (1.7 MB, some 13,000 elements) with a linked sheet, served from the host and
opened in a Blackcomb window. With the board's 48 MiB heap the page engine takes it, fetches its sheet and lays it out; with the
emulator's usual 32 MiB it says "web: page too big for the engine", which is what the board said, so the page is big enough to tell.
Skips (exit 0) when clang's aarch64 target, ld.lld or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-bigpage-check.py   (from anywhere)"""
import http.server, json, os, shutil, socket, subprocess, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
arch = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "arch", "arm64"))
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")): print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = scratch_dir("arm64-bigpage"); fails = []
PAGE = b"<html><head><title>Long</title><link rel=stylesheet href=/s.css></head><body>" + b"".join(
    b'<p class="para n%d">The %dth paragraph of a long article, with a <a href="/wiki/Some_other_article_%d" title="Some other article">link in it</a> and words after.</p>\n' % (i % 50, i, i) for i in range(6500)) + b"x" * 500000 + b"</body></html>"
CSS = b".para { color: #123456 }\n" * 40
class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        b = CSS if self.path == "/s.css" else PAGE
        self.send_response(200); self.send_header("Content-Type", "text/css" if b is CSS else "text/html"); self.send_header("Content-Length", str(len(b))); self.end_headers(); self.wfile.write(b)
    def log_message(self, *a): pass
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler); threading.Thread(target=srv.serve_forever, daemon=True).start()

def load(name, *flags):   # what the UART said about the page
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
    b = subprocess.run(["make", "-C", arch, "kernel8.elf", *flags], capture_output=True, text=True, timeout=900)
    if b.returncode: print((b.stdout + b.stderr)[-1500:]); sys.exit("FAIL: arch/arm64 does not build")
    log, sock = os.path.join(tmp, name + ".uart"), os.path.join(tmp, name)
    uart = lambda: open(log, errors="replace").read() if os.path.exists(log) else ""
    def wait(text, secs, after=0):
        end = time.time() + secs
        while time.time() < end:
            if any(t in uart()[after:] for t in text): return True
            time.sleep(.1)
        return False
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "1280", "-global", "virtio-mmio.force-legacy=false", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                          "-device", "ramfb", "-device", "virtio-keyboard-device", "-display", "none", "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        if not wait(["M2 input ready"], 60): sys.exit("FAIL: did not boot: %r" % uart()[-600:])
        time.sleep(.5); s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(sock); f = s.makefile("rw"); f.readline()
        def cmd(n, **a):
            f.write(json.dumps({"execute": n, "arguments": a}) + "\n"); f.flush()
            while True:
                r = json.loads(f.readline())
                if "return" in r or "error" in r: return
        def key(*k): cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k]); time.sleep(.12)
        cmd("qmp_capabilities"); wait(["net dhcp"], 30); key("f1"); time.sleep(.5)
        for ch in "browser": key(ch)
        key("ret"); wait(["browser open"], 10); time.sleep(.5); at = len(uart())
        for ch in "http://10.0.2.2:%d/long" % srv.server_port: key(*{" ": ("spc",), ".": ("dot",), "/": ("slash",), ":": ("shift", "semicolon")}.get(ch, (ch,)))
        key("ret"); wait(["web: laid out", "web: page too big", "web: styles did not fit"], 120, at); time.sleep(.5); return uart()[at:]
    finally: q.kill(); q.wait()
def check(what, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + what + ("" if ok else " -- " + repr(detail[-400:])), flush=True)
    if not ok: fails.append(what)
try:
    print("  a page of %d bytes" % len(PAGE)); out = load("board", "MAINFLAGS=-DHEAP_SIZE=50331648UL")
    check("with the board's heap the engine takes the page, fetches its sheet and lays it out", "web: sheet 1 fetched, %d bytes" % len(CSS) in out and "web: laid out at" in out and "too big" not in out, "\n".join(l for l in out.split("\n") if l.startswith(("web:", "heap", "nettask"))) or out)
    out = load("small"); check("with the emulator's it is too big, as it was on the board", "web: page too big for the engine" in out, out)
finally: subprocess.run(["make", "-C", arch, "clean"], capture_output=True); shutil.rmtree(tmp, ignore_errors=True)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: a 1.7 MB article fits the board's page engine, with its linked sheet")

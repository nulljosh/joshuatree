#!/usr/bin/env python3
"""30.53.0: one jaybulb.com sign-in for the Pi (arch/arm64/jaybulb.h, Settings > Users > jaybulb.com account).

An HTTPS server here plays jaybulb.com, under a CA made for this run, and QEMU's build signs in to it. A wrong password keeps
nothing; the right one leaves the renewal token on the card and nothing else secret; a restart is still signed in; signing out
renews, logs out with that pass and takes the file away; a server under a CA the Pi does not trust is sent nothing at all. The
password, the address and the tokens are never in the serial log, and the password is nowhere on the card. JT/JAYBULB.TXT is
one of the names no app or command may open (accounts.c, compiled here and asked).
Discriminating: drop it from that list, keep the password, or skip the renewal before logging out, and this fails.
Skips when clang's aarch64 target, ld.lld, openssl, mtools or qemu-system-aarch64 is missing."""
import datetime, http.server, json, os, shutil, socket, ssl, subprocess, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "openssl", "qemu-system-aarch64", "mmd", "mtype")):
    print("SKIP: clang, ld.lld, openssl, mtools or qemu-system-aarch64 not installed"); sys.exit(0)
W, H = 800, 600
SX = (W - 510) // 2   # Settings' window
MAIL, PASSWORD = "me@example.com", "Correct horse 9"
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-700:]), flush=True)
    if not ok: fails.append(name)
tmp = scratch_dir("arm64-account")

# the names no file command may open
code = open(os.path.join(arch, "accounts.c")).read()
part = code[code.index("static void fat83("):code.index("\n}\n", code.index("int accounts_protected(")) + 3]
open(tmp + "/p.c", "w").write("#include <stdio.h>\n" + part + 'int main(void) { const char *n[] = {"JAYBULB.TXT", "jaybulb.txt", "JAYBULB.TXTX", "NOTES.TXT"}; for (int i = 0; i < 4; i++) printf("%d", accounts_protected(n[i])); return 0; }')
b = subprocess.run(["clang", "-w", "-o", tmp + "/p", tmp + "/p.c"], capture_output=True, text=True)
check("no app or command can open the sign-in's file, whatever its name is dressed as", not b.returncode and subprocess.run([tmp + "/p"], capture_output=True, text=True).stdout == "1110", b.stderr[-600:])

# jaybulb.com, played here
got, state = [], {"token": "r1aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "n": 1}
class Handler(http.server.BaseHTTPRequestHandler):
    def do_POST(s):
        body = s.rfile.read(int(s.headers.get("Content-Length", 0))).decode("utf-8", "replace")
        got.append((s.path, s.headers.get("Authorization"), body))
        try: j = json.loads(body)
        except ValueError: j = {}
        st, out = 404, {}
        if s.path == "/auth/token?grant_type=password":
            st, out = (200, None) if j == {"email": MAIL, "password": PASSWORD} else (400, {"error": "Invalid login credentials"})
        elif s.path == "/auth/token?grant_type=refresh_token":
            st, out = (200, None) if j.get("refresh_token") == state["token"] else (401, {"error": "Invalid refresh token"})
            if st == 200: state["n"] += 1; state["token"] = "r%d" % state["n"] + "b" * 30
        elif s.path == "/auth/logout":
            st, out = (200, {}) if s.headers.get("Authorization") == "Bearer acc.%d.sig" % state["n"] else (401, {})
        if out is None: out = {"access_token": "acc.%d.sig" % state["n"], "token_type": "bearer", "expires_in": 3600, "refresh_token": state["token"], "user": {"email": MAIL}}
        data = json.dumps(out).encode()
        s.send_response(st); s.send_header("Content-Type", "application/json"); s.send_header("Content-Length", str(len(data))); s.end_headers(); s.wfile.write(data)
    def log_message(s, *a): pass

def openssl(*a): subprocess.run(["openssl", *a], check=True, capture_output=True)
def authority(name):
    ca, key, leaf, lkey, csr, ext = (tmp + "/%s.%s" % (name, x) for x in ("ca", "cakey", "leaf", "key", "csr", "ext"))
    openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "4", "-subj", "/CN=JT %s CA" % name, "-addext", "basicConstraints=critical,CA:TRUE", "-keyout", key, "-out", ca)
    openssl("req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=10.0.2.2", "-keyout", lkey, "-out", csr)
    open(ext, "w").write("basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:10.0.2.2\n")
    openssl("x509", "-req", "-in", csr, "-CA", ca, "-CAkey", key, "-CAcreateserial", "-days", "3", "-extfile", ext, "-out", leaf)
    return ca, leaf, lkey
ca, leaf, lkey = authority("trusted"); _, stranger, skey = authority("stranger")
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(leaf, lkey)
server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler); server.daemon_threads = True
server.socket = ctx.wrap_socket(server.socket, server_side=True)
port = server.server_address[1]; threading.Thread(target=server.serve_forever, daemon=True).start()

def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card): return mt(card, "mtype", "::JT/JAYBULB.TXT").stdout
class Pi:
    def __init__(s, name, card):
        s.log, s.sock, s.f = tmp + "/" + name, tmp + "/" + name + ".q", None
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                                "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card", "-global", "virtio-mmio.force-legacy=false",
                                "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
                                "-qmp", "unix:%s,server,nowait" % s.sock, "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    def out(s): return open(s.log, errors="replace").read() if os.path.exists(s.log) else ""
    def wait(s, text, secs=10, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in s.out()[after:]: return True
            time.sleep(.05)
        return False
    def cmd(s, c, **a):
        s.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); s.f.flush()
        while True:
            r = json.loads(s.f.readline())
            if "return" in r or "error" in r: return r
    def key(s, *k): s.cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k], **{"hold-time": 40}); time.sleep(.1)
    def type(s, t):
        for ch in t:
            q = {" ": "spc", ".": "dot"}.get(ch, ch.lower())
            if ch == "@": s.key("shift", "2")
            elif ch.isupper(): s.key("shift", q)
            else: s.key(q)
    def click(s, x, y):
        s.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": x * 32767 // (W - 1)}}, {"type": "abs", "data": {"axis": "y", "value": y * 32767 // (H - 1)}}]); time.sleep(.25)
        for d in (True, False): s.cmd("input-send-event", events=[{"type": "btn", "data": {"down": d, "button": "left"}}])
        time.sleep(.25)
    def settings(s):   # up to Settings' Users page, the sixth on the sidebar
        if not (s.wait("M2 input ready", 60) and s.wait("M1c fb ok", 30)): return False
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(s.sock); s.f = c.makefile("rw"); s.f.readline(); s.cmd("qmp_capabilities"); time.sleep(1.5)
        n = len(s.out()); s.key("f1"); s.wait("spotlight open", 5, n); s.type("sett"); s.key("ret")
        if not s.wait("settings section 0 About\n", 8, n): return False
        for _ in range(5): s.key("down")
        return s.wait("settings section 5 Users\n", 8, n)
    def stop(s): s.q.kill(); s.q.wait()

def boot(name, card, look):
    p = Pi(name, card)
    try:
        if not p.settings(): check("Settings opens (%s)" % name, False, p.out()[-600:]); return
        look(p)
        log = p.out()
        check("nothing secret is in the serial log, and nothing crashed (%s)" % name, "KERNEL CRASH" not in log and not any(x in log for x in (PASSWORD, "horse", MAIL, "example", "r1aaaa", "bbbbbb", "acc.")), log[-600:])
    finally: p.stop()
def signing(p):
    n = len(p.out()); p.key("a"); ok = p.wait("settings account open 0\n", 8, n)
    p.type(MAIL); p.key("ret"); p.type("wrong one"); p.key("ret"); ok = ok and p.wait("settings account signed in 0\n", 40, n)
    check("a wrong password signs in nobody and keeps nothing", ok and not kept(card) and len(got) == 1, (got, p.out()[n:][-500:]))
    n = len(p.out()); p.type(PASSWORD); p.key("ret"); ok = p.wait("settings account signed in 1\n", 40, n)
    check("the right one signs in, and the card keeps only who and the renewal token", ok and kept(card) == ("-\n%s\nr1%s\n" % (MAIL, "a" * 30)).encode(), (kept(card), got, p.out()[n:][-500:]))
def again(p):
    n = len(p.out()); p.click(SX + 274, 36 + 420 - 58); ok = p.wait("settings account open 1\n", 8, n)
    check("after a restart the Pi is still signed in (the button opens it too)", ok, p.out()[n:][-500:])
    del got[:]; p.key("ret"); ok = p.wait("settings account signed out\n", 60, n)
    check("signing out renews, logs out with that pass, and takes the file away", ok and [g[0] for g in got] == ["/auth/token?grant_type=refresh_token", "/auth/logout"] and got[1][1] == "Bearer acc.2.sig" and not kept(card), (got, kept(card)))
def strange(p):
    n = len(p.out()); p.key("a"); p.wait("settings account open 0\n", 8, n); p.type(MAIL); p.key("ret"); p.type(PASSWORD); del got[:]; p.key("ret"); ok = p.wait("settings account signed in 0\n", 60, n)
    check("a server the Pi does not trust is sent nothing, and nothing is kept", ok and not got and not kept(card), (got, p.out()[n:][-500:]))

make = lambda *a: subprocess.run(["make", "-s", "-C", arch, *a], capture_output=True, text=True, timeout=900)
try:
    make("clean")
    r = make("kernel8.elf", "MAINFLAGS=-DJAY_PORT=%d" % port, "TLS_TA=" + ca)
    if r.returncode: print("FAIL: the test build does not build\n" + r.stderr[-1500:]); sys.exit(1)
    card = tmp + "/card.img"; build_card(card, False); mt(card, "mmd", "::JT")
    boot("in", card, signing)
    check("the password is nowhere on the card", PASSWORD.encode() not in open(card, "rb").read())
    boot("again", card, again)
    ctx.load_cert_chain(stranger, skey)
    boot("stranger", card, strange)
finally:
    make("clean")   # this build trusts a test CA: nothing else may pick it up
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: the Pi signs in to jaybulb.com over checked TLS, keeps only the renewal token, and signs out")

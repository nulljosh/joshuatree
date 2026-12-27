#!/usr/bin/env python3
"""30.56.0: Temida on the Pi (user/temida.c): the signed-in person's own case, read through the jaybulb.com sign-in.

An HTTPS server here plays jaybulb.com with a made-up case, under a CA made for this run. With a sign-in on the card, Temida
shows the case: the kernel renews the sign-in and reads the one row with that pass. Nothing of the case is written to the card or
said on the serial line. Signed out, nothing is asked for. Only the program called temida may ask at all (app_net.h's rule,
compiled here and asked). A broken or oversized reply never stops the program.
Discriminating: open the path to another program, keep the case on the card, or walk a stray byte for ever, and this fails.
Skips when clang's aarch64 target, ld.lld, openssl, mtools or qemu-system-aarch64 is missing."""
import http.server, json, os, shutil, socket, ssl, subprocess, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "openssl", "qemu-system-aarch64", "mmd", "mtype")):
    print("SKIP: clang, ld.lld, openssl, mtools or qemu-system-aarch64 not installed"); sys.exit(0)
W, H = 800, 600
SHOTS = os.environ.get("JT_TEMIDA_SHOTS")
MAIL, FIRST, MARK = "me@example.com", "r1" + "a" * 30, "Zebrafinch"
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-900:]), flush=True)
    if not ok: fails.append(name)
tmp = scratch_dir("arm64-temida")

# who may ask
code = open(os.path.join(arch, "app_net.h")).read()
part = code[code.index("static int me_path("):code.index("\n}\n", code.index("static int me_allowed(")) + 3]
asks = [("temida", "/me/temida"), ("atlin", "/me/temida"), ("temida", "/me/other"), ("temida", "/me/temida/x"), ("temidax", "/me/temida"), ("temid", "/me/temida"), ("", "/me/temida")]
open(tmp + "/p.c", "w").write("#include <stdio.h>\n" + part + "int main(void) { " + "".join('printf("%%d", me_allowed("%s", "%s")); ' % a for a in asks) + 'printf("%d%d", me_path("/me/x"), me_path("/api/me/")); return 0; }')
b = subprocess.run(["clang", "-w", "-o", tmp + "/p", tmp + "/p.c"], capture_output=True, text=True)
check("only the program called temida may ask, for that one path", not b.returncode and subprocess.run([tmp + "/p"], capture_output=True, text=True).stdout == "100000010", b.stderr[-600:])
check("the kernel asks that rule before it fetches", "if (me_path(path) && !me_allowed(app_cur ? app_cur->name" in code)

CASE = {"FACTS": [{"key": "Moved in", "value": "Sep 1, 2024"}, {"key": "Marker", "value": MARK + " \u201cquoted\u201d caf\u00e9 \u2014 done"}, {"key": "Long", "value": "word " * 60}],
        "SCENARIOS": [{"name": "Best case", "amt": "$5.6k", "desc": "Deposit doubled."}],
        "TIMELINE": [{"when": "Nov 2025", "title": "Heater fails", "desc": "First written repair request."}],
        "CHECKLIST": [{"label": "Save the lease", "done": True}, {"label": "Send the letter", "done": False}],
        "GROUNDS": [{"title": "Deposit kept without an inspection", "val": "$2,400", "desc": "Nothing was returned.", "cite": "Tenancy rules"}],
        "WITNESSES": [{"name": "Jordan Tse", "role": "Neighbour", "statement": "Same heater problem.", "date": "Jan 2026"}],
        "LAWYERS": [{"name": "Lakeside Legal Clinic", "sub": "Free tenant advice"}],
        "JOURNAL_SEED": [{"date": "2026-01-14", "text": "Fourth night under 15 degrees."}], "CALL_SCRIPT": "Hi, I am calling about my deposit."}
def row(case): return json.dumps([{"value": case}], ensure_ascii=False).encode()
HOSTILE = (b'[{"value":{"FACTS":[{"key":"' + b"K" * 5000 + b'","value":"\\u0000\\u001b[2J\xe2\x80\xa8\xff\\"},\x01,{"key":"after"}],"SCENARIOS":[\x01],"TIMELINE":"not a list",'
           b'"CHECKLIST":[null,1,[],{"label":5,"done":"yes"}],"GROUNDS":' + b"[" * 4000 + b"]" * 4000 + b',"WITNESSES":[{"name"}],"LAWYERS":{,"JOURNAL_SEED":[{"date":"x","text":"never ends')
BIG = row({"FACTS": [{"key": "Row %d" % i, "value": "v" * 500} for i in range(400)]})
got, state, answer = [], {"token": FIRST, "n": 1}, [row(CASE)]
class Handler(http.server.BaseHTTPRequestHandler):
    def reply(s, st, data):
        s.send_response(st); s.send_header("Content-Type", "application/json"); s.send_header("Content-Length", str(len(data))); s.end_headers()
        try: s.wfile.write(data)
        except OSError: pass
    def do_POST(s):
        body = s.rfile.read(int(s.headers.get("Content-Length", 0))).decode("utf-8", "replace")
        got.append((s.path, None, body))
        try: j = json.loads(body)
        except ValueError: j = {}
        if s.path != "/auth/token?grant_type=refresh_token" or j.get("refresh_token") != state["token"]: return s.reply(401, b"{}")
        state["n"] += 1; state["token"] = "r%d" % state["n"] + "b" * 30
        s.reply(200, json.dumps({"access_token": "acc.%d.sig" % state["n"], "refresh_token": state["token"]}).encode())
    def do_GET(s):
        got.append((s.path, s.headers.get("Authorization"), ""))
        if s.path != "/rest/v1/brief_data?select=value&key=eq.cases" or s.headers.get("Authorization") != "Bearer acc.%d.sig" % state["n"]: return s.reply(401, b"{}")
        s.reply(200, answer[0])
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
ca, leaf, lkey = authority("trusted")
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
    def stop(s): s.q.kill(); s.q.wait()
    def shot(s, name):
        time.sleep(.3); path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)

def run(name, signed, look):
    card = "%s/%s.img" % (tmp, name); build_card(card, False); mt(card, "mmd", "::JT")
    if signed:
        state["token"], state["n"] = FIRST, 1
        open(tmp + "/who", "w").write("-\n%s\n%s\n" % (MAIL, FIRST)); mt(card, "mcopy", tmp + "/who", "::JT/JAYBULB.TXT")
    del got[:]
    p = Pi(name, card)
    try:
        if not (p.wait("M2 input ready", 60) and p.wait("M1c fb ok", 60)): check("the desktop comes up (%s)" % name, False, p.out()); return
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(p.sock); p.f = c.makefile("rw"); p.f.readline(); p.cmd("qmp_capabilities"); time.sleep(1.5)
        n = len(p.out()); p.key("f1"); p.wait("spotlight open", 5, n)
        for ch in "temida": p.key(ch)
        p.key("ret"); p.wait("M3c window temida first frame", 15, n)
        look(p, n, card)
        p.key("esc")
        check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app temida exit 0", 8, n) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out()[n:])
        log = p.out()
        check("neither the case nor a token is in the serial log (%s)" % name, not any(x in log for x in (MARK, "Heater", "Lakeside", FIRST, "bbbbbb", "acc.", MAIL)), log[-600:])
    finally: p.stop()
    check("nothing of the case is on the card (%s)" % name, not any(x.encode() in open(card, "rb").read() for x in (MARK, "Heater fails", "Lakeside")))
def pages(p, n, say="temida: page %d\n"):
    ok = True
    for i in (1, 2, 3, 4, 5, 0):
        m = len(p.out()); p.key("tab"); ok = ok and p.wait(say % i, 10, m); p.shot("temida-%d" % i)
    return ok
def mine(p, n, card):
    ok = p.wait("temida: case 1\n", 40, n); p.shot("temida")
    check("the case is read with the sign-in's pass", ok and [g[0] for g in got] == ["/auth/token?grant_type=refresh_token", "/rest/v1/brief_data?select=value&key=eq.cases"] and got[1][1] == "Bearer acc.2.sig", (got, p.out()[n:]))
    check("the renewed sign-in is kept", kept(card) == ("-\n%s\nr2%s\n" % (MAIL, "b" * 30)).encode(), kept(card))
    check("all six pages open", pages(p, n), p.out()[n:])
    m = len(p.out()); p.key("down"); p.key("down"); p.key("r"); check("r reads it again", p.wait("temida: case 1\n", 40, m), p.out()[m:])
def nobody(p, n, card):
    ok = p.wait("temida: fetch -13\n", 30, n); p.shot("temida-signed-out"); m = len(p.out()); p.key("ret")
    check("signed out, it says to sign in and asks the server nothing", ok and p.wait("temida: fetch -13\n", 20, m) and not got, (got, p.out()[n:]))
def hostile(p, n, card):
    ok = p.wait("temida: case ", 40, n); p.shot("temida-hostile")
    check("a broken reply never stops it", ok and pages(p, n), p.out()[n:])
def big(p, n, card):
    ok = p.wait("temida: case 1\n", 60, n); p.shot("temida-big")
    check("a case too long to fit still opens", ok and pages(p, n), p.out()[n:])

make = lambda *a: subprocess.run(["make", "-s", "-C", arch, *a], capture_output=True, text=True, timeout=900)
try:
    make("clean")
    r = make("kernel8.elf", "MAINFLAGS=-DJAY_PORT=%d" % port, "TLS_TA=" + ca)
    if r.returncode: print("FAIL: the test build does not build\n" + r.stderr[-1500:]); sys.exit(1)
    run("mine", True, mine)
    run("nobody", False, nobody)
    answer[0] = HOSTILE; run("hostile", True, hostile)
    answer[0] = BIG; run("big", True, big)
finally:
    make("clean")   # this build trusts a test CA: nothing else may pick it up
    server.shutdown()
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Temida shows the signed-in person's case, keeps none of it, and no other program may ask")

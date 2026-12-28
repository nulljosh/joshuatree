#!/usr/bin/env python3
"""Mailbag on the Pi (30.70.0): the inbox sorted into folders and the machine mail filed, against a fixture IMAP server.

First mailbag_rules.h is built for this Mac and asked about every case in tools/checks/mailbag/cases.json (the answers
the web app's worker.js gave, gen.mjs). Then in QEMU: the Terminal signs in, Mailbag opens, sorts the fixture's inbox,
and Enter files it. The server must see one UID MOVE per folder holding only the machine mail: never a person's, a
court notice's (its subject RFC 2047 encoded) or a STORE or EXPUNGE.
Discriminating: drop mb_words() in mailbag.h and the encoded notice is filed as a newsletter.
Skips (exit 0) without clang, ld.lld, openssl or qemu-system-aarch64.
"""
import base64, http.server, json, os, shutil, socket, socketserver, ssl, subprocess, sys, threading, time
from pathlib import Path

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
sys.path.insert(0, str(Path(__file__).resolve().parent))
from scratch import scratch_dir
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "openssl")):
    print("SKIP: clang, ld.lld, openssl or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = Path(scratch_dir("arm64-mailbag"))
cert, key = str(tmp / "cert.pem"), str(tmp / "key.pem")
subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj", "/CN=10.0.2.2",
                "-addext", "subjectAltName=DNS:10.0.2.2", "-keyout", key, "-out", cert], check=True, capture_output=True)


def rules():
    d = json.loads((root / "tools/checks/mailbag/cases.json").read_text())
    def c(s): return '"' + "".join("\\%03o" % b for b in s.encode()) + '"'
    rows = []
    for f in d["senders"]:
        i = 0
        for r in d["replies"]:
            for u in (0, 1):
                for k, s in enumerate(d["subjects"]):
                    want = "abcdefghijkl".index(d["rows"][f][i][k])
                    rows.append("{%s,%s,%s,%d,%d}" % (c(f), c(s), c(r), u, want))
                i += 1
    (tmp / "rules.c").write_text('#include <stdio.h>\n#include "mailbag_rules.h"\nstatic const struct { const char *f, *s, *r; int u, want; } t[] = {\n' + ",\n".join(rows) +
        '};\nint main(void) { int bad = 0; for (unsigned i = 0; i < sizeof t / sizeof *t; i++) { struct mb_mail m = { t[i].f, t[i].s, t[i].r, t[i].u }; int got = mb_sort(&m);'
        ' if (got != t[i].want && bad++ < 5) printf("%s | %s | %d: %d want %d\\n", t[i].f, t[i].s, t[i].u, got, t[i].want); } printf("%d wrong of %zu\\n", bad, sizeof t / sizeof *t); return !!bad; }\n')
    subprocess.run(["clang", "-O1", "-I", str(arch), "-o", str(tmp / "rules"), str(tmp / "rules.c")], check=True)
    r = subprocess.run([str(tmp / "rules")], capture_output=True, text=True, timeout=120)
    check("mailbag_rules.h answers as worker.js does", r.returncode == 0, r.stdout)

USER, PASS = "joshua@example.com", "app-pass-1234"
MSGS = [   # uid, From, Subject, List-Unsubscribe
    (11, "Sam Lee <sam@example.org>", "Lunch?", ""),
    (12, "GitHub <notifications@github.com>", "[nulljosh/pan] Build failed", ""),
    (13, "Substack <a@substack.com>", "Weekly digest", "<https://e.example/u>"),
    (14, "Press <weekly@press.example>", "=?UTF-8?B?Q291cnQgZGF0ZQ==?=", "<https://e.example/u>"),
    (15, "Stripe <receipts+acct@stripe.com>", "Your receipt from Apple", ""),
    (16, "Medium Daily <noreply@medium.com>", "=?UTF-8?Q?Issue_=2342?=", "<https://e.example/u>"),
]
seen = []
class Imap(socketserver.StreamRequestHandler):
    def handle(self):
        w = lambda b: self.wfile.write(b)
        w(b"* OK fixture ready\r\n")
        while True:
            line = self.rfile.readline()
            if not line: return
            tag, _, rest = line.decode(errors="replace").rstrip("\r\n").partition(" ")
            cmd = rest.upper()
            if not cmd.startswith("LOGIN"): seen.append(rest)
            if cmd.startswith("SELECT"):
                w(b"* %d EXISTS\r\n* OK [UIDVALIDITY 7] ok\r\n" % len(MSGS))
            elif cmd.startswith("FETCH"):
                for k, (uid, f, s, u) in enumerate(MSGS, 1):
                    h = ("From: %s\r\nSubject: %s\r\n" % (f, s) + ("List-Unsubscribe: %s\r\n" % u if u else "") + "\r\n").encode()
                    w(b"* %d FETCH (UID %d BODY[HEADER.FIELDS (FROM SUBJECT)] {%d}\r\n%s)\r\n" % (k, uid, len(h), h))
            elif cmd.startswith("UID MOVE"):
                gone = [int(x) for x in rest.split()[2].split(",")]
                MSGS[:] = [m for m in MSGS if m[0] not in gone]
            w(tag.encode() + b" OK done\r\n")
            if cmd.startswith("LOGOUT"): return
class TLSServer(socketserver.ThreadingTCPServer):
    allow_reuse_address = True; daemon_threads = True
    def get_request(self):
        s, a = super().get_request(); return ctx.wrap_socket(s, server_side=True), a
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(cert, key)
imap = TLSServer(("127.0.0.1", 0), Imap)
port = imap.server_address[1]
threading.Thread(target=imap.serve_forever, daemon=True).start()

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[-500:]))
    if not ok: fails.append(name)

log, sock = tmp / "uart", tmp / "qmp"
q = None
try:
    rules()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
    r = subprocess.run(["make", "-C", str(arch), "kernel8.elf", "TLS_TA=" + cert], capture_output=True, text=True, timeout=600)
    if r.returncode: print(r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                          "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                          "-device", "virtio-keyboard-device", "-display", "none", "-serial", "file:" + str(log),
                          "-qmp", "unix:%s,server,nowait" % sock, "-kernel", str(arch / "kernel8.elf")],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    def uart(): return log.read_text(errors="replace") if log.exists() else ""
    def wait_for(text, secs, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in uart()[after:]: return True
            time.sleep(0.1)
        return False
    if not wait_for("M2 input ready", 40): raise SystemExit("FAIL: did not boot: %r" % uart()[-600:])
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, args=None):
        f.write(json.dumps({"execute": name, **({"arguments": args} if args else {})}) + "\n"); f.flush()
        while True:
            reply = json.loads(f.readline())
            if "error" in reply: raise SystemExit("FAIL: QMP " + repr(reply))
            if "return" in reply: return reply["return"]
    def key(*names):
        command("send-key", {"keys": [{"type": "qcode", "data": k} for k in names], "hold-time": 50}); time.sleep(0.12)
    QCODE = {":": ("shift", "semicolon"), "/": ("slash",), ".": ("dot",), " ": ("spc",), "@": ("shift", "2"), "-": ("minus",)}
    def type_text(text):
        for ch in text: key(*QCODE.get(ch, (ch,)))
    def line(text): type_text(text); key("ret")
    def shot(name):
        d = os.environ.get("JT_MAILBAG_SHOTS")
        if d: command("screendump", {"filename": d + "/" + name + ".ppm"})
    command("qmp_capabilities")
    check("DHCP leased an address", wait_for("net dhcp 10.0.2.15 gw 10.0.2.2", 30), uart()[-300:])
    key("f2"); check("the Terminal opened", wait_for("terminal open", 10), uart()[-300:])
    n = len(uart()); line("mail login 10.0.2.2:%d %s" % (port, USER)); time.sleep(0.5); line(PASS)
    check("signed in", wait_for("mail: signed in as", 30, n), uart()[n:][-300:])
    key("esc"); time.sleep(0.5)
    n = len(uart()); key("f1"); time.sleep(0.5); type_text("mailbag"); key("ret")
    check("Mailbag opens and sorts six, four of them machine mail", wait_for("mailbag: machine 4", 40, n) and "mailbag: looked 6" in uart()[n:], uart()[n:][-500:])
    check("looking moved nothing", not [c for c in seen if "MOVE" in c], seen)
    time.sleep(1); shot("before")
    n = len(uart()); key("ret")
    check("Enter files the four", wait_for("mailbag: moved 4", 40, n) and wait_for("mailbag: machine 0", 30, n), uart()[n:][-500:])
    moves = {c.split('"')[1]: sorted(c.split()[2].split(",")) for c in seen if c.startswith("UID MOVE")}
    check("each into its folder, the person and the court notice left alone",
          moves == {"Mailbag/Dev": ["12"], "Mailbag/Receipts": ["15"], "Mailbag/Newsletters": ["13", "16"]}, moves)
    check("nothing is ever flagged or expunged", not [c for c in seen if "STORE" in c.upper() or "EXPUNGE" in c.upper()], seen)
    time.sleep(1); shot("after")
    n = len(uart()); key("esc")
    check("Esc closes it", wait_for("mailbag: closed", 10, n), uart()[n:][-300:])
finally:
    if q: q.kill(); q.wait()
    imap.shutdown()
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: Mailbag sorts the Pi's inbox as the web app does and files only the machine mail, with nothing deleted")

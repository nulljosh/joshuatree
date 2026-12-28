#!/usr/bin/env python3
"""30.61.0: Davey on the Pi (user/davey.c, user/davey_sim.h). Its server half is worker-davey-check.mjs.

The typed syntax is read here on the Mac under the address and undefined-behaviour checkers: the five templates, the character grid
for a banner, a field, boxes and a table, the describe path, and four thousand documents of junk. In QEMU, a feedsfix build fetching
from this script's own server: typing is saved, Ctrl+C copies, a description takes the screen and Ctrl+Z gives it back, a click
ticks a checkbox, templates never lose a typed screen, a refused description changes nothing, a restart remembers, and a file it
cannot read is kept as DAVEY.OLD.
Discriminating: lose the save, the undo or the person's screen under two templates, and this fails. JT_DAVEY_SHOTS=DIR keeps pictures."""
import http.server, json, os, re, shutil, socket, subprocess, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
W, H, SHOTS = 800, 600, os.environ.get("JT_DAVEY_SHOTS")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-700:]), flush=True)
    if not ok: fails.append(name)
tmp = scratch_dir("arm64-davey")

# the syntax, read on this machine
open(tmp + "/dv.c", "w").write(r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "davey_sim.h"
static struct dv_part p[DV_PARTS];
static char out[8192];
int main(void) {
    int ok = 1;
    for (int i = 0; i < 5; i++) { ok &= dv_parse(dv_template[i], p, DV_PARTS) >= 4; dv_art(dv_template[i], p, out, sizeof out); ok &= out[0] != 0; }
    dv_art("# Hi\n\"Email\"\n[x] On  ( ) Off\n| A | B |\n| c | dd |\n", p, out, sizeof out);
    fputs(out, stdout); puts("=====");
    char path[129]; int n = dv_path("a sign in screen, blue+", path, sizeof path); printf("%d %s\n", n, path);
    char far[200]; memset(far, 'a', 199); far[199] = 0; printf("%d\n", dv_path(far, path, sizeof path));
    static const char abc[] = "#[]()|\"- xov\nab  ";
    srand(7);
    for (int r = 0; r < 4000; r++) {
        int len = rand() % (DV_DOC - 1); char *d = malloc(len + 1);
        for (int i = 0; i < len; i++) d[i] = abc[rand() % (sizeof abc - 1)];
        d[len] = 0;
        if (dv_parse(d, p, DV_PARTS) > DV_PARTS) ok = 0;
        int cap = 1 + rand() % 2000; char *o = malloc(cap);
        if (dv_art(d, p, o, cap) >= cap) ok = 0;
        free(o); free(d);
    }
    printf("%d\n", ok);
    return 0;
}
""")
flags = ["clang", "-O1", "-w", "-I", os.path.join(root, "user"), tmp + "/dv.c", "-o", tmp + "/dv"]
b = subprocess.run(flags[:1] + ["-fsanitize=address,undefined", "-fno-sanitize-recover"] + flags[1:], capture_output=True, text=True)
if b.returncode: b = subprocess.run(flags, capture_output=True, text=True)   # a clang with no sanitizer runtime
r = subprocess.run([tmp + "/dv"], capture_output=True, text=True, timeout=600) if not b.returncode else b
ART = '+----+\n| Hi |\n+----+\n\n[ Email_________ ]\n\n[x] On  ( ) Off\n\n+---+----+\n| A | B  |\n+---+----+\n| c | dd |\n+---+----+\n'
got = r.stdout.split("=====\n")
check("the syntax draws the character grid it should", r.returncode == 0 and got[0] == ART, (r.stdout[:600], r.stderr[-600:]))
want = "/api/davey?q=a+sign+in+screen,+blue%2B"
check("a description fits the path or is refused, and junk never runs past an array", r.returncode == 0 and len(got) == 2 and got[1].split("\n")[:3] == ["%d %s" % (len(want), want), "0", "1"], (r.stdout[-300:], r.stderr[-600:]))

if not all(shutil.which(t) for t in ("ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(1 if fails else 0)
if subprocess.run(["make", "-s", "-C", arch, "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make feedsfixtest` does not build"); sys.exit(1)
answer, asked = [(200, b'# Hello\n"Name"\n[x] Agree\n[Go]')], []
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        mine = self.path.startswith("/api/davey?"); code, body = answer[0] if mine else (404, b"")
        if mine: asked.append(self.path)
        try:
            self.send_response(code); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
        except OSError: pass
    def log_message(self, *a): pass
try: server = http.server.ThreadingHTTPServer(("127.0.0.1", 18471), Server)
except OSError: print("FAIL: port 18471 is taken"); sys.exit(1)
threading.Thread(target=server.serve_forever, daemon=True).start()
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="DAVEY.TXT"): return mt(card, "mtype", "::JT/" + f).stdout.decode("latin-1")
class Pi:
    def __init__(s, name, card):
        s.log, s.sock, s.f = tmp + "/" + name, tmp + "/" + name + ".q", None
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                                "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card", "-global", "virtio-mmio.force-legacy=false",
                                "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
                                "-qmp", "unix:%s,server,nowait" % s.sock, "-kernel", os.path.join(arch, "feedsfix-kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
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
    def typed(s, text):
        plain = {" ": "spc", "[": "bracket_left", "]": "bracket_right", ",": "comma", ".": "dot"}
        for ch in text:
            if ch.isupper(): s.key("shift", ch.lower())
            else: s.key(plain.get(ch, ch))
    def click(s, x, y):
        s.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": k, "value": v * 32767 // m}} for k, v, m in (("x", x, W - 1), ("y", y, H - 1))]); time.sleep(.15)
        for down in (True, False): s.cmd("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": "left"}}]); time.sleep(.1)
        time.sleep(.2)
    def shot(s, name):
        time.sleep(.3); path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)

def says(p, line, after=0, secs=20): return p.wait("davey: " + line, secs, after)
def holds(card, text, secs=8):   # the card catches up a moment after the last key
    end = time.time() + secs
    while time.time() < end and kept(card) != text: time.sleep(.3)
    return kept(card) == text
def run(name, card, look):
    p = Pi(name, card)
    try:
        if not (p.wait("M2 input ready", 60) and p.wait("M1c fb ok", 60)): check("the desktop comes up (%s)" % name, False, p.out()); return
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(p.sock); p.f = c.makefile("rw"); p.f.readline(); p.cmd("qmp_capabilities"); time.sleep(1.5)
        n = len(p.out()); p.key("f1"); p.wait("spotlight open", 5, n)
        for ch in "davey": p.key(ch)
        p.key("ret"); p.wait("M3c window davey first frame", 15, n)
        look(p, n)
        p.key("esc")
        check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app davey exit 0", 10, n) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out()[-900:])
    finally: p.q.kill(); p.q.wait()
T0 = '# Sign in\n"Email"\n"Password"\n[x] Remember me\n[Sign in]  [Create account]'
T1 = '# Settings\n[x] Notifications\n[ ] Dark mode\n[v English]\n---\n[Sign out]'
MINE = T0 + "\n[Go]"
def first(p, n):
    ok = says(p, "open %d" % len(T0), n); p.shot("davey")
    m = len(p.out()); p.key("ret"); p.typed("[Go]")
    check("it opens on a sign in screen, and what is typed is on the card", ok and holds(a, MINE), (kept(a), p.out()[n:][-600:]))
    m = len(p.out()); p.key("ctrl", "c"); ok = says(p, "copied ", m)
    got = re.findall(r"davey: copied (-?\d+)", p.out()[m:])
    check("Ctrl+C puts the screen on the clipboard", ok and got and int(got[-1]) > 50, p.out()[m:][-400:])
    m = len(p.out()); p.key("tab"); p.typed("a hello screen"); p.shot("davey-asking"); p.key("ret"); ok = says(p, "described ", m, 40); p.shot("davey-described")
    check("a description takes the screen", ok and asked[-1:] == ["/api/davey?q=a+hello+screen"] and holds(a, answer[0][1].decode()), (asked[-1:], kept(a), p.out()[m:][-600:]))
    m = len(p.out()); p.key("ctrl", "z")
    check("Ctrl+Z gives back the screen it replaced", says(p, "undone ", m) and holds(a, MINE), (kept(a), p.out()[m:][-400:]))
    m = len(p.out()); p.click(300, 400); says(p, "click ", m)
    at = re.findall(r"davey: click (\d+) (\d+)", p.out()[m:]); size = re.findall(r"M3c window davey (\d+)x(\d+) at", p.out()[n:])
    if not (at and size): check("the window can be clicked", False, p.out()[m:][-400:]); return
    ox, oy = 300 - int(at[-1][0]), 400 - int(at[-1][1]); split = int(size[-1][0]) * 44 // 100
    m = len(p.out()); p.click(ox + split + 36, oy + 174)   # the box beside "Remember me"
    check("a click on a checkbox unticks it in the text", says(p, "ticked ", m) and holds(a, MINE.replace("[x] Remember", "[ ] Remember")), (kept(a), p.out()[m:][-400:]))
    mine = MINE.replace("[x] Remember", "[ ] Remember")
    m = len(p.out()); p.click(ox + 160, oy + 16); ok = says(p, "template 1", m) and holds(a, T1); p.shot("davey-template")
    m = len(p.out()); p.click(ox + 160, oy + 16); ok = ok and says(p, "template 2", m)
    m = len(p.out()); p.key("ctrl", "z")
    check("stepping through templates never loses the typed screen", ok and says(p, "undone ", m) and holds(a, mine), (kept(a), p.out()[m:][-600:]))
    answer[0] = (429, b"too many requests")
    m = len(p.out()); p.key("tab"); p.typed("x"); p.key("ret"); ok = says(p, "described -429", m, 40); p.shot("davey-refused")
    check("a refused description changes nothing", ok and holds(a, mine), (kept(a), p.out()[m:][-500:]))
def again(p, n):
    want = kept(a)
    check("after a restart the screen is still there", says(p, "open %d" % len(want), n) and want.startswith("# Sign in"), (want, p.out()[n:][-500:]))
def broken(p, n):
    ok = says(p, "could not read ", n); p.shot("davey-broken")
    check("a file that cannot be read is kept as DAVEY.OLD", ok and kept(b, "DAVEY.OLD") == "\xff" * 100, p.out()[n:][-600:])
a, b = (tmp + "/%s.img" % x for x in "ab")
for x in (a, b): build_card(x, False); mt(x, "mmd", "::JT")
open(tmp + "/junk", "wb").write(b"\xff" * 100); mt(b, "mcopy", tmp + "/junk", "::JT/DAVEY.TXT")
run("first", a, first); run("again", a, again); run("broken", b, broken)
server.shutdown()
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Davey draws typed screens, saves them, takes a description and gives back what it replaced")

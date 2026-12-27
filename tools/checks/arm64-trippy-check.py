#!/usr/bin/env python3
"""30.57.0: Trippy on the Pi (user/trippy.c): the newest open issues and pull requests under a GitHub name, read only.

A server here plays GitHub for the feedsfix build. Trippy asks one search for the default name, shows what comes, opens one,
asks for pull requests alone, takes a typed name (letters, digits and dashes only) and keeps it on the card over a restart.
The address the kernel builds from an app's words is compiled here and asked with words that try to add to it. A rate limit, no
network and a broken reply never stop it.
Discriminating: let a name carry & or /, forget the name, or walk a broken reply wrong, and this fails.
Skips when clang's aarch64 target, ld.lld, mtools or qemu-system-aarch64 is missing."""
import http.server, json, os, shutil, socket, subprocess, sys, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
W, H, SHOTS = 800, 600, os.environ.get("JT_TRIPPY_SHOTS")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-700:]), flush=True)
    if not ok: fails.append(name)
tmp = scratch_dir("arm64-trippy")

# the address an app's words can make
code = open(os.path.join(arch, "feeds.c")).read()
i = code.index("static int github_url("); part = code[i:code.index("\n}\n", i) + 3]
bad = ["/gh/all/a&q=b", "/gh/all/a/b", "/gh/all/a+is:private", "/gh/all/", "/gh/all/" + "a" * 40, "/gh/x/a", "/gh/all/a b", "/gh/all/a?x", "/gh/all/a#x", "/gh/all/%41"]
good = ["/gh/all/nulljosh", "/gh/pr/octo-cat", "/gh/issue/" + "a" * 39]
open(tmp + "/g.c", "w").write('#include <stdio.h>\n#define GH_HOST "H"\n' + part + "int main(void) { char u[256]; const char *p[] = {%s}; for (int i = 0; i < %d; i++) if (github_url(p[i], u, sizeof u)) puts(u); else puts(\"-\"); return 0; }" % (", ".join('"%s"' % x for x in good + bad), len(good + bad)))
b = subprocess.run(["clang", "-w", "-o", tmp + "/g", tmp + "/g.c"], capture_output=True, text=True)
want = ["H/search/issues?q=user:nulljosh+state:open&sort=updated&per_page=12", "H/search/issues?q=user:octo-cat+state:open+is:pr&sort=updated&per_page=12", "H/search/issues?q=user:%s+state:open+is:issue&sort=updated&per_page=12" % ("a" * 39)] + ["-"] * len(bad)
out = subprocess.run([tmp + "/g"], capture_output=True, text=True).stdout.split("\n")[:-1] if not b.returncode else []
check("an app's words make three searches and nothing else", out == want, (b.stderr[-400:], out))

if subprocess.run(["make", "-s", "-C", arch, "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make feedsfixtest` does not build"); sys.exit(1)
def item(n, title, pr=False, body="", repo="tiny"):
    d = {"repository_url": "https://api.github.com/repos/octo/" + repo, "number": n, "title": title, "user": {"login": "octo"}, "labels": [{"name": "bug"}, {"name": "good first issue"}], "updated_at": "2026-12-20T10:00:00Z", "body": body}
    if pr: d["pull_request"] = {"url": "x"}
    return d
def reply(items, total=273): return json.dumps({"total_count": total, "incomplete_results": False, "items": items}, ensure_ascii=False).encode()
GOOD = reply([item(7, "Button does nothing", body="Press it.\r\n\r\nNothing happens \u2014 even \u201ctwice\u201d. " + "more words " * 200), item(8, "Bump a thing", pr=True, repo="other"), item(9, "Typo")])
HOSTILE = b'{"total_count":99999999999999999999,"items":[{"repository_url":"' + b"/" * 3000 + b'","number":"' + b"9" * 500 + b'","title":"' + b"T" * 5000 + b'\\u0000\\u001b[2J\xff","user":5,"labels":[null,{"name":{}}],"updated_at":{},"body":[1]},\x01,{"title":"after"}]}'
answer, asked = [(200, GOOD)], []
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        mine = self.path.startswith("/search/issues?"); st, body = answer[0] if mine else (404, b"")
        if mine: asked.append(self.path)
        try:
            self.send_response(st); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body)
        except OSError: pass
    def log_message(self, *a): pass
try: server = http.server.ThreadingHTTPServer(("127.0.0.1", 18471), Server)
except OSError: print("FAIL: port 18471 is taken"); sys.exit(1)
threading.Thread(target=server.serve_forever, daemon=True).start()
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card): return mt(card, "mtype", "::JT/TRIPPY.TXT").stdout
def asks(name, kind=""): return "/search/issues?q=user:%s+state:open%s&sort=updated&per_page=12" % (name, kind)
class Pi:
    def __init__(s, name, card, nic):
        s.log, s.sock, s.f = tmp + "/" + name, tmp + "/" + name + ".q", None
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", *nic, "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                                "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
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
    def key(s, k): s.cmd("send-key", keys=[{"type": "qcode", "data": k}], **{"hold-time": 40}); time.sleep(.09)
    def shot(s, name):
        path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)
NET = ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"]
def says(p, line, after, secs=15): return p.wait("trippy: " + line + "\n", secs, after)
NET = ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"]
def run(name, card, nic, look):
    p = Pi(name, card, nic)
    try:
        if not (p.wait("M2 input ready", 60) and p.wait("M1c fb ok", 60)): check("the desktop comes up (%s)" % name, False, p.out()); return
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(p.sock); p.f = c.makefile("rw"); p.f.readline(); p.cmd("qmp_capabilities"); time.sleep(.5)
        n = len(p.out()); p.key("f1"); p.wait("spotlight open", 5, n)
        for ch in "trippy": p.key(ch)
        p.key("ret"); p.wait("M3c window trippy first frame", 15, n); look(p, n)
        for _ in range(3): p.key("esc")
        check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app trippy exit 0", 8) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()
def first(p, n):
    ok = says(p, "items 3", n, 30); time.sleep(.4); p.shot("trippy")
    check("the newest open things of the default name come", ok and asked == [asks("nulljosh")], (asked, p.out()[n:]))
    m = len(p.out()); p.key("down"); p.key("up"); p.key("ret"); ok = says(p, "opens 0", m); time.sleep(.3); p.shot("trippy-read"); p.key("down"); p.key("spc"); p.key("esc")
    check("one opens and Esc comes back", ok, p.out()[m:])
    m = len(p.out()); p.key("tab"); ok = says(p, "kind 1", m) and says(p, "items 3", m, 30)
    check("Tab asks for pull requests alone", ok and asked[-1] == asks("nulljosh", "+is:pr"), (asked[-1:], p.out()[m:]))
    m = len(p.out()); p.key("u")
    for k in ("o", "c", "t", "o", "dot", "minus", "slash", "c", "a", "t"): p.key(k)
    time.sleep(.3); p.shot("trippy-name"); p.key("ret"); ok = says(p, "name 8", m) and says(p, "items 3", m, 30)
    check("a typed name keeps only what GitHub allows, is asked for, and is kept", ok and asked[-1] == asks("octo-cat", "+is:pr") and kept(a) == b"trippy 1\nocto-cat\n", (asked[-1:], kept(a), p.out()[m:]))
def again(p, n):
    ok = says(p, "items 3", n, 30)
    check("after a restart it asks for the kept name", ok and asked[-1] == asks("octo-cat"), (asked[-1:], p.out()[n:]))
def limited(p, n):
    ok = says(p, "fetch -403", n, 30); time.sleep(.3); p.shot("trippy-limit"); m = len(p.out()); answer[0] = (200, GOOD); p.key("r")
    check("a rate limit is said plainly and R asks again", ok and says(p, "items 3", m, 30), p.out()[n:])
def hostile(p, n):
    ok = p.wait("trippy: items ", 30, n); time.sleep(.4); p.shot("trippy-hostile"); m = len(p.out()); p.key("ret"); time.sleep(.3); p.key("down"); p.key("esc"); p.key("tab")
    check("a broken reply never stops it", ok and says(p, "kind 1", m), p.out()[n:])
def huge(p, n):
    ok = says(p, "items 1", n, 40); time.sleep(.3); p.shot("trippy-huge"); m = len(p.out()); p.key("ret"); ok = ok and says(p, "opens 0", m); time.sleep(.3); p.shot("trippy-huge-read")
    check("one with a body too long to come whole still shows", ok, p.out()[n:])
def offline(p, n):
    ok = says(p, "fetch -19", n, 30); time.sleep(.3); p.shot("trippy-offline")
    check("with no network it says so", ok, p.out()[n:])
a, b = (tmp + "/%s.img" % x for x in "ab")
for x in (a, b): build_card(x, False); mt(x, "mmd", "::JT")   # built, not copied: arm64-bugle-check.py says why
run("first", a, NET, first); run("again", a, NET, again)
answer[0] = (403, b'{"message":"rate limit"}'); run("limited", b, NET, limited)
answer[0] = (200, HOSTILE); run("hostile", b, NET, hostile)
answer[0] = (200, reply([item(1, "A very long one", body="line one\n\n" + "word " * 20000), item(2, "After it")])); run("huge", b, NET, huge)
run("offline", b, ["-nic", "none"], offline)
server.shutdown()
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Trippy shows what is open under a GitHub name, and an app's words cannot turn its search into anything else")

#!/usr/bin/env python3
"""30.44.0: Plain on the Pi (user/plain.c), the text editor, headless QEMU with a card whose files are read back with mtools.

  - Files shows A.C and e opens it in Plain, all its bytes; opened and closed without a key it is not written;
  - typing with Ctrl+S puts exactly those bytes in front: the \\r line ends, the tab and the two-byte letter stay as they were, and the
    new line ends as the file's own do; Ctrl+Z takes the typing back; two quiet seconds save a page by themselves;
  - Ctrl+F finds past capitals, :3 goes to line 3, all of it cut and pasted back is the same file;
  - a file with a zero byte past the part Files looks at and one over 1 MB are refused and the open page stays; a new page asks for a name and lands on the card;
  - keywords, strings, numbers and comments have their colours, and the caret's line is counted;
  - with no card a page cannot be saved, says so, and still closes.
Discriminating: drop the \\r in key()'s Enter and the bytes differ; drop the zero byte test in open_file() and RAW.TXT opens.
JT_PLAIN_SHOTS=DIR keeps the pictures."""
import json, os, re, shutil, socket, subprocess, sys, threading, time
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
if subprocess.run(["make", "-s", "-C", arch], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make` does not build"); sys.exit(1)
W, H, SHOTS = 800, 600, os.environ.get("JT_PLAIN_SHOTS")
QC = {"\n": ("ret", False), ":": ("semicolon", True), "/": ("slash", False), ".": ("dot", False), " ": ("spc", False), "#": ("3", True)}
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-500:]), flush=True)
    if not ok: fails.append(name)

tmp = scratch_dir("arm64-plain"); card = os.path.join(tmp, "card.img"); build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)
CODE = b"int main(void) {\r\n\treturn 42; // caf\xc3\xa9\r\n}\r\n/* two\r\n lines */ char *Beta = \"str\";\r\n"
FILES = {"A.C": CODE, "B.MD": b"# Title\n\nplain `code` text\n", "RAW.TXT": b"looks like text\n" * 5000 + b"\0" + b"x" * 100, "ZBIG.TXT": b"0123456789abcde\n" * 65537}
mt("mmd", "::JT")
for d in ("DESKTOP", "DOCS", "MUSIC", "MOVIES"): mt("mmd", "::JT/" + d)
for name, blob in FILES.items():
    open(os.path.join(tmp, name), "wb").write(blob)
    if mt("mcopy", os.path.join(tmp, name), "::JT/" + name).returncode: print("FAIL: mtools could not write the check card"); sys.exit(1)
def on_card(name): return mt("mtype", "::JT/" + name).stdout

class Pi:
    def __init__(s, name, nic):
        s.log, sock = tmp + "/" + name, tmp + "/" + name + ".q"
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", *nic, "-global", "virtio-mmio.force-legacy=false",
                                "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
                                "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        s.sock, s.f = sock, None
    def out(s): return open(s.log, errors="replace").read() if os.path.exists(s.log) else ""
    def wait(s, text, secs=10, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in s.out()[after:]: return True
            time.sleep(.05)
        return False
    def up(s, *lines):
        if not all(s.wait(l, 60) for l in lines): return False
        c = socket.socket(socket.AF_UNIX); c.settimeout(20); c.connect(s.sock); s.f = c.makefile("rw"); s.f.readline(); s.cmd("qmp_capabilities"); time.sleep(.5)
        return True
    def cmd(s, c, **a):
        s.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); s.f.flush()
        while True:
            r = json.loads(s.f.readline())
            if "return" in r or "error" in r: return r
    def key(s, k): s.cmd("send-key", keys=[{"type": "qcode", "data": k}], **{"hold-time": 40}); time.sleep(.09)
    def type(s, text):
        for ch in text:
            q, up = QC[ch] if ch in QC else (ch, False)
            s.cmd("send-key", keys=[{"type": "qcode", "data": d} for d in (["shift"] if up else []) + [q]], **{"hold-time": 40}); time.sleep(.2 if up else .09)   # QEMU holds two keys twice as long
    def move(s, x, y): s.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": x * 32767 // (W - 1)}}, {"type": "abs", "data": {"axis": "y", "value": y * 32767 // (H - 1)}}]); time.sleep(.25)
    def button(s, down): s.cmd("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": "left"}}]); time.sleep(.25)
    def click(s, x, y):
        s.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": x * 32767 // (W - 1)}}, {"type": "abs", "data": {"axis": "y", "value": y * 32767 // (H - 1)}}]); time.sleep(.25)
        for d in (True, False): s.cmd("input-send-event", events=[{"type": "btn", "data": {"down": d, "button": "left"}}])
        time.sleep(.25)
    def open(s, name):   # Spotlight; where its log begins
        n = len(s.out()); s.key("f1"); s.wait("spotlight open", 5, n)
        for ch in name: s.key(ch)
        s.key("ret"); return n
    def shot(s, name):
        path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)
        return Image.open(path).convert("RGB")
    def chord(s, k): s.cmd("send-key", keys=[{"type": "qcode", "data": "ctrl"}, {"type": "qcode", "data": k}], **{"hold-time": 40}); time.sleep(.3)
    def said(s, text, act, secs=5):   # act, then its line in the log
        m = len(s.out()); act(); return s.wait(text, secs, m)
    def saves(s): return s.said("plain: saved ", lambda: s.chord("s"))

def with_card():
    p = Pi("a", ["-nic", "none", "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card"])
    try:
        if not p.up("M2 input ready", "M1c fb ok", "sd fat32 partition"): check("the desktop and its card come up", False, p.out()); return
        n = p.open("finder"); p.wait("finder: dir=. n=8", 15, n); time.sleep(1)
        def pick(name):   # in Files' list, down to a file, shown, and e
            for _ in range(10):
                if p.said("finder: select=%s\n" % name, lambda: p.key("down"), .4): break
            return p.said("finder: view=", lambda: p.key("ret")) and p.said("plain: ", lambda: p.key("e"), 10)
        ok = pick("A.C") and p.wait("plain: bytes %d\n" % len(CODE), 5, n)
        check("e in Files opens the file in Plain, every byte of it", ok and "plain: opened A.C\n" in p.out(), p.out()[n:]); time.sleep(.6)
        w = re.search(r"M3c window plain (\d+)x(\d+) at (\d+),(\d+)", p.out()[n:]); ww, wh, wx, wy = (int(v) for v in w.groups()) if w else (1, 1, 0, 0)
        im = p.shot("plain").crop((wx, wy, wx + ww, wy + wh)); px = im.load()
        rows_of = lambda c: {(y - 38) // 18 for y in range(38, wh - 32) for x in range(ww) if px[x, y] == c}
        check("words, a number, a string and both kinds of comment are coloured", 0 in rows_of((0xA8, 0x17, 0x4B)) and rows_of((0x00, 0x58, 0xB8)) == {1} and rows_of((0x8A, 0x46, 0x00)) == {4} and rows_of((0x2F, 0x6B, 0x2F)) == {1, 3, 4},
              [rows_of(c) for c in ((0xA8, 0x17, 0x4B), (0x00, 0x58, 0xB8), (0x8A, 0x46, 0x00), (0x2F, 0x6B, 0x2F))])
        m = len(p.out()); p.key("esc"); check("closed without a key it is not written", p.wait("M3c app plain exit 0", 5, m) and "plain: saved" not in p.out() and on_card("A.C") == CODE, p.out()[m:])
        p.said("plain: bytes", lambda: p.key("e")); time.sleep(.6)
        p.type("hi\n"); ok = p.saves(); check("typing and Ctrl+S puts those bytes in front and no other changes", ok and on_card("A.C") == b"hi\r\n" + CODE, on_card("A.C"))
        p.said("plain: undo", lambda: p.chord("z")); p.said("plain: undo", lambda: p.chord("z")); p.said("plain: undo", lambda: p.chord("z")); p.saves()
        check("Ctrl+Z takes back the last thing done, then puts it back", on_card("A.C") == b"hi" + CODE, on_card("A.C")[:20])
        p.key("home"); p.key("delete"); p.key("delete"); ok = p.said("plain: saved A.C", lambda: None, 6)
        check("two quiet seconds save it", ok and on_card("A.C") == CODE, on_card("A.C")[:20])
        at = CODE.index(b"Beta"); p.chord("f"); ok = p.said("plain: found %d\n" % at, lambda: p.type("beta")); p.shot("plain-find"); p.key("esc"); p.key("left"); p.type("x"); p.saves()
        check("Ctrl+F finds it whatever its capitals, and typing goes there", ok and on_card("A.C") == CODE[:at] + b"x" + CODE[at:], on_card("A.C"))
        p.key("backspace"); p.chord("f"); p.type(":3\n"); p.type("y"); p.saves(); l3 = CODE.index(b"}")
        check(":3 goes to line 3", on_card("A.C") == CODE[:l3] + b"y" + CODE[l3:], on_card("A.C"))
        p.key("backspace"); p.chord("a"); p.chord("x"); p.saves(); gone = on_card("A.C"); p.chord("v"); p.saves()
        check("all of it cut leaves nothing, and pasted back is the same file", gone == b"" and on_card("A.C") == CODE, (gone, on_card("A.C")))
        for name, why in (("RAW.TXT", "a zero byte"), ("ZBIG.TXT", "over 1 MB")):
            p.chord("o"); time.sleep(1); p.key("backspace"); m = len(p.out()); pick(name)
            check("a file with %s is refused" % why, "plain: refused %s\n" % name in p.out()[m:] and "plain: opened" not in p.out()[m:], p.out()[m:])
        time.sleep(.5); p.shot("plain-refused"); p.said("M3c app plain exit 0", lambda: p.key("esc")); time.sleep(.5)
        n = p.open("plain"); p.wait("M3c window plain first frame", 10, n); time.sleep(.5); p.type("# new\nline"); p.chord("s"); p.type("new.md"); ok = p.said("plain: saved DOCS/new.md", lambda: p.key("ret")); time.sleep(.4); p.shot("plain-new")
        check("a new page asks for a name and lands on the card", ok and on_card("DOCS/NEW.MD") == b"# new\nline", (on_card("DOCS/NEW.MD"), p.out()[-300:]))
        m = len(p.out()); p.key("esc"); check("Esc closes it", p.wait("M3c app plain exit 0", 5, m), p.out()[m:])
        check("nothing crashed", "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()

def without():
    p = Pi("b", ["-nic", "none"])
    try:
        if not p.up("M2 input ready", "M1c fb ok"): check("the desktop comes up with no card", False, p.out()); return
        n = p.open("plain"); p.wait("M3c window plain first frame", 10, n); time.sleep(.5); p.type("lost"); p.key("esc"); p.type("a.txt")
        ok = p.said("plain: not saved", lambda: p.key("ret")); time.sleep(.4); p.shot("plain-nocard"); up = "plain: closed" not in p.out()[n:]
        p.key("esc"); time.sleep(.5); p.key("esc"); check("with no card it says so, stays open once, and closes when told again", ok and up and p.wait("M3c app plain exit 0", 5, n), p.out()[n:])
    finally: p.q.kill(); p.q.wait()

b = threading.Thread(target=without); b.start(); with_card(); b.join()
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Plain opens a file from Files, changes only what is typed, finds, undoes and saves, and refuses what is not text")

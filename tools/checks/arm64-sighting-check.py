#!/usr/bin/env python3
"""30.49.0: Sighting on the Pi (user/sighting.c), the lost and found pets, through http_get.

The feedsfix build fetches from this script's own server on the host. Headless QEMUs, each on a card of its own:
  A, a network and an empty card: the board comes in one fetch and is kept byte for byte; Tab is lost, found and reunited, typed words
     find a pet by its place; Enter opens one, whose own photo and no other is asked for and drawn the right way up, and long notes scroll.
  B, A's card and no network: the last board is there, and an opened pet says there is no photo.
  C, a broken file on the card and a server with hostile rows: only whole pets count, sixty at most; a photo that is noise, cut short,
     or claims to be 65,000 pixels wide is no photo and nothing crashes. D, a reply that is not ours leaves the kept board alone.
Discriminating: drop parse()'s PETS cap, or its 160 letters a field, and C crashes; ask for the first pet's photo always and A fails.
JT_SIGHTING_SHOTS=DIR keeps the pictures; JT_SIGHTING_REAL=FILE serves a real board to A, and JT_SIGHTING_PHOTO=FILE its photo."""
import io, json, os, re, shutil, socket, subprocess, sys, threading, time
import http.server
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
if subprocess.run(["make", "-s", "-C", arch, "feedsfixtest"], capture_output=True).returncode:
    print("FAIL: arch/arm64 `make feedsfixtest` does not build"); sys.exit(1)
W, H, SHOTS, REAL = 800, 600, os.environ.get("JT_SIGHTING_SHOTS"), os.environ.get("JT_SIGHTING_REAL")
def pet(i, kind, name, species, place, notes="", photo=""): return "|".join(("n %08x" % i, kind, name, species, "grey", "female", place, "Sep 4, 2026", "Sep %d, 2026" % (i % 28 + 1), "$1000" if i == 1 else "", "", "604-555-01%02d" % i, photo, notes)) + "\n"
NOTES = " ".join("Line %d of the notes says she is shy and hides under porches." % i for i in range(24))
BOARD = ("have 1\n" + pet(1, "L", "Zeena", "cat", "200 St, Langley BC", NOTES, "1") + pet(2, "F", "Brown dog", "dog", "Portage Park", "", "1") + pet(3, "R", "Rex", "dog", "Surrey") + "".join(pet(i, "L", "Cat %d" % i, "cat", "Brookswood" if i == 6 else "Aldergrove") for i in range(4, 10))).encode()
FLOOD = ("have 1\nn 0000|L|x\nn zzzzzzzz|L|a|b|c|d|e|f|g|h|i|j|k|l\n" + pet(1, "X", "Bad kind", "cat", "x") + pet(2, "L", "", "cat", "no name") + pet(3, "L", "Extra", "cat", "x", "a|b|c") + pet(4, "L", "Endless", "s" * 3000, "x") + "|" * 900 + "\n"
         + "".join(pet(i, "L", "Pet %d " % i + "n" * 140, "s" * 90, "p" * 150, "w" * 340 + "\x01\xff", "1") for i in range(16, 86)) + "n 000000ff|L").encode("latin-1")
assert 50000 < len(FLOOD) < 65000   # more than sixty pets, and a reply the Pi takes whole
def jpeg():   # red over blue, so its place, its size and which way up it is all show
    im = Image.new("RGB", (360, 480), (200, 30, 30)); im.paste((30, 60, 200), (0, 240, 360, 480)); b = io.BytesIO(); im.save(b, "JPEG", quality=70, progressive=True); return b.getvalue()
PHOTO = open(os.environ["JT_SIGHTING_PHOTO"], "rb").read() if os.environ.get("JT_SIGHTING_PHOTO") else jpeg()
sof = PHOTO.index(b"\xff\xc2") + 5 if b"\xff\xc2" in PHOTO else 0
BAD = {"00000010": bytes(range(256)) * 200, "00000011": PHOTO[:len(PHOTO) // 2], "00000012": PHOTO[:sof] + b"\xfd\xe8\xfd\xe8" + PHOTO[sof + 4:], "00000013": b""}
LIAR = b"<html>n 00000001|L|x|y|z\n"
asked, answer, photos = [], [open(REAL, "rb").read() if REAL else BOARD], []
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        mine = self.path == "/api/sighting"; body = b""
        if mine: asked.append(1); body = answer[0]
        elif self.path.startswith("/api/sighting/photo?id="): photos.append(self.path[-8:]); body = BAD.get(self.path[-8:], PHOTO)
        try:
            self.send_response(200 if body else 404); self.send_header("Content-Type", "text/plain"); self.send_header("Content-Length", str(len(body)))
            self.end_headers(); self.wfile.write(body)
        except OSError: pass
    def log_message(self, *a): pass
try: server = http.server.ThreadingHTTPServer(("127.0.0.1", 18471), Server)
except OSError: print("FAIL: port 18471 is taken"); sys.exit(1)
threading.Thread(target=server.serve_forever, daemon=True).start()
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-500:]), flush=True)
    if not ok: fails.append(name)

tmp = scratch_dir("arm64-sighting")
def mt(card, *a): return subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env={**os.environ, "MTOOLS_SKIP_CHECK": "1"})
def kept(card, f="SIGHTING"): return mt(card, "mtype", "::JT/%s.TXT" % f).stdout
class Pi:
    def __init__(s, name, card, nic):
        s.log, sock = tmp + "/" + name, tmp + "/" + name + ".q"
        s.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", *nic, "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card", "-global", "virtio-mmio.force-legacy=false",
                                "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none", "-serial", "file:" + s.log,
                                "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "feedsfix-kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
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
    def click(s, x, y):
        s.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": x * 32767 // (W - 1)}}, {"type": "abs", "data": {"axis": "y", "value": y * 32767 // (H - 1)}}]); time.sleep(.25)
        for d in (True, False): s.cmd("input-send-event", events=[{"type": "btn", "data": {"down": d, "button": "left"}}])
        time.sleep(.25)
    def type(s, t):
        for ch in t.lower(): s.key(ch)
    def open(s, name):   # Spotlight; where its log begins
        n = len(s.out()); s.key("f1"); s.wait("spotlight open", 5, n)
        for ch in name: s.key(ch)
        s.key("ret"); return n
    def shot(s, name):
        path = os.path.join(os.path.abspath(SHOTS) if SHOTS else tmp, name + ".ppm"); s.cmd("screendump", filename=path); time.sleep(.3)
        return Image.open(path).convert("RGB")

NET = ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"]
def run(name, card, nic, look):
    p = Pi(name, card, nic)
    try:
        if not p.up("M2 input ready", "net dhcp " if nic is NET else "M1c fb ok"): check("the desktop comes up (%s)" % name, False, p.out()); return
        look(p, p.open("sighting")); p.key("esc"); p.key("esc"); p.key("esc"); check("Esc closes it and nothing crashed (%s)" % name, p.wait("M3c app sighting exit 0", 8) and "KERNEL CRASH" not in p.out() and "stopped," not in p.out(), p.out())
    finally: p.q.kill(); p.q.wait()

def seen(im, red): return sum(1 for r, g, b in im.getdata() if (r > 150 and g < 70 and b < 70 if red else b > 150 and r < 70 and g < 100))
def middle(im, red): ys = [i // W for i, (r, g, b) in enumerate(im.getdata()) if (r > 150 and g < 70 and b < 70 if red else b > 150 and r < 70 and g < 100)]; return sum(ys) / len(ys)
def pets(p, n):
    ok = p.wait("M3c window sighting first frame", 15, n) and p.wait("sighting: pets ", 20, n); time.sleep(.4); before = p.shot("sighting"); t = p.out()[n:]
    if REAL:
        for i in range(10):
            m = len(p.out()); p.key("ret"); p.wait("sighting: photo", 3 if i in (7, 8, 9) else .5, m); time.sleep(.3); p.shot("sighting-real%d" % i); p.key("esc"); p.key("down")
        return
    check("the board comes in one fetch and is on the card byte for byte", ok and "sighting: pets 9\n" in t and t.count("sighting: fetch") == 1 and kept(a) == BOARD, (asked, t))
    p.key("ret"); ok = p.wait("sighting: opens Zeena\n", 5, n) and p.wait("sighting: photo 360\n", 10, n); time.sleep(.4); x = p.shot("sighting-pet")
    red, blue = seen(x, True) - seen(before, True), seen(x, False) - seen(before, False)
    check("Enter opens one with its own photo, drawn whole and the right way up", ok and photos == ["00000001"] and red > 20000 and abs(red - blue) < red * .1 and middle(x, True) < middle(x, False), (photos, red, blue, p.out()[n:]))
    [p.key("down") for _ in range(3)]; time.sleep(.4); y = p.shot("sighting-down"); [p.key("up") for _ in range(4)]; time.sleep(.4); z = p.shot("sighting-up")
    check("long notes scroll down and back", x.tobytes() != y.tobytes() and x.tobytes() == z.tobytes())
    p.key("right"); ok = p.wait("sighting: opens Brown dog\n", 5, n); time.sleep(.6); p.key("right"); ok = ok and p.wait("sighting: opens Cat 4\n", 5, n); time.sleep(.5); p.shot("sighting-none")
    check("the next pets, a photo only where there is one", ok and photos == ["00000001", "00000002"], (photos, p.out()[n:])); p.key("esc")
    m = len(p.out()); [p.key("tab") for _ in range(4)]; time.sleep(.3)
    check("Tab is lost, found, reunited and all", re.findall("sighting: list (\\d+)", p.out()[m:]) == ["7", "1", "1", "8"], p.out()[m:])
    m = len(p.out()); p.type("brookswood"); ok = p.wait("sighting: list 1\n", 5, m); time.sleep(.3); p.shot("sighting-found"); p.key("ret"); check("words find a pet by its place", ok and p.wait("sighting: opens Cat 6\n", 5, m), p.out()[m:]); p.key("esc")
def last(p, n):
    ok = p.wait("sighting: kept 9\n", 15, n) and p.wait("sighting: fetch -19\n", 15, n); time.sleep(.4); p.shot("sighting-offline"); p.key("ret"); ok = ok and p.wait("sighting: no photo -19\n", 5, n); time.sleep(.3); p.shot("sighting-offline-pet")
    check("with no network the last board is there, and an opened pet says there is no photo", ok, p.out()[n:])
def hostile(p, n):
    ok = p.wait("sighting: pets ", 20, n); time.sleep(.5); p.shot("sighting-flood"); t = p.out()[n:]
    check("a broken file is no board, and of a flood sixty whole pets count", ok and "sighting: pets 60\n" in t and "sighting: kept" not in t, t)
    m = len(p.out()); p.key("ret"); ok = True
    for i in range(4): ok = ok and p.wait("sighting: no photo", 10, m); time.sleep(.3); p.shot("sighting-bad%d" % i); m = len(p.out()); p.key("right")
    check("noise, half a photo, one 65,000 wide and none at all are no photo", ok and p.wait("sighting: photo 360\n", 10, m), p.out()[n:])
def liar(p, n):
    ok = p.wait("sighting: kept 9\n", 15, n) and p.wait("sighting: fetch %d\n" % len(LIAR), 20, n); time.sleep(.5); p.shot("sighting-liar"); m = len(p.out()); p.key("down"); p.key("ret")
    check("a reply that is not ours is no pets, and the kept ones still open", ok and p.wait("sighting: opens Brown dog\n", 5, m) and "sighting: pets" not in p.out()[n:], p.out()[n:])

a, c, d = (os.path.join(tmp, x + ".img") for x in "acd")
def card(path, **files):   # built, not copied: arm64-bugle-check.py says why
    build_card(path, False); mt(path, "mmd", "::JT")
    for f, text in files.items():
        with open(path + f, "wb") as o: o.write(text)
        if mt(path, "mcopy", path + f, "::JT/%s.TXT" % f).returncode: print("FAIL: mtools could not write the check card"); sys.exit(1)
card(a)
def pair(*jobs): ts = [threading.Thread(target=run, args=x) for x in jobs]; [t.start() for t in ts]; [t.join() for t in ts]   # two machines at a time
run("a", a, NET, pets)
if not REAL:
    card(c, SIGHTING=b"have 1\nn 0000\xff" + b"\xff" * 3000); card(d, SIGHTING=BOARD)
    answer[0] = FLOOD; pair(("b", a, ["-nic", "none"], last), ("c", c, NET, hostile))
    answer[0] = LIAR; run("d", d, NET, liar); check("and what was kept stays", kept(d) == BOARD, len(kept(d)))
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: Sighting shows the board and each pet's own photo on the Pi, and takes only whole ones")

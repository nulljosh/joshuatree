#!/usr/bin/env python3
"""Depths, the first-person maze shooter, runs as a ring-3 program and plays.

Boots headless with `open=dept`. You start facing east down the top corridor
with a creature four tiles ahead, so space must log "depths: hit 1". The
picture must show textured walls (26.16.0: many colours down one column, not
a flat shade). Then two tiles' walk and
a quarter turn must each change the picture, m must hide the minimap in the
top right, and Esc must close it with exit 0.

The rules of the game (keys and locked doors, both levels, pickups, the three
creatures, bolts, light) and a plain player getting through both levels are
held on the host, where time is exact: tools/checks/depths-host-check.sh.
A scripted player racing real creatures in QEMU's time was not a fair test.

Discriminating: break the raycaster, the textures, the projection that puts
the creature in the crosshair, the walk, the map key or the key handler in
user/depths.c and one of these fails.

Usage: tools/checks/ring3-depths-check.py   (from the repo root, after make kernel.elf)
"""
import json, os, socket, subprocess, sys, time
from PIL import Image
from freeport import free_port
from scratch import scratch_dir

TMP = scratch_dir("ring3depths")
LOG = os.path.join(TMP, "serial.log")
DUMP = os.path.join(TMP, "fb.raw")
FB = 0xfd000000; W, H = 1920, 1080
PORT = free_port()
WIN = (100, 150, 1780, 800)   # device pixels inside the app window, below its title bar, above its HUD

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
for f in (LOG, DUMP):
    try: os.remove(f)
    except FileNotFoundError: pass

q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf", "-append", "open=dept",
                      "-display", "none", "-vga", "std",
                      "-qmp", f"tcp:127.0.0.1:{PORT},server,nowait", "-serial", "file:" + LOG],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
fails = []
def serial():
    try: return open(LOG, errors="replace").read()
    except OSError: return ""
def wait_serial(needle, secs):
    for _ in range(int(secs * 10)):
        if needle in serial(): return True
        time.sleep(0.1)
    return False
try:
    s = None
    for _ in range(150):
        time.sleep(0.2)
        try: s = socket.create_connection(("127.0.0.1", PORT)); break
        except OSError: pass
    if s is None: raise SystemExit("FAIL: QEMU's QMP socket never came up")
    f = s.makefile("rw")
    def cmd(o):
        f.write(json.dumps(o) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r
    f.readline()
    cmd({"execute": "qmp_capabilities"})
    def key(k):
        r = cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k}]}})
        if "error" in r: raise SystemExit(f"FAIL: QMP rejected send-key {k}: {r['error']}")
        time.sleep(0.08)
    def frame():
        cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": DUMP}})
        return Image.frombytes("RGBA", (W, H), open(DUMP, "rb").read(), "raw", "BGRA").convert("RGB").crop(WIN)

    if not wait_serial("ring3app: launching DEPTHS.BIN at ring 3", 40):
        fails.append("Depths was never launched as a ring-3 program (open=dept flag or ring3app.c broken)")
    if not wait_serial("depths: ready", 10):
        fails.append("the program never drew its first frame")
    time.sleep(0.5)
    for _ in range(50):   # the window can take a moment to reach the screen: wait until the crop is not one flat colour
        a = frame()
        if len(set(a.crop((0, 0, a.width, a.height // 2)).getdata())) > 20: break
        time.sleep(0.2)
    if os.environ.get("JT_SHOT"): a.save(os.environ["JT_SHOT"])
    hh = a.height
    cols = max(len({a.getpixel((x, y)) for y in range(hh // 2 - 60, hh // 2 + 60)}) for x in range(40, a.width - 40, 37))
    print(f"up to {cols} colours down a column of the first frame")
    if cols < 6:
        fails.append("the walls are flat colour, not textured (%d colours a column at most)" % cols)

    key("spc")
    if not wait_serial("depths: hit 1", 3):
        fails.append("space did not hit the creature straight ahead")
    # 2. a walk, a turn, the map key: each must change what is drawn
    time.sleep(0.3); before = frame()
    for _ in range(10): key("up")
    time.sleep(0.4); walked = frame()
    for _ in range(8): key("left")
    time.sleep(0.4); turned = frame()
    def differ(p, q): return sum(1 for x, y in zip(p.getdata(), q.getdata()) if x != y)
    print(f"pixels changed: walk {differ(before, walked)}, turn {differ(walked, turned)}")
    if differ(before, walked) < 5000: fails.append("two tiles' walk did not change the picture")
    if differ(walked, turned) < 5000: fails.append("a quarter turn did not change the picture")
    mm = (turned.width - 260, 0, turned.width, 220)
    key("m"); time.sleep(0.4); hidden = frame()
    if differ(turned.crop(mm), hidden.crop(mm)) < 200: fails.append("m did not hide the minimap")

    exits = serial().count("DEPTHS.BIN exited 0")
    key("esc")
    if not wait_serial("depths: closed", 5):
        fails.append("Esc did not reach the program (no closed line)")
    for _ in range(50):
        if serial().count("DEPTHS.BIN exited 0") > exits: break
        time.sleep(0.1)
    if serial().count("DEPTHS.BIN exited 0") <= exits:
        fails.append("Depths did not exit 0 on Esc")
    if "exception: ring-0" in serial() or "panic in" in serial() or "ring3app: BUG" in serial():
        fails.append("the kernel faulted or ring3app logged a BUG line")
finally:
    try: cmd({"execute": "quit"})
    except (ConnectionResetError, BrokenPipeError, OSError, ValueError, NameError): pass
    q.terminate()
    try: q.wait(5)
    except subprocess.TimeoutExpired: q.kill()

if fails:
    print("FAIL:")
    for x in fails: print("  - " + x)
    print("--- serial tail ---")
    print(serial()[-1500:])
    sys.exit(1)
print("PASS: Depths ran at ring 3, drew textured walls, hit the creature ahead, walked, turned and hid its minimap, and closed on Esc")

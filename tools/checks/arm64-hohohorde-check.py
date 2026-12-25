#!/usr/bin/env python3
"""30.40.0: Ho Ho Horde, the Christmas game made of Joshua's other games (user/hohohorde.c), plays on the Pi.

Boots the Pi build headless and opens the game from Spotlight at EL0. Enter goes from the title to the heroes and into the
night; a held d walks (the picture moves); p pauses, and a paused night stands still; Esc closes it with exit 0. Then
`userrun hohohorde check` plays the same minute of the same night as the Mac, Windows, Linux and browser builds and must
print their number, NUMBER below: one wrong sum anywhere in the game, the compiler or the loader changes it.
QEMU, a virtio keyboard and screendumps; no network. Set ARM_HOHO_SHOTS=dir to keep a PPM of each step.
Discriminating: drop hohohorde from user_apps (userapps.S) or game_names (windows.c) and it never opens; change one rule in
user/hohohorde_core.h and the number is another one."""
import json, os, shutil, socket, subprocess, sys, tempfile, time

NUMBER = "8418485f"   # nulljosh/hohohorde's own CI holds its Mac, Windows and Linux apps to it
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."); arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)
if subprocess.run(["make", "-C", arch, "kernel8.elf"], capture_output=True, text=True, timeout=900).returncode:
    raise SystemExit("FAIL: make -C arch/arm64 kernel8.elf failed")
tmp = tempfile.mkdtemp(); log = tmp + "/uart"; sock = tmp + "/qmp"; fails = []; keep = os.environ.get("ARM_HOHO_SHOTS")
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-nic", "none",
                      "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb", "-device", "virtio-keyboard-device", "-display", "none",
                      "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
uart = lambda: open(log, errors="replace").read() if os.path.exists(log) else ""
def wait(needle, secs=20, after=0):
    for _ in range(int(secs * 20)):
        if needle in uart()[after:]: return True
        time.sleep(.05)
    return False
def ok(cond, what):
    print(("  ok: " if cond else "  FAIL: ") + what, flush=True)
    if not cond: fails.append(what)
try:
    if not wait("M1c fb ok", 60): raise SystemExit("FAIL: the desktop did not come up")
    time.sleep(.5)
    s_ = socket.socket(socket.AF_UNIX); s_.settimeout(10); s_.connect(sock); f = s_.makefile("rw"); f.readline()
    def command(c):
        f.write(json.dumps(c) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "error" in r: raise AssertionError(r)
            if "return" in r: return
    def key(k):
        command({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k}], "hold-time": 50}}); time.sleep(.12)
    def held(k, secs):
        for down in (True, False):
            command({"execute": "input-send-event", "arguments": {"events": [{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}]}})
            if down: time.sleep(secs)
    def view(name):   # the middle of the screen, inside the window and clear of the menu bar's clock
        command({"execute": "screendump", "arguments": {"filename": tmp + "/s.ppm"}})
        if keep: os.makedirs(keep, exist_ok=True); shutil.copy(tmp + "/s.ppm", os.path.join(keep, name + ".ppm"))
        _, size, _, data = open(tmp + "/s.ppm", "rb").read().split(b"\n", 3)
        w, h = map(int, size.split())
        return b"".join(data[(y * w + w // 4) * 3:(y * w + w * 3 // 4) * 3] for y in range(h // 6, h * 3 // 5))
    def moved(a, b): return sum(a[i:i + 3] != b[i:i + 3] for i in range(0, len(a), 3)) * 300 / len(a)
    command({"execute": "qmp_capabilities"})
    key("f1")
    for k in "hohohorde": key(k)
    key("ret")
    ok(wait("hohohorde: ready") and wait("M3c window hohohorde first frame"), "Ho Ho Horde opens from Spotlight and draws")
    time.sleep(1.5); a = view("1-title")
    ok(len({a[i:i + 3] for i in range(0, len(a), 3)}) >= 12, "the title is drawn in the game's own colours")
    key("ret"); ok(wait("hohohorde: heroes"), "Enter goes to the heroes"); time.sleep(1.2); view("2-heroes")
    key("ret"); ok(wait("hohohorde: playing"), "Enter starts the night"); time.sleep(1.5); a = view("3-night")
    held("d", 1.5); b = view("4-walked"); m = moved(a, b)
    ok(m > 15, "a held d walks through the town (%.0f%% of the picture changed)" % m)
    key("p"); ok(wait("hohohorde: paused"), "p pauses"); time.sleep(1.5); a = view("5-paused"); time.sleep(1); m = moved(a, view("6-still"))
    ok(m < 8, "a paused night stands still (%.1f%% changed)" % m)
    key("esc"); ok(wait("hohohorde: closed") and wait("M3c app hohohorde exit 0"), "Esc closes it")
    n = len(uart()); key("f1")
    for k in "terminal": key(k)
    key("ret"); time.sleep(1.5)
    for c in "userrun hohohorde check": key("spc" if c == " " else c)
    key("ret")
    done = wait("APP ", 150, n); time.sleep(.3); at = uart()[n:]; got = at[at.find("APP "):][4:12] if done else "nothing"
    ok(got == NUMBER, "a minute played here gives the other builds' number, %s (got %s)" % (NUMBER, got))
    ok("KERNEL CRASH" not in uart() and "M3c app hohohorde stopped" not in uart(), "no fault")
finally:
    q.kill(); q.wait(); shutil.rmtree(tmp, ignore_errors=True) if not fails else print("log kept in", tmp)
if fails: print("FAIL: " + "; ".join(fails)); print(uart()[-1500:]); sys.exit(1)
print("PASS: Ho Ho Horde opens from Spotlight on the Pi, plays, pauses, closes, and plays the same night as every other build")

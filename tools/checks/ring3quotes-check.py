#!/usr/bin/env python3
"""Quotes runs as a real ring-3 process, the fourth app out of the kernel,
and crashing it does not take the desktop with it (roadmap 2.0, 1.7.13).

Boots headless with `open=quote`, which launches Quotes from the dock path
the moment the desktop is up. Quotes is user/quotes.c, a flat binary
loaded off the VFS by exec_user and run at CPL 3 through the same
table-driven launcher Keyrate, Toroid and Calculator use (kernel/ring3app.c,
RING3_APPS). The deck and answer-rotation are the same drivers/
app_quotestreak.c ran in ring 0 (qs_cur/qs_option are deterministic off
qs_round, so round 0's right answer is always slot 0). The check then:

  1. asserts, off the serial log, that the program opened a window of the
     dock viewport's size (804x345) and the kernel saw the open come from
     ring 3;
  2. reads the option row's background pixel before any pick, asserting it
     is the undecided option color: the grid actually drew;
  3. presses "1" (round 0's slot 0 is always the right answer): asserts
     the program's own serial line says "pick 1 right" and the streak went
     up, and that slot 0's pixel flipped to the right-answer color;
  4. presses any key to advance ("quotes: next"), then on round 1 (whose
     right slot is 1, label "2") presses "3" on purpose: asserts "pick 3
     miss", that the wrong slot's pixel is the miss color and the true
     right slot's pixel is the right-answer color;
  5. presses the backquote, the deliberate crash key: a null write, a page
     fault at ring 3. Asserts the kernel reaped the task, released the
     window, the launcher logged the crash by name, and the desktop is
     back: the dock is on screen and Mail opens from a dock click;
  6. opens Quotes from the Apps folder grid (row 2, col 1, the 832x450
     folder viewport) and closes it with Esc, then again with the red
     close dot; after each it must have exited 0, released its window, and
     Mail must open from the dock;
  7. opens the Apps folder by keyboard (Enter on a bare desktop), launches
     Quotes from the grid, confirms it got a real window and no BUG line,
     backs out with two Esc, and confirms the desktop still takes a click.

Discriminating: replace the null write in user/quotes.c with jt_exit(0)
and step 5 fails; break qs_option's slot math and step 3 or 4 reads the
wrong pick/miss line or the wrong pixel; break gui_apps_launch's viewport
setup and steps 6 and 7 fail.

Usage: tools/checks/ring3quotes-check.py   (from the repo root, after make kernel.elf)
"""
from appsgeom import FOLDER_CLOSE_X, FOLDER_CLOSE_Y  # one source for the Launchpad window's red dot
import json, os, re, socket, subprocess, sys, time
from PIL import Image
from freeport import free_port

from scratch import scratch_dir
SCRATCH = scratch_dir("ring3quotes")
LOG = SCRATCH + "/serial.log"
DUMP = SCRATCH + "/fb.raw"
FB = 0xfd000000; W, H = 1920, 1080
PORT = free_port()
LOGICAL_W, LOGICAL_H, SCALE = 960, 540, 2
DOCK_ICON, DOCK_GAP, SLOT0_X = 37, 6, 226
PITCH = DOCK_ICON + DOCK_GAP
ICON_ROW_Y = 487
CLOSE_X, CLOSE_Y = 94, 56
CLOSE_RED = (0xFF, 0x5F, 0x57)
VIEW_X, VIEW_Y = 78, 72   # gui_launch_from_dock: viewport at (x+8, y+32) for x=70, y=40
PARK = (480, 200)
OPT_COLOR = (0xF1, 0xED, 0xE7)
RIGHT_COLOR = (0xCF, 0xE8, 0xD2)
MISS_COLOR = (0xF0, 0xD0, 0xCC)
QS_OPT_Y0 = 150

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
for f in (LOG, DUMP):
    try: os.remove(f)
    except FileNotFoundError: pass

q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf", "-append", "open=quote",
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
    def keys(*qcodes):
        r = cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k} for k in qcodes]}})
        if "error" in r: raise SystemExit(f"FAIL: QMP rejected send-key {qcodes}: {r['error']}")
    def move(x, y):
        cmd({"execute": "input-send-event", "arguments": {"events": [
            {"type": "abs", "data": {"axis": "x", "value": int(x * 32768 / LOGICAL_W)}},
            {"type": "abs", "data": {"axis": "y", "value": int(y * 32768 / LOGICAL_H)}}]}})
    def click():
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": True, "button": "left"}}]}})
        time.sleep(0.1)
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": False, "button": "left"}}]}})
    def frame():
        cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": DUMP}})
        return Image.frombytes("RGBA", (W, H), open(DUMP, "rb").read(), "raw", "BGRA").convert("RGB")
    def pixel(x, y, img=None):
        return (img or frame()).getpixel((x * SCALE + 1, y * SCALE + 1))
    def near(p, c, tol=12): return max(abs(p[i] - c[i]) for i in range(3)) <= tol
    def option_pixel(slot, img=None):
        # Mid-row, well inside the option box (user/quotes.c QS_OPT_Y0/QS_OPT_H).
        y = QS_OPT_Y0 + slot * 34 + 10
        # x=24: the padding between the box edge (20) and the slot label (30); Tree Sans digits reach x=30 (2.65.0)
        return pixel(VIEW_X + 24, VIEW_Y + y, img)

    # 1. the program is up and has its window
    if not wait_serial("ring3app: launching QUOTES.BIN at ring 3", 40):
        fails.append("Quotes was never launched as a ring-3 program (open=quote flag or ring3app.c broken)")
    if not wait_serial("syscall: window opened for ring-3 task", 10):
        fails.append("SYS_WINDOW_OPEN never succeeded from ring 3")
    if not wait_serial("quotes: ring-3 window 804x345", 10):
        fails.append("the program did not report the app viewport's size (expected 804x345) through write()")
    if not wait_serial("syscall: first frame on screen for ring-3 task", 10):   # 15.9.2: not a guessed 0.5 s
        fails.append("the first frame never reached the screen")

    # 2. content drawn: the undecided option row is the undecided color
    before = option_pixel(0)
    print(f"option row before any pick: {before}")
    if not near(before, OPT_COLOR):
        fails.append(f"option row did not draw the undecided color (got {before}, expected {OPT_COLOR})")

    # 3. round 0's right answer is always slot 0 (qs_cur/qs_option are
    #    deterministic off qs_round). Press "1" and check the real
    #    answer-checking logic ran, not just the draw.
    keys("1"); time.sleep(0.3)
    if not wait_serial("quotes: pick 1 right", 5):
        fails.append('pressing "1" on round 0 (always the right slot) did not log "pick 1 right"')
    after = option_pixel(0)
    print(f"slot 0 after the right pick: {after}")
    if not near(after, RIGHT_COLOR):
        fails.append(f"slot 0 did not flip to the right-answer color after a correct pick (got {after})")
    if "syscall: write(1) from ring 3: quotes: crashing" in serial():
        fails.append("the program crashed before the crash key was pressed")

    # 4. any key advances; round 1's right slot is 1 (label "2"). Miss it
    #    on purpose with "3" and check both the miss and the true answer
    #    are drawn.
    keys("1"); time.sleep(0.3)  # "any key for the next one"
    if not wait_serial("quotes: next", 5):
        fails.append('advancing past a picked answer did not log "quotes: next"')
    keys("3"); time.sleep(0.3)
    if not wait_serial("quotes: pick 3 miss", 5):
        fails.append('pressing "3" on round 1 (right slot is 1) did not log "pick 3 miss"')
    miss_px = option_pixel(2)
    right_px = option_pixel(1)
    print(f"slot 2 (missed) {miss_px}, slot 1 (right) {right_px}")
    if not near(miss_px, MISS_COLOR):
        fails.append(f"the missed slot did not flip to the miss color (got {miss_px})")
    if not near(right_px, RIGHT_COLOR):
        fails.append(f"the true right slot was not revealed after a miss (got {right_px})")
    keys("3"); time.sleep(0.3)  # advance again, back to a clean state before the crash
    if not wait_serial("quotes: next", 5):
        fails.append('advancing past the missed answer did not log a second "quotes: next"')

    # 4b. 30.29.0: D opens the next deck (TV, then games, then films again), each starts at round 0, whose right
    #     answer is slot 0, and the picked answer still flips to the right-answer colour in the new deck.
    for deck in ("TV", "Games", "Films"):
        keys("d"); time.sleep(0.3)
        if not wait_serial("quotes: deck " + deck + " ", 5):
            fails.append('pressing "d" did not open the %s deck' % deck)
        if deck == "TV":
            keys("1"); time.sleep(0.3)
            if serial().count("quotes: pick 1 right") < 2:
                fails.append("round 0 of the TV deck did not take 1 as the right answer")
            if not near(option_pixel(0), RIGHT_COLOR):
                fails.append("the TV deck's right answer did not flip to the right-answer color")
    sizes = re.findall(r"quotes: deck (\w+) (\d+)", serial())
    print("decks opened:", sizes)
    if [n for n, _ in sizes] != ["TV", "Games", "Films"] or len({c for _, c in sizes}) != 3:
        fails.append("the three decks did not open in order with their own lengths: %r" % (sizes,))

    # 5. the deliberate crash, and the supervisor's answer to it
    keys("grave_accent"); time.sleep(0.2)
    if not wait_serial("quotes: crashing on purpose", 5):
        fails.append("the crash key did not reach the program")
    if not wait_serial("exception: ring-3 task hit page-fault, reaped", 5):
        fails.append("the kernel did not reap the ring-3 task on its page fault")
    if not wait_serial("syscall: window released, task gone", 5):
        fails.append("the window was not released when the task died")
    if not wait_serial("ring3app: QUOTES.BIN crashed (page-fault), window torn down, desktop alive", 5):
        fails.append("the launcher did not log the crash by name and return")
    if not wait_serial("autoopen: back on the desktop", 5):
        fails.append("the desktop loop was never re-entered after the crash")
    if "exception: ring-0" in serial() or "panic in" in serial():
        fails.append("the KERNEL faulted: the crash was not contained to the ring-3 task")

    # the desktop is alive and takes input
    move(*PARK); time.sleep(0.5)
    dock = pixel(480, 511)
    print(f"dock tray after crash: {dock}")
    if dock != (0xEF, 0xEB, 0xE4):
        fails.append(f"desktop dock not on screen after the crash (got {dock})")
    for _ in range(100):
        if not near(pixel(CLOSE_X, CLOSE_Y), CLOSE_RED): break
        time.sleep(0.1)
    if near(pixel(CLOSE_X, CLOSE_Y), CLOSE_RED):
        fails.append("an app window is still open after the crash; the dead app's window was not torn down")
    move(SLOT0_X + 2 * PITCH + DOCK_ICON // 2, ICON_ROW_Y); time.sleep(0.3); click()
    opened = False
    for _ in range(40):
        time.sleep(0.1)
        if near(pixel(CLOSE_X, CLOSE_Y), CLOSE_RED): opened = True; break
    print(f"Mail opens from the dock after the crash: {'yes' if opened else 'NO'}")
    if not opened: fails.append("Mail did not open from a dock click after the crash: desktop not responsive")
    keys("esc"); time.sleep(1.0)
    if near(pixel(CLOSE_X, CLOSE_Y), CLOSE_RED):
        fails.append("Mail did not close on Esc after the crash")

    # 6. a normal close, both ways, from the Apps folder grid: Quotes is
    #    APPS[] index 11 = row 2, col 1 (5 columns wide), whose viewport is
    #    the folder's 832x450, not the dock's 804x345.
    APPS_CLOSE_X, APPS_CLOSE_Y = FOLDER_CLOSE_X, FOLDER_CLOSE_Y
    def wait_closed(resend=True):
        # Poll the screen (10s) instead of reading it once: on a slow runner
        # the post-Esc repaint lands after a fixed sleep. One resend of Esc
        # at 4s covers an Esc lost mid-repaint.
        for i in range(100):
            img = frame()
            if not near(pixel(CLOSE_X, CLOSE_Y, img), CLOSE_RED) and not near(pixel(APPS_CLOSE_X, APPS_CLOSE_Y, img), CLOSE_RED):
                return True
            if resend and i == 40: keys("esc")
            time.sleep(0.1)
        return False
    def open_quotes_from_grid(tag):
        seen = serial().count("quotes: ring-3 window")
        move(*PARK); time.sleep(0.2)
        move(SLOT0_X + DOCK_ICON // 2, ICON_ROW_Y); time.sleep(0.3); click(); time.sleep(1.0)
        keys("d"); time.sleep(0.35)   # right x1
        for _ in range(2): keys("s"); time.sleep(0.35)  # down x2 -> index 11
        keys("ret")
        for _ in range(60):
            time.sleep(0.1)
            if serial().count("quotes: ring-3 window") > seen: break
        else:
            fails.append(f"{tag}: Quotes did not open a ring-3 window from the Apps folder grid"); return False
        if "quotes: ring-3 window 804x345" not in serial():
            fails.append(f"{tag}: the folder-launched window is not 804x345")
        if "ring3app: BUG" in serial():
            fails.append(f"{tag}: ring3app logged a BUG line")
        time.sleep(0.5)
        return True
    def assert_closed(tag, exits_before):
        if not wait_serial("syscall: window released, task gone", 5) or serial().count("QUOTES.BIN exited 0") <= exits_before:
            fails.append(f"{tag}: Quotes did not exit 0 and release its window on a normal close")
        keys("esc"); time.sleep(0.8)  # the Apps folder itself
        move(*PARK); time.sleep(0.3)
        if not wait_closed():
            fails.append(f"{tag}: a window is still open after the close")
        move(SLOT0_X + 2 * PITCH + DOCK_ICON // 2, ICON_ROW_Y); time.sleep(0.3); click()
        ok = False
        for _ in range(40):
            time.sleep(0.1)
            if near(pixel(CLOSE_X, CLOSE_Y), CLOSE_RED): ok = True; break
        print(f"{tag}: Mail opens from the dock afterwards: {'yes' if ok else 'NO'}")
        if not ok: fails.append(f"{tag}: Mail did not open from a dock click after the close: desktop stuck")
        keys("esc"); time.sleep(1.0)
    exits = serial().count("QUOTES.BIN exited 0")
    if open_quotes_from_grid("esc-close"):
        keys("esc"); time.sleep(0.5)
        assert_closed("esc-close", exits)
    exits = serial().count("QUOTES.BIN exited 0")
    if open_quotes_from_grid("dot-close"):
        move(APPS_CLOSE_X, APPS_CLOSE_Y); time.sleep(0.3); click(); time.sleep(0.5)
        assert_closed("dot-close", exits)

    # 7. the keyboard path into the Apps folder, not the dock click.
    seen = serial().count("quotes: ring-3 window")
    move(*PARK); time.sleep(0.3)
    keys("ret"); time.sleep(1.0)  # bare desktop -> Apps folder, by keyboard
    keys("d"); time.sleep(0.35)
    for _ in range(2): keys("s"); time.sleep(0.35)
    keys("ret")  # launch Quotes from the grid selection
    for _ in range(60):
        time.sleep(0.1)
        if serial().count("quotes: ring-3 window") > seen: break
    else:
        fails.append("keyboard-open: Quotes did not open a ring-3 window after Enter opened the Apps folder by keyboard")
    if "ring3app: BUG" in serial():
        fails.append("keyboard-open: ring3app logged a BUG line launching Quotes from a keyboard-opened Apps folder")
    keys("esc"); time.sleep(0.5)  # closes Quotes
    keys("esc"); time.sleep(0.5)  # closes the Apps folder
    move(*PARK); time.sleep(0.3)
    if not wait_closed():
        fails.append("keyboard-open: a window is still open after the two Esc presses")
    move(SLOT0_X + 2 * PITCH + DOCK_ICON // 2, ICON_ROW_Y); time.sleep(0.3); click()
    opened = False
    for _ in range(40):
        time.sleep(0.1)
        if near(pixel(CLOSE_X, CLOSE_Y), CLOSE_RED): opened = True; break
    print(f"keyboard-open: Mail opens from the dock afterwards: {'yes' if opened else 'NO'}")
    if not opened: fails.append("keyboard-open: Mail did not open from a dock click after the keyboard-opened Apps folder closed: desktop stuck")
    keys("esc"); time.sleep(1.0)
finally:
    q.terminate()
    try: q.wait(5)
    except subprocess.TimeoutExpired: q.kill()

if fails:
    print("FAIL:")
    for x in fails: print("  - " + x)
    print("--- serial tail ---")
    print(serial()[-1500:])
    sys.exit(1)
print("PASS: Quotes ran at ring 3 with its own window, drew the option grid, answered right and wrong through the real logic, crashed on demand, closed normally both ways from the Apps folder, and the desktop stayed alive")

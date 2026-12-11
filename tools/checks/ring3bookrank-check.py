#!/usr/bin/env python3
"""Bookrank runs as a real ring-3 process, the fifth app out of the kernel
(roadmap 2.0). Boots headless with `open=bookr`, which launches Bookrank
from the dock path the moment the desktop is up. Bookrank is
user/bookrank.c, a flat binary loaded off the VFS by exec_user and run at
CPL 3 through the same table-driven launcher Keyrate, Toroid, Calculator
and Quotes use (kernel/ring3app.c, RING3_APPS[4]). The ten-book list and
two-pane layout (ranked list left, title/author/summary right) are the
same kernel/bookrank.h ran in ring 0, now redrawn from user space. The
check then:

  1. asserts, off the serial log, that the program opened a window of the
     dock viewport's size and the kernel saw the open come from ring 3;
  2. reads row 0's background pixel, asserting it is the selected-row
     color (row 0 is selected by default) and row 1 is the plain row
     color;
  3. presses down-arrow: asserts the program's own serial line says
     "bookrank: sel 2" and the pixel at row 1 flips to the selected color
     while row 0 goes back to the plain row color;
  4. clicks row 3 directly (the JT_EV_CLICK path, not the keyboard):
     asserts "bookrank: sel 3" and the matching pixel flip;
  5. presses the backquote, the deliberate crash key: a null write, a
     page fault at ring 3. Asserts the kernel reaped the task, released
     the window, the launcher logged the crash by name, and the desktop
     is back: the dock is on screen and Mail opens from a dock click;
  6. opens Bookrank from the Apps folder grid (row 2, col 0 -- APPS[]
     index 10, 5 columns wide) and closes it with Esc, then again with
     the red close dot; after each it must have exited 0, released its
     window, and Mail must open from the dock;
  7. opens the Apps folder by keyboard (Enter on a bare desktop), launches
     Bookrank from the grid, confirms it got a real window and no BUG
     line, backs out with two Esc, and confirms the desktop still takes
     a click.

Discriminating: replace the null write in user/bookrank.c with jt_exit(0)
and step 5 fails; break the selection math (br_sel clamping or the sel-log
write) and step 3 or 4 reads the wrong log line or the wrong pixel; break
gui_apps_launch's viewport setup and steps 6 and 7 fail.

Usage: tools/checks/ring3bookrank-check.py   (from the repo root, after make kernel.elf)
"""
from appsgeom import FOLDER_CLOSE_X, FOLDER_CLOSE_Y  # one source for the Launchpad window's red dot
import json, os, socket, subprocess, sys, time
from PIL import Image

LOG = "/tmp/jt-ring3bookrank-serial.log"
DUMP = "/tmp/jt-ring3bookrank.raw"
FB = 0xfd000000; W, H = 1920, 1080
PORT = 4474
LOGICAL_W, LOGICAL_H, SCALE = 960, 540, 2
DOCK_ICON, DOCK_GAP, SLOT0_X = 37, 6, 226
PITCH = DOCK_ICON + DOCK_GAP
ICON_ROW_Y = 487
CLOSE_X, CLOSE_Y = 94, 56
CLOSE_RED = (0xFF, 0x5F, 0x57)
VIEW_X, VIEW_Y = 78, 72   # gui_launch_from_dock: viewport at (x+8, y+32) for x=70, y=40
PARK = (480, 200)
ROW_COLOR = (0xF1, 0xED, 0xE7)   # ROW
SEL_COLOR = (0xE2, 0xD8, 0xCC)   # SEL
BR_LIST_X, BR_LIST_TOP, BR_ITEM_H = 20, 56, 28

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
for f in (LOG, DUMP):
    try: os.remove(f)
    except FileNotFoundError: pass

q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf", "-append", "open=bookr",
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
    for _ in range(50):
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
    def row_pixel(row, img=None):
        y = BR_LIST_TOP + row * BR_ITEM_H + 2  # above the title glyphs (y+6), AA text no longer lands on the probe
        return pixel(VIEW_X + BR_LIST_X + 30, VIEW_Y + y, img)

    # 1. the program is up and has its window
    if not wait_serial("ring3app: launching BOOKRANK.BIN at ring 3", 40):
        fails.append("Bookrank was never launched as a ring-3 program (open=bookr flag or ring3app.c broken)")
    if not wait_serial("syscall: window opened for ring-3 task", 10):
        fails.append("SYS_WINDOW_OPEN never succeeded from ring 3")
    win_line = None
    for line in serial().splitlines():
        if "bookrank: ring-3 window " in line: win_line = line
    if win_line is None:
        fails.append("the program did not report its window size through write()")
    else:
        print(f"window line: {win_line}")
        if "804x345" not in win_line:
            fails.append(f"expected the dock viewport's 804x345, got: {win_line}")
# 14.1.2: the first frame, not one sample a fixed 0.5 s after the app's line: on a loaded runner the window's first
    # present landed after it and the rows read the wallpaper (CI run 46698398118). Same 10 s deadline as the waits above.
    def settle(drawn, secs=10):
        end = time.time() + secs
        while True:
            img = frame()
            if drawn(img) or time.time() > end: return img
            time.sleep(0.2)
    img = settle(lambda im: near(row_pixel(0, im), SEL_COLOR) and near(row_pixel(1, im), ROW_COLOR))

    # 2. content drawn: row 0 is selected by default, row 1 is plain
    row0 = row_pixel(0, img)
    row1 = row_pixel(1, img)
    print(f"row 0 (selected) {row0}, row 1 (plain) {row1}")
    if not near(row0, SEL_COLOR):
        fails.append(f"row 0 was not drawn as selected by default (got {row0}, expected {SEL_COLOR})")
    if not near(row1, ROW_COLOR):
        fails.append(f"row 1 was not drawn as a plain row (got {row1}, expected {ROW_COLOR})")

    # 3. down-arrow moves the selection to row 1 (br_sel 1, "sel 2")
    keys("down"); time.sleep(0.3)
    if not wait_serial("bookrank: sel 2", 5):
        fails.append('pressing down-arrow did not log "bookrank: sel 2"')
    row0 = row_pixel(0); row1 = row_pixel(1)
    print(f"after down: row 0 {row0}, row 1 {row1}")
    if not near(row1, SEL_COLOR):
        fails.append(f"row 1 did not flip to selected after down-arrow (got {row1})")
    if not near(row0, ROW_COLOR):
        fails.append(f"row 0 did not go back to the plain color after selection moved (got {row0})")

    # 4. a direct click on row 3 (JT_EV_CLICK path, not the keyboard)
    click_x = VIEW_X + BR_LIST_X + 40
    click_y = VIEW_Y + BR_LIST_TOP + 2 * BR_ITEM_H + 10
    move(click_x, click_y); time.sleep(0.3); click(); time.sleep(0.3)
    if not wait_serial("bookrank: sel 3", 5):
        fails.append('clicking row 2 (index 2, "3rd") did not log "bookrank: sel 3"')
    row2 = row_pixel(2)
    print(f"after click: row 2 {row2}")
    if not near(row2, SEL_COLOR):
        fails.append(f"the clicked row did not flip to selected (got {row2})")

    # 5. the deliberate crash, and the supervisor's answer to it
    keys("grave_accent"); time.sleep(0.2)
    if not wait_serial("bookrank: crashing on purpose", 5):
        fails.append("the crash key did not reach the program")
    if not wait_serial("exception: ring-3 task hit page-fault, reaped", 5):
        fails.append("the kernel did not reap the ring-3 task on its page fault")
    if not wait_serial("syscall: window released, task gone", 5):
        fails.append("the window was not released when the task died")
    if not wait_serial("ring3app: BOOKRANK.BIN crashed (page-fault), window torn down, desktop alive", 5):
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

    # 6. a normal close, both ways, from the Apps folder grid: Bookrank is
    #    APPS[] index 10 = row 2, col 0 (5 columns wide), whose viewport is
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
    def open_bookrank_from_grid(tag):
        seen = serial().count("bookrank: ring-3 window")
        move(*PARK); time.sleep(0.2)
        move(SLOT0_X + DOCK_ICON // 2, ICON_ROW_Y); time.sleep(0.3); click(); time.sleep(1.0)
        for _ in range(2): keys("s"); time.sleep(0.35)  # down x2 -> index 10, no right needed
        keys("ret")
        for _ in range(60):
            time.sleep(0.1)
            if serial().count("bookrank: ring-3 window") > seen: break
        else:
            fails.append(f"{tag}: Bookrank did not open a ring-3 window from the Apps folder grid"); return False
        if "bookrank: ring-3 window 804x345" not in serial():
            fails.append(f"{tag}: the folder-launched window is not 804x345")
        if "ring3app: BUG" in serial():
            fails.append(f"{tag}: ring3app logged a BUG line")
        time.sleep(0.5)
        return True
    def assert_closed(tag, exits_before):
        if not wait_serial("syscall: window released, task gone", 5) or serial().count("BOOKRANK.BIN exited 0") <= exits_before:
            fails.append(f"{tag}: Bookrank did not exit 0 and release its window on a normal close")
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
    exits = serial().count("BOOKRANK.BIN exited 0")
    if open_bookrank_from_grid("esc-close"):
        keys("esc"); time.sleep(0.5)
        assert_closed("esc-close", exits)
    exits = serial().count("BOOKRANK.BIN exited 0")
    if open_bookrank_from_grid("dot-close"):
        move(APPS_CLOSE_X, APPS_CLOSE_Y); time.sleep(0.3); click(); time.sleep(0.5)
        assert_closed("dot-close", exits)

    # 7. the keyboard path into the Apps folder, not the dock click.
    seen = serial().count("bookrank: ring-3 window")
    move(*PARK); time.sleep(0.3)
    keys("ret"); time.sleep(1.0)  # bare desktop -> Apps folder, by keyboard
    for _ in range(2): keys("s"); time.sleep(0.35)
    keys("ret")  # launch Bookrank from the grid selection
    for _ in range(60):
        time.sleep(0.1)
        if serial().count("bookrank: ring-3 window") > seen: break
    else:
        fails.append("keyboard-open: Bookrank did not open a ring-3 window after Enter opened the Apps folder by keyboard")
    if "ring3app: BUG" in serial():
        fails.append("keyboard-open: ring3app logged a BUG line launching Bookrank from a keyboard-opened Apps folder")
    keys("esc"); time.sleep(0.5)  # closes Bookrank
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
print("PASS: Bookrank ran at ring 3 with its own window, drew the ranked list with a default selection, moved it by keyboard and mouse through the real logic, crashed on demand, closed normally both ways from the Apps folder, and the desktop stayed alive")

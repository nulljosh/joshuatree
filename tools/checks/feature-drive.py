#!/usr/bin/env python3
"""Headless feature-drive: every app's main action, headless.

Opens each app and performs its MAIN ACTION (not just opens it), saves a PNG
after the action, closes it, and fails on any crash. The point is exercising
each feature once.

Per-app actions:
- Notes: type "soak" then Ctrl+S (saves to disk)
- Reminders: press a, type "milk", Enter (adds a reminder)
- Calendar: press right (next tab, Week view)
- Terminal: type "help" Enter
- Chat: type "hi" Enter (offline, just proving no crash)
- Search: type "read" (filters the file list)
- Calculator: type "2+2" Enter
- Stocks: press right (next tab)
- Epiphany: press right (next tab)
- Contacts: press a then Esc (add prompt then cancel)
- Patois: press 1 (pick first answer)
- Quotes: press 1
- Thinkpond: press u (upvote)
- Toroid: press space (pause/unpause)
- Keyrate: type "the"
- Bookrank, Fieldbook, Scrounge, Portfolio, Activity: press down twice
- Files, Mail, Weather, Trash: open only (already covered by gallery)

Before/after pixel comparison with PIL ImageChops to detect screen changes.

Usage: tools/checks/feature-drive.py [outdir]   (from the repo root, after make kernel.elf)
"""
from appsgeom import FOLDER_CLOSE_X, FOLDER_CLOSE_Y  # one source for the Launchpad window's red dot
import json, os, re, socket, subprocess, sys, time
from PIL import Image, ImageChops
from freeport import free_port
from scratch import scratch_dir

TMP = scratch_dir("feature-drive")  # private per run, see scratch.py
LOG = os.path.join(TMP, "serial.log")
DUMP = os.path.join(TMP, "fb.raw")
FB = 0xfd000000; W, H = 1920, 1080
PORT = free_port()
LOGICAL_W, LOGICAL_H, SCALE = 960, 540, 2
DOCK_ICON, DOCK_GAP, SLOT0_X = 37, 6, 226
PITCH = DOCK_ICON + DOCK_GAP
ICON_ROW_Y = 487
APPS_CLOSE_X, APPS_CLOSE_Y = FOLDER_CLOSE_X, FOLDER_CLOSE_Y
CLOSE_X, CLOSE_Y = 94, 56
WIDE_CLOSE_X, WIDE_CLOSE_Y = 94, 56  # ring-3 windows now open at the resizable full-pane frame (feat/win-resize)
CLOSE_RED = (0xFF, 0x5F, 0x57)
PARK = (480, 200)

# App names from kernel/kernel.c APPS[].name (indices 0-25)
APPS = ["Files", "Mail", "Calendar", "Notes", "Reminders", "Terminal", "Samantha", "Weather",
        "Scrounge", "Keyrate", "Bookrank", "Quotes", "Plan", "Patois", "Toroid", "Thinkpond",
        "Fieldbook", "Contacts", "Calculator", "Stocks", "Search", "Epiphany",
        "Portfolio", "Activity", "Apps", "Trash"]

# Apps to test with actions: (index, name, action_keys_or_string)
# action_keys: list of qcode strings or special commands like ("type", "text")
ACTIONS = [
    (3, "Notes", [("type", "soak"), "ctrl-s"]),
    (4, "Reminders", ["a", ("type", "milk"), "ret"]),
    (2, "Calendar", ["right"]),
    (5, "Terminal", [("type", "help"), "ret"]),
    (6, "Samantha", [("type", "hi"), "ret"]),
    (19, "Search", [("type", "read")]),
    (17, "Calculator", [("type", "2+2"), "ret"]),
    (18, "Stocks", ["right"]),
    (20, "Epiphany", ["right"]),
    (16, "Contacts", ["a", "esc"]),
    (12, "Patois", ["1"]),
    (11, "Quotes", ["1"]),
    (14, "Thinkpond", ["u"]),
    (13, "Toroid", ["space"]),
    (9, "Keyrate", [("type", "the")]),
    (10, "Bookrank", ["down", "down"]),
    (15, "Fieldbook", ["down", "down"]),
    (8, "Scrounge", ["down", "down"]),
    (21, "Portfolio", ["down", "down"]),
    (22, "Activity", ["down", "down"]),
    (0, "Files", []),  # open only
    (1, "Mail", []),   # open only
    (7, "Weather", []),  # open only
    (25, "Trash", []),  # open only
]

CRASH_PATTERNS = [
    r"Kernel panic",
    r"Exception",
    r"GPF",
    r"NULL pointer",
    r"SIGSEGV",
]

outdir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(TMP, "shots")
os.makedirs(outdir, exist_ok=True)

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
for f in (LOG, DUMP):
    try: os.remove(f)
    except FileNotFoundError: pass

q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf", "-display", "none", "-vga", "std",
                      "-qmp", f"tcp:127.0.0.1:{PORT},server,nowait", "-serial", "file:" + LOG],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
results = []
fails = []
start_time = time.time()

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

    def move(x, y):
        cmd({"execute": "input-send-event", "arguments": {"events": [
            {"type": "abs", "data": {"axis": "x", "value": int(x * 32768 / LOGICAL_W)}},
            {"type": "abs", "data": {"axis": "y", "value": int(y * 32768 / LOGICAL_H)}}]}})
    def click():
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": True, "button": "left"}}]}})
        time.sleep(0.1)
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": False, "button": "left"}}]}})
    def key(qcode):
        # "shift-equal" style combos are several qcodes in one send-key, not
        # one qcode string (QMP rejects that and the key silently vanishes).
        cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k} for k in qcode.split("-")]}})
        time.sleep(0.35)
    def type_text(text):
        """Type a text string character by character."""
        for c in text:
            if c.isupper():
                qcode = "shift-" + c.lower()
            elif c == ' ':
                qcode = "spc"
            elif c == '.':
                qcode = "dot"
            elif c == ',':
                qcode = "comma"
            elif c == '+':
                qcode = "shift-equal"
            else:
                qcode = c.lower()
            key(qcode)
    def dump():
        cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": DUMP}})
        return Image.frombytes("RGBA", (W, H), open(DUMP, "rb").read(), "raw", "BGRA").convert("RGB")
    def pixel(x, y):
        cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": DUMP}})
        img = Image.frombytes("RGBA", (W, H), open(DUMP, "rb").read(), "raw", "BGRA").convert("RGB")
        return img.getpixel((x * SCALE + 1, y * SCALE + 1))
    def window_open():
        p1 = pixel(CLOSE_X, CLOSE_Y)
        p2 = pixel(APPS_CLOSE_X, APPS_CLOSE_Y)
        is_red_1 = max(abs(p1[i] - CLOSE_RED[i]) for i in range(3)) <= 12
        is_red_2 = max(abs(p2[i] - CLOSE_RED[i]) for i in range(3)) <= 12
        p3 = pixel(WIDE_CLOSE_X, WIDE_CLOSE_Y)
        is_red_3 = max(abs(p3[i] - CLOSE_RED[i]) for i in range(3)) <= 12
        p4 = pixel(24, 24)   # 2.9.0: Samantha is full screen, her red dot sits at the corner
        is_red_4 = max(abs(p4[i] - CLOSE_RED[i]) for i in range(3)) <= 12
        return is_red_1 or is_red_2 or is_red_3 or is_red_4

    # Wait for desktop to be ready
    for _ in range(120):
        if pixel(480, 511) == (0xEF, 0xEB, 0xE4):
            break
        time.sleep(0.25)
    else:
        raise SystemExit("FAIL: desktop dock did not appear within 30 seconds")
    time.sleep(0.3)

    def close_window():
        """Close current window via pointer, at most once.

        A second click here after the first one already closed the app
        would land on whatever redrew at the same pixel next -- the Apps
        folder underneath, whose own close control sits at the same
        titlebar position -- and close that too. That leaves the
        deliberate trailing Esc below (meant to close the folder) to land
        on a bare desktop instead, and kernel.c's gui_run quits the whole
        GUI to the text shell on an Esc with zero windows open. Linux CI's
        QEMU redraws the folder behind a self-closing app (Quotes: any
        click outside its answer grid closes it) fast enough for this
        loop to catch and re-click it before returning; macOS didn't hit
        the same window. One click, then stop -- retrying only while
        nothing has registered yet, never after a click already landed.
        """
        for _ in range(5):
            if not window_open(): break
            p1 = pixel(CLOSE_X, CLOSE_Y)
            p2 = pixel(APPS_CLOSE_X, APPS_CLOSE_Y)
            is_red_1 = max(abs(p1[i] - CLOSE_RED[i]) for i in range(3)) <= 12
            is_red_2 = max(abs(p2[i] - CLOSE_RED[i]) for i in range(3)) <= 12
            p3 = pixel(WIDE_CLOSE_X, WIDE_CLOSE_Y)
            is_red_3 = max(abs(p3[i] - CLOSE_RED[i]) for i in range(3)) <= 12
            if is_red_3:
                move(WIDE_CLOSE_X, WIDE_CLOSE_Y); time.sleep(0.3); click(); time.sleep(0.8)
                break
            elif is_red_1:
                move(CLOSE_X, CLOSE_Y); time.sleep(0.3); click(); time.sleep(0.8)
                break
            elif is_red_2:
                move(APPS_CLOSE_X, APPS_CLOSE_Y); time.sleep(0.3); click(); time.sleep(0.8)
                break
            elif max(abs(pixel(24, 24)[i] - CLOSE_RED[i]) for i in range(3)) <= 12:
                move(24, 24); time.sleep(0.3); click(); time.sleep(0.8)   # Samantha's red dot (2.9.0)
                break
            else:
                break
        move(*PARK); time.sleep(0.3)

    # Process each action
    for app_idx, app_name, action_keys in ACTIONS:
        opened = False
        action_changed = False
        png_path = None

        try:
            move(*PARK); time.sleep(0.2)
            grid = dump().crop((200, 120, 1720, 900))
            if app_idx == 25:
                # Trash is not in the Apps folder grid; it is dock slot 10.
                move(SLOT0_X + 10 * PITCH + DOCK_ICON // 2, ICON_ROW_Y); time.sleep(0.3)
                click()
            else:
                apps_centre = SLOT0_X + 0 * PITCH + DOCK_ICON // 2
                move(apps_centre, ICON_ROW_Y); time.sleep(0.3)
                click(); time.sleep(1.0)
                for _ in range(app_idx % 5):
                    key("d")  # right
                for _ in range(app_idx // 5):
                    key("s")  # down
                grid = dump().crop((200, 120, 1720, 900))
                key("ret")  # launch app

            # Wait for window to open
            for _ in range(60):
                time.sleep(0.1)
                now = dump().crop((200, 120, 1720, 900))
                hist = ImageChops.difference(grid, now).convert('L').histogram()
                changed = sum(hist) - hist[0]
                if window_open() and changed > 0.05 * grid.width * grid.height:
                    opened = True
                    break
            time.sleep(0.5)

            if opened:
                # Capture before-action state
                before_action = dump().crop((200, 120, 1720, 900))

                # Perform the action
                if action_keys:
                    for item in action_keys:
                        if isinstance(item, tuple) and item[0] == "type":
                            type_text(item[1])
                        else:
                            key(item)
                    time.sleep(0.5)  # wait for action to settle

                # Capture after-action state
                after_action = dump().crop((200, 120, 1720, 900))

                # Check if the screen changed
                hist = ImageChops.difference(before_action, after_action).convert('L').histogram()
                diff_pixels = sum(hist) - hist[0]
                action_changed = diff_pixels > 300  # a changed digit is a few hundred pixels; 2% of the pane was far too coarse

                # Dump framebuffer and save PNG
                img = dump()
                png_path = os.path.join(outdir, f"{app_idx:02d}-{app_name}-action.png")
                img.save(png_path)

                action_str = "yes" if action_changed else "NO"
                results.append((app_idx, app_name, True, action_changed, png_path))
                print(f"{app_idx:2d} {app_name:15s} opened yes    action {action_str:3s}  {png_path}")
            else:
                results.append((app_idx, app_name, False, False, None))
                print(f"{app_idx:2d} {app_name:15s} opened NO")
                fails.append(f"app {app_idx} ({app_name}) never opened a window")

            # Close the window
            close_window()
            # Close the Apps folder
            key("esc"); time.sleep(0.5)

        except Exception as e:
            results.append((app_idx, app_name, False, False, None))
            print(f"{app_idx:2d} {app_name:15s} ERROR: {e}")
            fails.append(f"app {app_idx} ({app_name}) exception: {e}")
            try: key("esc"); time.sleep(0.3)
            except: pass

    # Check for crashes in the serial log
    try:
        with open(LOG, errors="replace") as lf:
            log_content = lf.read()
            for pattern in CRASH_PATTERNS:
                if re.search(pattern, log_content, re.IGNORECASE):
                    fails.append(f"kernel crash detected: {pattern}")
    except FileNotFoundError:
        pass

    try: cmd({"execute": "quit"})
    except (ConnectionResetError, BrokenPipeError, OSError): pass

finally:
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill()

elapsed = time.time() - start_time
print()
opened_count = sum(1 for _, _, opened, _, _ in results if opened)
action_count = sum(1 for _, _, opened, changed, _ in results if opened and changed)
print(f"Summary: {opened_count}/{len(results)} apps opened in {elapsed:.1f}s, {action_count} actions changed the screen")
print(f"Output: {outdir}")

if fails:
    for x in fails: print("FAIL:", x)
    sys.exit(1)

print("PASS: every app opened and action executed, no crashes detected")

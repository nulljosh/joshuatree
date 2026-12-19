#!/usr/bin/env python3
"""Headless pixel proof that windowed apps start their content right under
the title bar, and that Calendar fits a six-week month inside its window.

Bug (2026-09-21 QA tour, docs/ROADMAP.md "Bugs"): Mail, Calendar, Notes,
Reminders and Chat (and, found after, Trash, Contacts, Calculator and
Search) drew their first line at y=52, left over from the
full-screen layout where the app drew its own title strip across the top.
Inside a dock window the frame already draws the title bar, so each app
left a blank band about 50px tall under it. Stocks switches its top margin
on gui_app_windowed and looked right. Calendar also placed its grid at a
fixed y=150 with 44px rows, so the fifth week of a month was cut in half by
the bottom of the 385px window and a sixth week was never drawn at all.

This boots with the clock pinned to 2026-08-15 (August 2026 starts on a
Saturday, 31 days, so it needs all six grid rows), opens each app from the
dock, dumps the framebuffer, and checks:

  1. Top gap: the first row of dark ink inside the window's content
     viewport is at most MAX_GAP logical pixels below the viewport's top.
     Before the fix every one of the five apps sits at ~20px + the 32px
     blank band, well over the limit.
  2. Apps-folder apps open as their own ring-3 window with their own name
     in the frame (not the folder's "Apps"), and Esc closes that window and
     leaves the desktop clear of it.
  3. Calendar: below the weekday rule there are exactly six bands of day
     numbers, and the bottom few rows of the viewport are clear of ink
     (nothing cut off by the window edge).

Usage: tools/checks/apptop-check.py   (from the repo root, after make kernel.elf)
"""
import json, os, socket, subprocess, sys, time
from PIL import Image
from freeport import free_port

LOG = "/tmp/jt-apptop-serial.log"
DUMP = "/tmp/jt-apptop.raw"
FB = 0xfd000000; W, H = 1920, 1080
PORT = free_port()
LOGICAL_W, LOGICAL_H, SCALE = 960, 540, 2
DOCK_ICON, DOCK_GAP, SLOT0_X = 37, 6, 226
PITCH = DOCK_ICON + DOCK_GAP
ICON_ROW_Y = 487
PARK = (930, 300)          # right of the window: the pointer sprite must not read as ink
CLOSE = (94, 56)             # window 0's red traffic light (gui_multiwin_geom slot 0 / gui_launch_from_dock)
VX0, VY0, VX1, VY1 = 78, 72, 890, 417  # content viewport: (x+8, y+32, w-16, h-40) for x=70,y=40,w=820,h=385
MAX_GAP = 46   # 2.0 ring-3 apps keep a ~40px header margin on purpose; the 2026-09 bug sat at 52+
SLOTS = {"Mail": 2, "Calendar": 3, "Notes": 4, "Reminders": 5, "Trash": 11}   # Samantha has no title bar since 2.9.0 (full screen); samantha-fullscreen-check.py covers her
# In 2.0 an Apps-folder app opens as its own ring-3 window over the folder
# (x=10,y=40,w=812,h=385), viewport (x+8, y+32, w-16, h-40), and the folder
# keeps its "Apps" title strip underneath. Grid index i sits at row i/5,
# col i%5 (APPS_COLS); d moves right, s moves down.
FOLDER_APPS = {"Contacts": 16, "Calculator": 17, "Search": 19}
FOLDER_VIEW = (18, 72, 814, 417)

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
for p in (LOG, DUMP):
    try: os.remove(p)
    except FileNotFoundError: pass

q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf", "-display", "none", "-vga", "std",
                      "-rtc", "base=2026-08-15T12:00:00",
                      "-name", "jt-apptop-check",
                      "-qmp", f"tcp:127.0.0.1:{PORT},server,nowait", "-serial", "file:" + LOG],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
fails = []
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

    def wait_desktop_up(deadline=20.0, quiet_for=0.35):
        """drivers/window.c's window_present() writes a "present\\r\\n"
        line to serial every frame it actually flips to the screen, capped
        at 256 lines for the whole boot (window.c's own present_logged
        guard, so one long-running check never buries every other check's
        markers under megabytes of "present" spam). The boot splash plus
        the first several idle-desktop frames burn through that cap in
        about two seconds of real time, after which the count is pinned
        for good -- a one-shot, discriminating signal that boot has gotten
        well past the splash and into the idle desktop, not a guess at how
        long that takes. Poll the serial log until the count stops
        growing for `quiet_for` seconds instead of blindly sleeping past
        the splash on a slow host. `deadline` is a generous floor so a
        loaded CI runner that's genuinely still booting doesn't get cut
        short; it only makes a real hang take longer to fail, never a
        false pass."""
        start = time.time(); last_count = -1; last_change = start
        while time.time() - start < deadline:
            try:
                count = open(LOG, "rb").read().count(b"present\r\n")
            except FileNotFoundError:
                count = 0
            now = time.time()
            if count != last_count:
                last_count = count; last_change = now
            elif count > 0 and now - last_change >= quiet_for:
                return
            time.sleep(0.05)
    wait_desktop_up()

    def move(x, y):
        cmd({"execute": "input-send-event", "arguments": {"events": [
            {"type": "abs", "data": {"axis": "x", "value": int(x * 32768 / LOGICAL_W)}},
            {"type": "abs", "data": {"axis": "y", "value": int(y * 32768 / LOGICAL_H)}}]}})
    def click():
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": True, "button": "left"}}]}})
        time.sleep(0.1)
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": False, "button": "left"}}]}})
    def click_at(x, y, settle=1.2):
        move(x, y); time.sleep(0.3); click(); time.sleep(settle)
    def dump():
        cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": DUMP}})
        return Image.frombytes("RGBA", (W, H), open(DUMP, "rb").read(), "raw", "BGRA").convert("RGB")
    centre = lambda slot: SLOT0_X + slot * PITCH + DOCK_ICON // 2

    def ink_rows(img, view=(VX0, VY0, VX1, VY1)):
        """Logical rows inside the content viewport holding dark (text) ink."""
        x0, y0, x1, y1 = view
        px = img.load(); rows = []
        for ly in range(y0, y1):
            y = ly * SCALE
            if any(sum(px[lx * SCALE, y]) < 520 or sum(px[lx * SCALE + 1, y + 1]) < 520 for lx in range(x0 + 4, x1 - 4)):
                rows.append(ly)
        return rows
    def bands(rows):
        out = []
        for r in rows:
            if out and r - out[-1][1] <= 2: out[-1][1] = r
            else: out.append([r, r])
        return out

    move(*PARK); time.sleep(0.5)
    for name, slot in SLOTS.items():
        click_at(centre(slot), ICON_ROW_Y, 0.3)
        move(*PARK)
        # A fixed settle sleep before one single dump is a coin flip on a
        # loaded host: poll until the window's ink has actually stopped
        # changing across two dumps 0.3s apart (same pattern as the
        # Apps-folder title-stability poll below), up to a generous
        # deadline for a slow run.
        deadline = time.time() + 8
        prev_rows, img = None, dump()
        while True:
            rows = ink_rows(img)
            if rows and rows == prev_rows: break
            if time.time() > deadline: break
            prev_rows = rows
            time.sleep(0.3)
            img = dump()
        img.save(f"/tmp/jt-apptop-{name.lower()}.png")
        rows = ink_rows(img)
        if not rows:
            fails.append(f"{name}: no ink in the content viewport at all (did the window open?)")
        else:
            gap = rows[0] - VY0
            print(f"{name}: first ink {gap}px below the title bar")
            if gap > MAX_GAP: fails.append(f"{name}: blank strip under the title bar, first ink {gap}px down (max {MAX_GAP})")
        if name == "Calendar" and rows:
            # The weekday rule: a long run of the rule colour across the grid.
            px = img.load(); rule = None
            for ly in range(VY0, VY1):
                run = sum(1 for lx in range(VX0, VX1) if px[lx * SCALE, ly * SCALE] == (0xE3, 0xE3, 0xE8))
                if run > 560: rule = ly; break   # 26.29.0: the grid is 584 wide, the panel beside it 220
            if rule is None:
                fails.append("Calendar: weekday rule not found")
            else:
                weeks = [b for b in bands([r for r in ink_rows(img, (VX0, VY0, VX0 + 584, VY1)) if r > rule])]
                print(f"Calendar: {len(weeks)} week rows under the rule (want 6), bands {weeks}")
                if len(weeks) != 6: fails.append(f"Calendar: August 2026 shows {len(weeks)} week rows, want 6")
            if rows[-1] >= VY1 - 3: fails.append(f"Calendar: ink touches the bottom of the window (y={rows[-1]}), last week is clipped")
        click_at(*CLOSE, 1.0)
        move(*PARK); time.sleep(0.5)
    def title(img):
        # The folder window's frame title strip, x+90..x+410, y+4..y+26.
        return img.crop(((56 + 90) * SCALE, (30 + 4) * SCALE, (56 + 410) * SCALE, (30 + 26) * SCALE)).tobytes()
    def key(qc):
        cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": qc}]}}); time.sleep(0.35)  # search-check.py: faster drops scancodes
    for name, idx in FOLDER_APPS.items():
        click_at(SLOT0_X + DOCK_ICON // 2, ICON_ROW_Y, 1.2)
        move(*PARK); time.sleep(0.3)
        # Reference "Apps" title: wait until the strip holds still across two
        # dumps, so a slow runner's half-drawn folder isn't the reference.
        prev, deadline = None, time.time() + 8
        while True:
            title_apps = title(dump())
            # A stale wallpaper frame is also "still" across two dumps: the
            # reference must hold the folder's own title strip (light frame).
            drawn = sum(1 for i in range(0, len(title_apps), 3) if title_apps[i] >= 0xF0 and title_apps[i+1] >= 0xEE) > len(title_apps) // 6
            if (drawn and title_apps == prev) or time.time() > deadline: break
            prev = title_apps; time.sleep(0.5)
        for _ in range(idx % 5): key("d")
        for _ in range(idx // 5): key("s")
        # Wait for the app itself, not a fixed sleep: on a loaded CI runner the
        # grid's scroll repaint is slow enough that a 1.2 s wait (or the ret
        # itself) can be lost. One more ret only if it never showed up.
        fx0, fy0, fx1, fy1 = FOLDER_VIEW
        def app_bg(img):
            samples = [img.getpixel((x * SCALE, y * SCALE)) for y in range(fy0, fy1, 9) for x in range(fx0, fx1, 9)]
            return sum(1 for p in samples if p == (0xFA, 0xF8, 0xF6)) * 100 // len(samples)
        key("ret")
        for attempt in range(2):
            deadline = time.time() + 8
            while True:
                time.sleep(0.5); img = dump(); bg = app_bg(img)
                if bg >= 60 or time.time() > deadline: break
            if bg >= 60 or attempt: break
            key("ret")  # exactly one retry
        time.sleep(0.5); img = dump(); bg = app_bg(img)
        img.save(f"/tmp/jt-apptop-{name.lower()}.png")
        if title(img) == title_apps: fails.append(f"{name}: window frame still says Apps, not the app's own name")
        rows = ink_rows(img, FOLDER_VIEW)
        if bg < 60:
            fails.append(f"{name}: did not open from the Apps folder (viewport only {bg}% app background)")
        elif not rows:
            fails.append(f"{name}: no ink in the Apps-folder viewport (did it open?)")
        else:
            gap = rows[0] - FOLDER_VIEW[1]
            print(f"{name}: first ink {gap}px below the title bar")
            if gap > MAX_GAP: fails.append(f"{name}: blank strip under the title bar, first ink {gap}px down (max {MAX_GAP})")
        # Esc can be lost on a loaded runner (scancode drop). Poll until the
        # app's paper is gone from the viewport; if it is still there when
        # the wait ends, the Esc never arrived, so send exactly one more.
        # In 2.0 the app window is all there is: Esc closes it and the
        # desktop (wallpaper, dock) is what remains.
        title_open = title(img)
        key("esc")
        for attempt in range(2):
            deadline = time.time() + 10
            while app_bg(dump()) >= 5 and time.time() < deadline: time.sleep(0.5)
            if app_bg(dump()) < 5 or attempt: break
            key("esc")
        time.sleep(0.3)
        img = dump()
        if app_bg(img) >= 5 or title(img) == title_open:
            img.save(f"/tmp/jt-apptop-{name.lower()}-after-esc.png")
            fails.append(f"{name}: window still on screen after Esc")
        move(*PARK); time.sleep(0.4)
    try: cmd({"execute": "quit"})
    except (ConnectionResetError, BrokenPipeError, json.JSONDecodeError): pass
finally:
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill()

serial = open(LOG, errors="replace").read() if os.path.exists(LOG) else ""
for bad in ("PANIC", "panic", "Page fault", "EXCEPTION"):
    if bad in serial: fails.append(f"serial log contains {bad!r}")

if fails:
    print("FAIL:"); [print("  " + x) for x in fails]; sys.exit(1)
print("PASS: windowed apps start under the title bar, Calendar fits six weeks")

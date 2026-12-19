#!/usr/bin/env python3
"""Headless pixel proof of Calendar's Day, Week, Month and Year views
(user/calendar.c, a ring-3 program since 1.9.12; kernel/calendar.h before).

Boots with the clock pinned to 2026-08-15 (a Saturday), opens Calendar from
the dock, and drives it with the real keys: 1/2/3/4 pick a view, right steps
by the view's unit, t returns to today, enter + text + enter saves an event.
From real framebuffer dumps it checks:

  1. The segmented control lights exactly the segment for the view the key
     picked (accent fill inside that pill only).
  2. Day view puts the date in the accent disc on today, and right (one day
     forward) removes the disc; t brings it back.
  3. Week view draws its six column separators, and an event saved from
     week view shows up as a card in the selected (Saturday) column.
  4. Year view draws twelve mini months: three rows of mini grids, each
     holding small antialiased date numbers, and today's accent disc sits in August (column 4,
     row 2 of the 4x3 layout).
  5. Month view is still the default and still fits six weeks (the
     apptop-check.py contract), after visiting the other views.

Before this change the Calendar had one view: keys 1-4 did nothing, so the
segment and every per-view assertion fail.

1.9.12: the old step 6 (snap the window to the left half and check the
grid narrows) is gone. Calendar is a ring-3 program now and a ring-3
window's framebuffer is fixed at the size SYS_WINDOW_OPEN handed out, so
it opens as a single window that the desktop does not drag or snap; the
narrow-window layout code still runs whenever the viewport is narrow (a
phone). 26.29.0: the redesign's coordinates and colours; the side panel takes 220 px, the grid the 584 left.

Usage: tools/checks/calviews-check.py   (from the repo root, after make kernel.elf)
"""
import json, os, socket, subprocess, sys, time
from PIL import Image
from freeport import free_port

LOG = "/tmp/jt-calviews-serial.log"
DUMP = "/tmp/jt-calviews.raw"
FB = 0xfd000000; W, H = 1920, 1080
PORT = free_port()
LOGICAL_W, LOGICAL_H, SCALE = 960, 540, 2
DOCK_ICON, DOCK_GAP, SLOT0_X = 37, 6, 226
PITCH = DOCK_ICON + DOCK_GAP
ICON_ROW_Y = 487
PARK = (930, 300)
CLOSE = (94, 56)
VX0, VY0, VX1, VY1 = 78, 72, 890, 417   # window 0's content viewport, logical
WIDE = 804 - 220                         # the grid, beside the panel
GRID_Y = 61
ACCENT = (0x00, 0x62, 0xCC)
SEP = (0xE3, 0xE3, 0xE8)                 # the grid's lines and the weekday rule
EV_BG = (0xD6, 0xE8, 0xFC)               # an event's card

def vx(x): return VX0 + x
def vy(y): return VY0 + y

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
for p in (LOG, DUMP):
    try: os.remove(p)
    except FileNotFoundError: pass

q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf", "-display", "none", "-vga", "std",
                      "-rtc", "base=2026-08-15T12:00:00", "-name", "jt-calviews-check",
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
    time.sleep(5.0)

    def move(x, y):
        cmd({"execute": "input-send-event", "arguments": {"events": [
            {"type": "abs", "data": {"axis": "x", "value": int(x * 32768 / LOGICAL_W)}},
            {"type": "abs", "data": {"axis": "y", "value": int(y * 32768 / LOGICAL_H)}}]}})
    def click():
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": True, "button": "left"}}]}})
        time.sleep(0.1)
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": False, "button": "left"}}]}})
    def key(qc):
        cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": qc}]}})
        time.sleep(0.35)
    def dump(name):
        time.sleep(0.4)
        cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": DUMP}})
        img = Image.frombytes("RGBA", (W, H), open(DUMP, "rb").read(), "raw", "BGRA").convert("RGB")
        img.save(f"/tmp/jt-calviews-{name}.png")
        return img
    def px(img, x, y): return img.getpixel((x * SCALE, y * SCALE))
    def near(a, b, tol=14): return max(abs(a[i] - b[i]) for i in range(3)) <= tol
    def accent_count(img, x0, y0, x1, y1, want=ACCENT):
        return sum(1 for y in range(y0, y1) for x in range(x0, x1) if near(px(img, x, y), want))

    def active_segment(img):
        # Each pill is 54 wide from x 538, its middle at y 20; sample its left end, clear of the name.
        hits = [i for i in range(4) if near(px(img, vx(538 + 54 * i + 3), vy(20)), ACCENT)]
        return hits

    move(*PARK)
    move(SLOT0_X + 3 * PITCH + DOCK_ICON // 2, ICON_ROW_Y); time.sleep(0.3); click(); time.sleep(1.5)
    move(*PARK); time.sleep(0.4)

    img = dump("month0")
    if active_segment(img) != [2]: fails.append(f"default view: active segment {active_segment(img)}, want [2] (Month)")

    # ---- Day ----
    key("1"); img = dump("day")
    seg = active_segment(img)
    if seg != [0]: fails.append(f"Day: active segment {seg}, want [0]")
    disc = lambda img: accent_count(img, vx(18), vy(52), vx(43), vy(77))   # round the date, at 30,64
    tag = disc(img)
    print(f"Day: segment {seg}, today's disc accent px {tag}")
    if tag < 200: fails.append(f"Day: no disc on today ({tag} accent px)")
    key("right"); img = dump("day-next")
    tag2 = disc(img)
    if tag2 > 20: fails.append(f"Day: today's disc still shown after stepping a day ({tag2} px)")
    key("t"); img = dump("day-today")
    if disc(img) < 200: fails.append("Day: t did not return to today")

    # ---- Week ----
    key("2"); img = dump("week")
    seg = active_segment(img)
    if seg != [1]: fails.append(f"Week: active segment {seg}, want [1]")
    seps = sum(1 for c in range(1, 7) if near(px(img, vx(WIDE * c // 7), vy(218)), SEP, 4))
    print(f"Week: segment {seg}, column separators {seps}/6")
    if seps != 6: fails.append(f"Week: {seps} column separators, want 6")
    # Save an event on the selected day (Saturday the 15th, last column).
    key("ret")
    for c in "wk": key(c)
    key("ret"); img = dump("week-event")
    bar = accent_count(img, vx(WIDE * 6 // 7 + 5), vy(GRID_Y + 38), vx(WIDE - 4), vy(GRID_Y + 66), EV_BG)
    print(f"Week: the event's card in Saturday's column {bar} px")
    if bar < 1000: fails.append(f"Week: saved event's card not drawn in the selected column ({bar} px)")

    # ---- Year ----
    key("4"); img = dump("year")
    seg = active_segment(img)
    if seg != [3]: fails.append(f"Year: active segment {seg}, want [3]")
    mw = (804 - 40) // 4; top = 45; mh = (345 - 6 - top) // 3
    # August = month 8: column 3, row 1 of the 4x3 layout.
    aug = accent_count(img, vx(20 + 3 * mw), vy(top + mh + 18), vx(20 + 4 * mw), vy(top + 2 * mh))
    other = accent_count(img, vx(20), vy(top + 18), vx(20 + mw), vy(top + mh))  # January
    print(f"Year: segment {seg}, today disc accent px in August {aug}, in January {other}")
    if aug < 30: fails.append(f"Year: today's disc not in August's mini month ({aug} px)")
    if other > 10: fails.append(f"Year: accent ink in January's mini month ({other} px)")
    # Read two date shapes in every mini month: identical 3x3 dots cannot pass.
    import calendar
    col_w = (mw - 16) // 7
    for mo in range(1, 13):
        gx = 20 + ((mo - 1) % 4) * mw
        gy = top + ((mo - 1) // 4) * mh
        gx0 = gx + (mw - col_w * 7) // 2
        row_h = (mh - 24) // 6
        first = (calendar.weekday(2026, mo, 1) + 1) % 7
        masks = []
        for day in (26, 27):
            row, col = divmod(first + day - 1, 7)
            cx = gx0 + col * col_w + col_w // 2
            cy = gy + 20 + row * row_h + row_h // 2
            ink = {(x, y) for y in range(8) for x in range(12)
                   if sum(px(img, vx(cx - 6 + x), vy(cy - 4 + y))) < 600}
            masks.append(ink)
            if not ink or max(x for x,y in ink) - min(x for x,y in ink) < 4 or max(y for x,y in ink) - min(y for x,y in ink) < 4:
                fails.append(f"Year: month {mo} date {day} is not a readable two-digit glyph")
        if masks[0] == masks[1]: fails.append(f"Year: month {mo} dates 26 and 27 have identical shapes")
    print("Year: distinct date numbers checked in all twelve months")
    key("right"); img = dump("year-next")
    if accent_count(img, vx(20 + 3 * mw), vy(top + mh + 18), vx(20 + 4 * mw), vy(top + 2 * mh)) > 10:
        fails.append("Year: right did not step to the next year (today's disc still drawn)")
    key("t")

    # ---- Month again ----
    key("3"); img = dump("month")
    seg = active_segment(img)
    if seg != [2]: fails.append(f"Month: active segment {seg}, want [2]")

    # Month view's weekday rule must still span the 584px grid, the same
    # layout the six-week apptop-check.py contract rests on.
    rule_y = vy(GRID_Y - 1)
    rule = [x for x in range(VX0, VX1) if near(px(img, x, rule_y), SEP, 4)]
    print(f"Month: weekday rule spans x {rule[:1]}..{rule[-1:]} (viewport {VX0}..{VX1 - 1})")
    if len(rule) < 560: fails.append("Month: the weekday rule is missing or short after visiting the other views")

    move(*CLOSE); time.sleep(0.3); click(); time.sleep(0.8)  # a click closes the ring-3 window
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
print("PASS: Calendar Day, Week, Month and Year views")

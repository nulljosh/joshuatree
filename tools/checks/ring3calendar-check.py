#!/usr/bin/env python3
"""Calendar runs as a real ring-3 process, the seventeenth app out of the kernel
(roadmap 2.0, 1.9.12).

Boots headless with `open=cale`, which launches Calendar from the dock path
the moment the desktop is up, and with the clock pinned to 2026-08-15 (a
Saturday). Calendar is user/calendar.c, a flat binary loaded off the VFS by
exec_user and run at CPL 3 through the table-driven launcher
(kernel/ring3app.c, RING3_APPS). Today comes to it through SYS_TIME, so the
epoch-to-date and Zeller weekday math now run in ring 3, and EVENTS.TXT goes
through the ordinary file calls: no new syscall. The check then:

  1. asserts, off the serial log, that the program opened a window of the
     dock viewport's size (804x345), computed today as 2026-08-15 with
     weekday 6 (Saturday) from SYS_TIME, found no file and loaded 0 events;
  2. reads the framebuffer: the month grid's weekday rule spans the grid,
     today's accent disc sits in the third row's Saturday cell, and that
     cell also carries the selection tint;
  3. presses Enter, types "dentist" through the real editor (the
     "calendarprompt" marker must grow once per keystroke), presses Enter
     and waits for "calendar: saved 1" and "calendar: event 2026-08-15":
     the save hit EVENTS.TXT, and the event's name is drawn under today;
  4. switches to Week view (key 2) and finds the event's card in
     Saturday's column, then back to Month (key 3); then does all of it with the mouse: picks the 20th, New, types,
     Save, clicks the day again, Delete, Week, Month, Today;
  5. closes on Esc and asserts a clean exit 0 and a window released;
  6. reopens Calendar through the Apps folder (digit 3, grid index 2):
     "calendar: loaded 1" proves a fresh process read the event back off
     the file; Esc closes it and the folder;
  7. opens Samantha, asks "what is on my calendar today" and, with a fake
     /api/pick server on the host naming calendar_today (the same fixture
     tools/checks/chattools-check.py uses), waits for
     "chattool=calendar_today:dentist": the kernel tool read the file the
     ring-3 program wrote;
  8. asserts the desktop is back (dock drawn, Mail opens from the dock).

Every wait has a deadline. Discriminating: on a kernel without the port
(1.9.9) there is no `open=cale` flag and no CALENDAR.BIN, so step 1 fails
at once; with the save skipped in set_event, step 6's "loaded 1" and step
7's "calendar_today:dentist" both fail.

Usage: tools/checks/ring3calendar-check.py   (from the repo root, after make kernel.elf)
"""
import http.server, json, os, socket, subprocess, sys, threading, time
from PIL import Image
from freeport import free_port

from scratch import scratch_dir
SCRATCH = scratch_dir("ring3calendar")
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
DOCK_CHAT = 7
ACCENT, SEL, RULE, EV_BG = (0x00, 0x62, 0xCC), (0xEA, 0xF3, 0xFE), (0xE3, 0xE3, 0xE8), (0xD6, 0xE8, 0xFC)
WHITE = (0xFF, 0xFF, 0xFF)
# August 2026 in an 804x345 viewport (27.0.0): the panel takes 220 of it, so the seven columns share 584; six rows of 47 from
# y 61. The 1st is a Saturday (column 6), so the 15th is row 2, column 6. A day's number is 16 in from its cell's right edge.
GRID_Y, CELL_H = 61, (345 - 61) // 6
def col_x(c): return 584 * c // 7
def day_at(row, col): return col_x(col), GRID_Y + row * CELL_H, col_x(col + 1) - col_x(col)
TX, TY, TWD = day_at(2, 6)
TODAY_CX, TODAY_CY = TX + TWD - 16, TY + 13

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
for f in (LOG, DUMP):
    try: os.remove(f)
    except FileNotFoundError: pass


class Pick(http.server.BaseHTTPRequestHandler):
    """The picker Samantha asks which local tool fits a message. Names
    calendar_today for anything mentioning the calendar, null otherwise."""
    def log_message(self, *a): pass
    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0")); body = self.rfile.read(n)
        if self.path == "/api/pick":
            try: q = json.loads(body.decode("utf-8")).get("q", "")
            except Exception: q = ""
            rep = json.dumps({"tool": "calendar_today", "arg": ""} if "calendar" in q.lower() else {"tool": None, "arg": ""}).encode()
        else:
            rep = json.dumps({"model": "samantha", "message": {"role": "assistant", "content": "ok"}, "done": True}).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(rep)))
        self.end_headers()
        self.wfile.write(rep)


srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Pick)
srv.daemon_threads = True
threading.Thread(target=srv.serve_forever, daemon=True).start()
llm_port = srv.server_address[1]

q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf",
                      "-append", f"open=cale llmhost=10.0.2.2 llmport={llm_port}",
                      "-display", "none", "-vga", "std",
                      "-rtc", "base=2026-08-15T12:00:00",
                      "-net", "nic,model=rtl8139", "-net", "user",
                      "-qmp", f"tcp:127.0.0.1:{PORT},server,nowait", "-serial", "file:" + LOG],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
fails = []
def serial():
    try: return open(LOG, errors="replace").read()
    except OSError: return ""
def wait_serial(needle, secs, count=1):
    for _ in range(int(secs * 10)):
        if serial().count(needle) >= count: return True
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
        time.sleep(0.35)  # faster than this drops scancodes on a loaded host
    def typed(word):
        for ch in word: keys({" ": "spc", ".": "dot"}.get(ch, ch))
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
    def vpx(x, y, img=None): return pixel(VIEW_X + x, VIEW_Y + y, img)
    def near(p, c, tol=12): return max(abs(p[i] - c[i]) for i in range(3)) <= tol
    def count_color(img, x0, y0, x1, y1, c, tol=12):
        return sum(1 for y in range(y0, y1) for x in range(x0, x1) if near(vpx(x, y, img), c, tol))

    # 1. the program is up, got today from SYS_TIME and found no file
    if not wait_serial("autoopen=calendar", 40):
        fails.append("the open=cale boot flag was not recognised (ring3app.c)")
    if not wait_serial("ring3app: launching CALENDAR.BIN at ring 3", 40):
        fails.append("Calendar was never launched as a ring-3 program (open=cale flag or ring3app.c broken)")
    if not wait_serial("syscall: window opened for ring-3 task", 10):
        fails.append("SYS_WINDOW_OPEN never succeeded from ring 3")
    if not wait_serial("calendar: ring-3 window 804x345", 10):
        fails.append("the program did not report the app viewport's size (expected 804x345) through write()")
    if not wait_serial("calendar: today 2026-08-15 dow 6", 10):
        fails.append('expected "calendar: today 2026-08-15 dow 6" from SYS_TIME with the RTC pinned to that Saturday: '
                     + repr([l for l in serial().splitlines() if l.startswith("calendar: today")]))
    if not wait_serial("calendar: loaded 0", 10):
        fails.append('expected "calendar: loaded 0" on a disk with no EVENTS.TXT')
    # The window is only presented once boot's network fetches (geo, weather, wallpaper) let the compositor run,
    # which on a CI box with a NIC takes seconds: wait for its red close dot, never sample a bare desktop.
    for _ in range(80):
        if near(frame().getpixel((CLOSE_X * SCALE + 1, CLOSE_Y * SCALE + 1)), CLOSE_RED): break
        time.sleep(0.5)
    time.sleep(0.6)

    # 2. the month grid is on screen
    img = frame()
    rule = count_color(img, 0, GRID_Y - 1, 584, GRID_Y, RULE, 4)
    print(f"month grid: weekday rule {rule} px wide (want the 584px grid)")
    if rule < 560: fails.append(f"the month grid's weekday rule is missing or short ({rule} px)")
    disc = vpx(TODAY_CX, TODAY_CY - 10, img)
    tint = vpx(TX + 6, TY + 6, img)
    print(f"today's cell: disc centre {disc}, selection tint at the corner {tint}")
    if not near(disc, ACCENT): fails.append(f"today's accent disc is not in the 15th's cell (got {disc})")
    if not near(tint, SEL): fails.append(f"today's cell is not the selected day (corner {tint}, want {SEL})")

    # 3. add an event through the real editor
    keys("ret")
    if not wait_serial("calendarprompt\n", 5):
        fails.append("pressing Enter did not open the event editor (no calendarprompt marker)")
    p0 = serial().count("calendarprompt\n")
    typed("dentist")
    if not wait_serial("calendarprompt\n", 5, p0 + 7):
        fails.append("typing seven letters did not redraw the editor once per keystroke")
    keys("ret")
    if not wait_serial("calendar: saved 1", 5):
        fails.append('the save did not log "calendar: saved 1" (EVENTS.TXT not written)')
    if not wait_serial("calendar: event 2026-08-15", 5):
        fails.append('the save did not log "calendar: event 2026-08-15"')
    if serial().find("calendar: saved 1") < serial().find("calendar: event 2026-08-15"):
        fails.append("the file was written before the sheet closed: on a slow card the window stands still")   # 27.0.0
    time.sleep(0.5)
    name = vpx(TX + TWD - 10, TY + 34)
    print(f"the event's name under today: its colour {name}")
    if not near(name, EV_BG, 4): fails.append(f"the event is not named under today after the save (got {name})")

    # 4. week view shows the event's bar in Saturday's column; back to month
    keys("2")
    if not wait_serial("calendar: view 1", 5):
        fails.append('key 2 did not switch to Week view ("calendar: view 1")')
    time.sleep(0.5)
    img = frame()
    bar = count_color(img, TX + 5, GRID_Y + 38, TX + TWD - 4, GRID_Y + 66, EV_BG, 4)
    print(f"week view: the event's card in Saturday's column {bar} px")
    if bar < 1000: fails.append(f"week view did not draw the saved event's card in the selected column ({bar} px)")
    keys("3")
    if not wait_serial("calendar: view 2", 5):
        fails.append('key 3 did not switch back to Month view ("calendar: view 2")')

    # 27.0.0: all of it is to click: a day, New, Save; a second click on a day edits it, and Delete takes it away; a view, Today
    def click_at(x, y): move(VIEW_X + x, VIEW_Y + y); time.sleep(0.3); click(); time.sleep(0.4)
    def want(line, why, count=1):
        if not wait_serial(line, 5, count): fails.append(f"{why} (no {line!r})")
    x20, y20, w20 = day_at(2, 4)   # Thursday the 13th; a row down is the 20th
    click_at(x20 + w20 // 2, y20 + CELL_H + 30); want("calendar: picked 2026-08-20", "a click on the 20th did not choose it")
    click_at(778, 20); typed("ferry"); click_at((804 - 380) // 2 + 380 - 16 - 36, (345 - 138) // 2 - 10 + 104)
    want("calendar: event 2026-08-20", "New, typing and a click on Save did not write the 20th"); want("calendar: saved 2", "the second event was not saved")
    click_at(x20 + w20 // 2, y20 + CELL_H + 30); click_at((804 - 380) // 2 + 16 + 36, (345 - 138) // 2 - 10 + 104)
    want("calendar: removed 2026-08-20", "a second click on the day, then Delete, did not take the event away"); want("calendar: saved 1", "the file still has it", 2)
    click_at(619, 20); want("calendar: view 1", "a click on Week did not switch to it", 2)
    click_at(673, 20); want("calendar: view 2", "a click on Month did not switch to it", 2)
    click_at(476, 20)   # Today

    # 5. Esc closes it cleanly
    exits = serial().count("CALENDAR.BIN exited 0")
    keys("esc")
    if not wait_serial("calendar: closed", 5):
        fails.append("Esc did not reach the program (no closed line)")
    if not wait_serial("CALENDAR.BIN exited 0", 5, exits + 1):
        fails.append("Calendar did not exit 0 on Esc")
    if not wait_serial("syscall: window released, task gone", 5):
        fails.append("Calendar did not release its window on Esc")
    move(*PARK); time.sleep(0.5)
    for _ in range(100):
        if not near(pixel(CLOSE_X, CLOSE_Y), CLOSE_RED): break
        time.sleep(0.1)
    if near(pixel(CLOSE_X, CLOSE_Y), CLOSE_RED):
        fails.append("an app window is still open after Esc")

    # 6. reopen through the Apps folder: a fresh process must read EVENTS.TXT back
    launches = serial().count("ring3app: launching CALENDAR.BIN")
    n = serial().count("appsfullrepaint")
    move(SLOT0_X + DOCK_ICON // 2, ICON_ROW_Y); time.sleep(0.3); click()
    if not wait_serial("appsfullrepaint", 10, n + 1):
        fails.append("the Apps folder did not open from the dock")
    else:
        time.sleep(0.6)
        keys("3")  # grid index 2 is Calendar: digits 1-9 launch the first nine tiles
        if not wait_serial("ring3app: launching CALENDAR.BIN", 10, launches + 1):
            fails.append("Calendar did not launch from the Apps folder grid (digit 3)")
        if not wait_serial("calendar: loaded 1", 10):
            fails.append('the reopened app did not report "calendar: loaded 1": the event did not persist in EVENTS.TXT')
        time.sleep(0.5)
        keys("esc"); time.sleep(0.8)  # 2.0: closing a folder-launched app returns to the desktop, not the folder

    # 7. Samantha's calendar_today tool reads the same file
    move(SLOT0_X + DOCK_CHAT * PITCH + DOCK_ICON // 2, ICON_ROW_Y); time.sleep(0.3); click()
    opened = False
    for _ in range(100):
        time.sleep(0.1)
        if near(pixel(24, 24), CLOSE_RED): opened = True; break   # 2.9.0: she is full screen, her red dot is the corner
    if not opened:
        fails.append("Samantha did not open from the dock")
    else:
        time.sleep(0.5)
        typed("what is on my calendar today")
        keys("ret")
        if not wait_serial("chattool=calendar_today:dentist", 30):
            fails.append("Samantha's calendar_today tool did not see the event the ring-3 program saved: "
                         + repr([l for l in serial().splitlines() if l.startswith("chattool=") or l.startswith("chatpick")]))
        time.sleep(0.5)
        keys("esc"); time.sleep(0.8)   # Esc closes her (she has no window frame to click)

    # 8. the desktop must answer
    if "exception: ring-0" in serial() or "panic in" in serial() or "ring3app: BUG" in serial():
        fails.append("the kernel faulted or ring3app logged a BUG line")
    move(*PARK); time.sleep(0.5)
    dock = pixel(480, 511)
    for _ in range(100):   # her full-screen face is slow to leave on a loaded runner: wait for the dock instead of a fixed beat
        if dock == (0xEF, 0xEB, 0xE4): break
        time.sleep(0.2); dock = pixel(480, 511)
    if dock != (0xEF, 0xEB, 0xE4):
        fails.append(f"desktop dock not on screen after the close (got {dock})")
    move(SLOT0_X + 2 * PITCH + DOCK_ICON // 2, ICON_ROW_Y); time.sleep(0.3); click()
    opened = False
    for _ in range(40):
        time.sleep(0.1)
        if near(pixel(CLOSE_X, CLOSE_Y), CLOSE_RED): opened = True; break
    print(f"Mail opens from the dock after the close: {'yes' if opened else 'NO'}")
    if not opened: fails.append("Mail did not open from a dock click after Calendar closed: desktop not responsive")
    keys("esc"); time.sleep(0.5)
finally:
    try: cmd({"execute": "quit"})
    except (ConnectionResetError, BrokenPipeError, OSError, ValueError, NameError): pass
    q.terminate()
    try: q.wait(5)
    except subprocess.TimeoutExpired: q.kill()
    srv.shutdown()

if fails:
    print("FAIL:")
    for x in fails: print("  - " + x)
    print("--- serial tail ---")
    print(serial()[-1500:])
    sys.exit(1)
print("PASS: Calendar ran at ring 3 with its own window, got today from SYS_TIME, drew the month grid, saved an event through the real editor, kept EVENTS.TXT across a fresh run, fed Samantha's calendar_today, closed on Esc, and the desktop stayed alive")

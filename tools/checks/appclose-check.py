#!/usr/bin/env python3
"""Headless proof that every dock app opens AND closes from the pointer
alone, the same QMP absolute-pointer + pmemsave shape as dockhover-check.py.

Why this exists (v67 / 0.62.2): "that notes app stuck glitch" was reported
from the landing page's live v86 demo, then re-reported as "all apps",
and the honest finding was narrower and real: Notes (kernel/editor.h) ran
its own mouse loop on mouse_get_delta only, never mouse_get_absolute, so
under v62's vmmouse backdoor (live on QEMU's default pc machine and in
v86) its pointer froze at the dock-click spot and the close hitbox could
never be reached; Chat's message box read get_key() only, click-blind.
Every other app goes through gui_wait_close/get_key_or_click and was
fine. The "all apps" impression was the modal Notes window sitting over
the still-visible dock, so every dock click after it looked dead.

For every dock slot (Apps folder, Files, Mail, Calendar, Notes, Reminders,
Terminal, Chat, Weather, Stocks, Trash), in order:
  1. click the slot, dump the real framebuffer, assert the window chrome's
     red close button is on screen (0xFF5F57 at logical (94,56), or (80,46)
     for the Apps folder's larger window, a colour the wallpaper never has);
  2. click that red button, park the pointer away from it, dump again,
     assert the red button is gone (the desktop is back).
Then the "all apps" scenario itself: open Notes, click the Reminders
dock slot with Notes still open, and assert the screen is no longer stuck
on Notes. Finally open and close Mail once more to prove input survived
the whole sweep. Any app that stays open fails the run by name.

Discriminating: on the v66 kernel Notes and Chat both fail step 2 (proven
before the fix landed, see ROADMAP.md's v67 entry).

Usage: tools/checks/appclose-check.py   (from the repo root, after make kernel.elf)
"""
from appsgeom import FOLDER_CLOSE_X, FOLDER_CLOSE_Y  # one source for the Launchpad window's red dot
import json, os, socket, subprocess, sys, time
from PIL import Image
from freeport import free_port

LOG = "/tmp/jt-appclose-serial.log"
DUMP = "/tmp/jt-appclose.raw"
FB = 0xfd000000; W, H = 1920, 1080
PORT = free_port()
LOGICAL_W, LOGICAL_H, SCALE = 960, 540, 2
DOCK_ICON, DOCK_GAP, SLOT0_X = 37, 6, 226
PITCH = DOCK_ICON + DOCK_GAP
ICON_ROW_Y = 487
CLOSE_X, CLOSE_Y = 94, 56          # gui_launch_from_dock: red circle at (x+24, y+16) for x=70, y=40
APPS_CLOSE_X, APPS_CLOSE_Y = FOLDER_CLOSE_X, FOLDER_CLOSE_Y  # the Apps folder's own larger window origin (56, 30)
CLOSE_RED = (0xFF, 0x5F, 0x57)
PARK = (480, 200)                  # open wallpaper, away from every hit target
SLOTS = ["Apps", "Files", "Mail", "Calendar", "Notes", "Reminders", "Terminal", "Samantha", "Weather", "Stocks", "Settings", "Trash"]

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
for f in (LOG, DUMP):
    try: os.remove(f)
    except FileNotFoundError: pass

q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf", "-display", "none", "-vga", "std",
                      "-qmp", f"tcp:127.0.0.1:{PORT},server,nowait", "-serial", "file:" + LOG],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
fails = []
try:
    s = None
    for _ in range(150):  # QEMU's QMP socket can take a few seconds to come up on a loaded machine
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
    # QMP becoming available does not mean the guest has finished booting.
    # On loaded CI runners the old fixed five-second delay began the sweep
    # before the desktop could handle clicks, losing the first few apps.

    def move(x, y):
        cmd({"execute": "input-send-event", "arguments": {"events": [
            {"type": "abs", "data": {"axis": "x", "value": int(x * 32768 / LOGICAL_W)}},
            {"type": "abs", "data": {"axis": "y", "value": int(y * 32768 / LOGICAL_H)}}]}})
    def click():
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": True, "button": "left"}}]}})
        time.sleep(0.1)
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": False, "button": "left"}}]}})
    def pixel(x, y):
        cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": DUMP}})
        img = Image.frombytes("RGBA", (W, H), open(DUMP, "rb").read(), "raw", "BGRA").convert("RGB")
        return img.getpixel((x * SCALE + 1, y * SCALE + 1))  # +1: inside the s x s block, never its seam
    def is_red(p): return max(abs(p[i] - CLOSE_RED[i]) for i in range(3)) <= 12
    # Bottom padding of the dock tray, under the icon row and horizontally
    # centred, so neither an icon nor either rounded corner is in the sample.
    # DOCK_TRAY_COLOR is opaque and appears only once the GUI has presented
    # the desktop, so this is a real "boot finished" edge, not a fixed sleep.
    for _ in range(120):
        if pixel(480, 511) == (0xEF, 0xEB, 0xE4):
            break
        time.sleep(0.25)
    else:
        raise SystemExit("FAIL: desktop dock did not appear within 30 seconds")
    time.sleep(0.3)  # let the input loop begin after its first presentation
    def close_button():
        """Where the red button is right now: the app window's, the Apps folder's, or None.

        v0.76.19: a previous pass replaced the Apps-folder arm of this with a
        sample of the launchpad's frosted glass panel, on the belief that the
        folder has no traffic light. It does: gui_launch_from_dock draws the
        same red/yellow/grey circles for GUI_APPS_FOLDER, only at its own
        larger window origin (56, 30) instead of (70, 40). The glass sample
        was the actual CI failure -- the panel is a 76% blend over whatever
        wallpaper is underneath, so "did it change by more than 12" is a
        contrast race that happened to pass on a Mac and fail on the GitHub
        runner's wallpaper, taking Apps down and then eating the next three
        dock clicks (the folder is modal, so it swallowed them while it
        stayed open). The red circle is a fixed, wallpaper-independent
        colour, which is why every other slot here keys off it."""
        if is_red(pixel(CLOSE_X, CLOSE_Y)): return (CLOSE_X, CLOSE_Y)
        if is_red(pixel(APPS_CLOSE_X, APPS_CLOSE_Y)): return (APPS_CLOSE_X, APPS_CLOSE_Y)
        if is_red(pixel(24, 24)): return (24, 24)   # 2.9.0: Samantha is full screen, her red dot sits at the corner
        return None
    def window_open(): return close_button() is not None
    centre = lambda slot: SLOT0_X + slot * PITCH + DOCK_ICON // 2
    def keys(*qcodes):
        cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k} for k in qcodes]}})

    def open_slot(slot):
        # Same reasoning as close_via_x below, applied to the open half: a
        # fixed post-click sleep cannot tell "this app never opened" from
        # "this runner needed another second to paint the window chrome".
        # Poll up to ~4s instead, and return as soon as the real red button
        # is on screen. The assertion is unchanged, only the patience is.
        move(centre(slot), ICON_ROW_Y); time.sleep(0.3)
        click()
        for _ in range(40):
            time.sleep(0.1)
            if window_open(): return
    def close_via_x():
        # v0.76.18: real CI flake found and fixed, not hand-waved. Run 111
        # (GitHub Actions, not reproduced in ~10 local runs) failed here on
        # the very first slot with "still open after clicking its close
        # button" -- then the sweep's own esc-key recovery immediately
        # closed it and every remaining slot passed clean, proving the
        # window really did close, just not within this function's old
        # single fixed 0.8s wait on a more loaded/slower CI runner. A fixed
        # sleep-then-check has no way to tell "genuinely stuck" from "closed
        # one frame later than usual" apart; polling does, without weakening
        # the real assertion (still fails if truly stuck after the same
        # ~2s worst case this used to allow only 0.8s of).
        # v0.76.19: the poll ceiling that used to be 2s is now 4s, matching
        # open_slot. Real CI evidence, not padding: run 35521868175 got every
        # one of the eleven slots open and closed except "Apps: still open
        # after pointer close", on a run where the sweep afterwards proved
        # input was fine end to end. The Apps folder is the one slot whose
        # close runs a full gui_draw_desktop repaint of the whole 1920x1080
        # framebuffer on the way out, so it is reliably the slowest close in
        # the sweep and the first to fall off a ceiling a loaded runner
        # cannot meet. Still fails if a window is genuinely stuck.
        at = close_button()
        if at is None: return
        move(*at); time.sleep(0.3)
        # Re-click every ~4s for up to ~20s: a loaded runner can drop a click
        # edge while the kernel repaints, or just paint very late. Either way
        # a window that is truly stuck still fails after the last attempt.
        for _ in range(5):
            click()
            for _ in range(40):
                time.sleep(0.1)
                if not window_open(): break
            else:
                continue
            break
        move(*PARK); time.sleep(0.5)

    move(*PARK); time.sleep(0.5)
    if window_open(): fails.append("desktop: red close button visible before anything was opened (sampling point is wrong)")
    for slot, name in enumerate(SLOTS):
        open_slot(slot)
        opened = window_open()
        print(f"{name:9s} open: {'yes' if opened else 'NO'}", end="  ")
        if not opened:
            fails.append(f"{name}: dock click did not open a window"); print(); continue
        if name == "Notes":
            # Real typed text, so the close also runs the dirty-save path. This
            # boot has no disk (same as the landing page's v86), so the save
            # fails; the close must still go through, text kept in RAM.
            for k in ("h", "i"): keys(k); time.sleep(0.15)
            time.sleep(0.5)
        close_via_x()
        closed = not window_open()
        print(f"close via pointer: {'yes' if closed else 'NO, still open'}")
        if not closed:
            fails.append(f"{name}: still open after pointer close")
            # Evidence, not guesses: which sample point is red, and what the
            # kernel itself logged, so a runner-only failure is diagnosable.
            print(f"  diag: app-X{(CLOSE_X, CLOSE_Y)}={pixel(CLOSE_X, CLOSE_Y)} apps-X{(APPS_CLOSE_X, APPS_CLOSE_Y)}={pixel(APPS_CLOSE_X, APPS_CLOSE_Y)} centre={pixel(480, 270)}")
            try: print("  serial tail:", open(LOG, errors="replace").read()[-400:].replace("\n", " | "))
            except OSError: pass
            # Try to recover so the sweep can go on: esc is the keyboard exit every app honours.
            for _ in range(2):
                if window_open(): keys("esc"); time.sleep(0.8)

    # The reported "all apps" shape: Notes open, then a dock click on another app.
    # v67 made that click close Notes; v68 (0.63.0) opened the clicked app in
    # Notes' place. Since the compositor (gate 5) apps are real windows, so the
    # honest result is a SECOND window: Terminal opens cascaded 60px down and
    # right of Notes, Notes stays open underneath. Terminal is the target
    # because its viewport is 0x1A1512, which tells it apart from Notes (cream)
    # and from the desktop. Then both close by their own red buttons.
    CASCADE = 60
    open_slot(4)
    if not window_open(): fails.append("scenario: Notes did not open")
    else:
        move(centre(6), ICON_ROW_Y); time.sleep(0.3); click(); time.sleep(1.5)
        move(*PARK); time.sleep(0.5)
        p = pixel(78 + 400, 72 + 50)
        still_notes = max(abs(p[i] - (0xEA, 0xE4, 0xDC)[i]) for i in range(3)) <= 8
        c = pixel(78 + 402 + CASCADE, 72 + 172 + CASCADE)
        terminal = max(abs(c[i] - (0x1A, 0x15, 0x12)[i]) for i in range(3)) <= 8
        top_red = is_red(pixel(CLOSE_X + CASCADE, CLOSE_Y + CASCADE))
        print(f"scenario  Notes open, click Terminal in dock: {'Terminal opened as a second window' if terminal and top_red else ('STUCK on Notes' if still_notes else 'Terminal NOT opened')}")
        if not (terminal and top_red): fails.append("scenario: dock click with Notes open did not open Terminal as a second window")
        elif not is_red(pixel(CLOSE_X, CLOSE_Y)): fails.append("scenario: Notes's own window vanished when Terminal opened")
        # Close the top window (Terminal) by its red button, then Notes by its own.
        for at in ((CLOSE_X + CASCADE, CLOSE_Y + CASCADE), (CLOSE_X, CLOSE_Y)):
            move(*at); time.sleep(0.3)
            for _ in range(5):
                click()
                for _ in range(40):
                    time.sleep(0.1)
                    if not is_red(pixel(*at)): break
                else:
                    continue
                break
        move(*PARK); time.sleep(0.5)
        if window_open() or is_red(pixel(CLOSE_X + CASCADE, CLOSE_Y + CASCADE)): fails.append("scenario: a window stayed open after both red buttons were clicked")
        for _ in range(2):
            if window_open(): keys("esc"); time.sleep(0.8)

    # Esc closes the focused window and nothing else. Found by eye in the QA
    # tour: Esc with Files open quit the whole desktop to text mode, because
    # Files has no key handler and fell into the bare-desktop quit path. The
    # next open in the loop proves the desktop is still alive after each Esc.
    for slot, name in enumerate(SLOTS):
        open_slot(slot)
        if not window_open():
            fails.append(f"esc sweep, {name}: did not open (desktop dead after the previous esc?)"); continue
        keys("esc"); time.sleep(1.0)
        closed = not window_open()
        print(f"{name:9s} close via esc: {'yes' if closed else 'NO'}")
        if not closed:
            fails.append(f"{name}: still open after esc"); close_via_x()

    open_slot(2)
    ok = window_open()
    if ok: close_via_x(); ok = not window_open()
    print(f"after sweep, Mail open+close again: {'yes' if ok else 'NO'}")
    if not ok: fails.append("input dead after the sweep: Mail could not be opened and closed again")
    # QEMU can tear down the QMP socket the instant it processes quit,
    # before this side ever reads a reply -- a real race, not a bug in
    # the assertions above (which already ran); a reset here must not
    # mask a genuine PASS as a crash.
    try: cmd({"execute": "quit"})
    except (ConnectionResetError, BrokenPipeError, OSError): pass
finally:
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill()

if fails:
    for x in fails: print("FAIL:", x)
    sys.exit(1)
print("PASS: every dock app opens and closes from the pointer alone and on esc, input intact afterwards")

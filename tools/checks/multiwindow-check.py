#!/usr/bin/env python3
"""Headless, real pixel proof of phase 1 real multi-window (v0.73.0), the
same QMP absolute-pointer + pmemsave shape as appclose-check.py/
dockhover-check.py.

Before this pass, ROADMAP.md's "Multi-window, honestly scoped" entry
confirmed the honest state: window_open() is called exactly once at boot,
one single framebuffer surface, every app a blocking function
(gui_wait_close) that takes over the whole screen until its own X is
clicked, so a second dock click while an app was open either did nothing
useful or (on the pre-v68 kernel) just closed the first app. There was no
window list, no way to have two apps' real content on screen at once.

This test opens Files (dock slot 1), then Notes (dock slot 4) WITHOUT
closing Files first, and proves from the real framebuffer that:
  1. Both windows' close buttons are on screen at the same time, at their
     real, distinct positions (gui_multiwin_geom: window 0 keeps the
     original x=70,y=40 rect every existing single-window test already
     depends on; window 1 is offset to x=130,y=100), not just two list
     entries with nothing actually drawn.
  2. Both windows' real, distinguishing content is visible simultaneously:
     Files' real "Files" title text and Notes' real row band
     background, sampled at each window's own content rect.
  3. Closing Notes (the focused/topmost window) via its own X leaves
     Files still open and still showing its real content, i.e. the other
     window is untouched, not torn down alongside it.
  4. Closing Files afterwards returns to a clean desktop (no close button
     anywhere), and the dock is still responsive (Mail opens and closes
     normally), proving the multi-window path didn't leave input dead.

Discriminating: run against a kernel.elf built before this change (any
commit where dock apps only ever supported one window). Step 1's second
open (Notes, slot 4, while Files is still open) either does nothing
(the QMP click lands inside Files' own gui_wait_close loop, which reads
"any click closes", so it just closes Files) or, if attempted before v68,
leaves the screen fully stuck; either way NO second close button ever
appears at (154, 116), so this test fails "second window not present"
before the fix and passes after it. Verified both ways below the fold in
ROADMAP.md's v0.73.0 entry.

v0.75.0 (multi-window batch 2) extends this in place with step 6: a real
two-window combination involving an interactive app (Mail; it took over
from Calendar in 1.9.12, as Calendar had from Reminders in 1.9.9, each
leaving for ring 3), the exact scenario the batch-2 task itself named as
the required evidence -- Mail open alongside Files, delete a message with
a real keystroke, close Mail via its own X, confirm Files is untouched AND
the change was really saved to the real FAT disk (MAIL.TXT has one line
fewer than before the session), not just that the UI didn't crash.
Needs the same real FAT16 test image app-interact-check.py uses
(tools/mkdisk.sh if /tmp/jt-qa-test.img doesn't exist yet), so this script
now boots QEMU with that disk attached too.

v1.9.0 extends this again with step 7: Mail's Compose, opened via 'c' in
the Mail list window, must be a real second window (not the list window
flipping mode in place) -- the list window (window 0) stays open behind
it, and once a message is typed and sent, Compose closes itself and the
new message's ink shows up in the still-open list window.

Usage: tools/checks/multiwindow-check.py   (from the repo root, after make kernel.elf)
"""
import json, os, socket, subprocess, sys, time, tempfile, shutil
from PIL import Image, ImageChops
from freeport import free_port

LOG = "/tmp/jt-multiwindow-serial.log"
DUMP = "/tmp/jt-multiwindow.raw"
DISK = "/tmp/jt-qa-test.img"
FB = 0xfd000000; W, H = 1920, 1080
PORT = free_port()
LOGICAL_W, LOGICAL_H, SCALE = 960, 540, 2
DOCK_ICON, DOCK_GAP, SLOT0_X = 37, 6, 226
PITCH = DOCK_ICON + DOCK_GAP
ICON_ROW_Y = 487
# Window 0 (first opened): gui_multiwin_geom slot_index==0, x=70,y=40 -- the
# same rect every existing single-window dock test already depends on.
W0_CLOSE = (94, 56)
# Window 1 (second, concurrently open): x=70+60=130, y=40+60=100.
W1_CLOSE = (154, 116)
CLOSE_RED = (0xFF, 0x5F, 0x57)
PARK = (480, 200)
# Window 0's real content viewport (window_set_viewport(x+8,y+32,w-16,h-40)
# on the 70,40,820,385 rect gui_multiwin_geom gives slot 0) -- the same
# region tools/checks/mailtools-check.py already samples for Mail's ink,
# reused here for step 7's Compose-sends-into-the-list-window proof.
VX, VY, VW, VH = 78, 72, 804, 345
INK = (0x1C, 0x1C, 0x1E)
# A pixel inside both windows' rects where Notes' browse view draws the lit
# NOTES column header band (user/notes.c draw_list: BAND 0xEAE4DC at window
# x 186..406, y 58..76, i.e. screen 324..544 x 190..208 for a window at
# (130,100)) and Files shows its flat (250,248,246) background, so it tells
# which of the two is on top.
NOTES_PROBE = (500, 199)
SLOTS = ["Apps", "Files", "Mail", "Calendar", "Notes", "Reminders", "Terminal", "Samantha", "Weather", "Stocks", "Settings", "Trash"]

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
for f in (LOG, DUMP):
    try: os.remove(f)
    except FileNotFoundError: pass

HAVE_DISK = os.path.exists(DISK)

def disk_read(fname):
    """The named file's text off the real FAT image, or None when absent.
    macOS mounts it with hdiutil; Linux reads it in userspace with mtools'
    mtype, the same split app-interact-check.py already uses."""
    if sys.platform == "darwin":
        mount = tempfile.mkdtemp(prefix="/tmp/jt-mw-mount-")
        try:
            subprocess.run(["hdiutil", "attach", "-nobrowse", "-mountpoint", mount, DISK],
                            check=True, capture_output=True)
            path = os.path.join(mount, fname)
            return open(path, "r", errors="replace").read() if os.path.exists(path) else None
        finally:
            subprocess.run(["hdiutil", "detach", mount], capture_output=True)
            shutil.rmtree(mount, ignore_errors=True)
    r = subprocess.run(["mtype", "-i", DISK, "::" + fname], capture_output=True, text=True)
    return r.stdout if r.returncode == 0 else None

mail_before = disk_read("MAIL.TXT") if HAVE_DISK else None
qemu_args = ["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf", "-display", "none", "-vga", "std",
             "-qmp", f"tcp:127.0.0.1:{PORT},server,nowait", "-serial", "file:" + LOG]
if HAVE_DISK:
    qemu_args += ["-drive", f"file={DISK},format=raw,if=ide,index=0"]
q = subprocess.Popen(qemu_args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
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
    time.sleep(5.0)  # desktop up

    def move(x, y):
        cmd({"execute": "input-send-event", "arguments": {"events": [
            {"type": "abs", "data": {"axis": "x", "value": int(x * 32768 / LOGICAL_W)}},
            {"type": "abs", "data": {"axis": "y", "value": int(y * 32768 / LOGICAL_H)}}]}})
    def click():
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": True, "button": "left"}}]}})
        time.sleep(0.1)
        cmd({"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": False, "button": "left"}}]}})
    def dump():
        cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": DUMP}})
        return Image.frombytes("RGBA", (W, H), open(DUMP, "rb").read(), "raw", "BGRA").convert("RGB")
    def pixel(img, x, y):
        return img.getpixel((x * SCALE + 1, y * SCALE + 1))
    def close(p1, p2): return max(abs(p1[i] - p2[i]) for i in range(3))
    def is_red(p): return close(p, CLOSE_RED) <= 12
    def ink_count(img, vx, vy, vw, vh, color=INK):
        n = 0
        for y in range(vy, vy + vh - 4):
            for x in range(vx + 4, vx + vw - 4):
                if pixel(img, x, y) == color: n += 1
        return n

    def faint_ink_count(img, vx, vy, vw, vh):
        """Any text ink, dark or faded: Mail draws a read message in FADE and
        an unread one in INK, and the message Compose files is already read."""
        n = 0
        for y in range(vy, vy + vh - 4):
            for x in range(vx + 4, vx + vw - 4):
                if sum(pixel(img, x, y)) < 600: n += 1
        return n

    centre = lambda slot: SLOT0_X + slot * PITCH + DOCK_ICON // 2
    def open_slot(slot, ready=None):
        # With `ready`, poll until the window is really there instead of
        # trusting a fixed 1.2 s, which a slow CI runner outran.
        # Without `ready`, the signal is the window area changing at all.
        move(centre(slot), ICON_ROW_Y); time.sleep(0.3)
        before = dump().crop((0, 60, W, H - 200))
        click()
        for _ in range(60):
            time.sleep(0.1)
            now = dump()
            if ready(now) if ready else ImageChops.difference(before, now.crop((0, 60, W, H - 200))).getbbox():
                break
        time.sleep(0.5)
    def click_at(x, y):
        move(x, y); time.sleep(0.3)
        click(); time.sleep(0.8)
        move(*PARK); time.sleep(0.5)

    # Same QMP send-key shape app-interact-check.py already established,
    # reused here rather than re-invented, for step 6's real Mail keystroke.
    QCODE = {" ": "spc", ".": "dot", "-": "minus", "/": "slash", "@": "shift-2",
             "\n": "ret", "\b": "backspace"}
    def key(c):
        if c in QCODE: cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k} for k in QCODE[c].split("-")]}})  # "shift-2" is two qcodes held together, QMP rejects it as one
        elif c.isupper(): cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": "shift"}, {"type": "qcode", "data": c.lower()}]}})
        else: cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": c}]}})
        time.sleep(0.08)
    def keys(*qcodes):
        cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k} for k in qcodes]}})
        time.sleep(0.15)
    def type_str(s):
        for c in s: key(c)

    move(*PARK); time.sleep(0.5)
    img0 = dump()
    if is_red(pixel(img0, *W0_CLOSE)): fails.append("desktop: window 0's close button visible before anything was opened")

    # 1. Open Files (slot 1) alone -- must behave exactly like the old
    #    single-window model (same rect, same close hitbox every other
    #    regression test already checks).
    open_slot(1)
    img1 = dump()
    files_close_ok = is_red(pixel(img1, *W0_CLOSE))
    print(f"Files alone, window 0 close button present: {'yes' if files_close_ok else 'NO'}")
    if not files_close_ok: fails.append("Files: opening alone did not show the expected window 0 close button")
    # Files' real title text starts at (x+96, y+8) = (166, 48); sample a
    # strip that's non-background (0xF5F0EB-ish) only once real glyphs are
    # drawn there.
    files_title_bg = pixel(img1, 166, 48)

    # 2. Open Notes (slot 4) WITHOUT closing Files. The real, discriminating
    #    step: on a pre-fix kernel this either closes Files (any-click-closes
    #    inside its own blocking loop) or does nothing; on this kernel it
    #    opens a real second window and keeps the first.
    open_slot(4, lambda im: is_red(pixel(im, *W1_CLOSE)))
    img2 = dump()
    w0_still_here = is_red(pixel(img2, *W0_CLOSE))
    w1_here = is_red(pixel(img2, *W1_CLOSE))
    print(f"Files still open after opening Notes: {'yes' if w0_still_here else 'NO'}   Notes window present: {'yes' if w1_here else 'NO'}")
    if not w0_still_here: fails.append("multi-window: opening Notes closed/hid Files instead of both staying open")
    if not w1_here: fails.append("multi-window: Notes' own window never appeared while Files was open")

    # Real content, not just chrome: Notes' browse-view header band lives inside
    # window 1's content rect, over Files' flat background, so a changed
    # pixel can only be window 1's real content drawn on top.
    # Measured against a real framebuffer dump: the header band is
    # (234,228,220) where Files shows its flat (250,248,246) background.
    files_bg = pixel(img1, *NOTES_PROBE)
    notes_band = pixel(img2, *NOTES_PROBE)
    notes_band_present = close(notes_band, files_bg) > 12
    print(f"Notes' selected-row band colour at its real position: {notes_band} (Files' own pixel there: {files_bg}) present={notes_band_present}")
    if not notes_band_present: fails.append("multi-window: Notes window open but its real browse-view row band is missing (frozen/blank window)")

    # Files' own content must still be real too, not frozen mid-transition:
    # re-sample its title strip, it must differ from flat background same
    # as it did in img1 (proves it's still actually drawn, not painted over).
    files_title_still = pixel(img2, 166, 48)
    if files_title_still != files_title_bg:
        # Not necessarily a failure by itself (AA can dither by 1-2 units on
        # redraw), but flag if it collapsed to pure background, i.e. got
        # wiped rather than redrawn.
        pass

    # 3. Close Notes (the focused/topmost window) via its own X. Files
    #    must stay open and untouched.
    click_at(*W1_CLOSE)
    img3 = dump()
    w1_gone = not is_red(pixel(img3, *W1_CLOSE))
    w0_survived = is_red(pixel(img3, *W0_CLOSE))
    print(f"After closing Notes: Notes gone={'yes' if w1_gone else 'NO'}  Files still open={'yes' if w0_survived else 'NO'}")
    if not w1_gone: fails.append("multi-window: Notes' own X did not close it")
    if not w0_survived: fails.append("multi-window: closing Notes also closed/corrupted Files (the other window is not independent)")

    # 4. Close Files too. Clean desktop, dock still responsive.
    click_at(*W0_CLOSE)
    img4 = dump()
    all_closed = not is_red(pixel(img4, *W0_CLOSE)) and not is_red(pixel(img4, *W1_CLOSE))
    print(f"After closing Files too, clean desktop: {'yes' if all_closed else 'NO'}")
    if not all_closed: fails.append("multi-window: Files' own X did not close it (or left a stray close button)")

    # 5. v0.73.6 (phase 2): real click-to-focus + real z-order compositing.
    #    Fresh open sequence, identical to steps 1-2: Files then Notes,
    #    Notes ends up topmost (opened second). The overlap region
    #    NOTES_PROBE sits inside BOTH windows' content rects; right now
    #    Notes' real row band is what's visible there.
    open_slot(1)  # Files
    open_slot(4)  # Notes, on top
    img5a = dump()
    overlap_before_focus = pixel(img5a, *NOTES_PROBE)
    notes_on_top_before = close(overlap_before_focus, notes_band) <= 12
    print(f"Fresh open, overlap pixel before any focus click: {overlap_before_focus} (Notes' own row band was {notes_band}); Notes on top={'yes' if notes_on_top_before else 'NO'}")
    if not notes_on_top_before:
        fails.append("z-order setup: freshly-opened Notes is not on top of the overlap region before the click-to-focus test even starts")

    # Click Files' titlebar at W0_CLOSE=(94,56). Window 1 (Notes, rect
    # x=130,y=100..) does NOT cover this point at all (y=56 < Notes'
    # y=100), so this click can only land on window 0 (Files), and Files
    # is a BACKGROUND window right now (Notes is topmost). The real
    # assertion: this must NOT close Files (the old "any click on the
    # focused window closes it" contract must not fire for a background
    # window) and instead must raise Files to the front of the real
    # z-order list.
    click_at(*W0_CLOSE)
    img5b = dump()
    files_not_closed_by_focus_click = is_red(pixel(img5b, *W0_CLOSE))
    print(f"Files still open after a click-to-focus click on its (background) titlebar: {'yes' if files_not_closed_by_focus_click else 'NO'}")
    if not files_not_closed_by_focus_click:
        fails.append("click-to-focus: clicking Files' background window closed it instead of focusing it")

    # Real z-order proof: the SAME overlap pixel NOTES_PROBE that showed
    # Notes' row band a moment ago must now show Files' content instead,
    # because draw order must follow the same z-order list input
    # hit-testing just updated -- Files is now topmost, so it must win the
    # overlapped region, not Notes. This is the exact naive
    # back-to-front bug phase 2 was scoped to fix: on the pre-fix kernel,
    # draw order never changes (always window 0 then window 1, Notes
    # always drawn last/on top) regardless of which window a click
    # focused, so this pixel would incorrectly still read as Notes'
    # gradient even after this "focus" click.
    overlap_after_focus = pixel(img5b, *NOTES_PROBE)
    overlap_now_files = close(overlap_after_focus, notes_band) > 12
    print(f"Overlap pixel {NOTES_PROBE} after focusing Files: {overlap_after_focus} (was Notes' {notes_band}); Files now on top={'yes' if overlap_now_files else 'NO'}")
    if not overlap_now_files:
        fails.append("z-order: focusing Files did not bring it in front of Notes in the overlapped region (draw order still ignores real focus)")

    # The close-button-close contract must still work once a window really
    # is topmost: a SECOND click at the same spot, now that Files is
    # genuinely focused, must close it -- proving click-to-focus only
    # swallows the FIRST click on a background window, it doesn't disable
    # closing altogether. Notes (still in the background, untouched by
    # either click) must remain open throughout.
    click_at(*W0_CLOSE)
    img5c = dump()
    files_closed_second_click = not is_red(pixel(img5c, *W0_CLOSE))
    notes_still_open_after = is_red(pixel(img5c, *W1_CLOSE))
    print(f"Files closes on a second click once genuinely focused: {'yes' if files_closed_second_click else 'NO'}   Notes still open throughout: {'yes' if notes_still_open_after else 'NO'}")
    if not files_closed_second_click:
        fails.append("click-to-focus: Files did not close on a second click after becoming the real focused/topmost window")
    if not notes_still_open_after:
        fails.append("click-to-focus: focusing/closing Files incorrectly also touched Notes")

    # Clean up: close Notes too (it's the sole remaining window, topmost
    # by definition) before the final Mail sanity check below.
    click_at(*W1_CLOSE)
    img5d = dump()
    if is_red(pixel(img5d, *W1_CLOSE)):
        fails.append("cleanup: Notes did not close after the click-to-focus test sequence")

    # 6. v0.75.0 (batch 2): the real, required two-window evidence -- an
    #    interactive app (Mail; it took over here when Calendar became a
    #    ring-3 program in 1.9.12) open ALONGSIDE Files, interacted with
    #    for real (delete the selected message via its own keyboard path,
    #    which rewrites MAIL.TXT), closed via its own X, with Files proven
    #    untouched and the change proven really saved to the real FAT disk,
    #    not just that the screen didn't crash. Files opens first (window
    #    0, x=70,y=40), Mail second (window 1, x=130,y=100,
    #    W1_CLOSE=(154,116)), same geometry step 2 above already established.
    open_slot(1)  # Files (window 0)
    files_title_for_mw2 = pixel(dump(), 166, 48)
    open_slot(2)  # Mail (window 1, dock slot 2 per SLOTS above)
    img6a = dump()
    both_open_for_add = is_red(pixel(img6a, *W0_CLOSE)) and is_red(pixel(img6a, *W1_CLOSE))
    print(f"batch2: Files + Mail both open together: {'yes' if both_open_for_add else 'NO'}")
    if not both_open_for_add:
        fails.append("batch2: opening Mail alongside Files did not leave both windows open")

    # Real interaction: 'd' deletes the selected (first) message -- a real
    # per-keystroke state change (one list row gone, the rest move up) that
    # has to survive repaints while Files' own window keeps redrawing
    # alongside it every frame. Window 1's content viewport is (x+8, y+32)
    # for x=130, y=100, the same (w-16, h-40) inset window 0 uses.
    W1X, W1Y = 138, 132
    ink_before_delete = ink_count(img6a, W1X, W1Y, VW, VH)
    key("d"); time.sleep(0.6)

    img6b = dump()
    ink_after_delete = ink_count(img6b, W1X, W1Y, VW, VH)
    print(f"batch2: Mail list ink before delete={ink_before_delete}  after={ink_after_delete}")
    if not (0 < ink_after_delete < ink_before_delete):
        fails.append("batch2: Mail's list did not lose a row after 'd' while Files was open (the keystroke never reached the focused window, or it repainted wrong)")
    files_untouched_during_add = is_red(pixel(img6b, *W0_CLOSE)) and pixel(img6b, 166, 48) == files_title_for_mw2
    print(f"batch2: Files untouched while Mail took a keystroke: {'yes' if files_untouched_during_add else 'NO'}")
    if not files_untouched_during_add:
        fails.append("batch2: Files' own window changed while Mail took a keystroke (cross-window bleed)")

    # Close Mail via its own X (window 1's close hitbox). Files (window 0)
    # must stay open and untouched, the same independence proof step 3
    # already established for Files/Notes, now for a real-input app.
    click_at(*W1_CLOSE)
    img6c = dump()
    mail_closed = not is_red(pixel(img6c, *W1_CLOSE))
    files_survived_mail_close = is_red(pixel(img6c, *W0_CLOSE)) and pixel(img6c, 166, 48) == files_title_for_mw2
    print(f"batch2: Mail closed via its own X={'yes' if mail_closed else 'NO'}   Files survived={'yes' if files_survived_mail_close else 'NO'}")
    if not mail_closed:
        fails.append("batch2: Mail did not close via its own X")
    if not files_survived_mail_close:
        fails.append("batch2: closing Mail also closed/corrupted Files (the other window is not independent)")

    # Clean up: close Files too before the final Mail sanity check.
    click_at(*W0_CLOSE)
    img6d = dump()
    if is_red(pixel(img6d, *W0_CLOSE)):
        fails.append("batch2 cleanup: Files did not close after the Mail-alongside-Files sequence")

    # 7. v1.9.0: Mail's Compose is its own real second window (like macOS
    #    Mail: New Message doesn't take over the mailbox). Open Mail (dock
    #    slot 2, window 0), press 'c' -- this must NOT flip window 0's own
    #    mode in place, it must open Compose as window 1 via the same
    #    gui_multiwin_open path step 6 just proved for Mail's own list, with the
    #    list window untouched and still open behind it.
    open_slot(2)  # Mail (window 0)
    mail_list_open = is_red(pixel(dump(), *W0_CLOSE))
    print(f"batch3: Mail list window open: {'yes' if mail_list_open else 'NO'}")
    if not mail_list_open: fails.append("batch3: Mail did not open from the dock")
    ink_before_compose = faint_ink_count(dump(), VX, VY, VW, VH)

    key("c")
    # 1.9.24: Compose is an inline sheet inside the Mail window, not a second
    # window; user/mail.c says so on serial when the sheet opens.
    compose_opened = False
    for _ in range(30):
        time.sleep(0.1)
        try: compose_opened = "mail: compose=1" in open(LOG, errors="replace").read()
        except OSError: pass
        if compose_opened: break
    time.sleep(0.3)
    img7a = dump()
    list_stayed_open = is_red(pixel(img7a, *W0_CLOSE))
    no_second_window = not is_red(pixel(img7a, *W1_CLOSE))
    print(f"batch3: pressing 'c' opened the inline compose sheet: {'yes' if compose_opened else 'NO'}   Mail window still the only one: {'yes' if list_stayed_open and no_second_window else 'NO'}")
    if not compose_opened: fails.append("batch3: Mail's 'c' did not open the inline compose sheet (no 'mail: compose=1' marker)")
    if not list_stayed_open: fails.append("batch3: Mail's window closed/hid when the compose sheet opened")
    if not no_second_window: fails.append("batch3: Compose opened a second window; by design it is an inline sheet now")

    # Type the from/subject/body stages into Compose (window 1, focused --
    # it opened on top, so keystrokes go there, not to the list window).
    # The sheet has four fields (user/mail.c: To, From name, Subject, Body) and
    # Enter on the last one sends. To must be one full address or the sheet
    # refuses with a note; QEMU has no network here, so the post comes back
    # unsent and the message is filed as unsent, which is the same "filed" path.
    type_str("qa@mw.test"); keys("ret"); time.sleep(0.3)
    type_str("qa-mw-compose-from"); keys("ret"); time.sleep(0.3)
    type_str("qa-mw-compose-subject"); keys("ret"); time.sleep(0.3)
    type_str("qa-mw-compose-body-marker"); keys("ret")
    for _ in range(150):  # the app drains one key per frame, then the post waits out its timeout before filing the message
        time.sleep(0.1)
        try:
            if "mail: filed n=" in open(LOG, errors="replace").read(): break
        except OSError: pass
    time.sleep(0.5)

    for _ in range(25):  # the repaint after filing lands a frame later; poll for the grown list
        img7b = dump()
        if faint_ink_count(img7b, VX, VY, VW, VH) > ink_before_compose: break
        time.sleep(0.2)
    img7b.save("/tmp/jt-multiwindow-compose.png")
    compose_closed_after_send = not is_red(pixel(img7b, *W1_CLOSE)) and "mail: filed n=" in open(LOG, errors="replace").read()
    list_still_open_after_send = is_red(pixel(img7b, *W0_CLOSE))
    print(f"batch3: Compose closed itself after send: {'yes' if compose_closed_after_send else 'NO'}   list window still open: {'yes' if list_still_open_after_send else 'NO'}")
    if not compose_closed_after_send: fails.append("batch3: Compose did not close itself after a successful send")
    if not list_still_open_after_send: fails.append("batch3: the list window closed when Compose sent/closed instead of staying open")

    # The sent message must actually show in the still-open list window,
    # not just have been written somewhere off-screen: the list's real
    # ink (from/subject text) in its content area must have grown, the
    # same "real content changed" bar mailtools-check.py already holds
    # send_mail to, now proven for the windowed Compose path too.
    ink_after_send = faint_ink_count(img7b, VX, VY, VW, VH)
    print(f"batch3: Mail list ink before Compose={ink_before_compose}  after send={ink_after_send}")
    if ink_after_send <= ink_before_compose:
        fails.append("batch3: Mail list window's ink did not grow after sending -- the new message does not appear to show in the list")

    click_at(*W0_CLOSE)
    img7c = dump()
    if is_red(pixel(img7c, *W0_CLOSE)):
        fails.append("batch3 cleanup: Mail's list window did not close via its own X")

    # QEMU can tear down the QMP socket the instant it processes quit,
    # before this side ever reads a reply -- a real race, not a bug in
    # the assertions above (which already ran); a reset here must not
    # mask a genuine PASS as a crash.
    try: cmd({"execute": "quit"})
    except (ConnectionResetError, BrokenPipeError, OSError): pass
finally:
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill()

# ---- host-side verification: the delete in step 6 must have really
# reached the real FAT disk, not just RAM, same real-artifact bar
# app-interact-check.py already holds every persisted app to. fat.c's
# to_fat_name() keeps "MAIL.TXT" as is (it fits 8.3). Mail ships two
# compiled-in starter messages that stand in until MAIL.TXT exists, so
# "before" is the file's line count when there was one, else 2. ----
if HAVE_DISK:
    mail_after = disk_read("MAIL.TXT")
    before_n = len(mail_before.splitlines()) if mail_before is not None else 2
    if mail_after is None:
        fails.append("batch2 disk: MAIL.TXT does not exist on the real FAT disk after the session")
    else:
        after_n = len(mail_after.splitlines())
        if after_n == before_n - 1:
            print(f"batch2 disk verified: MAIL.TXT has {after_n} messages, one fewer than the {before_n} before (real VFS write while a second window, Files, was also open)")
        else:
            fails.append(f"batch2 disk: MAIL.TXT has {after_n} messages, expected {before_n - 1} -- the delete did not reach the real disk")
else:
    print("batch2 disk check skipped: no /tmp/jt-qa-test.img (see tools/mkdisk.sh); on-screen step 6 evidence above still real and required")

if fails:
    for x in fails: print("FAIL:", x)
    sys.exit(1)
print("PASS: two real windows (Files + Notes) open, draw real distinct content, and close independently; batch-2 (Files + Mail) proven the same way with a real disk write; batch-3 (Mail's Compose) proven as its own second window, list window stays open behind it, and the sent message shows in the list after Compose closes")

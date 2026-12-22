#!/usr/bin/env python3
"""ARM64 games: Spotlight opens Mines, Toroid, Hamurabi, Keyrate and (4.24.0) Solitaire, Paddle, Bricks, Depths and Snake, and (4.25.0) Chess
(the unchanged user/*.c at EL0), one real move each
changes the pixels, and each closes (headless QEMU, own private scratch). Set ARM_GAMES_SHOTS=dir to keep a screenshot of each."""
import json
import os
import re
from pathlib import Path
import shutil
import socket
import subprocess
import time
from PIL import Image
from scratch import scratch_dir

ROOT = Path(__file__).resolve().parents[2]
TMP = Path(scratch_dir("arm-games"))
KEEP = os.environ.get("ARM_GAMES_SHOTS")
WIN = (216, 70, 792, 468)   # the app window on the 800x600 ramfb desktop
subprocess.run(["make", "-s", "-C", str(ROOT / "arch/arm64"), "kernel8.elf"], check=True)
log = TMP / "uart"; sock = TMP / "qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
    "-nic", "none", "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb",
    "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
    "-serial", "file:" + str(log), "-qmp", "unix:" + str(sock) + ",server,nowait",
    "-kernel", str(ROOT / "arch/arm64/kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
s = None; f = None
def uart(): return log.read_text(errors="replace") if log.exists() else ""
def wait(text, secs=10, after=0):
    for _ in range(int(secs * 10)):
        if text in uart()[after:]: return
        assert q.poll() is None, "QEMU exited"
        time.sleep(.1)
    raise AssertionError("timed out waiting for %r\n%s" % (text, uart()[-800:]))
try:
    wait("M2 input ready", 30)
    s = socket.socket(socket.AF_UNIX); s.settimeout(10); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, args=None):
        f.write(json.dumps({"execute": name, **({"arguments": args} if args else {})}) + "\n"); f.flush()
        while True:
            reply = json.loads(f.readline())
            assert "error" not in reply, reply
            if "return" in reply: return reply["return"]
    def key(name, hold=50):
        command("send-key", {"keys": [{"type": "qcode", "data": name}], "hold-time": hold}); time.sleep(hold / 1000 + .15)
    def shot(name):
        path = TMP / (name + ".ppm"); command("screendump", {"filename": str(path)})
        return Image.open(path).convert("RGB")
    def keep(name, image):
        if KEEP:
            Path(KEEP).mkdir(parents=True, exist_ok=True); image.save(Path(KEEP) / (name + ".png"))
    def win(image): return image.crop(WIN).tobytes()
    def click(x, y):
        command("input-send-event", {"events": [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 800)}},
                                                {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 600)}}]})
        time.sleep(.2)
        for down in (True, False):
            command("input-send-event", {"events": [{"type": "btn", "data": {"button": "left", "down": down}}]}); time.sleep(.1)
        time.sleep(.3)
    def drag(x0, y0, x1, y1):
        def at(x, y): command("input-send-event", {"events": [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 800)}}, {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 600)}}]}); time.sleep(.1)
        def button(down): command("input-send-event", {"events": [{"type": "btn", "data": {"button": "left", "down": down}}]}); time.sleep(.2)
        at(x0, y0); button(True)
        for i in range(1, 9): at(x0 + (x1 - x0) * i / 8, y0 + (y1 - y0) * i / 8)
        button(False); time.sleep(.6)
    def open_app(name, app):
        key("f1")
        for k in name: key(k)
        n = len(uart()); key("ret")
        wait("M3c app %s starts" % app, after=n); wait("M3c window %s first frame" % app, after=n); time.sleep(.5)
    def close(app):
        n = len(uart())   # once: a slow CI runner can print the exit after the next Esc went out, so look back to the first
        for _ in range(6):   # Hamurabi takes an Esc per screen on its way back to the title
            key("esc"); time.sleep(.3)
            if "M3c app %s exit 0" % app in uart()[n:]: return
        for _ in range(60):   # CI's runners are about 3x slower: held keys can queue ahead of the Esc
            if "M3c app %s exit 0" % app in uart()[n:]: return
            time.sleep(.2)
        raise AssertionError(app + " did not close on Esc\n" + uart()[-600:])
    command("qmp_capabilities")

    # Spotlight finds all four by name (Hamurabi's game shows as Hamurapi, so both spellings find it)
    for typed, row in (("mine", "Mines"), ("toro", "Toroid"), ("hamurabi", "Hamurapi"), ("hamurapi", "Hamurapi"), ("keyr", "Keyrate"),
                      ("soli", "Solitaire"), ("padd", "Paddle"), ("bricks", "Bricks"), ("dept", "Depths"), ("snak", "Snake"), ("ches", "Chess")):
        n = len(uart()); key("f1")
        for k in typed: key(k)
        assert "spotlight: %s 1\n" % typed in uart()[n:], "Spotlight does not find " + typed + "\n" + uart()[-400:]
        key("esc")

    base = len(uart())   # the boot self-tests fault on purpose; only what the games do counts
    open_app("mines", "mines")                      # 9x9, fixed first deal
    def inside(app, image, x0, y0, x1, y1):   # that part of the app's own window, in its own pixels
        x, y = map(int, re.findall(r"M3c window %s \d+x\d+ at (\d+),(\d+)" % app, uart())[-1])
        return list(image.crop((x + x0, y + y0, x + x1, y + y1)).getdata())
    card = sum(p == (0xFF, 0xB0, 0x20) for p in inside("mines", shot("mines-card"), 345, 16, 490, 110))
    assert card > 60, "Mines: no side card with the mines left in a half-screen window (27.0.0): %d amber pixels" % card
    a = shot("mines-a"); key("ret")                 # the cursor's cell opens (and the empty ones around it)
    wait("M3c event key", 5); time.sleep(.4); b = shot("mines-b")
    assert win(a) != win(b), "Mines: Enter revealed nothing"
    click(414, 362); c = shot("mines-c")            # a mouse click on a hidden cell near the bottom
    assert win(b) != win(c), "Mines: a click revealed nothing"
    keep("mines", c); close("mines")

    open_app("toroid", "toroid")                    # Game of Life on a torus
    key("spc"); time.sleep(.4); a = shot("toroid-a")
    key("s"); time.sleep(.4); b = shot("toroid-b")  # paused: s steps one generation
    assert win(a) != win(b), "Toroid: s did not step a generation"
    keep("toroid", b); close("toroid")

    open_app("hamurabi", "hamurabi")                # the title, then Classic 1968 by keyboard, then one year
    key("right"); key("right"); key("ret"); wait("phase orders year 1", 8)
    time.sleep(.5); a = shot("hamurabi-a"); n = len(uart())
    key("ret"); wait("report year 1", 8, n); time.sleep(.8); b = shot("hamurabi-b")
    assert win(a) != win(b), "Hamurabi: the year did not change the screen"
    keep("hamurabi", b); close("hamurabi")

    open_app("keyrate", "keyrate")                  # a typing test: type to begin
    a = shot("keyrate-a")
    for k in "thequickbrown": key(k, 30)
    time.sleep(.4); b = shot("keyrate-b")
    assert win(a) != win(b), "Keyrate: typing changed nothing"
    keep("keyrate", b); close("keyrate")
    # 15.12.0: a held arrow or a mouse drag slides the paddle in Bricks, a held key keeps turning in Depths (JT_SYS_HELD, JT_EV_DRAG)
    def paddle():   # the left edge of the 72 px amber bar near the window's bottom (26.21.2: amber, and 14 px up off the arena's margin)
        im = shot("hold")
        for y in range(WIN[3] - 120, WIN[3] - 8):
            run = 0
            for x in range(WIN[0], WIN[2]):
                run = run + 1 if im.getpixel((x, y)) in ((0xFF, 0xB0, 0x20), (0xFF, 0xF3, 0xDD)) else 0
                if run == 60: return x - 59
        raise AssertionError("Bricks: no paddle found")
    def button(down): command("input-send-event", {"events": [{"type": "btn", "data": {"button": "left", "down": down}}]}); time.sleep(.15)
    def move(x, y): command("input-send-event", {"events": [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 800)}}, {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 600)}}]}); time.sleep(.15)
    def press(name, secs):   # send-key queues a long hold and the keys after it, so down and up are sent by hand
        for down in (True, False):
            command("input-send-event", {"events": [{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": name}}}]})
            if down: time.sleep(secs)
        time.sleep(.3)
    open_app("bricks", "bricks")
    press("left", 1.5); p0 = paddle()
    press("right", .05); p1 = paddle()
    assert 20 <= p1 - p0 <= 36, "Bricks: a tap moved the paddle from %d to %d, not one step\n%s" % (p0, p1, uart()[-700:])
    press("right", .9); p2 = paddle()
    assert p2 - p1 > 100, "Bricks: a held arrow moved the paddle only %d px" % (p2 - p1)
    move(WIN[0] + 150, 300); button(True); p3 = paddle(); move(WIN[0] + 260, 300); move(WIN[0] + 350, 300); time.sleep(.3); p4 = paddle(); button(False)
    move(WIN[0] + 150, 300); time.sleep(.3)
    assert abs(p4 - p3 - 200) < 12 and paddle() == p4, "Bricks: the paddle did not follow a held mouse (%d to %d), or followed a free one" % (p3, p4)
    close("bricks")
    open_app("depths", "depths")
    n = len(uart()); key("spc", 60); wait("depths: hit 1", 8, n)   # 26.17.0: Space fires; a grub waits four tiles ahead
    key("left", 50); time.sleep(.3); a = shot("d1"); command("input-send-event", {"events": [{"type": "key", "data": {"down": True, "key": {"type": "qcode", "data": "left"}}}]})
    time.sleep(.5); b = shot("d2"); time.sleep(.4); c = shot("d3")
    command("input-send-event", {"events": [{"type": "key", "data": {"down": False, "key": {"type": "qcode", "data": "left"}}}]}); time.sleep(.4); d = shot("d4"); time.sleep(.4); e = shot("d5")
    assert win(a) != win(b) and win(b) != win(c), "Depths: a held key did not keep turning"
    def hold(names, secs):   # 26.17.0: keys down together, then up
        for down in (True, False):
            command("input-send-event", {"events": [{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}} for k in names]})
            if down: time.sleep(secs)
        time.sleep(.3)
    n = len(uart()); hold(["q"], .8); wait("depths: strafing", 4, n)
    n = len(uart()); hold(["shift", "up"], .8); wait("depths: running", 4, n)
    close("depths")

    for app, move in (("solitaire", "d"), ("paddle", "w"), ("bricks", "a"), ("depths", "a"), ("snake", "w")):
        open_app(app, app)                          # 4.24.0: the 4.23 games wait for a key, then one move each
        a = shot(app + "-a")
        for _ in range(3): key(move, 60)
        time.sleep(.6); b = shot(app + "-b")
        end = time.time() + 10   # 6.26.0: a loaded CI runner can draw late (paddle: w changed nothing, 2026-10-26, and again with 4 s on 2026-11-01); keep pressing and looking
        while win(a) == win(b) and time.time() < end: key(move, 60); time.sleep(.5); b = shot(app + "-b")
        assert win(a) != win(b), app + ": " + move + " changed nothing\n" + uart()[-1200:]
        keep(app, b); close(app)
    open_app("coda", "coda")                        # 15.12.0: a film line and four titles; the first round's answer is 1
    x, y, w, h = [int(re.findall(r"M3c window coda (\d+)x(\d+) at (\d+),(\d+)", uart())[-1][i]) for i in (2, 3, 0, 1)]
    def dark(image, x0, y0, x1, y1): return sum(max(p) < 0x60 for p in inside("coda", image, x0, y0, x1, y1))
    low = dark(shot("coda-a"), 20, h - 52, 200, h - 34)
    assert low > 30, "Coda: no streak under the answers in its own %dx%d window: %d dark pixels" % (w, h, low)
    drag(x + w // 2, y + h + 4, x + w // 2, y + h - 56)   # as short as a half-screen window
    top = dark(shot("coda-short"), w - 190, 38, w - 20, 60)
    assert top > 30, "Coda: in a short window the streak is not at the top right, where the last answer cannot cover it (27.0.0): %d dark pixels" % top
    n = len(uart()); key("1"); wait("quotes: pick 1 right", after=n)
    n = len(uart()); key("d"); wait("quotes: deck TV ", after=n)   # 30.29.0: the TV deck, then the games, each from round 0
    n = len(uart()); key("1"); wait("quotes: pick 1 right", after=n)
    n = len(uart()); key("d"); wait("quotes: deck Games ", after=n); close("coda")
    open_app("chess", "chess")                      # 4.25.0: a typed e2e4, then the computer's answer
    a = shot("chess-a"); n = len(uart())
    for k in "e2e4": key(k, 60)
    wait("chess: tree ", 30, n); time.sleep(.5); b = shot("chess-b")
    assert "chess: you e2e4" in uart()[n:], "Chess: typing e2e4 did not play it"
    assert win(a) != win(b), "Chess: the board did not change"
    keep("chess", b); close("chess")
    assert "EL0 fault" not in uart()[base:], "an app faulted\n" + uart()[-600:]
    print("PASS: Spotlight opens Mines, Toroid, Hamurabi, Keyrate, Solitaire, Paddle, Bricks, Depths, Snake and Chess at EL0; a move in each changes the pixels and each closes on Esc", flush=True)
finally:
    if f: f.close()
    if s: s.close()
    if q.poll() is None: q.terminate()
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill(); q.wait()
    q.stderr.close()

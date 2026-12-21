#!/usr/bin/env python3
"""ARM64 Vancouver Vice: Spotlight finds "vice" and "vancouver", opens user/vice.c at EL0, and the city draws in 3D: many
colours, sky over road, the key help clear of the right edge. A key leaves the title, a held w walks the hero ("vice:
walked") through Gastown Guns' door ("vice: at the gun store") and moves the picture, a held d turns the camera, p pauses
(and then '.' moves the picture on by itself) and plays, Ctrl+Cmd+F gives it the whole screen and a click on the top row
gives it back (30.22.0), and Esc closes it, with no EL0 fault (headless QEMU, -display none,
own private scratch). Set ARM_VICE_SHOTS=dir to keep a PNG of each step and a clip of the hero walking the city (vice.gif,
and vice.mp4 when ffmpeg is there); CI does, and uploads them as the vice-shots artifact.

Discriminating: with user/vice3d.h's fill_job() returning at once the window is one colour, so the colour count fails; without
sky_row() the top is black; with tick() emptied the hero never walks. tools/checks/vice-host-check.sh holds the rules on the host."""
import json
import os
import shutil
from pathlib import Path
import socket
import subprocess
import time
from PIL import Image
from scratch import scratch_dir

ROOT = Path(__file__).resolve().parents[2]
TMP = Path(scratch_dir("arm-vice"))
KEEP = os.environ.get("ARM_VICE_SHOTS")
WIN = (216, 70, 792, 468)   # the app window on the 800x600 ramfb desktop, as arm64-games-check.py
subprocess.run(["make", "-s", "-C", str(ROOT / "arch/arm64"), "kernel8.elf"], check=True)
log = TMP / "uart"; sock = TMP / "qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-smp", "4", "-m", "512",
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
    def held(name, secs):
        for down in (True, False):
            command("input-send-event", {"events": [{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": name}}}]})
            if down: time.sleep(secs)
        time.sleep(.3)
    def shot(name):
        path = TMP / (name + ".ppm"); command("screendump", {"filename": str(path)})
        return Image.open(path).convert("RGB")
    def win(image): return image.crop(WIN)
    def keep(name, image):
        if KEEP: Path(KEEP).mkdir(parents=True, exist_ok=True); image.crop(WIN).save(Path(KEEP) / (name + ".png"))
    VIEW = (8, 32, 568, 392)   # the game's own pixels inside WIN: 560 by 360 at 800x600
    def view(image): return win(image).crop(VIEW)
    def changed(p, q):   # the share of the picture that is not what it was
        return sum(max(abs(x - y) for x, y in zip(u, v)) > 16 for u, v in zip(view(p).getdata(), view(q).getdata())) / (560 * 360)
    def part(image, box):   # the mean red, green, blue of a piece of the view
        px = list(view(image).crop(box).getdata()); return [sum(c[i] for c in px) / len(px) for i in range(3)]
    command("qmp_capabilities")

    for typed in ("vice", "vancouver"):
        n = len(uart()); key("f1")
        for k in typed: key(k)
        assert "spotlight: %s 1\n" % typed in uart()[n:], "Spotlight does not find " + typed + "\n" + uart()[-400:]
        key("esc")

    base = len(uart())   # the boot self-tests fault on purpose; only what the game does counts
    key("f1")
    for k in "vice": key(k)
    n = len(uart()); key("ret")
    wait("M3c app vice starts", after=n); wait("vice: city drawn", 120, n); time.sleep(2)
    a = shot("vice-a")
    keep("0-title", a); opening = a
    assert "vice: gun store and respray open" in uart()[n:], "Vice: the shops did not open\n" + uart()[-400:]
    key("f"); time.sleep(4); a = shot("vice-a2"); keep("1-start", a)   # any key leaves the title, and the first card fades
    colours = len(set(view(a).getdata()))
    assert colours > 4000, "Vice: %d colours in the view: not a 3D city" % colours
    sky, road = part(a, (250, 0, 400, 12)), part(a, (200, 300, 330, 350))
    assert sky[2] > 120 and sum(sky) > sum(road) + 90, "Vice: no sky above the road (top %s, bottom %s)" % (sky, road)
    INK = (0xC8, 0xCD, 0xD4)   # the key help's letters: clear of the right edge (560 wide)
    ink = [x for x in range(560) for y in range(338, 352) if max(abs(u - v) for u, v in zip(view(opening).getpixel((x, y)), INK)) < 24]
    assert ink and max(ink) <= 552, "Vice: the key help runs to the window's edge (letters in columns %s to %s)" % (min(ink, default=None), max(ink, default=None))
    white = sum(min(px) > 216 for px in view(opening).crop((0, 335, 560, 358)).getdata())   # its dark strip: a white crossing hid the words (30.17.0)
    assert white == 0, "Vice: %d white pixels of the street behind the key help" % white
    n = len(uart()); held("w", 4)
    wait("vice: walked", 30, n); wait("vice: at the gun store", 30, n); time.sleep(.5)
    b = shot("vice-b")
    moved = changed(a, b); assert moved > .15, "Vice: walking changed only %.0f%% of the picture" % (moved * 100)
    keep("2-walked", b)
    held("d", .6); time.sleep(1); c = shot("vice-c"); keep("3-turned", c)
    moved = changed(b, c); assert moved > .15, "Vice: turning changed only %.0f%% of the picture" % (moved * 100)
    n = len(uart()); key("spc"); time.sleep(.6); keep("4-shot", shot("vice-d"))
    if KEEP:   # the clip: hold w with a turn now and then, a frame every screendump (about 8 a second on a runner)
        frames = []
        command("input-send-event", {"events": [{"type": "key", "data": {"down": True, "key": {"type": "qcode", "data": "w"}}}]})
        for i in range(60):
            if i in (20, 40): held("d", .4)
            frames.append(shot("clip").crop(WIN))
        command("input-send-event", {"events": [{"type": "key", "data": {"down": False, "key": {"type": "qcode", "data": "w"}}}]})
        frames[0].save(Path(KEEP) / "vice.gif", save_all=True, append_images=frames[1:], duration=120, loop=0)
        if shutil.which("ffmpeg"):
            for i, fr in enumerate(frames): fr.save(TMP / ("clip%03d.png" % i))
            subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-framerate", "8", "-i", str(TMP / "clip%03d.png"),
                            "-pix_fmt", "yuv420p", "-vf", "pad=ceil(iw/2)*2:ceil(ih/2)*2", str(Path(KEEP) / "vice.mp4")], check=False)

    n = len(uart()); key("p"); wait("vice: paused", 10, n); time.sleep(1.5); e = shot("vice-e"); keep("6-paused", e); time.sleep(1)
    still = changed(e, shot("vice-f")); assert still < .05, "Vice: paused, and %.0f%% of the picture still moves" % (still * 100)
    key("dot"); time.sleep(1.5); step = changed(e, shot("vice-g")); assert step > .05, "Vice: '.' while paused drew no new frame without PAUSED over it (%.1f%%)" % (step * 100)
    key("p"); wait("vice: playing", 10, n)

    # 30.22.0: Ctrl+Cmd+F gives it the whole screen, with no menu bar, dock or frame; a click on the top row gives it back
    def point(x, y): command("input-send-event", {"events": [{"type": "abs", "data": {"axis": k, "value": v * 32767 // m}} for k, v, m in (("x", x, 799), ("y", y, 599))]})
    def apart(p, q, box): u, v = list(p.crop(box).getdata()), list(q.crop(box).getdata()); return sum(max(abs(i - j) for i, j in zip(g, h)) > 16 for g, h in zip(u, v)) / len(u)
    BAR, DOCK = (0, 0, 300, 24), (0, 480, 800, 600)
    time.sleep(.5); desk = shot("vice-desk"); n = len(uart())
    command("send-key", {"keys": [{"type": "qcode", "data": k} for k in ("ctrl", "meta_l", "f")], "hold-time": 60})
    wait("full screen on", 10, n); wait("M3c window vice redrawn 800x600", 60, n); time.sleep(5)   # the hint is gone after 3.5 s
    full = shot("vice-full")
    if KEEP: full.save(Path(KEEP) / "7-full.png")
    gone = [apart(desk, full, b) for b in (BAR, DOCK)]
    assert min(gone) > .6, "Vice, whole screen: the bar or the dock is still there (%.0f%% and %.0f%% of them changed)" % (gone[0] * 100, gone[1] * 100)
    assert len(set(full.getdata())) > 6000, "Vice, whole screen: %d colours: not the city" % len(set(full.getdata()))
    n = len(uart()); point(400, 300); time.sleep(.3); point(400, 0); time.sleep(.3)
    for down in (True, False): command("input-send-event", {"events": [{"type": "btn", "data": {"down": down, "button": "left"}}]}); time.sleep(.1)
    wait("full screen off", 10, n); wait("dock: nothing under it", 10, n); wait("M3c window vice redrawn", 60, n); time.sleep(1.5)
    back = shot("vice-back"); same = [apart(desk, back, b) for b in (BAR, DOCK)]
    assert max(same) == 0, "Vice, back in its window: the bar and the dock are not as they were (%.1f%% and %.1f%% off)" % (same[0] * 100, same[1] * 100)

    n = len(uart())
    for _ in range(6):
        key("esc"); time.sleep(.3)
        if "M3c app vice exit 0" in uart()[n:]: break
    wait("M3c app vice exit 0", 15, n)
    assert "EL0 fault" not in uart()[base:], "Vice faulted\n" + uart()[-600:]
    print("PASS: Spotlight finds Vancouver Vice by vice and vancouver; at EL0 the city draws in 3D (%d colours), a held w walks the hero through "
          "the gun store's door and moves the picture, a held d turns it, p pauses and plays, '.' steps a frame, Esc closes, no fault" % colours, flush=True)
finally:
    if f: f.close()
    if s: s.close()
    if q.poll() is None: q.terminate()
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill(); q.wait()
    q.stderr.close()

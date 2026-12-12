#!/usr/bin/env python3
"""ARM64 Vancouver Vice (19.10.0): Spotlight finds "vice" and "vancouver", opens user/vice.c at EL0, the city draws (asphalt,
lane paint and the hero's red jacket in the window), a held w walks the hero ("vice: walked") and moves the picture, p pauses
and plays, and Esc closes it, with no EL0 fault (headless QEMU, -display none, own private scratch). Set ARM_VICE_SHOTS=dir
to keep a PNG of each step and a clip of the hero walking the city (vice.gif, and vice.mp4 when ffmpeg is there); CI does,
and uploads them as the vice-shots artifact.

Discriminating: user/vice.c with its draw() returning at once leaves the window blank, so the asphalt and jacket counts fail;
with tick() emptied the hero never walks, so "vice: walked" never comes. 26.10.0: the walk east from the start goes
through Gastown Guns' door ring, so "vice: at the gun store" must come (tools/checks/vice-host-check.sh holds the shops
to their rules on the host). 26.14.0: the key help at the window's foot ends clear of its right edge; with the whole line
drawn, as before, it runs to the edge at 800x600."""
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
ASPH, SHIRT, LANE = (0x3B, 0x3D, 0x40), (0xC0, 0x28, 0x1E), (0xE6, 0xC3, 0x4A)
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
    def count(image, rgb, tol=10):
        return sum(1 for p in win(image).getdata() if all(abs(p[i] - rgb[i]) <= tol for i in range(3)))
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
    wait("M3c app vice starts", after=n); wait("vice: city drawn", 15, n); time.sleep(1)
    a = shot("vice-a")
    keep("1-city", a)
    asph, shirt, lane = count(a, ASPH), count(a, SHIRT), count(a, LANE)
    assert asph > 2000, "Vice: too little asphalt in the window (%d px)\n%s" % (asph, uart()[-600:])
    assert shirt > 20, "Vice: the hero's red jacket is not drawn (%d px)" % shirt
    assert "vice: gun store and respray open" in uart()[n:], "Vice: the shops did not open\n" + uart()[-400:]
    assert lane > 50, "Vice: no lane paint (%d px)" % lane
    # 26.14.0: the key help in the band at the window's foot ends clear of its right edge. At 800x600 the window's content is
    # 560 wide (columns 8 to 567 of WIN) and the whole line ran past it, its last glyph cut at the edge.
    BAND = (0x12, 0x14, 0x18)
    ink = [x for x in range(8, 568) for y in range(369, 386) if max(abs(c - b) for c, b in zip(win(a).getpixel((x, y)), BAND)) > 24]
    assert ink and max(ink) <= 559, "Vice: the key help runs to the window's edge (ink in columns %s to %s)" % (min(ink, default=None), max(ink, default=None))

    n = len(uart()); held("w", 1.5)
    wait("vice: walked", 15, n); wait("vice: at the gun store", 5, n); time.sleep(.5)
    b = shot("vice-b")
    assert win(a).tobytes() != win(b).tobytes(), "Vice: walking did not move the picture"
    keep("2-walked", b)
    held("d", .6); held("w", 1.0); keep("3-turned", shot("vice-c"))
    n = len(uart()); key("spc"); time.sleep(.6); keep("4-shot", shot("vice-d"))
    key("tab"); wait("vice: hero Alexandre", 5, n); time.sleep(.6); keep("5-victoria", shot("vice-e"))
    key("tab"); time.sleep(.4)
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

    n = len(uart()); key("p"); wait("vice: paused", 5, n); time.sleep(.4); keep("6-paused", shot("vice-f")); key("p"); wait("vice: playing", 5, n)

    n = len(uart())
    for _ in range(6):
        key("esc"); time.sleep(.3)
        if "M3c app vice exit 0" in uart()[n:]: break
    wait("M3c app vice exit 0", 15, n)
    assert "EL0 fault" not in uart()[base:], "Vice faulted\n" + uart()[-600:]
    print("PASS: Spotlight finds Vancouver Vice by vice and vancouver; at EL0 the city draws (%d px asphalt, %d lane, %d jacket), "
          "a held w walks the hero through the gun store's door and moves the picture, p pauses and plays, Esc closes, no fault" % (asph, lane, shirt), flush=True)
finally:
    if f: f.close()
    if s: s.close()
    if q.poll() is None: q.terminate()
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill(); q.wait()
    q.stderr.close()

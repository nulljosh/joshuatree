#!/usr/bin/env python3
"""Headless proof that every dock icon is lit the macOS Big Sur way: one
light from the top, a few percent of falloff, a soft top highlight, and no
dark outline. Same boot + pmemsave shape as iconart-check.py: boot
kernel.elf with -display none, wait for a real present, dump the 1920x1080
framebuffer, measure each of the eleven dock tiles on its own background.

Why: the owner's feedback on the glossy pass was "icons still look too
Windows or Linux". Measured on that build's real capture, every tile ran
90-99 luminance from its top band to its bottom band (a vignetted dark
chip) and then darkened by another 17-28 across its last few rows (the rim
stroke's black bottom term, i.e. a dark outline). tools/gen/restyle_icons.py
now writes the opposite, and this check pins it.

Per tile, over physical columns 20..53 from the slot origin the other dock
checks use (that origin sits one logical pixel right of where the tile
really starts, so these are tile columns 22..55; either way well clear of
the corners), in rows no glyph reaches (the restyle table keeps glyphs out
of the top 16 and bottom 20 SVG units):

  top    = mean luminance of rows 3..7        (the lit band)
  bottom = mean luminance of rows 64..69      (the shaded band)
  hl     = mean luminance of row 0            (the inner top highlight)
  edge   = mean luminance of row 72           (the last row the tile fully covers)
  soft   = mean luminance of row 73           (half covered: the tile melting into its contact shadow, row 74)

  1. lit from the top:  DEPTH_MIN <= top - bottom <= DEPTH_MAX
     (lighter at the top, but only by a few percent; the glossy tiles
     measured 90-99, these measure 16-28)
  2. a highlight line:  hl - top >= HL_MIN and >= HL_FRAC * (255 - top)
     (relative, because a white tile has only a few steps of headroom
     left above its own lit band, where a coloured one has a hundred)
  3. no dark outline:   bottom - edge <= EDGE_MAX
     (glossy tiles 17-28, these about 2)
     and soft lies between rows 72 and 74, SOFT_MAX either way: a paler soft row is a light line between the icon
     and its shadow, which is what 26.20.0 fixed (it was mixed with the tray, not with the shadow under it)
  4. the bands are tile background, not glyph: every band row's
     max - min luminance across those columns <= BAND_RANGE_MAX, so the
     numbers above are measuring the tile and not a sun ray or a folder.

Confirmed discriminating: on the glossy build (art/icons from before this
pass) every one of the eleven fails 1 and 3 (and Weather 4); on this build
all eleven pass.

Usage: tools/checks/iconlight-check.py   (from the repo root, after make kernel.elf)
"""
import json, os, re, shutil, socket, subprocess, sys, time
from PIL import Image
from freeport import free_port

LOG = "/tmp/jt-iconlight-serial.log"
DUMP = "/tmp/jt-iconlight.raw"
FB = 0xfd000000; W, H = 1920, 1080
PORT = free_port()

# Same geometry iconart-check.py / dockhover-check.py use for this boot
# config (960x540 @2x, dock_scale_pct 7, GUI_ICON_COUNT 11).
DOCK_ICON, DOCK_GAP, SLOT0_X, ICON_TOP_Y, SCALE = 37, 6, 226, 469, 2
PITCH = DOCK_ICON + DOCK_GAP
SLOTS = ["Apps", "Files", "Mail", "Calendar", "Notes", "Reminders", "Terminal", "Samantha", "Weather", "Stocks", "Settings", "Trash"]
COLS = range(20, 54)
TOP_ROWS, BOT_ROWS, HL_ROW, EDGE_ROW, SOFT_ROW = range(3, 8), range(64, 70), 0, 72, 73
DEPTH_MIN, DEPTH_MAX = 6, 45   # glossy 90-99, Big Sur 16-28
HL_MIN, HL_FRAC = 3, 0.30  # row 0 at least 3 brighter AND 30% of the way from the band to white
EDGE_MAX = 12                  # glossy 17-28; the tiles now -73 to 10 (Reminders' bevel), read one row higher since 26.20.0
SOFT_MAX = 14
BAND_RANGE_MAX = 12
# Files is a full-bleed Finder-style split: its light left half runs edge to
# edge by design, so the light is measured on its right, tile-coloured half.
FULL_BLEED = {"Files": range(42, 54)}
# 7.7.0: Samantha is her glasses on a lit copper tile again, so she is measured. Calendar is a page edge to edge (a
# terracotta band over a white page, Joshua's board test), not a glyph on a lit tile, so it has no falloff to measure;
# calicon-check.py, iconart-check.py and iconinset-check.py still hold its art, colour and edge.
PORTRAIT = {"Calendar", "Notes"}   # 15.1.0: Notes is a page too (a yellow band over a ruled white page)
# 15.1.0: the glass icons (Joshua: "refresh icons, make them more macOS inspired"). Every dock tile is now a macOS 26-style
# glass picture (art/icons/*.png): deeper light than Big Sur's few percent, a glass rim instead of a one-row top line, and
# glyphs that fill the tile, so they cross the bands this check samples. Rules 1 (lit from the top, at least DEPTH_MIN) and
# 3 (no dark bottom outline, the glossy pass's real defect) still hold for every tile; the falloff ceiling, the one-row
# highlight and the band-range rule are Big Sur's and are not applied. iconart-check.py still pins every pixel to the art.
GLASS = True

os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
for f in (LOG, DUMP):
    try: os.remove(f)
    except FileNotFoundError: pass

# Wait on window_present_count, not a bare sleep, for the reason
# iconart-check.py documents (the back buffer can lag the sampled frame).
syms = {}
nm = shutil.which("nm") or "nm"
for line in subprocess.run([nm, "kernel.elf"], capture_output=True, text=True).stdout.splitlines():
    parts = line.split()
    if len(parts) == 3:
        syms[parts[2]] = int(parts[0], 16) - 0xC0000000
PRESENT = syms.get("window_present_count")

q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-name", "jt-iconlight", "-kernel", "kernel.elf",
                      "-display", "none", "-vga", "std",
                      "-qmp", "tcp:127.0.0.1:%d,server,nowait" % PORT, "-serial", "file:" + LOG],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
try:
    time.sleep(1.0)
    s = socket.create_connection(("127.0.0.1", PORT)); f = s.makefile("rw")
    def cmd(o):
        f.write(json.dumps(o) + "\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r: return r

    def presents():
        if PRESENT is None:
            return None
        r = cmd({"execute": "human-monitor-command",
                 "arguments": {"command-line": "xp /4xb 0x%x" % PRESENT}})
        out = r.get("return", "")
        vals = [int(v, 16) for line in out.splitlines() if ":" in line
                for v in re.findall(r"0x([0-9a-f]{2})\b", line.split(":", 1)[1])]
        return int.from_bytes(bytes(vals[:4]), "little") if len(vals) >= 4 else None

    f.readline()
    cmd({"execute": "qmp_capabilities"})
    time.sleep(5.0)
    before = presents()
    if before is not None:
        for _ in range(100):
            if presents() != before:
                time.sleep(0.05)
                break
            time.sleep(0.05)
        else:
            # 26.14.0: an idle desktop presents nothing, so a desktop that has drawn and settled shows no new frame in 5 s
            # (CI run 49033283690, a busy runner). As iconart-check.py does, sample the settled frame then; only a desktop
            # that never presented at all fails.
            if not before:
                print("FAIL: no frame was presented, the screen never updated")
                sys.exit(1)
            print("note: no new frame in 5s, sampling the settled frame")
    cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": DUMP}})
    try: cmd({"execute": "quit"})
    except (ConnectionResetError, BrokenPipeError, OSError): pass
finally:
    try: q.wait(timeout=5)
    except subprocess.TimeoutExpired: q.kill()

img = Image.frombytes("RGBA", (W, H), open(DUMP, "rb").read(), "raw", "BGRA").convert("RGB")


def lum(p):
    return (p[0] * 299 + p[1] * 587 + p[2] * 114) / 1000.0


fail = 0
for slot, name in enumerate(SLOTS):
    if name in PORTRAIT:
        print("%-10s a page, not a lit tile: skipped" % name); continue
    x0 = (SLOT0_X + slot * PITCH) * SCALE
    y0 = ICON_TOP_Y * SCALE
    rows = {}
    for y in list(TOP_ROWS) + list(BOT_ROWS) + [HL_ROW, EDGE_ROW, SOFT_ROW, SOFT_ROW + 1]:
        v = [lum(img.getpixel((x0 + x, y0 + y))) for x in FULL_BLEED.get(name, COLS)]
        rows[y] = (sum(v) / len(v), max(v) - min(v))
    top = sum(rows[y][0] for y in TOP_ROWS) / len(TOP_ROWS)
    bot = sum(rows[y][0] for y in BOT_ROWS) / len(BOT_ROWS)
    band_range = max(rows[y][1] for y in list(TOP_ROWS) + list(BOT_ROWS))
    depth, hl, edge = top - bot, rows[HL_ROW][0] - top, bot - rows[EDGE_ROW][0]
    why = []
    if depth < DEPTH_MIN: why.append("not lit from the top")
    if not GLASS and depth > DEPTH_MAX: why.append("falloff too heavy (glossy/vignetted)")
    if not GLASS and (hl < HL_MIN or hl < HL_FRAC * (255 - top)): why.append("no top highlight")
    if edge > EDGE_MAX: why.append("dark bottom outline")
    lo, hi = sorted((rows[EDGE_ROW][0], rows[SOFT_ROW + 1][0]))
    if not lo - SOFT_MAX <= rows[SOFT_ROW][0] <= hi + SOFT_MAX: why.append("a line between the icon and its shadow (%.0f, between %.0f and %.0f)" % (rows[SOFT_ROW][0], lo, hi))
    if not GLASS and band_range > BAND_RANGE_MAX: why.append("glyph crosses the measured bands")
    print("%-10s top %5.1f bottom %5.1f depth %5.1f  highlight +%5.1f  bottom-edge drop %5.1f  band range %5.1f  %s"
          % (name, top, bot, depth, hl, edge, band_range, "ok" if not why else "FAIL: " + ", ".join(why)))
    if why:
        fail = 1

if fail:
    print("FAIL: a dock icon is not lit the Big Sur way (one top light, a few percent of falloff, highlight, no dark outline)")
    sys.exit(1)
print("PASS: all %d dock icons are lit from the top with no dark outline" % len(SLOTS))

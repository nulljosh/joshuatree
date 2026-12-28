#!/usr/bin/env python3
"""Rasterize the authored icon SVGs in art/icons/ into a C header of PNG
bytes, the same host-side-generator pattern gen_vga_font.py and
gen_png_testdata.py already use in this repo.

Why authored art instead of more primitive tweaking: every dock icon used
to be assembled at runtime out of a dozen gui_* primitive calls (rounded
rects, capsules, circles, wedges) inside gui_render_icon_cached's 6x
supersample. That approach has a real ceiling. A primitive pass can give a
shape a clean anti-aliased edge, but it cannot give it per-pixel interior
shading, a soft glyph drop shadow with a real blur kernel, or a rim light
that fades along the squircle's own curve, which is exactly what makes a
real macOS icon read as an object rather than as pixel art. Those are
authoring decisions, so they belong in authored artwork.

rsvg-convert does the
rasterizing on the host, at build time, at one size. The kernel png_decode()s
an icon on a cache miss, area-averages it down to whatever physical size the
dock is actually drawing at, composites it over the surface colour and frees
the decoded buffer. No primitive assembly, and no new decoder: drivers/png.c
has shipped since v74 and rsvg emits exactly its supported subset.

One size, not a size ladder, on purpose: the real physical sizes this
kernel draws an icon at are 74 (dock, dock_scale_pct 7 at 960x540@2x), 92
(dock magnified) and 120 (Apps folder grid). All three are DOWNsamples of
the stored size, which is where authored art wins and where an area filter
is exact and cheap. A ladder of pre-rendered sizes would cost 3x the kernel
image for pixels the box filter already reproduces.

148, not 128: exactly twice the dock's 74 physical pixels. 128 -> 74 is a
1.73:1 ratio, so every dock pixel averaged an uneven 1-or-2 source pixels
per axis and edges came out alternately crisp and soft (the "sharpen them
up a tad" feedback). At 148 the resting dock is an exact 2x2 box average,
and gui_icon_art_scale's exact area weights handle the other sizes.

Kernel-image budget. Storing decoded RGBA was the first design: 24 artworks
at 128*128*4 is 1.5MB, and that collided with the ring-3 program window
boot/linker.ld pins at 0xC0501000, which docs/ARCHITECTURE.md names as part
of the published v1 contract. As PNG the same 24 artworks are 141KB. Run
this with --budget for the real figure.

Usage:
    python3 tools/gen/gen_icon_art.py            # regenerate kernel/icon_art.h
    python3 tools/gen/gen_icon_art.py --check    # fail if the header is stale
"""
import os
import re
import struct
import subprocess
import sys

SIZE = 148  # 2 x the dock's 74 physical px, see the docstring

# Icon index in kernel.c's APPS[] order -> SVG basename.
# Only the icons that have real authored art are listed; every other index
# keeps the existing primitive path, so this can be filled in incrementally.
ART = {
    0: "burrow",
    1: "mail",
    2: "calendar",
    3: "notes",
    4: "reminders",
    5: "terminal",
    6: "chat",
    7: "weather",
    8: "curbfind",
    9: "keyrate",
    10: "bookrank",
    11: "quotes",
    12: "tonchi",
    13: "toroid",
    14: "hikko",
    15: "fieldbook",
    16: "contacts",
    17: "calculator",
    18: "stocks",
    19: "search",
    20: "epiphany",
    21: "portfolio",
    22: "activity",
    23: "clock",
    24: "music",
    25: "movies",
    26: "hamurabi",
    27: "windgate",
    28: "panes",
    29: "chess",   # 16.0.0: in the Claude app's old slot
    # 30 is Mines, 31 is Books, 32 is Solitaire, 33 is Paddle, 34 is Bricks, 35 is Depths, 36 is Snake. Apps and Trash are 37/38.
    30: "mines",
    31: "books",
    32: "solitaire",
    33: "paddle",
    34: "bricks",
    35: "depths",
    36: "snake",
    37: "apps",
    38: "trash",
    39: "settings",
    40: "photos",   # 12.0: Photos on the Pi, its Spotlight and Launchpad art; no APPS row on i386
    41: "vice",     # 19.10.0: Vancouver Vice on the Pi (user/vice.c), the game's own dusk skyline; no APPS row on i386
    43: "eponym",   # 30.42.0: Eponym on the Pi; no APPS row on i386
    42: "hohohorde",   # 30.40.0: Ho Ho Horde on the Pi, the game's own icon; no APPS row on i386
    49: "costanza",   # 30.48.0
    50: "sighting",   # 30.49.0
    51: "talli",   # 30.50.0
    52: "comfrey",   # 30.51.0
    53: "doorstock",   # 30.52.0
    54: "flamingo",   # 30.54.0
    55: "atlin",   # 30.55.0
    56: "temida",   # 30.56.0
    57: "trippy",   # 30.57.0
    58: "lantern",   # 30.58.0
    59: "gastown",   # 30.59.0
    60: "ringtails",   # 30.60.0
    61: "davey",   # 30.61.0
    62: "echo",   # 30.62.0
    63: "mailbag",   # 30.70.0
    64: "sheets",   # 42
    48: "cartons",   # 30.47.0
    47: "bugle",   # 30.46.0
    46: "elah",   # 30.45.0
    45: "plain",   # 30.44.0: Plain on the Pi; no APPS row on i386
    44: "pan",   # 30.43.0
}

# Icons whose glyph depends on runtime state get a second artwork keyed by
# gui_render_icon_cached's existing `variant`. Trash is the only one today:
# the primitive gui_icon_trash draws two crumpled sheets above the rim when
# trash_count() > 0, and converting it to a single static artwork would have
# silently thrown that away, turning a real state indicator into decoration.
VARIANT = {
    38: "trash_full",
}

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
SVG_DIR = os.path.join(ROOT, "art", "icons")
OUT = os.path.join(ROOT, "kernel", "icon_art.h")


def sharpen(im):
    """20.1.0: "sharpen the icons". The kernel draws the 148 px art at 74 (the resting dock at 1080p), 96 (the Launchpad) and
    up to 148 (magnified) with an area average, which is soft: a 2x2 box after a Lanczos step. An unsharp mask here, radius
    1.2 at 90 percent, puts back what the box takes, so the dock reads about as crisp as a straight Lanczos to 74. It works on
    premultiplied colour, so the transparent border adds no dark rim, and keeps each channel at or under alpha."""
    from PIL import Image, ImageChops, ImageFilter
    r, g, b, a = im.split()
    mask = ImageFilter.UnsharpMask(radius=1.2, percent=90, threshold=0)
    pm = [ImageChops.multiply(c, a).filter(mask) for c in (r, g, b)]
    a2 = a.filter(mask)
    A = a2.tobytes()
    out = []
    for c in pm:
        C = ImageChops.darker(c, a2).tobytes()
        out.append(Image.frombytes("L", im.size, bytes(min(255, (C[i] * 255 + A[i] // 2) // A[i]) if A[i] else 0 for i in range(len(C)))))
    return Image.merge("RGBA", out + [a2])


def from_png(name):
    """13.27.0: a painted icon, art/icons/NAME.png (296 px RGBA; 15.1.0: macOS 26-style glass tiles; 15.13.0: every app, cut by mask_icons.py), wins over its SVG.
    Scaled to SIZE with Lanczos and written as 8-bit RGBA, the one PNG form drivers/png.c decodes."""
    import io
    from PIL import Image
    im = sharpen(Image.open(os.path.join(SVG_DIR, name + ".png")).convert("RGBA").resize((SIZE, SIZE), Image.LANCZOS))
    # 15.11.0: Pillow's zlib output differs between the Mac and CI's Ubuntu for the same pixels, so keep the
    # bytes already in kernel/icon_art.h whenever they decode to exactly these pixels; only a real change re-encodes.
    m = re.search(r"icon_art_%s\[\d+\] = \{(.*?)\};" % name, open(OUT).read() if os.path.exists(OUT) else "", re.S)
    if m:
        old = bytes(int(x) for x in re.findall(r"\d+", m.group(1)))
        if Image.open(io.BytesIO(old)).convert("RGBA").tobytes() == im.tobytes():
            return old
    b = io.BytesIO(); im.save(b, "PNG", optimize=True); return b.getvalue()


def rasterize(name):
    """The rsvg PNG bytes, stored as-is (or a painted PNG's, from_png, when art/icons/NAME.png exists).

    Storing decoded RGBA was the first design and it did not survive contact
    with the real kernel image. 24 artworks at 128*128*4 is 1.5MB, which
    collided with the ring-3 program window boot/linker.ld pins at
    0xC0500000 (v0.80.0's syscall ABI), and that address is named in
    docs/ARCHITECTURE.md as part of the published v1 contract, so it is not
    something an icon pass gets to move. The same bytes as PNG are 141KB,
    a 10.9x saving, and they need no new decoder: drivers/png.c has shipped
    since v74 with byte-exact regression tests, and rsvg-convert emits
    precisely the subset it supports. Verified, not assumed: every file's
    IHDR reads SIZE x SIZE, 8-bit, colour type 6 (RGBA), compression 0,
    filter 0, interlace 0, and the assertions below re-check that on every
    regeneration rather than trusting rsvg to keep doing it.
    """
    png = from_png(name) if os.path.exists(os.path.join(SVG_DIR, name + ".png")) else subprocess.run(
        ["rsvg-convert", "-w", str(SIZE), "-h", str(SIZE),
         os.path.join(SVG_DIR, name + ".svg")],
        check=True, stdout=subprocess.PIPE).stdout
    if png[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit("%s: rsvg-convert did not produce a PNG" % name)
    w, h, depth, ctype, comp, filt, inter = struct.unpack(">IIBBBBB", png[16:29])
    if (w, h) != (SIZE, SIZE):
        raise SystemExit("%s rasterized to %dx%d, expected %dx%d" % (name, w, h, SIZE, SIZE))
    if (depth, ctype, comp, filt, inter) != (8, 6, 0, 0, 0):
        raise SystemExit(
            "%s: IHDR is depth %d colour-type %d interlace %d; drivers/png.c only "
            "decodes 8-bit RGBA non-interlaced, so this would fail at runtime"
            % (name, depth, ctype, inter))
    return png


def c_array(name, data):
    out = ["static const unsigned char icon_art_%s[%d] = {" % (name, len(data))]
    for i in range(0, len(data), 16):
        out.append("    " + ",".join("%d" % b for b in data[i:i + 16]) + ",")
    out.append("};")
    out.append("#define ICON_ART_%s_LEN %d" % (name.upper(), len(data)))
    return "\n".join(out)


_sizes = []
# 19.13.0: art only the Pi draws (Photos, Vancouver Vice: no APPS row on i386, no dock slot on x86-64). A build that
# defines ICON_ART_DOCK_ONLY (arch/x86_64/desk.c, whose image must end under 4 MiB) gets a 0 in their slots instead.
PI_ONLY = {40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64}


def build():
    parts = ["""/* GENERATED by tools/gen/gen_icon_art.py from the SVGs in art/icons -- do not edit.
   Authored icon artwork, rasterized on the host at %dx%d and stored as
   the PNG bytes rsvg-convert produced (8-bit RGBA, non-interlaced, exactly
   drivers/png.c's supported subset). The kernel png_decode()s one on an
   icon-cache miss, area-averages it to the physical size it is drawing at,
   composites it over the surface colour and frees the decoded buffer; see
   gui_render_icon_cached in kernel/kernel.c.
   Regenerate with: python3 tools/gen/gen_icon_art.py */
#ifndef ICON_ART_H
#define ICON_ART_H

#define ICON_ART_SIZE %d
""" % (SIZE, SIZE, SIZE)]

    for name in [ART[i] for i in sorted(ART)] + [VARIANT[i] for i in sorted(VARIANT)]:
        blob = rasterize(name)
        _sizes.append(blob)
        if name in {ART[i] for i in PI_ONLY}:
            parts.append("#ifndef ICON_ART_DOCK_ONLY")
            parts.append(c_array(name, blob))
            parts.append("#else")
            parts.append("#define icon_art_%s ((const unsigned char *)0)" % name)
            parts.append("#define ICON_ART_%s_LEN 0" % name.upper())
            parts.append("#endif")
        else:
            parts.append(c_array(name, blob))
        parts.append("")

    n = max(max(ART), max(VARIANT)) + 1
    parts.append("/* Icon index -> artwork, 0 where no authored art exists yet (that icon")
    parts.append("   keeps the runtime primitive path). Sized by the caller's GUI_APP_COUNT. */")
    parts.append("static const unsigned char *const ICON_ART[%d] = {" % n)
    for i in range(n):
        parts.append("    %s," % ("icon_art_" + ART[i] if i in ART else "0"))
    parts.append("};")
    parts.append("static const unsigned int ICON_ART_LEN[%d] = {" % n)
    for i in range(n):
        parts.append("    %s," % ("ICON_ART_%s_LEN" % ART[i].upper() if i in ART else "0"))
    parts.append("};")
    parts.append("")
    parts.append("/* The variant-1 artwork for the icons that have runtime state, 0 for")
    parts.append("   the rest. Indexed the same way, selected by gui_render_icon_cached's")
    parts.append("   own `variant` so the empty/full Trash distinction survives. */")
    parts.append("static const unsigned char *const ICON_ART_VARIANT[%d] = {" % n)
    for i in range(n):
        parts.append("    %s," % ("icon_art_" + VARIANT[i] if i in VARIANT else "0"))
    parts.append("};")
    parts.append("static const unsigned int ICON_ART_VARIANT_LEN[%d] = {" % n)
    for i in range(n):
        parts.append("    %s," % ("ICON_ART_%s_LEN" % VARIANT[i].upper() if i in VARIANT else "0"))
    parts.append("};")
    parts.append("#define ICON_ART_COUNT %d" % n)
    parts.append("")
    parts.append("#endif")
    parts.append("")
    return "\n".join(parts)


def main():
    text = build()
    if "--budget" in sys.argv:
        n = sum(len(rasterize(v)) for v in list(ART.values()) + list(VARIANT.values()))
        print("%d artworks, %d bytes of .rodata (%.0f KB); as decoded RGBA it would be %d"
              % (len(ART) + len(VARIANT), n, n / 1024.0, (len(ART) + len(VARIANT)) * SIZE * SIZE * 4))
        return 0
    if "--check" in sys.argv:
        have = open(OUT).read() if os.path.exists(OUT) else ""
        if have != text:
            print("FAIL: kernel/icon_art.h is stale, re-run tools/gen/gen_icon_art.py")
            return 1
        print("PASS: kernel/icon_art.h matches art/icons/*.svg")
        return 0
    open(OUT, "w").write(text)
    print("wrote %s (%d artworks, %d bytes of PNG)"
          % (OUT, len(ART) + len(VARIANT), sum(len(m) for m in _sizes)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

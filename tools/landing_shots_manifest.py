"""Which source files draw each landing tile, and a hash of them.

tools/landing-shots.py writes landing/shots/sources.json after it retakes a tile.
tools/checks/landing-shots-fresh-check.py fails when the hash of an app's sources no
longer matches, which means the app changed and its tile was not retaken.
"""
import hashlib, json, os

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
MANIFEST = os.path.join(ROOT, "landing", "shots", "sources.json")

# tile file stem -> the user program that draws it
PROGRAM = {
    "app-notes": "notes", "app-calendar": "calendar", "app-weather": "weather", "app-files": "burrow",
    "app-terminal": "terminal", "app-stocks": "stocks",
    "app-bookrank": "bookrank", "app-tonchi": "tonchi", "app-curbfind": "curbfind", "app-epiphany": "epiphany",
    "app-hamurapi": "hamurabi", "app-windgate": "windgate", "app-panes": "panes",
    "app-solitaire": "solitaire", "app-paddle": "paddle", "app-bricks": "bricks", "app-depths": "depths", "app-snake": "snake", "app-chess": "chess",
}
# Tiles drawn by the kernel itself, not one program: the hero is the menu bar, wallpaper and dock, with the Terminal and Weather open
# (their programs are added below SHARED).
KERNEL = {"desktop-apps": ["kernel/menu.c", "kernel/dock_draw.c", "kernel/dock_geom.c", "kernel/icons.c", "kernel/icon_art.h",
                      "kernel/gui_paint.c", "kernel/gui_prims.c", "kernel/gui_shapes.c", "kernel/wallmap.c", "kernel/clockicon.c",
                           "kernel/menubar.c", "kernel/boot_mark.h"]}
# Tiles of the Pi's desktop, from `arm64-webgl-check.py --shots DIR` and cropped by hand: tools/landing-shots.py boots the PC build and cannot retake them.
PI = {"app-blackcomb": ["tools/web/gl/knot.html", "user/webgl.c", "user/glsl.c"]}
KERNEL.update(PI)
# Headers a program includes that also change its picture (the sprite sheet and the rules and story the game shows).
EXTRA = {"app-chess": ["user/chess_core.h"], "app-hamurapi": ["user/hamurabi_sprites.h", "user/hamurabi_rules.h", "user/hamurabi_story.h"]}
# Shared drawing code every program links in. Changing it can change every tile.
SHARED = ["lib/text_ink.h", "user/libjt/mono.c", "user/libjt/aamono.h", "user/jtsys.h", "user/libjt/text.c", "user/libjt/text.h", "user/libjt/aafont.h",
          "user/libjt/stdio.c", "user/libjt/stdio.h", "user/libjt/string.c", "user/libjt/stdlib.c"]
KERNEL["desktop-apps"] += SHARED
# The shot script itself: a new crop, size or clock changes every tile.
SCRIPT = "tools/landing-shots.py"


def sources(tile):
    if tile in KERNEL: return KERNEL[tile]
    return [f"user/{PROGRAM[tile]}.c"] + EXTRA.get(tile, []) + SHARED


def source_hash(tile):
    h = hashlib.sha256()
    for rel in sources(tile) + [SCRIPT]:
        h.update(rel.encode() + b"\0")
        with open(os.path.join(ROOT, rel), "rb") as f:
            h.update(f.read())
    return h.hexdigest()[:16]


def load():
    try:
        with open(MANIFEST) as f:
            return json.load(f)
    except FileNotFoundError:
        return {}


def record(tile):
    m = load(); m[tile] = source_hash(tile)
    with open(MANIFEST, "w") as f:
        json.dump(dict(sorted(m.items())), f, indent=2); f.write("\n")

"""The x86-64 desktop as a 1024x768 screendump must show it: shared by x86_64-desk-check.py (multiboot) and
x86_64-uefi-check.py (OVMF). The geometry is worked out here from the Pi's own numbers, not read from the kernel.

desktop_faults(size, px) lists every way a screen (px: rows of RGB bytes) is not the desktop; [] when it is: the
wallpaper flat blue #3B6EA5, the menu bar's glass, rule and mark (26.20.0: no name beside it), the dock's tray, hairline and 12 distinct tiles,
the Console's frame, title and boot log, and no tribute line above the dock (15.9.2).
"""
W, H = 1024, 768
BLUE, GLASS, RULE = (0x3B, 0x6E, 0xA5), (157, 183, 210), (0xBD, 0xB8, 0xB0)
TRAY, HAIR, CREAM, LABEL = (0xEF, 0xEB, 0xE4), (0xD6, 0xD0, 0xC6), (0xF5, 0xF0, 0xEB), (0xF4, 0xF1, 0xEC)
sg, sc = (lambda v: v * H // 540), (lambda v: v * H // 600)   # arch/arm64/main.c: the 960x540 grid and the 800x600 design
MB = sg(26)
ICON = max(16, min(H * 7 // 100, (740 - 2 * 10 - 11 * 6) // 12))   # kernel/dock_geom.c gui_dock_icon at scale 1
DOCK_W = 12 * ICON + 11 * 6 + 2 * 10
DOCK_X0, DOCK_Y0 = (W - DOCK_W) // 2, H - ICON - 2 * 10 - 24
BAND_Y = DOCK_Y0 - 24 - 6                                             # gui_dock_band_top() less DOCK_BAND_LIFT
slot_cx = lambda k: DOCK_X0 + 10 + k * (ICON + 6) + ICON // 2
WIN_W, WIN_H, WIN_Y = sc(500), sc(350), sc(100)                       # arch/arm64/desk.c fb_desktop's Console
WIN_X = (W - WIN_W) // 2
CON_X, CON_Y, CON_CH = WIN_X + sc(8), WIN_Y + sc(32), sc(16)
CON_ROWS = (WIN_H - sc(46)) // CON_CH - 1
INPUT_Y = CON_Y + CON_ROWS * CON_CH                                   # the bottom row, under the log


def at(px, x, y): return tuple(px[(y * W + x) * 3:(y * W + x) * 3 + 3])
def dark(px, x0, y0, x1, y1): return sum(1 for y in range(y0, y1) for x in range(x0, x1) if max(at(px, x, y)) < 0x80)

def desktop_faults(size, px):
    """Every way this screen is not the desktop; [] when it is."""
    if size != (W, H): return ["the screen is %dx%d, not %dx%d" % (size + (W, H))]
    bad = []
    inside = lambda x, y, x0, y0, x1, y1: x0 <= x < x1 and y0 <= y < y1
    spots = [(x, y) for y in range(MB + 8, H - 4, 12) for x in range(6, W - 4, 12)
             if not inside(x, y, WIN_X - 12, WIN_Y - 12, WIN_X + WIN_W + 12, WIN_Y + WIN_H + 16)
             and not inside(x, y, DOCK_X0 - 24, BAND_Y - 20, DOCK_X0 + DOCK_W + 24, H)]
    off = [(x, y, at(px, x, y)) for x, y in spots if at(px, x, y) != BLUE]
    if off: bad.append("wallpaper: %d of %d samples are not #3B6EA5, first %s" % (len(off), len(spots), off[:3]))
    glass = [(x, y, at(px, x, y)) for y in (2, MB // 2, MB - 3) for x in range(300, W - 8, 37) if at(px, x, y) != GLASS]
    if glass: bad.append("menu bar: not half blue, half white glass %s at %s" % (GLASS, glass[:3]))
    rule = [x for x in range(0, W, 16) if at(px, x, MB - 1) != RULE]
    if rule: bad.append("menu bar: row %d is not the rule %s at x %s" % (MB - 1, RULE, rule[:4]))
    if at(px, W // 2, MB) == RULE: bad.append("menu bar: taller than %d rows" % MB)
    if dark(px, 8, 2, 40, MB - 2) < 20: bad.append("menu bar: no tree mark in ink at the left (%d dark pixels)" % dark(px, 8, 2, 40, MB - 2))
    if dark(px, 52, 4, 200, MB - 4): bad.append("menu bar: something is written beside the mark (%d dark pixels)" % dark(px, 52, 4, 200, MB - 4))
    if at(px, W // 2, DOCK_Y0 + 5) != TRAY: bad.append("dock: no tray colour in the pad above the tiles: %s" % (at(px, W // 2, DOCK_Y0 + 5),))
    if at(px, W // 2, DOCK_Y0) != HAIR: bad.append("dock: no hairline on the tray's top edge: %s" % (at(px, W // 2, DOCK_Y0),))
    cover = []
    for k in range(12):
        x0, y0 = DOCK_X0 + 10 + k * (ICON + 6), DOCK_Y0 + 10
        tile = [at(px, x, y) for y in range(y0 + 4, y0 + ICON - 4) for x in range(x0 + 4, x0 + ICON - 4)]
        cover.append(sum(1 for c in tile if c != TRAY) * 100 // len(tile))
    if min(cover) < 60: bad.append("dock: slots %s show the tray, not art (cover %% %s)" % ([k for k, c in enumerate(cover) if c < 60], cover))
    if len({at(px, slot_cx(k), DOCK_Y0 + 10 + ICON // 3) for k in range(12)}) < 6: bad.append("dock: the 12 tiles look alike")
    if at(px, WIN_X, WIN_Y) == CREAM: bad.append("Console: its top-left corner is square, not rounded onto the wallpaper")
    for name, (x, y), want in (("title band", (WIN_X + 100, WIN_Y + 6), CREAM), ("close dot", (WIN_X + 19, WIN_Y + 16), (0xFF, 0x5F, 0x57)),
                               ("minimize dot", (WIN_X + 41, WIN_Y + 16), (0xFF, 0xD6, 0x4A)), ("well", (W // 2, WIN_Y + WIN_H - 10), (255, 255, 255))):
        if at(px, x, y) != want: bad.append("Console: %s at %d,%d is %s, not %s" % (name, x, y, at(px, x, y), want))
    if dark(px, W // 2 - 30, WIN_Y + 4, W // 2 + 30, WIN_Y + 26) < 15: bad.append("Console: no title in ink in the title band")
    if dark(px, CON_X, CON_Y, WIN_X + WIN_W - 8, INPUT_Y) < 2000: bad.append("Console: no boot log in its well (%d dark pixels)" % dark(px, CON_X, CON_Y, WIN_X + WIN_W - 8, INPUT_Y))
    light = sum(1 for y in range(BAND_Y - 30, BAND_Y + 6) for x in range(W // 2 - 110, W // 2 + 110) if min(at(px, x, y)) > 0xC8)
    if light >= 40: bad.append("a light line above the dock (%d light pixels): 15.9.2 took the tribute out" % light)
    return bad

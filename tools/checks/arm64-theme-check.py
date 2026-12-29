#!/usr/bin/env python3
"""18.12.0, the first step of 20 (Themes): arch/arm64/theme.h, the table Settings' Theme picks from, and the menu bar that reads it.

A host harness (clang, ASan, UBSan) builds theme.h on its own:
1. Light is the bar as it always was, to the bit: for every wallpaper lane value (0 to 255) and every Glass setting (Clear 64 to
   Tinted 224), theme_bar_px equals 11.3.0's (wall * (256 - a) >> 8) + a, under the same ink (0x1C1C1E) and rule (0xBDB8B0).
2. Dark is readable everywhere: at every Glass setting, over white, black, mid grey and the pure primaries and secondaries, its
   ink is at least 4.5 to 1 against the bar (WCAG AA for the bar's 13 px text), using WCAG's relative luminance.
3. The index wraps both ways.
4. 18.14.0, the dock: Light's tray is DOCK_TRAY_COLOR and its hairline 0xD6D0C6; Dark's differs. The tray is drawn in gui_tray,
   crash.c blends the Pi's tiles against it, and the kept magnify tiles re-blend when it changes.
5. 18.13.0, the windows: Light's frame is the old one (band 0xF5F0EB, title 0x1C1C1E, hairline 0xD9D3CB, hint 0x75726E);
   every theme's title is at least 4.5 to 1 on its band, and Dark's grey status text too. gui_paint.c's frame draws the
   band, hairline and title from gui_band and the rest (only the content well stays cream) and settings.c sets them.
6. 18.15.0, the apps: Stocks' Light palette is its old page to the value, its Dark inks (text, muted, up, down) are at least
   4.5 to 1 on every surface (page, sidebar, selected row), it asks for the theme when it draws and when idle, and JT_SYS_THEME
   is 418 in jtsys.h and main.c.
And desk.c draws every piece of the bar in the theme's ink and rule: no fixed near-black ink and no MENUBAR_RULE left in the bar.
Mutants that must fail: the lane without its + 1 (Light shifts by one); Dark without its floor of 176 (unreadable over white at Clear).
Needs only clang. Usage: tools/checks/arm64-theme-check.py   (from anywhere)
"""
import os, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
THEME = open(os.path.join(ROOT, "arch", "arm64", "theme.h")).read()
DESK = open(os.path.join(ROOT, "arch", "arm64", "desk.c")).read()
HOST = r'''
#include <math.h>
#include <stdio.h>
#include "theme.h"
static const int glass[5] = { 64, 96, 128, 176, 224 };   /* settings.c: Clear, Light, Standard, Frosted, Tinted */
static double lin(unsigned c) { double v = c / 255.0; return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }
static double lum(unsigned rgb) { return 0.2126 * lin(rgb >> 16 & 255) + 0.7152 * lin(rgb >> 8 & 255) + 0.0722 * lin(rgb & 255); }
static double ratio(unsigned a, unsigned b) { double x = lum(a), y = lum(b); return x > y ? (x + 0.05) / (y + 0.05) : (y + 0.05) / (x + 0.05); }
int main(void) {
    if (THEMES < 2 || jt_themes[0].ink != 0x001C1C1Eu || jt_themes[0].rule != 0x00BDB8B0u || jt_themes[0].glass != 0x00FFFFFFu) return 10;
    for (int g = 0; g < 5; g++) for (unsigned v = 0; v < 256; v++) {
        unsigned a = (unsigned)glass[g], want = ((v * (256 - a)) >> 8) + a;
        unsigned w = v << 16 | (255 - v) << 8 | (v * 7 & 255), got = theme_bar_px(0, w, glass[g]);
        unsigned want_px = want << 16 | ((((255 - v) * (256 - a)) >> 8) + a) << 8 | ((((v * 7 & 255) * (256 - a)) >> 8) + a);
        if (got != want_px) { printf("light: glass %d, wall %06x: %06x, not %06x\n", glass[g], w, got, want_px); return 11; }
    }
    static const unsigned walls[] = { 0xFFFFFF, 0x000000, 0x808080, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0x00FFFF, 0xFF00FF, 0xE5E5E7 };
    double worst = 99;
    for (int t = 1; t < THEMES; t++) for (int g = 0; g < 5; g++) for (unsigned i = 0; i < sizeof walls / sizeof walls[0]; i++) {
        double r = ratio(jt_themes[t].ink, theme_bar_px(t, walls[i], glass[g]));
        if (r < worst) worst = r;
        if (r < 4.5) { printf("%s: glass %d over %06x: %.2f to 1\n", jt_themes[t].name, glass[g], walls[i], r); return 12; }
    }
    if (theme_clamp(-1) != THEMES - 1 || theme_clamp(THEMES) != 0) return 13;
    if (jt_themes[0].band != 0x00F5F0EBu || jt_themes[0].band_ink != 0x001C1C1Eu || jt_themes[0].band_rule != 0x00D9D3CBu || jt_themes[0].hint != 0x0075726Eu) return 14;
    if (jt_themes[0].tray != 0x00EFEBE4u || jt_themes[0].tray_rule != 0x00D6D0C6u) return 16;   /* 18.14.0: Light's dock is DOCK_TRAY_COLOR */
    for (int t = 1; t < THEMES; t++) if (jt_themes[t].tray == jt_themes[0].tray) return 17;
    for (int t = 0; t < THEMES; t++) {   /* 18.13.0: every window title readable on its band; Dark's grey status text too */
        double r = ratio(jt_themes[t].band_ink, jt_themes[t].band), h = ratio(jt_themes[t].hint, jt_themes[t].band);
        if (r < 4.5 || (t && h < 4.5)) { printf("%s: title %.2f, hint %.2f to 1 on the band\n", jt_themes[t].name, r, h); return 15; }
    }
    printf("PASS %.2f\n", worst);
    return 0;
}
'''

def run(theme):
    with tempfile.TemporaryDirectory() as t:
        open(os.path.join(t, "theme.h"), "w").write(theme)
        open(os.path.join(t, "h.c"), "w").write(HOST)
        b = subprocess.run(["clang", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                            "-I", t, os.path.join(t, "h.c"), "-o", os.path.join(t, "h"), "-lm"], capture_output=True, text=True)
        if b.returncode: return ("build: " + b.stderr[-600:], "")
        r = subprocess.run([os.path.join(t, "h")], capture_output=True, text=True, timeout=60)
        return (r.returncode, r.stdout.strip())

fails = []
code, out = run(THEME)
if code != 0: fails.append("theme.h on the host: %r %s" % (code, out))
bar = DESK[DESK.index("static void menubar_base(void)"):]
bar = bar[:bar.index("\n}\n")]
if "theme_bar_px(ui_theme" not in bar: fails.append("menubar_base does not mix the theme's glass")
if "MENUBAR_RULE" in DESK: fails.append("desk.c still draws MENUBAR_RULE, not the theme's rule")
if "fb_color(0x001C1C1E)" in DESK: fails.append("desk.c still draws bar text in a fixed 0x001C1C1E, not BAR_INK")
if "menu_mark_paint(sg(24), mb / 2, sg(20), BAR_INK)" not in DESK: fails.append("the bar's mark is not in the theme's ink")
PAINT = open(os.path.join(ROOT, "kernel", "gui_paint.c")).read()
frame = PAINT[PAINT.index("void gui_draw_traffic(int x, int y, int st){"):PAINT.index("void gui_draw_window_frame(int x, int y")]
if frame.count("0x00F5F0EB") != 0 or "window_rect(x + 8, y + 30, w - 16, h - 38, gui_well)" not in frame:   # 18.13.0; 20.0.3: the well is the theme's too
    fails.append("gui_paint.c's frame still draws the band or the well in a fixed cream, not gui_band and gui_well")
if "unsigned int gui_well = 0x00F5F0EB;" not in PAINT: fails.append("gui_paint.c's well is not cream before a theme is set (i386 keeps it)")
for want in ("gui_rounded_rect_on_wallpaper(x, y, w, h, gui_band, 18)", "gui_band_rule)", "gui_band_ink)"):
    if want not in frame: fails.append("gui_paint.c's frame lacks " + want)
SET = open(os.path.join(ROOT, "arch", "arm64", "settings.c")).read()
if "gui_band = jt_themes[ui_theme].band;" not in SET: fails.append("settings.c does not hand the theme's band to the frames")
if "gui_well = jt_themes[ui_theme].well;" not in SET: fails.append("settings.c does not hand the theme's well to the frames (20.0.3: a light line under every title in Dark)")
# 18.14.0: the dock. The tray and its hairlines are gui_tray's; the Pi's tiles blend against it and its kept tiles re-blend.
CRASH = open(os.path.join(ROOT, "arch", "arm64", "crash.c")).read()
tray = PAINT[PAINT.index("void gui_draw_dock_tray_at("):]; tray = tray[:tray.index("\n}\n")]
if "gui_rounded_rect_on_wallpaper(dock_x, y0, dock_w, dock_h, gui_tray, 18)" not in tray or tray.count("gui_tray_rule)") != 2: fails.append("the tray is not drawn in gui_tray")
if "DOCK_TRAY_COLOR" in CRASH: fails.append("crash.c still blends the Pi's dock tiles against the fixed DOCK_TRAY_COLOR")
if "mag_ttray[i] != gui_tray" not in CRASH: fails.append("the kept magnify tiles do not re-blend when the tray changes")
if "gui_tray = jt_themes[ui_theme].tray;" not in SET: fails.append("settings.c does not hand the theme's tray to the dock")
if "unsigned int gui_tray = DOCK_TRAY_COLOR" not in PAINT: fails.append("gui_tray does not start as DOCK_TRAY_COLOR")
# 18.15.0, the apps: an app asks for the theme (JT_SYS_THEME, jtsys.h's jt_dark) and paints from a Light and a Dark palette.
# Light must be the page as it was; in Dark every ink must be at least 4.5 to 1 on every surface it is drawn on.
import re
def wlum(c):
    f = lambda v: v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    return 0.2126 * f((c >> 16 & 255) / 255) + 0.7152 * f((c >> 8 & 255) / 255) + 0.0722 * f((c & 255) / 255)
def wratio(a, b): x, y = sorted((wlum(a), wlum(b))); return (y + 0.05) / (x + 0.05)
APPS = [("user/stocks_pi.c", {"BG": 0x00F5F0EB, "SIDEBG": 0x00F1ECE6, "RULE": 0x00E0D8CE, "SELBG": 0x00E2D9CC, "INK": 0x001C1C1E,
                              "MUTED": 0x00807468, "GREEN": 0x0041854B, "RED": 0x00B51616},
         ["INK", "MUTED", "GREEN", "RED"], ["BG", "SIDEBG", "SELBG"]),
        ("user/remindpi.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "DIM": 0x0075726E, "GREY": 0x00A39C92, "SEL": 0x00F1EBE3,   # 18.16.0
                             "FIELD": 0x00FFFFFF, "RULE": 0x00E4DED4},
         ["INK", "DIM"], ["BG", "SEL", "FIELD"]),
        ("user/mailpi.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "DIM": 0x00807468, "FADE": 0x00A39C92, "SEL": 0x00EDE6DC,   # 19.0.0
                           "RULE": 0x00E0D8CE, "SIDE": 0x00F1EDE6},
         ["INK", "DIM", "FADE"], ["BG", "SIDE", "SEL"]),
        ("user/notes.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "DIM": 0x00636368, "FADE": 0x006E6E73, "SEL": 0x00DCEBFD,   # 19.1.0; white and cool grey since 26.25.0
                          "SELOFF": 0x00EBEBF0, "BAND": 0x00F2F2F7, "RULE": 0x00DCDCE1, "ACCENT": 0x000062CC, "TICK": 0x00E09A00, "ED_CARET": 0x000062CC, "ED_HILITE": 0x00B4D5FE},
         ["INK", "DIM", "FADE", "ACCENT"], ["BG", "SEL", "SELOFF", "BAND"]),
        ("user/calendar.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "DIM": 0x0074747A, "HINT": 0x00636368, "TITLE": 0x000062CC,   # 19.2.0, 27.0.0
                             "SEL": 0x00EAF3FE, "RULE": 0x00E3E3E8, "PILL": 0x00EFEFF3, "EVENT": 0x00004C9E, "FIELD": 0x00FFFFFF, "PANEL": 0x00F7F7FA, "EV_BG": 0x00D6E8FC,
                             "CARD": 0x00F7F7FA, "FAINT": 0x00B4B4BC, "SUBS": 0x001B6644, "SUB_BG": 0x00D8F1E4},
         ["INK", "HINT", "TITLE", "EVENT"], ["BG", "PILL", "FIELD", "PANEL", "EV_BG", "CARD"]),
        ("user/music.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "HINT": 0x0075726E, "TINT": 0x00E6ECF5, "RULE": 0x00DFE3E9},   # 19.3.0
         ["INK", "HINT"], ["BG", "TINT"]),
        ("user/books.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "DIM": 0x0075726E, "FADE": 0x00A29A90, "SEL": 0x00EDE6DC, "MARK": 0x00DFE7F2},   # 19.4.0; MARK, Find's line, 30.33.0
         ["INK", "DIM", "FADE"], ["BG", "SEL", "MARK"]),
        ("user/photos.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "DIM": 0x0075726E, "PALE": 0x00ECE6DE},   # 19.5.0
         ["INK", "DIM"], ["BG", "PALE"]),
        ("user/finder.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "DIM": 0x00636368, "FADE": 0x0074747A, "SEL": 0x00DCEBFD,   # 19.6.0, 26.25.0
                           "SELOFF": 0x00E9E9EE, "SIDE": 0x00F5F5F8, "RULE": 0x00DCDCE1},
         ["INK", "DIM", "FADE"], ["BG", "SIDE", "SEL", "SELOFF"]),
        ("user/quotes.c", {"BG": 0x00FAF8F6, "OPT": 0x00F1EDE7, "RIGHT": 0x00CFE8D2, "MISS": 0x00F0D0CC, "INK": 0x001C1C1E,   # 19.7.0
                           "HINT": 0x0075726E},
         ["INK", "HINT"], ["BG", "OPT", "RIGHT", "MISS"]),
        ("user/movies.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "DIM": 0x0075726E, "RULE": 0x00E0D8CE, "SELROW": 0x00F5F0EB},   # 19.8.0
         ["INK", "DIM"], ["BG", "SELROW"]),
        ("user/keyrate.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "DONE": 0x00884B16, "HINT": 0x0075726E, "WRONG": 0x00B51616,   # 19.9.0
                            "LIT": 0x000062CC, "KEYBG": 0x00E8E5E0},
         ["INK", "DONE", "HINT", "WRONG", "LIT"], ["BG", "KEYBG"]),
        # 30.41.0: our own apps, on the Pi
        ("user/curbfind.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "HINT": 0x0075726E, "ROWBG": 0x00F1EDE7, "SELBG": 0x00E2D8CC, "BAREMPTY": 0x00E8E6E1, "BARFULL": 0x002F7B4F},
         ["INK", "HINT"], ["BG", "ROWBG", "SELBG"]),
        ("user/tonchi.c", {"BG": 0x00FAF8F6, "OPT": 0x00F1EDE7, "SEL": 0x00E2D8CC, "RIGHT": 0x00CFE8D2, "MISS": 0x00F0D0CC, "INK": 0x001C1C1E, "HINT": 0x0075726E},
         ["INK", "HINT"], ["BG", "OPT", "SEL", "RIGHT", "MISS"]),
        ("user/hikko.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "HINT": 0x0075726E, "ROWBG": 0x00F1EDE7, "SELBG": 0x00E2D8CC},
         ["INK", "HINT"], ["BG", "ROWBG", "SELBG"]),
        ("user/bookrank.c", {"BG": 0x00FAF8F6, "ROW": 0x00F1EDE7, "SEL": 0x00E2D8CC, "INK": 0x001C1C1E, "HINT": 0x0075726E, "BARFULL": 0x002F7B4F, "BAREMPTY": 0x00E8E6E1},
         ["INK", "HINT"], ["BG", "ROW", "SEL"]),
        ("user/fieldbook.c", {"BG": 0x00FAF8F6, "ROW": 0x00F1EDE7, "SELBG": 0x00E2D8CC, "INK": 0x001C1C1E, "HINT": 0x0075726E},
         ["INK", "HINT"], ["BG", "ROW", "SELBG"]),
        ("user/portfolio.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "HINT": 0x0075726E, "HEAD": 0x00807468, "PLAIN": 0x00403439, "LINK": 0x00234A78, "SELBG": 0x00EDE6DC},
         ["INK", "HINT", "HEAD", "PLAIN", "LINK"], ["BG", "SELBG"]),
        ("user/contacts.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "HINT": 0x0075726E, "DIM": 0x00807468, "SEL": 0x00EDE6DC, "WHITE": 0x00FFFFFF},
         ["INK", "HINT", "DIM"], ["BG", "SEL", "WHITE"]),
        ("user/windgate.c", {"BG": 0x00F4F7FB, "INK": 0x00232338, "MUTED": 0x005C6B7D, "PANEL": 0x00DBE6F7, "GUIDE": 0x00E8EEF9, "GUIDE_LN": 0x00C4D3EE},
         ["INK", "MUTED"], ["BG", "PANEL"]),
        ("user/epiphany.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "MUTED": 0x00807468, "GREEN": 0x0041854B, "RED": 0x00B51616, "RULE": 0x00E0D8CE, "SELBG": 0x00E2D9CC},
         ["INK", "MUTED", "GREEN", "RED"], ["BG", "SELBG"]),
        ("user/eponym.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "HINT": 0x0075726E, "FIELD": 0x00FFFFFF, "RULE": 0x00E0D8CE, "LINK": 0x000062CC},   # 30.42.0
         ["INK", "HINT", "LINK"], ["BG", "FIELD"]),
        ("user/pan.c", {"BG": 0x00FAF8F6, "INK": 0x001C1C1E, "HINT": 0x0075726E, "FIELD": 0x00FFFFFF, "RULE": 0x00E0D8CE},   # 30.43.0
         ["INK", "HINT"], ["BG", "FIELD"]),
        ("user/costanza.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x006A6763, "FIELD": 0x00F5F3F0, "RULE": 0x00E0D8CE, "LINK": 0x001F5DB4, "PICK": 0x00DCE9FB},   # 30.48.0
         ["INK", "HINT", "LINK"], ["BG", "FIELD", "PICK"]),
        ("user/sighting.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x006A6763, "FIELD": 0x00F5F3F0, "RULE": 0x00E0D8CE, "LINK": 0x00A34700, "PICK": 0x00FDEBD9, "LOST": 0x00B3261E, "FOUND": 0x00146C43},   # 30.49.0
         ["INK", "HINT", "LINK", "LOST", "FOUND"], ["BG", "FIELD", "PICK"]),
        ("user/talli.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x005F6368, "FIELD": 0x00F2F4F7, "RULE": 0x00D5DBE3, "LINK": 0x00235F9C, "PICK": 0x00DDEBF8},   # 30.50.0
         ["INK", "HINT", "LINK"], ["BG", "FIELD", "PICK"]),
        ("user/comfrey.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x005F6368, "FIELD": 0x00F2F4F7, "RULE": 0x00D5DBE3, "LINK": 0x00235F9C, "PICK": 0x00DDEBF8, "RED": 0x00B51616},   # 30.51.0
         ["INK", "HINT", "LINK", "RED"], ["BG", "FIELD", "PICK"]),
        ("user/doorstock.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x005F6368, "FIELD": 0x00F2F4F7, "RULE": 0x00D5DBE3, "LINK": 0x00235F9C, "PICK": 0x00DDEBF8, "RED": 0x00B51616},   # 30.52.0
         ["INK", "HINT", "LINK", "RED"], ["BG", "FIELD", "PICK"]),
        ("user/flamingo.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x005F6368, "RULE": 0x00D5DBE3, "LINK": 0x00235F9C, "PICK": 0x00DDEBF8, "SEA": 0x00CFE3F6, "LAND": 0x00D9E8C8},   # 30.54.0
         ["INK", "HINT", "LINK"], ["BG", "PICK"]),
        ("user/atlin.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x005F6368, "RULE": 0x00D5DBE3, "LINK": 0x00235F9C, "PICK": 0x00DDEBF8, "GOOD": 0x00146C43},   # 30.55.0
         ["INK", "HINT", "LINK", "GOOD"], ["BG", "PICK"]),
        ("user/temida.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x005F6368, "LINK": 0x00235F9C},   # 30.56.0
         ["INK", "HINT", "LINK"], ["BG"]),
        ("user/trippy.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x005F6368, "LINK": 0x00235F9C, "PICK": 0x00DDEBF8},   # 30.57.0
         ["INK", "HINT", "LINK"], ["BG", "PICK"]),
        ("user/cartons.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x006A6763, "FIELD": 0x00F5F3F0, "RULE": 0x00E0D8CE, "LINK": 0x008A5320, "PICK": 0x00F7E9D7},   # 30.47.0
         ["INK", "HINT", "LINK"], ["BG", "FIELD", "PICK"]),
        ("user/bugle.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x006A6763, "FIELD": 0x00F5F3F0, "RULE": 0x00E0D8CE, "LINK": 0x000058B8, "PICK": 0x00DCE9FB, "LEFTC": 0x000064D0, "MIDC": 0x008A8782, "RIGHTC": 0x00C62828},   # 30.46.0
         ["INK", "HINT", "LINK"], ["BG", "FIELD", "PICK"]),
        ("user/elah.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x006A6763, "FIELD": 0x00F5F3F0, "RULE": 0x00E0D8CE, "LINK": 0x000058B8, "PICK": 0x00DCE9FB},   # 30.45.0
         ["INK", "HINT", "LINK"], ["BG", "FIELD", "PICK"]),
        ("user/plain.c", {"BG": 0x00FFFFFF, "INK": 0x001C1C1E, "HINT": 0x006A6763, "BAR": 0x00F5F3F0, "RULE": 0x00E0D8CE, "PICK": 0x00CFE3FC, "WORDC": 0x00A8174B, "STR": 0x008A4600, "NUMC": 0x000058B8, "NOTE_": 0x002F6B2F},   # 30.44.0
         ["INK", "HINT", "WORDC", "STR", "NUMC", "NOTE_"], ["BG", "BAR"]),
        # 19.11.0: the games. Depths is already dark (its maze and HUD); Hamurapi is painted art and stays as drawn.
        # 26.21.3: Snake joined Paddle and Bricks: a night-teal board in the navy arena
        ("user/snake.c", {"BAND": 0x000E1C44, "FIELD": 0x00103040, "SQA": 0x00143A4C, "SQB": 0x00113444, "CARD": 0x000A1536, "TEXTW": 0x00F2F6FF,
                          "BANDDIM": 0x00A9B9E2, "SUBINK": 0x00B6C4E6}, ["TEXTW", "BANDDIM", "SUBINK"], ["BAND", "CARD"]),
        # 26.21.4: Mines joined the arcade look: raised blue tiles in a dark well in the navy arena
        ("user/mines.c", {"BAND": 0x000E1C44, "PANEL": 0x000A1536, "HIDDEN": 0x002A64D0, "HIDHI": 0x004A86EC, "HIDLO": 0x001E4CA8, "SHOWN": 0x0013224A,
                          "TEXTW": 0x00F2F6FF, "BANDDIM": 0x00A9B9E2, "SUBINK": 0x00B6C4E6}, ["TEXTW", "BANDDIM", "SUBINK"], ["BAND", "PANEL"]),
        ("user/toroid.c", {"BG": 0x000E1C44, "BOARD": 0x000A1536, "INK": 0x00F2F6FF, "CELL": 0x0034D399, "HINT": 0x00A9B9E2}, ["INK", "HINT"], ["BG", "BOARD"]),   # 26.21.8: the arcade look
        # 26.21.1: Paddle is a blue table under a navy scoreboard now (Joshua: "give it some color"), so its Light is new, not
        # the old cream page; the players and the ball are fixed colours outside this table. Text reads on the band and the card.
        ("user/paddle.c", {"BAND": 0x000E1C44, "COURT": 0x001D62D6, "COURTHI": 0x002A74EA, "COURTLO": 0x00174FBE, "RAIL": 0x0062A0F5, "LINE": 0x005C93EC, "EDGE": 0x008DB6F7,
                           "GLOW": 0x0071A0EE, "TRAILC": 0x009BBDF6, "CARD": 0x000C2257, "TEXTW": 0x00F2F6FF, "BANDDIM": 0x00A9B9E2,
                           "SUBINK": 0x00B6C4E6}, ["TEXTW", "BANDDIM", "SUBINK"], ["BAND", "CARD"]),
        # 26.21.2: Bricks joined Paddle: a night field in a navy arena, its own Light too
        ("user/bricks.c", {"BAND": 0x000E1C44, "FIELDHI": 0x001C3478, "FIELDLO": 0x000F1E4C, "RAIL": 0x004F82E0, "GLOW": 0x004A64A8, "TRAILC": 0x006F86C4,
                           "CARD": 0x000A1536, "TEXTW": 0x00F2F6FF, "BANDDIM": 0x00A9B9E2, "SUBINK": 0x00B6C4E6},
         ["TEXTW", "BANDDIM", "SUBINK"], ["BAND", "CARD"]),
        # 26.21.5: Solitaire joined the arcade look: green felt, light cards in both themes
        ("user/solitaire.c", {"TABLE": 0x000E5240, "PANEL": 0x000A3D30, "SLOTC": 0x002A6E5A, "FACE": 0x00FFFFFF, "EDGE": 0x00C8CEDA, "INK": 0x001C1C1E,
                              "RED": 0x00C0362C, "TEXTW": 0x00F2F6FF, "HINT": 0x00B4D6C8}, ["INK", "RED"], ["FACE"]),
        # 26.21.6: Chess joined the arcade look: a blue board in a dark well in the navy arena
        ("user/chess.c", {"BAND": 0x000E1C44, "PANEL": 0x000A1536, "TEXTW": 0x00F2F6FF, "BANDDIM": 0x00A9B9E2, "SUBINK": 0x00B6C4E6},
         ["TEXTW", "BANDDIM", "SUBINK"], ["BAND", "PANEL"])]
worst_app = 99.0
for path, light, inks, grounds in APPS:
    src = open(os.path.join(ROOT, path)).read()
    pal = {m.group(1): (int(m.group(2), 16), int(m.group(3), 16)) for m in re.finditer(r"#define (\w+)\s+\(dark \? (0x[0-9A-Fa-f]+)u : (0x[0-9A-Fa-f]+)u\)", src)}
    if set(pal) != set(light): fails.append("%s: its palette is %s, not %s" % (path, sorted(pal), sorted(light))); continue
    for k, v in light.items():
        if pal[k][1] != v: fails.append("%s: Light's %s is %06X, not the old %06X" % (path, k, pal[k][1], v))
    for i in inks:
        for g in grounds:
            r = wratio(pal[i][0], pal[g][0]); worst_app = min(worst_app, r)
            if r < 4.5: fails.append("%s: Dark's %s on %s is %.2f to 1" % (path, i, g, r))
    if "dark = jt_dark();" not in src or "jt_dark() != dark)" not in src: fails.append("%s does not ask for the theme when it draws and when it is idle" % path)
# 19.12.0: Spotlight's, the Launchpad's and Mission Control's card read the theme's panel colours: Light is the old cream card,
# Dark's text reads on it, and keys.c paints no fixed card colour any more.
import re as _re
ents = {m.group(1): [int(x, 16) for x in _re.findall(r"0x([0-9A-Fa-f]{8})u", m.group(2))]
        for m in _re.finditer(r'\{ "(\w+)",(.*?)\}', THEME, _re.S)}
darkflag = {m.group(1): int(m.group(2)) for m in _re.finditer(r'\{ "(\w+)",.*?, (\d) \}', THEME, _re.S)}
PF = ["panel", "panel_ink", "panel_hint", "panel_rule", "panel_chip", "panel_grey", "well", "field", "link",
      "side", "side_rule", "side_sel", "card_rule", "track", "button", "pick"]
if sorted(ents) != ["Contrast", "Dark", "Graphite", "Light", "Midnight"] or any(len(v) != 25 for v in ents.values()):
    fails.append("theme.h's entries are not Light, Dark, Midnight, Graphite and Contrast with the panel colours")
elif darkflag != {"Light": 0, "Dark": 1, "Midnight": 1, "Graphite": 0, "Contrast": 0}:
    fails.append("theme.h's dark flags are %r: apps would paint the wrong palette" % darkflag)
else:
    # 30.22.0: the dot under an open app's tile (gui_draw_dock_dot_at) is seen on every theme's dock. It was one dark grey: 1.2 to 1 on Dark's
    GEOM = open(os.path.join(ROOT, "kernel/dock_geom.h")).read(); on_light, on_dark = (int(re.search(r"#define %s\s+(0x[0-9A-Fa-f]+)" % d, GEOM).group(1), 16) for d in ("DOCK_DOT_COLOR", "DOCK_DOT_LIGHT"))
    if "(gui_tray >> 8 & 0xFF) < 0x80 ? DOCK_DOT_LIGHT : DOCK_DOT_COLOR" not in PAINT: fails.append("gui_paint.c's dock dot does not follow the tray")
    for name, v in ents.items():
        r = wratio(on_dark if (v[7] >> 8 & 0xFF) < 0x80 else on_light, v[7])
        if r < 4.5: fails.append("%s: the open app's dot on the dock is %.2f to 1" % (name, r))
    lp = dict(zip(PF, ents["Light"][9:]))
    if lp != {"panel": 0x00FAF8F4, "panel_ink": 0x001C1C1E, "panel_hint": 0x0075726E, "panel_rule": 0x00DDD8CE, "panel_chip": 0x00E6E1D9, "panel_grey": 0x00A8A39C, "well": 0x00F5F0EB, "field": 0x00FFFFFF, "link": 0x000062CC,
              "side": 0x00F0EAE1, "side_rule": 0x00DDD5C8, "side_sel": 0x00E2D9C9, "card_rule": 0x00E8E2D8, "track": 0x00C7C0B4, "button": 0x00EDE6DC, "pick": 0x00F3E2D8}:
        fails.append("Light's panel is not the old Spotlight and Launchpad card")
    for name in ("Dark", "Midnight", "Graphite", "Contrast"):   # 19.13.0: every theme but Light, which is the old page
      dp = dict(zip(PF, ents[name][9:])); dp["tray"] = ents[name][7]   # tray: the Calculator's operator keys and Brick's court
      for i, g in (("panel_ink", "panel"), ("panel_hint", "panel"), ("panel_ink", "panel_chip"), ("panel_ink", "well"), ("panel_hint", "well"),
                   ("panel_ink", "field"), ("panel_hint", "field"), ("link", "field"), ("panel_ink", "tray"),
                   ("panel_ink", "side"), ("panel_ink", "side_sel"), ("panel_ink", "button"), ("panel_ink", "pick"), ("panel_hint", "side")):
        r = wratio(dp[i], dp[g]); worst_app = min(worst_app, r)
        if r < 4.5: fails.append("%s's %s on %s is %.2f to 1" % (name, i, g, r))
KEYS = open(os.path.join(ROOT, "arch", "arm64", "keys.c")).read()
if _re.search(r"0x00(faf8f4|FAF8F4|E6E1D9|DDD8CE|A8A39C)", KEYS) or KEYS.count("PANEL") < 12:
    fails.append("arch/arm64/keys.c still paints a fixed card colour (Spotlight, the Launchpad or Mission Control)")
for ui in ("clock_ui.h", "brick_ui.h"):   # the Clock and Brick: the well, the court, the ink and the hints are the theme's
    src = open(os.path.join(ROOT, "arch", "arm64", ui)).read()
    if _re.search(r"0x00(faf8f4|FAF8F4|1C1C1E|1c1c1e|75726E|EFEBE4)", src): fails.append("arch/arm64/%s still paints a fixed page colour" % ui)
CALC = _re.search(r"void calc_paint\(void\) \{.*?\n\}", open(os.path.join(ROOT, "arch", "arm64", "pointer.c")).read(), _re.S)
if not CALC or _re.search(r"0x00(DDD8CE|FFFFFF|EFEBE4|1C1C1E|75726E|0062cc|0062CC)", CALC.group(0).replace("eq ? 0x00FFFFFF", "")):
    fails.append("pointer.c's calc_paint still paints a fixed colour (the Calculator)")
for ui in ("settings_ui.h", "lang_ui.h", "bt_ui.h", "users_ui.h", "wifi_ui.h", "login_ui.h", "browser_ui.h"):   # Settings and its pages: a card, a rule, a page or a text colour is the theme's
    src = open(os.path.join(ROOT, "arch", "arm64", ui)).read()
    if _re.search(r"0x00(faf8f4|E8E2D8|F0EAE1|DDD5C8|E2D9C9|EFEBE4|C7C0B4|EDE6DC|F3E2D8|1C1C1E|75726E)|0x00FFFFFF, (10|7)\)", src):
        fails.append("arch/arm64/%s still paints a fixed colour (Settings)" % ui)
if "else if (clock_live) clock_paint();" not in open(os.path.join(ROOT, "arch", "arm64", "desk.c")).read():
    fails.append("desk.c does not repaint the Clock when Auto turns")
# 2026-12-19: the Terminal and the Console too. White with the old ink in the light themes, the theme's well and ink in the dark.
KMAIN = open(os.path.join(ROOT, "arch", "arm64", "kmain.h")).read()
if "#define CON_BG (CON_DARK ? WELL : 0x00ffffffu)" not in KMAIN or "#define CON_FG (CON_DARK ? PANEL_INK : 0x00202020u)" not in KMAIN or re.search(r"#define CON_[BF]G", open(os.path.join(ROOT, "arch", "arm64", "console.c")).read()):
    fails.append("the Terminal does not follow the theme (kmain.h CON_BG, CON_FG)")
# 19.1.0: the phone keyboard under a dark Notes is dark too: Light is the old keyboard, Dark's letters read on its keys.
OSK = open(os.path.join(ROOT, "user", "libjt", "osk.c")).read()
opal = {m.group(1): (int(m.group(2), 16), int(m.group(3), 16)) for m in re.finditer(r"#define (\w+)\s+\(dark \? (0x[0-9A-Fa-f]+)u : (0x[0-9A-Fa-f]+)u\)", OSK)}
if {k: v[1] for k, v in opal.items()} != {"PANEL": 0x00E9E4DD, "TILE": 0x00FAF8F6, "INK": 0x001C1C1E}:
    fails.append("user/libjt/osk.c: its palette is not PANEL, TILE and INK with the old Light keyboard")
else:
    r = wratio(opal["INK"][0], opal["TILE"][0]); worst_app = min(worst_app, r)
    if r < 4.5: fails.append("user/libjt/osk.c: Dark's INK on TILE is %.2f to 1" % r)
if "jt_osk_draw_dark(&win, dark)" not in open(os.path.join(ROOT, "user", "notes.c")).read():
    fails.append("user/notes.c does not draw the keyboard in the theme (jt_osk_draw_dark)")
JTSYS = open(os.path.join(ROOT, "user", "jtsys.h")).read(); MAIN = open(os.path.join(ROOT, "arch", "arm64", "main.c")).read()
if "#define JT_SYS_THEME 418" not in JTSYS or "#define JT_SYS_THEME 418" not in MAIN or "else if (n == JT_SYS_THEME) { int settings_dark(void); r = settings_dark(); }" not in MAIN \
        or "int settings_dark(void) { return jt_themes[theme_clamp(ui_theme)].dark; }" not in SET:
    fails.append("JT_SYS_THEME is not 418 in both jtsys.h and main.c, answered with the theme's dark flag (settings_dark)")
for name, a, b, want in [("the lane without its + 1", "(g + 1) * al", "g * al", 11),
                         ("Dark without its floor", "0x00000000u, 176,", "0x00000000u, 0,", 12)]:
    if a not in THEME: fails.append("the mutant %s no longer applies" % name); continue
    got = run(THEME.replace(a, b, 1))[0]
    if got != want: fails.append("the copy %s gave %r, not %d" % (name, got, want))
SUI = open(os.path.join(ROOT, "arch", "arm64", "settings_ui.h")).read()
APW = open(os.path.join(ROOT, "arch", "arm64", "appwin.c")).read()
WIN = open(os.path.join(ROOT, "arch", "arm64", "windows.c")).read()
if "app_kill(" in SUI or "main_over();" not in SUI or "over_app = app_front; over_calc = calc_front; app_front = calc_front = 0;" not in WIN \
        or "if (main_other()) { struct app *me = ap; settings_close();" not in APW \
        or "if (main_other()) { app_front = 0; app_paint_behind(); main_draw(); cur_show(); return; }" not in APW or "if (!af) app_paint_behind();" not in DESK:
    fails.append("19.14.0: Settings must keep the apps running behind it (no app_kill in settings_ui.h, app_front 0 while it is open), "
                 "a dock tile or Cmd+Tab must close it first, an app ending behind it must repaint it, and a theme change must repaint the apps")
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: theme.h: Light is the old bar and window frame to the bit at every Glass; Dark's ink is at least %s to 1 over any wallpaper at any Glass; "
      "every title reads on its band; the index wraps; desk.c's bar, gui_paint.c's frames and the dock read the theme (two mutants fail); "
      "Stocks', Reminders', Mail's, Notes', Calendar's, Music's, Books', Photos', Files', Coda's, Movies' and Keyrate's Light pages, and Snake's, Mines', Toroid's, Paddle's, Bricks', Solitaire's and Chess's (and the phone keyboard, and Spotlight's, the Launchpad's and Mission Control's card, the Clock, Brick, the Calculator, Settings, the login card and the Browser, in every named theme: Midnight, Graphite and Contrast too) are the old ones and their Dark inks are at least %.2f to 1" % (out.split()[-1], worst_app))

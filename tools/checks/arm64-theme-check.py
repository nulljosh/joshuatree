#!/usr/bin/env python3
"""18.12.0, the first step of 20 (Themes): arch/arm64/theme.h, the table Settings' Theme picks from, and the menu bar that reads it.

A host harness (clang, ASan, UBSan) builds theme.h on its own:
1. Light is the bar as it always was, to the bit: for every wallpaper lane value (0 to 255) and every Glass setting (Clear 64 to
   Tinted 224), theme_bar_px equals 11.3.0's (wall * (256 - a) >> 8) + a, under the same ink (0x1C1C1E) and rule (0xBDB8B0).
2. Dark is readable everywhere: at every Glass setting, over white, black, mid grey and the pure primaries and secondaries, its
   ink is at least 4.5 to 1 against the bar (WCAG AA for the bar's 13 px text), using WCAG's relative luminance.
3. The index wraps both ways (Settings' Left on Light is Dark).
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
for name, a, b, want in [("the lane without its + 1", "(g + 1) * al", "g * al", 11),
                         ("Dark without its floor", "0x00000000u, 176 }", "0x00000000u, 0 }", 12)]:
    if a not in THEME: fails.append("the mutant %s no longer applies" % name); continue
    got = run(THEME.replace(a, b, 1))[0]
    if got != want: fails.append("the copy %s gave %r, not %d" % (name, got, want))
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: theme.h: Light is the old bar to the bit at every Glass; Dark's ink is at least %s to 1 over any wallpaper at any Glass; "
      "the index wraps; desk.c's bar reads the theme's glass, ink and rule (two mutants fail)" % out.split()[-1])

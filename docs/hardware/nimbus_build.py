# SPDX-License-Identifier: CC-BY-NC-SA-4.0
# Copyright (c) 2026 Joshua Trommel. Hardware design, see docs/hardware/LICENSE-NOTICE.md
# The landing's build film: sheet 5 (taken apart) as white lines on the wallpaper blue, each part tagged with how far it moves
# to sit in place. Line widths and the caption are the page's, so they read at any size. The landing draws the lines, slides the parts together, then wipes to the render (#build in landing/index.html).
#   python3 docs/hardware/nimbus_build.py          (nimbus_pack.py runs it after writing the sheets)
import os, re

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, "..", "..")
# nimbus_pack.py's "apart" view, back to front: each part sits (0.5, -0.28) x dy x 0.93 from where it belongs
PARTS = (("back_cover", 150), ("bay_plate", 110), ("board", 60), ("ports", 60), ("driver", 10), ("module", 0), ("front_shell", -80), ("glass", -130))
COLOUR = {"#1C1C1E": "#24486F", "#E9EBEE": "#4E7FB5", "#D6D7DB": "#5F8DC0"}


def build(sheet):
    parts = [p for p in re.findall(r'<path [^>]*fill-rule="evenodd"/>', sheet)]
    assert len(parts) == len(PARTS), "sheet 5 has %d parts, expected %d" % (len(parts), len(PARTS))
    body = ""
    for i, (p, (name, dy)) in enumerate(zip(parts, PARTS)):
        fill = re.search(r'fill="(#[0-9A-F]{6})"', p).group(1)
        d = re.search(r' d="[^"]*"', p).group(0)
        body += '<path class="p" data-part="%s" style="--i:%d;--dx:%.2fpx;--dy:%.2fpx"%s pathLength="1" fill="%s" stroke="#fff" stroke-linejoin="round" fill-rule="evenodd"/>' % (
            name, i, -0.465 * dy, 0.2604 * dy, d, COLOUR[fill])
    # cropped to the render's 16:10, so one picture can wipe into the other
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="8 8 404 252.5" aria-hidden="true"><rect x="8" y="8" width="404" height="252.5" fill="#3B6EA5"/>'
            + '<g class="g">' + body + "</g></svg>\n")


if __name__ == "__main__":
    sheet = open(os.path.join(HERE, "nimbus", "pack", "sheets", "sheet5.svg")).read()
    out = os.path.join(ROOT, "landing", "nimbus-build.svg"); open(out, "w").write(build(sheet)); print("wrote", out)

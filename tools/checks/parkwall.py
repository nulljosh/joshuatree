"""The Pi's default wallpaper worked out per screen pixel exactly as wall.c's wall_span draws it, for the checks that read
bare wallpaper on a Pi image. park(x, y, w, h) is the (r, g, b) at x, y of a w x h screen.
13.27.0: the park, 256 colours, a byte a pixel, no scanline. 15.1.0: Dunes (arch/arm64/dunes_wall.h), HD: 1920 x 1080 in
full colour from one JPEG. The pixels come from the kernel's own decoder, drivers/jpeg.c, built here with host clang
(tools/jpeg-host/wall.c makes wall.c's exact call), so they are the kernel's pixels, not PIL's."""
import os, re, subprocess, tempfile

_root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
_src = open(os.path.join(_root, "arch/arm64/dunes_wall.h")).read()
PW, PH = (int(re.search(r"#define DUNES_%s (\d+)" % k, _src).group(1)) for k in "WH")
_tmp = tempfile.mkdtemp(prefix="jt-parkwall-")
_exe = os.path.join(_tmp, "dunes")
subprocess.run(["clang", "-O2", "-I", os.path.join(_root, "tools/jpeg-host"), "-I", os.path.join(_root, "drivers"), "-o", _exe,
                os.path.join(_root, "tools/jpeg-host/wall.c"), os.path.join(_root, "drivers/jpeg.c")], check=True)
_raw = subprocess.run([_exe], check=True, stdout=subprocess.PIPE).stdout
assert len(_raw) == PW * PH * 4, "dunes: the host decode is %d bytes, want %d" % (len(_raw), PW * PH * 4)

def park(x, y, w, h):
    step = (PW << 16) // w; px = (x * step) >> 16; py = y * PH // h
    i = (py * PW + px) * 4
    return (_raw[i + 2], _raw[i + 1], _raw[i])   # 0RGB words, little-endian: B, G, R, 0

#!/usr/bin/env python3
"""26.26.0: WebP pictures. Builds drivers/webp.c for this machine under ASan and UBSan and holds it to libwebp (Pillow's):
noise, gradients, flat art and cut-outs, saved lossy at seven qualities and lossless at four efforts, with alpha and
without, at awkward sizes, must come out byte for byte the same. Shrunk 2 to 5 times
as it comes (28.1.0), it must be the whole picture shrunk after. Then 4,000 damaged copies: any answer, no bad read.
Needs Pillow with WebP."""
import io, random, shutil, subprocess, sys, tempfile
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter
root = Path(__file__).resolve().parents[2]; tmp = Path(tempfile.mkdtemp(prefix="jt-webp-"))
(tmp / "t.c").write_text(r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "webp.h"
static unsigned shrunk;
int main(int c, char **v) {   /* for each file: its size and its pixels, or a line that says it was refused */
    for (int i = 1; i < c; i++) {
        FILE *f = fopen(v[i], "rb"); fseek(f, 0, 2); long n = ftell(f); rewind(f); unsigned char *d = malloc((size_t)n + !n), *px; if (fread(d, 1, (size_t)n, f) != (size_t)n) return 2; fclose(f);
        unsigned w, h; int r = webp_decode(d, (unsigned)n, &px, &w, &h);
        for (unsigned by = 2; by < 6 && !r; by++) {   /* 28.1.0: shrunk as it comes, the same as the whole one shrunk after; or whole, when it has alpha or is lossless */
            unsigned char *s; unsigned sw, sh; if (w < by || h < by || webp_decode_by(d, (unsigned)n, by, &s, &sw, &sh)) { if (w >= by && h >= by) return 3; continue; }
            if (sw == w && sh == h) { if (memcmp(s, px, (size_t)w * h * 4)) return 3; free(s); continue; }
            if (sw != w / by || sh != h / by) return 3;
            for (unsigned y = 0; y < sh; y++) for (unsigned x = 0; x < sw; x++) for (int k = 0; k < 4; k++) {
                unsigned t = 0; for (unsigned j = 0; j < by; j++) for (unsigned i2 = 0; i2 < by; i2++) t += px[((size_t)(y * by + j) * w + x * by + i2) * 4 + (unsigned)k];
                if (s[((size_t)y * sw + x) * 4 + (unsigned)k] != t / (by * by)) return 3;
            }
            free(s); shrunk++;
        }
        free(d);
        if (r) { printf("- %d\n", r); continue; }
        printf("%u %u\n", w, h); fwrite(px, 4, (size_t)w * h, stdout); free(px);
    }
    fprintf(stderr, "shrunk %u\n", shrunk); return 0;
}''')
r = subprocess.run(["cc", "-g", "-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined", "-Wall", "-Wextra", "-I" + str(root / "tools/png-host"), "-I" + str(root / "drivers"), "-o", str(tmp / "t"), str(tmp / "t.c"), str(root / "drivers/webp.c")], capture_output=True, text=True)
if r.returncode: print(r.stderr[-2500:]); print("FAIL: webp.c did not build"); sys.exit(1)

def run(files):
    r = subprocess.run([str(tmp / "t"), *map(str, files)], capture_output=True, timeout=600)
    if r.returncode: print(r.stderr.decode(errors="replace")[:1800]); print("FAIL: the decoder fell over, or shrinks to other pixels"); sys.exit(1)
    if len(files) > 99 and b"shrunk 0\n" in r.stderr: print("FAIL: nothing was shrunk as it came"); sys.exit(1)
    out, o = [], r.stdout
    for _ in files:
        line, o = o.split(b"\n", 1); p = line.split()
        if p[0] == b"-": out.append(None); continue
        w, h = int(p[0]), int(p[1]); out.append((w, h, o[:w * h * 4])); o = o[w * h * 4:]
    return out

rnd = random.Random(7)
def picture(kind, w, h):
    if kind == "noise": return Image.frombytes("RGB", (w, h), rnd.randbytes(w * h * 3)).filter(ImageFilter.GaussianBlur(1.2))
    if kind == "ramp": return Image.merge("RGB", [Image.linear_gradient("L").resize((w, h)), Image.radial_gradient("L").resize((w, h)), Image.linear_gradient("L").rotate(90).resize((w, h))])
    im = Image.new("RGBA" if kind == "cut" else "RGB", (w, h), (0, 0, 0, 0) if kind == "cut" else (244, 244, 247)); d = ImageDraw.Draw(im)
    for _ in range(9):
        x, y, s = rnd.randrange(w), rnd.randrange(h), rnd.randrange(4, 60); d.ellipse((x - s, y - s, x + s, y + s), fill=tuple(rnd.choice((0, 64, 98, 204, 255)) for _ in range(3)) + ((rnd.choice((90, 180, 255)),) if kind == "cut" else ()))
    return im.filter(ImageFilter.GaussianBlur(.6)) if kind == "cut" else im
cases = []
for kind in ("noise", "ramp", "flat", "cut"):
    for w, h in ((64, 64), (97, 61), (1, 1), (17, 130), (320, 211)):
        im = picture(kind, w, h)
        for opts in [dict(quality=q, method=m) for q, m in ((3, 4), (20, 6), (45, 0), (70, 4), (85, 6), (95, 2), (100, 4))] + [dict(lossless=True, quality=q, method=m) for q, m in ((0, 0), (50, 3), (75, 4), (100, 6))]:
            b = io.BytesIO(); im.save(b, "WEBP", **opts); p = tmp / f"{len(cases)}.webp"; p.write_bytes(b.getvalue()); cases.append((p, kind, w, h, opts))
bad = 0
for (p, kind, w, h, opts), got in zip(cases, run([c[0] for c in cases])):
    want = Image.open(p); alpha = want.mode == "RGBA"; want = want.convert("RGBA").tobytes()
    if got is None or got[:2] != (w, h) or got[2] != want:
        bad += 1
        if bad < 9: print("FAIL: %s %dx%d %s%s: %s" % (kind, w, h, opts, " with alpha" if alpha else "", "refused" if got is None else "%d bytes differ, the first at %d" % (sum(a != b for a, b in zip(got[2], want)), next((i for i, (a, b) in enumerate(zip(got[2], want)) if a != b), -1))))
if bad: print("FAIL: %d of %d pictures are not libwebp's" % (bad, len(cases))); sys.exit(1)
print("  ok: %d pictures, byte for byte libwebp's" % len(cases))
small = [c[0].read_bytes() for c in cases if c[2] * c[3] < 9000 and c[2] > 1]; files = []
for i in range(4000):
    d = bytearray(rnd.choice(small))
    for _ in range(rnd.randrange(1, 9)): d[rnd.randrange(12 if rnd.random() < .9 else 0, len(d))] = rnd.randrange(256)
    if rnd.random() < .3: d = d[:rnd.randrange(len(d) + 1)]
    p = tmp / f"bad{i}.webp"; p.write_bytes(d); files.append(p)
n = sum(x is not None for i in range(0, 4000, 500) for x in run(files[i:i + 500]))
shutil.rmtree(tmp)
print("PASS: WebP pictures, lossy, lossless and with alpha, decode byte for byte as libwebp does (%d of them), and 4000 damaged ones (%d still a picture) read nothing out of bounds" % (len(cases), n))

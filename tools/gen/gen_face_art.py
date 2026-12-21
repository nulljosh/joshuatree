#!/usr/bin/env python3
"""Samantha's face as JPEGs the ARM64 kernel decodes at run time: arch/arm64/face_art.h.

30.1.0: the 736 px portrait (landing/face/hd.jpg), large enough to fill the chat view's window, and her open mouth as a patch
over it: talk-24.jpg's mouth, lined up with the portrait and feathered into it, so the patch's own edges are the portrait's.
The chat view (arch/arm64/console.c) blends the patch in by how loud her voice is at that moment, so her mouth opens with
what she says. The kernel's own jpeg_decode reads both. Run from the repo root:  python3 tools/gen/gen_face_art.py
Uses Pillow and numpy.
"""
import io, os
import numpy as np
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
N, MX, MY, MW, MH = 736, 288, 384, 192, 144   # the portrait's side; the mouth patch in it


def load(name): return np.asarray(Image.open(os.path.join(ROOT, "landing/face", name)).convert("RGB").resize((N, N), Image.LANCZOS)).astype(float)


def main():
    hd, idle, talk = load("hd.jpg"), load("idle-0.jpg"), load("talk-24.jpg")
    cut = lambda im, dx, dy: im[MY + dy:MY + dy + MH, MX + dx:MX + dx + MW]
    flat = lambda a: (a.mean(2) - a.mean()) / a.std()
    want = flat(cut(hd, 0, 0))   # the closed mouths of both, lined up: the frames are the same portrait, framed a little lower
    dx, dy = max(((x, y) for y in range(-48, 49) for x in range(-40, 41)), key=lambda d: (want * flat(cut(idle, *d))).mean())
    yy, xx = np.mgrid[0:MH, 0:MW]
    r = np.hypot((xx - MW / 2) / (MW / 2), (yy - MH / 2) / (MH / 2))
    f = np.clip((1 - r) / .4, 0, 1)[..., None]; f = f * f * (3 - 2 * f)
    here, mouth = cut(hd, 0, 0), cut(talk, dx, dy)
    mouth = mouth + (here - cut(idle, dx, dy)).mean((0, 1))   # the frames are a shade greyer than the portrait
    art = [("idle", hd, 84), ("talk", here * (1 - f) + mouth * f, 90)]
    out = ["/* Samantha's face, %d x %d, and her open mouth as a patch over it: JPEGs written by tools/gen/gen_face_art.py from landing/face. Do not edit. */" % (N, N),
           "#ifndef FACE_ART_H", "#define FACE_ART_H", "#define FACE_PX %d" % N,
           "#define FACE_MX %d" % MX, "#define FACE_MY %d" % MY, "#define FACE_MW %d" % MW, "#define FACE_MH %d" % MH]
    sizes = []
    for name, im, q in art:
        buf = io.BytesIO(); Image.fromarray(np.clip(im, 0, 255).astype(np.uint8)).save(buf, "JPEG", quality=q, subsampling=0); jpg = buf.getvalue(); sizes.append("%s %d bytes" % (name, len(jpg)))
        out.append("#define FACE_%s_LEN %d" % (name.upper(), len(jpg)))
        out.append("static const unsigned char face_%s_jpg[FACE_%s_LEN] = {" % (name, name.upper()))
        for i in range(0, len(jpg), 16): out.append("    " + ", ".join("0x%02x" % b for b in jpg[i:i + 16]) + ",")
        out.append("};")
    out.append("#endif")
    open(os.path.join(ROOT, "arch/arm64/face_art.h"), "w").write("\n".join(out) + "\n")
    print("face_art.h: mouth moved by %d, %d;" % (dx, dy), ", ".join(sizes))
    if os.environ.get("FACE_LOOK"):
        both = np.concatenate([hd, hd.copy()], 1); both[MY:MY + MH, N + MX:N + MX + MW] = art[1][1]; Image.fromarray(np.clip(both, 0, 255).astype(np.uint8)).save(os.environ["FACE_LOOK"])


if __name__ == "__main__":
    main()

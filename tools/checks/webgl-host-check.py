#!/usr/bin/env python3
"""26.23.0: Blackcomb's WebGL (user/glsl.c compiles the shaders, user/webgl.c draws) against Chrome, on the host.

  1. tools/web/glsl-host.c: shader expressions, functions, loops, structs and arrays each give the right number.
  2. tools/web/gl/scene.html, a three.js scene with soft shadows, fog, a texture, a point light and filmic colour, is drawn at
     1200 x 750 and held to scene.webp, Chrome's own picture of it: 99% of pixels within 4 of 255 in every channel.
  Chrome's picture was taken headless with its software renderer. Discriminating: drop the shadow pass or the sRGB step in
  user/webgl.c, or make glsl.c's pow wrong, and the share falls under the gate. Skips (exit 0) when cc or PIL is missing.
"""
import gzip, os, shutil, subprocess, sys
from pathlib import Path
root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "tools/checks"))
try:
    from PIL import Image, ImageChops
    from scratch import scratch_dir
    import qjs_host
except ImportError:
    print("SKIP: PIL is not installed"); sys.exit(0)
if not shutil.which("cc"): print("SKIP: cc not installed"); sys.exit(0)
tmp, pages = Path(scratch_dir("webglhost")), root / "tools/web/gl"
def build(out, *src):
    r = subprocess.run(["cc", "-O2", "-w", "-I" + str(root / "user"), *src, "-lm", "-lpthread", "-o", str(out)], capture_output=True, text=True)
    if r.returncode: print(r.stderr[-2000:]); print("FAIL: %s did not build" % out.name); sys.exit(1)
try: objs = qjs_host.objects(tmp)
except RuntimeError as e: print(e); print("FAIL: the page runner did not build on the host"); sys.exit(1)
build(tmp / "glsl", str(root / "tools/web/glsl-host.c"), str(tmp / "glsl.o"))
r = subprocess.run([str(tmp / "glsl")], capture_output=True, text=True, timeout=120)
if r.returncode or "FAIL" in r.stdout: print(r.stdout[-2000:]); print("FAIL: a shader gives the wrong number"); sys.exit(1)
build(tmp / "host", str(root / "tools/web/jsdom-host.c"), *objs)
(tmp / "three.min.js").write_bytes(gzip.decompress((pages / "three.min.js.gz").read_bytes())); shutil.copy(pages / "scene.html", tmp / "scene.html")
r = subprocess.run([str(tmp / "host"), str(tmp / "scene.html")], capture_output=True, text=True, timeout=300, env=dict(os.environ, JT_CANVAS=str(tmp)))
pic = tmp / "canvas1.pam"
if not pic.exists(): print((r.stdout[-300:] + r.stderr)[-1500:]); print("FAIL: scene.html drew nothing"); sys.exit(1)
raw = pic.read_bytes(); head, px = raw.split(b"ENDHDR\n", 1); d = dict(l.split()[:2] for l in head.decode().splitlines() if l.startswith(("WIDTH", "HEIGHT")))
ours = Image.frombytes("RGBA", (int(d["WIDTH"]), int(d["HEIGHT"])), px).convert("RGB"); want = Image.open(pages / "scene.webp").convert("RGB")
if ours.size != want.size: print("FAIL: drew %r, Chrome %r" % (ours.size, want.size)); sys.exit(1)
a, b, c = ImageChops.difference(ours, want).split(); h = ImageChops.lighter(ImageChops.lighter(a, b), c).histogram(); n = sum(h)
near, far = sum(h[:5]) / n, sum(h[17:]) / n
if near < 0.99: ours.save(tmp / "ours.png"); print("FAIL: only %.2f%% of the three.js scene is within 4 of Chrome's, %.2f%% is over 16 off (%s)" % (100 * near, 100 * far, tmp / "ours.png")); sys.exit(1)
print("PASS: every shader test gives the right number, and the three.js scene is Chrome's: %.2f%% of pixels within 4 of 255, %.2f%% over 16 off" % (100 * near, 100 * far))

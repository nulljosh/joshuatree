#!/usr/bin/env python3
"""The Pi's kernel8.img must stay small enough for a Pi's `update` to fetch (13.27.3).

browser.c reads a reply into at most RAW_MAX (6 MiB since 15.2.2, headers and all), so the release job refuses to publish a kernel8.img
of 8323072 bytes or more (6225920 until 30.30.1, when Pis had run 30.19.2's 12 MiB fetch; 4128768 until 15.2.2) and the Pi's `update` has nothing to install. 13.27.0's painted icons and wallpaper took it to
4.33 MB and no PR check noticed: only the release job went red, after the merge. This builds the real image and fails
over the same limit, read from .github/workflows/release.yml so the two cannot drift. 26.3.0: it builds the image as
release.yml does, with plankc in it (PLANKC_APP=, tools/plankapp.sh --plankc). Without that, 26.1.0's QuickJS put the
released image at 6.6 MB while this check, building without plankc's 370 KB, still passed: two releases had no kernel.
The fix packs the apps (tools/gen/appz.py), 5.2 MB; the limit stays, as Pis in the field fetch with 6 MiB. In CI it
fails without Plank (PLANK=); locally it says the image was built without plankc. It also counts one JTZ1 header per
app in UAPPS (and plankc's) in the image; that they unpack and run is arm64-m3c-check.py's job.

Discriminating: store park_wall.h's pixels raw again (park_px, 518 KB) and the image is 4.39 MB, over the limit.
It also proves the stored pictures unpack: park_wall.h and splash_mark.h each carry an Adler-32 of the unpacked bytes;
dunes_wall.h (15.1.0, HD) carries one of its JPEG, which the kernel's own decoder (built on the host by parkwall.py) turns into 1920 x 1080.
Usage: python3 tools/checks/arm64-image-size-check.py"""
import os, re, subprocess, sys, zlib

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ARCH = os.path.join(ROOT, "arch", "arm64")
wf = open(os.path.join(ROOT, ".github", "workflows", "release.yml")).read()
m = re.search(r'if \[ "\$size" -ge (\d+) \]', wf)
if not m: sys.exit("FAIL: release.yml no longer names the kernel8.img size limit")
LIMIT = int(m.group(1))

bad = []
for hdr, name, total, sumdef in (("park_wall.h", "park_z", 960 * 540, "PARK_Z_SUM"), ("splash_mark.h", "splash_mark_z", 400 * 400, "SPLASH_MARK_Z_SUM")):
    src = open(os.path.join(ARCH, hdr)).read()
    if name + "[" not in src: bad.append(f"{hdr}: no {name}, the picture is stored raw"); continue
    body = src[src.index(name + "["):]
    z = bytes(int(t) for t in re.findall(r"\d+", body[body.index("{"):body.index("}")]))
    try: raw = zlib.decompress(z, -15)
    except zlib.error as e: bad.append(f"{hdr}: {name} does not inflate ({e})"); continue
    want = int(re.search(r"#define %s 0x([0-9A-Fa-f]{8})u" % sumdef, src).group(1), 16)
    if len(raw) != total: bad.append(f"{hdr}: {name} unpacks to {len(raw)} bytes, want {total}")
    elif zlib.adler32(raw) != want: bad.append(f"{hdr}: {name} unpacks to bytes whose Adler-32 is not {sumdef}")
    else: print(f"  ok: {hdr}: {len(z)} bytes stored, {total} unpacked, checksum matches")

# 15.1.0: Dunes is one JPEG, decoded by drivers/jpeg.c: its checksum, and the host build of that decoder gives 1920 x 1080.
src = open(os.path.join(ARCH, "dunes_wall.h")).read()
jpg = bytes(int(t) for t in re.search(r"dunes_jpg\[\d+\] = \{([^}]*)\}", src, re.S).group(1).split(",") if t.strip())
if zlib.adler32(jpg) != int(re.search(r"#define DUNES_JPG_SUM 0x([0-9A-Fa-f]{8})u", src).group(1), 16): bad.append("dunes_wall.h: the JPEG's Adler-32 is not DUNES_JPG_SUM")
else:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import parkwall   # raises if drivers/jpeg.c cannot decode it at 1920 x 1080
    print(f"  ok: dunes_wall.h: a {len(jpg)} byte JPEG, checksum matches, the kernel's decoder gives {parkwall.PW} x {parkwall.PH}")

import tempfile
extra, how = [], "without plankc (no PLANK=), so smaller than a release"
if os.environ.get("PLANK"):
    app = os.path.join(tempfile.mkdtemp(prefix="jt-imgsize-"), "PLANKC.APP")
    r = subprocess.run([os.path.join(ROOT, "tools", "plankapp.sh"), "--plankc", os.path.join(ROOT, "user", "plankc", "plankc.pk"), app], capture_output=True, text=True, timeout=900)
    if r.returncode: sys.exit("FAIL: plankc did not build for the image:\n" + (r.stdout + r.stderr)[-2000:])
    extra, how = ["PLANKC_APP=" + app], "with plankc, as release.yml builds it"
elif os.environ.get("CI"): sys.exit("FAIL: no Plank (PLANK=), so the image cannot be built as release.yml builds it")
subprocess.run(["make", "-s", "-C", ARCH, "clean"], capture_output=True)
r = subprocess.run(["make", "-s", "-C", ARCH, "kernel8.img", *extra], capture_output=True, text=True)
if r.returncode: sys.exit("FAIL: kernel8.img did not build:\n" + r.stderr[-2000:])
size = os.path.getsize(os.path.join(ARCH, "kernel8.img"))
apps = re.search(r"^UAPPS = (.*)$", open(os.path.join(ARCH, "Makefile")).read(), re.M).group(1).split()
packed = open(os.path.join(ARCH, "kernel8.img"), "rb").read().count(b"JTZ1")
want = len(apps) + (1 if extra else 0)
if packed < want: bad.append(f"kernel8.img holds {packed} packed apps (JTZ1), want {want}: an app went in raw")
else: print(f"  ok: all {want} built-in apps are packed in the image")
subprocess.run(["make", "-s", "-C", ARCH, "clean"], capture_output=True)
# 30.19.2: the Pi itself takes up to 12 MiB (update.c IMG_CAP), so a later release can raise release.yml's limit once Pis run it
upd = open(os.path.join(ARCH, "update.c")).read()
cap = re.search(r"#define IMG_CAP \((\d+)u << 20\)", upd)
if not cap or int(cap.group(1)) < 12 or upd.count("kmalloc(IMG_CAP)"): bad.append("update.c must fetch and commit into IMG_CAP, at least 12 MiB, falling back to IMG_MIN")
elif (int(cap.group(1)) - 4 << 20) < LIMIT: bad.append("release.yml's limit must stay two 2 MiB steps under update.c's IMG_CAP, so a Pi with a busy heap still fetches it (30.30.1)")
else: print(f"  ok: a Pi's update takes up to {cap.group(1)} MiB (update.c IMG_CAP), two steps of a busy heap over release.yml's {LIMIT}")
if size >= LIMIT: bad.append(f"kernel8.img is {size} bytes, over the {LIMIT} a Pi's update can fetch (release.yml, browser.c RAW_MAX)")
else: print(f"  ok: kernel8.img ({how}) is {size} bytes, {LIMIT - size} under the {LIMIT} a Pi's update can fetch")
if bad:
    for b in bad: print("FAIL:", b)
    sys.exit(1)
print("PASS: the Pi image fits a Pi's update, and its stored pictures unpack to what they claim")

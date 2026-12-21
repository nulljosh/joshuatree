#!/usr/bin/env python3
"""The landing's Vancouver Vice loop (30.17.1): the Pi's desktop boots headless in QEMU (tools/gen/book-shots.py), the game
opens in its own window and plays itself (b), stepped a frame at a time by tools/film/vice_story.py's Pi, so it is smooth
however slow the machine. Then the game's own picture is cut out of the desk and written as landing/vice.mp4 and vice.webp.

  python3 tools/film/vice_loop.py            (needs clang, ld.lld, qemu-system-aarch64, ffmpeg, Pillow; about ten minutes)
  python3 tools/film/vice_loop.py RAW.mp4    only the cut, from a raw film made before"""
import importlib.util, io, os, subprocess, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
FRAMES = 600          # 20 s of play, after the title
START, SECS = 2.5, 12   # from the Genius Bar card into the chase, a stretch of the landing loop
CROP = "1040:734:864:90"   # the game's window on the desk: w:h:x:y, the size of the other app tiles


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, os.path.join(ROOT, path)); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m); return m


def film(raw):
    sys.path.insert(0, os.path.join(ROOT, "tools", "film"))
    vs, book = load("vice_story", "tools/film/vice_story.py"), load("book_shots", "tools/gen/book-shots.py")
    def scene(d):
        d.W, d.H = book.W, book.H; d.click = lambda *a: None   # no green dot: at full size the game runs out of app memory (ROADMAP, Next)
        b = vs.Pi(d, tempfile.mkdtemp(prefix="jt-vice-loop-"), raw)
        try:
            for _ in range(75): b.step(vs.SLOW)
            b.key("ret"); b.key("b")
            for _ in range(FRAMES): b.step(vs.SLOW)
        finally: b.close()
    book.main(tempfile.mkdtemp(prefix="jt-vice-log-"), scene, mem=2048)


def cut(raw):
    out, vf = os.path.join(ROOT, "landing", "vice"), "crop=%s" % CROP
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-ss", str(START), "-t", str(SECS), "-i", raw, "-an", "-vf", vf, "-c:v", "libx264", "-preset", "slow", "-crf", "30",
                    "-pix_fmt", "yuv420p", "-movflags", "+faststart", out + ".mp4"], check=True)
    png = subprocess.run(["ffmpeg", "-v", "error", "-ss", str(START), "-i", raw, "-frames:v", "1", "-vf", vf, "-f", "image2pipe", "-c:v", "png", "-"], stdout=subprocess.PIPE, check=True).stdout
    from PIL import Image; Image.open(io.BytesIO(png)).convert("RGB").save(out + ".webp", quality=84, method=6)   # as build.py's loops: this ffmpeg has no webp encoder
    print("vice loop: %.1f MB -> %s.mp4" % (os.path.getsize(out + ".mp4") / 1e6, out))


if __name__ == "__main__":
    if len(sys.argv) > 1: cut(sys.argv[1])
    else:
        raw = tempfile.mktemp(suffix=".mp4", prefix="jt-vice-raw-"); film(raw); cut(raw)

#!/usr/bin/env python3
"""Films the trailer's opening (40, talk first): F5 held, a few words, and the app is there, with no network card in the machine.

Nothing is staged but the microphone: QEMU has none, so the heartest kernel hears JT/HEARD.PCM on the card. That file is
rewritten in place before each hold (tools/film/voice/*.m4a). Her hearing model (the file `llm get` fetches) turns it into
words on the machine, and the kernel opens or closes the app itself. An emulator is far slower than a Pi, so the thinking is
cut: each command comes out as NAME-hold.mp4 (F5 down, she listens) and NAME.mp4 (from the frame before the screen changes).
Half a gigabyte of model: run by .github/workflows/landing-shots.yml ([voice]), never on the family iMac.
Usage: tools/film/voice.py OUTDIR SAMANTHA.LLM HEARING.STT   (needs what book-shots.py needs, ffmpeg and mkfs.fat)"""
import importlib.util, mmap, os, re, shutil, struct, subprocess, sys, tempfile, time

from PIL import Image, ImageChops

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
spec = importlib.util.spec_from_file_location("book_shots", os.path.join(ROOT, "tools/gen/book-shots.py"))
book = importlib.util.module_from_spec(spec); spec.loader.exec_module(book)
OUT, MODEL, HEARING = map(os.path.abspath, sys.argv[1:4])
W, H = book.W, book.H
# (recording, the word the words heard must hold). "close this" is last: it needs a window in front.
SAY = (("open-notes", "note"), ("open-music", "music"), ("open-chess", "chess"), ("open-calendar", "calendar"),
       ("open-depths", "dep"), ("open-snake", "snake"), ("close-this", "close"))
LEN = 16000 * 2 * 5 // 2                  # two and a half seconds of 16 kHz mono
MARK = (b"joshua-tree-heard-pcm " * LEN)[:LEN]
card_at = {}


def prep(card):   # as tools/film/offline.py's, with HEARD.PCM a placeholder whose place in the image is then found
    part, n = 2048, (os.path.getsize(HEARING) >> 9) + (512 << 11); mbr = bytearray(512)
    struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\xfe\xff\xff", 0x0C, b"\xfe\xff\xff", part, n); mbr[510:] = b"\x55\xaa"
    with open(card, "wb") as f: f.write(mbr); f.truncate((part + n) * 512)
    d = tempfile.mkdtemp(prefix="jt-voice-"); img = ["-i", "%s@@%d" % (card, part * 512)]
    open(d + "/note", "w").write("skip the first-boot account setup\n")
    open(d + "/pcm", "wb").write(MARK)
    for c in (["mkfs.fat", "-F", "32", "-s", "64", "--offset", str(part), card, str(n // 2)], ["mmd", *img, "::JT"], ["mcopy", *img, d + "/note", "::NOSETUP.TXT"],
              ["mcopy", *img, d + "/pcm", "::JT/HEARD.PCM"], ["mcopy", *img, HEARING, "::JT/HEARING.STT"]):   # no chat model: a misheard word must not keep her thinking
        subprocess.run(c, check=True, stdout=subprocess.DEVNULL, env=dict(os.environ, MTOOLS_SKIP_CHECK="1"))
    with open(card, "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        at = m.find(MARK)
        if at < 0: raise SystemExit("voice: HEARD.PCM is not in one piece on the card")
    card_at.update(path=card, at=at); shutil.rmtree(d)


def hear(name):   # the next hold hears this (NAME, or NAME.3, NAME.4: the same words in another voice)
    pcm = subprocess.run(["ffmpeg", "-v", "error", "-i", "%s/tools/film/voice/%s.m4a" % (ROOT, name), "-ac", "1", "-ar", "16000", "-f", "s16le", "-"], capture_output=True, check=True).stdout
    with open(card_at["path"], "r+b") as f: f.seek(card_at["at"]); f.write(pcm[:LEN].ljust(LEN, b"\0"))


def film(d):
    tmp = tempfile.mkdtemp(prefix="jt-voice-film-"); count = [0]
    def grab():
        p = "%s/%05d.ppm" % (tmp, count[0]); count[0] += 1; d.cmd("screendump", filename=p); return p, time.time()
    def body(p): return Image.open(p).crop((0, 40, W, H))        # under the menu bar: its clock and its microphone mark
    def moved(a, b):                                             # how much of the screen is different, 0 to 1
        d_ = ImageChops.difference(body(a), body(b)).convert("L").point(lambda v: 255 if v > 24 else 0)
        return d_.histogram()[255] / (W * (H - 40))
    def f5(down): d.cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": "f5"}}}])
    def clip(path, frames):   # [(file, seconds)]
        with open(tmp + "/list", "w") as f:
            for p, s in frames: f.write("file '%s'\nduration %.4f\n" % (p, s))
            f.write("file '%s'\n" % frames[-1][0])
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", tmp + "/list", "-vf", "fps=30", "-an", "-c:v", "libx264", "-preset", "medium", "-crf", "12", "-pix_fmt", "yuv444p", path], check=True)
    def timed(shots): return [(p, min(.25, max(1 / 30, (shots[i + 1][1] if i + 1 < len(shots) else t + .25) - t))) for i, (p, t) in enumerate(shots)]
    def say(name, word, camera, take):
        hear(take); n = len(d.uart()); before = grab(); hold = [before]
        for _ in range(5):
            f5(True)
            if d.wait_for("voice: listening", 4, n): break
            f5(False); time.sleep(3)
        else:
            print("voice: F5 did not start her listening\n" + d.uart()[-800:], flush=True); return False
        end = time.time() + 1.4
        while time.time() < end: hold.append(grab())
        f5(False)
        end = time.time() + 600
        while not re.search(r"you: ", d.uart()[n:]):
            if time.time() > end: raise SystemExit("voice: she heard nothing\n" + d.uart()[n:][-2500:])
            time.sleep(.02)
        after = []; end = time.time() + (6 if camera else 4)
        while time.time() < end: after.append(grab())
        heard = re.search(r"you: (.*)", d.uart()[n:]).group(1).strip()
        first = next((i for i, (p, _) in enumerate(after) if moved(before[0], p) > .02), None)
        ok = word in heard.lower() and first is not None
        print("voice: %s heard %r, screen %s" % (name, heard, "changed" if first is not None else "did not change"), flush=True)
        print(d.uart()[n:].strip()[-600:], flush=True)
        if camera and ok:
            rest = after[first:]
            clip("%s/%s-hold.mp4" % (OUT, name), timed(hold))
            clip("%s/%s.mp4" % (OUT, name), [(before[0], .25)] + timed(rest) + [(rest[-1][0], 1.0)])
            Image.open(rest[-1][0]).save("%s/%s.png" % (OUT, name))
        return ok
    os.makedirs(OUT, exist_ok=True)
    d.point(W - 1, H - 1); time.sleep(1)
    say("open-notes", "note", False, "open-notes"); d.keys("esc", wait=.4); d.close(); time.sleep(1)     # off camera: the first turn reads her model from the card
    good = []
    for name, word in SAY:
        if name == "close-this" and not good: break
        for take in [t for t in (name, name + ".3", name + ".4") if os.path.exists("%s/tools/film/voice/%s.m4a" % (ROOT, t))]:
            if name == "close-this": d.keys("meta_l", "spc", wait=.8); d.text("notes"); time.sleep(.5); d.keys("ret", wait=3)
            d.point(W - 1, H - 1); time.sleep(.6)
            ok = say(name, word, True, take)
            time.sleep(1); d.keys("esc", wait=.4); d.close(); time.sleep(.6)
            if ok: good.append(name); break
    print("voice: %d of %d filmed: %s" % (len(good), len(SAY), " ".join(good)), flush=True); shutil.rmtree(tmp)
    if "KERNEL CRASH" in d.uart(): raise SystemExit("voice: the kernel crashed")
    if len(good) < 3: raise SystemExit("voice: fewer than three commands worked")


if __name__ == "__main__":
    book.main(tempfile.mkdtemp(prefix="jt-voice-log-"), film, prep, None, 2048, "hear-kernel8.elf")

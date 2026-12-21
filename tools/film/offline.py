#!/usr/bin/env python3
"""Films the trailer's shot of 30: Samantha hears a question and answers it, with no network card in the machine.

Nothing is staged but the microphone: QEMU has none, so the heartest kernel hears a recording (tools/film/ask.m4a, "What is the
capital of France?") when Space is held. Her real models, the files `llm get` fetches, do the rest. An emulator is far
slower than a Pi, so a picture is kept each time the window changes, as shoot.py does for typing. She is asked once off camera
first: that reads the models from the card.
Half a gigabyte of model: run by .github/workflows/landing-shots.yml, never on the family iMac.
Usage: tools/film/offline.py OUTDIR SAMANTHA.LLM HEARING.STT   (needs what book-shots.py needs, ffmpeg and mkfs.fat)"""
import importlib.util, os, re, shutil, struct, subprocess, sys, tempfile, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
spec = importlib.util.spec_from_file_location("book_shots", os.path.join(ROOT, "tools/gen/book-shots.py"))
book = importlib.util.module_from_spec(spec); spec.loader.exec_module(book)
OUT, MODEL, HEARING = map(os.path.abspath, sys.argv[1:4])
W, H = book.W, book.H
ASK = (("what is 17*24", "408"), ("who wrote Hamlet", "Shakespeare"), ("set a timer for 5 minutes", "5 min"))   # what is typed, and what her answer must hold


def prep(card):   # a FAT32 partition big enough for both models, as tools/flash-pi.sh leaves a card, in place of the small one
    part, n = 2048, (os.path.getsize(MODEL) + os.path.getsize(HEARING) >> 9) + (64 << 11); mbr = bytearray(512)
    struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\xfe\xff\xff", 0x0C, b"\xfe\xff\xff", part, n); mbr[510:] = b"\x55\xaa"
    with open(card, "wb") as f: f.write(mbr); f.truncate((part + n) * 512)
    d = tempfile.mkdtemp(prefix="jt-offline-"); img = ["-i", "%s@@%d" % (card, part * 512)]
    open(d + "/note", "w").write("skip the first-boot account setup\n")
    subprocess.run(["ffmpeg", "-v", "error", "-i", ROOT + "/tools/film/ask.m4a", "-ac", "1", "-ar", "16000", "-f", "s16le", d + "/pcm"], check=True)
    for c in (["mkfs.fat", "-F", "32", "-s", "64", "--offset", str(part), card, str(n // 2)], ["mmd", *img, "::JT"], ["mcopy", *img, d + "/note", "::NOSETUP.TXT"],
              ["mcopy", *img, d + "/pcm", "::JT/HEARD.PCM"], ["mcopy", *img, HEARING, "::JT/HEARING.STT"], ["mcopy", *img, MODEL, "::JT/SAMANTHA.LLM"]):
        subprocess.run(c, check=True, stdout=subprocess.DEVNULL, env=dict(os.environ, MTOOLS_SKIP_CHECK="1"))
    shutil.rmtree(d)


def film(d):
    tmp, frames = tempfile.mkdtemp(prefix="jt-offline-film-"), []
    def picture(p):
        d.cmd("screendump", filename=p); b = open(p, "rb").read(); return b[len(b) - W * H * 3 + W * 3 * 60:]   # under the menu bar: its clock turns over
    def space(down): d.cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": "spc"}}}])
    def ask(camera):
        n, last = len(d.uart()), None
        def keep(hold):
            nonlocal last
            p = "%s/%05d.ppm" % (tmp, len(frames)); now = picture(p)
            if now != last: frames.append((p, hold)); last = now
            else: frames[-1] = (frames[-1][0], min(frames[-1][1] + .02, .5))
        if camera: keep(.5)
        space(True); time.sleep(.05); space(False); time.sleep(.1); space(True)   # tap, then hold
        if not d.wait_for("voice: listening", 10, n): raise SystemExit("offline: she is not listening\n" + d.uart()[-800:])
        if camera: keep(.6)
        time.sleep(.6); space(False); end = time.time() + 600
        while time.time() < end:
            out = d.uart()[n:]
            if camera: keep(.09)
            if re.search(r"you: [\s\S]*llm: \d+ tokens", out): break
            time.sleep(.05)
        else: raise SystemExit("offline: no answer\n" + d.uart()[n:][-2500:])
        if "Paris" not in d.uart()[n:]: raise SystemExit("offline: the wrong answer\n" + d.uart()[n:][-2500:])
        end = time.time() + 3.5
        while camera and time.time() < end:   # 30.13.0: she mouths the answer, at the pace it really has
            began = time.time(); keep(.03); frames[-1] = (frames[-1][0], frames[-1][1] + max(0, time.time() - began - .03))
        time.sleep(1.5)
        if camera: keep(1.5); frames[-1] = (frames[-1][0], 2)
        print(d.uart()[n:].strip(), flush=True)
    def write(q, want):   # 30.17.2: typed ones after it. Joshua: "right now it only asks one question"
        n, last = len(d.uart()), None
        def keep(hold):
            nonlocal last
            p = "%s/%05d.ppm" % (tmp, len(frames)); now = picture(p)
            if now != last: frames.append((p, hold)); last = now
            else: frames[-1] = (frames[-1][0], min(frames[-1][1] + .02, .6))
        for ch in q: d.keys(*(book.KEYS.get(ch) or (["shift", ch.lower()] if ch.isupper() else [ch])), wait=.13); keep(.06)
        keep(.3); d.keys("ret", wait=0); end = time.time() + 600
        while want not in d.uart()[n + len(q):]:   # a sum and a timer she does herself, the rest is the model's
            if time.time() > end: raise SystemExit("offline: %r never got %r\n" % (q, want) + d.uart()[n:][-2500:])
            keep(.09); time.sleep(.05)
        end = time.time() + 6
        while time.time() < end: keep(.09); time.sleep(.05)
        frames[-1] = (frames[-1][0], 1.8); print(d.uart()[n:].strip(), flush=True)
    os.makedirs(OUT, exist_ok=True)
    d.click(1175, 975); time.sleep(2.5); d.keys("ret", wait=1.5); d.point(W - 1, H - 1)   # her own tile in the dock types `sam `; Enter alone is the chat view, with her face
    ask(False); d.run("/clear", 1); ask(True)
    for q, want in ASK: write(q, want)
    with open(tmp + "/list", "w") as f:
        for p, s in frames: f.write("file '%s'\nduration %.4f\n" % (p, s))
        f.write("file '%s'\n" % frames[-1][0])
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", tmp + "/list", "-vf", "fps=30", "-an", "-c:v", "libx264", "-preset", "medium", "-crf", "12", "-pix_fmt", "yuv444p", OUT + "/offline.mp4"], check=True)
    print("offline: %d pictures, %.1f s" % (len(frames), sum(s for _, s in frames)), flush=True); shutil.rmtree(tmp)
    if "KERNEL CRASH" in d.uart(): raise SystemExit("offline: the kernel crashed")


if __name__ == "__main__":
    book.main(tempfile.mkdtemp(prefix="jt-offline-log-"), film, prep, None, 2048, "hear-kernel8.elf")

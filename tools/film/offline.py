#!/usr/bin/env python3
"""Films the trailer's shot of 30: Samantha hears a question and answers it, with no network card in the machine.

Nothing is staged but the microphone: QEMU has none, so the heartest kernel hears a recording (tools/film/ask.m4a, "What is the
capital of France?") when Space is held. Her real models, the files `llm get` fetches, do the rest. An emulator is far
slower than a Pi, so the thinking is cut; what she says and what is typed run at the speed they really have. She is asked once off camera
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
    # 30.18.0: in real time, or she talks in slow motion. She blinks now, so the window is never still: the long thinking of an
    # emulator is not filmed at all (cut), where until then a still window was held for a moment.
    last = stamp = None
    def keep():   # one picture, and the one before it stays up for as long as it really did
        nonlocal last, stamp
        p = "%s/%05d.ppm" % (tmp, len(frames)); t = time.time(); now = picture(p)
        if stamp: frames[-1][1] += t - stamp
        stamp = t
        if now != last: frames.append([p, 0]); last = now
    def roll(secs):
        end = time.time() + secs
        while time.time() < end: keep()
    def cut():
        nonlocal stamp
        stamp = None
    def until(what, n, why):
        end = time.time() + 600; cut()
        while not re.search(what, d.uart()[n:]):
            if time.time() > end: raise SystemExit("offline: %s\n" % why + d.uart()[n:][-2500:])
            time.sleep(.02)
    def answer(n, want, camera, rest):   # from the moment her line is up until she has said it, 13 letters a second (ask.c mime_level)
        until(r"tui\| line sam: ", n, "no answer")
        if camera: roll(.6); said = " ".join(re.findall(r"tui\| line (?!you: )(?:sam: )?(.*)", d.uart()[n:])); roll(len(said) / 13 + rest)
        until(want, n, "never got %r" % want); print(d.uart()[n:].strip(), flush=True)
    def ask(camera):
        n = len(d.uart())
        if camera: roll(.6)
        space(True); time.sleep(.05); space(False); time.sleep(.1); space(True)   # tap, then hold
        if not d.wait_for("voice: listening", 10, n): raise SystemExit("offline: she is not listening\n" + d.uart()[-800:])
        if camera: roll(1.2)
        else: time.sleep(.6)
        space(False)
        if camera: roll(.5)
        until(r"tui\| line you: ", n, "she heard nothing")
        if camera: roll(1)
        answer(n, "Paris", camera, 1.2); until(r"llm: \d+ tokens", n, "she never finished")
    def write(q, want):   # 30.17.3: typed ones after it. Joshua: "right now it only asks one question"
        n = len(d.uart())
        for ch in q: d.keys(*(book.KEYS.get(ch) or (["shift", ch.lower()] if ch.isupper() else [ch])), wait=.03); keep()
        roll(.25); d.keys("ret", wait=0); roll(.4)   # a sum and a timer she does herself, the rest is the model's
        answer(n, want, True, 1.1)
    os.makedirs(OUT, exist_ok=True)
    d.click(1175, 975); time.sleep(2.5); d.keys("ret", wait=1.5); d.point(W - 1, H - 1)   # her own tile in the dock types `sam `; Enter alone is the chat view, with her face
    ask(False); d.run("/clear", 1); ask(True)
    for q, want in ASK: write(q, want)
    frames[-1][1] += 1.5
    with open(tmp + "/list", "w") as f:
        for p, s in frames: f.write("file '%s'\nduration %.4f\n" % (p, s))
        f.write("file '%s'\n" % frames[-1][0])
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", tmp + "/list", "-vf", "fps=30", "-an", "-c:v", "libx264", "-preset", "medium", "-crf", "12", "-pix_fmt", "yuv444p", OUT + "/offline.mp4"], check=True)
    print("offline: %d pictures, %.1f s" % (len(frames), sum(s for _, s in frames)), flush=True); shutil.rmtree(tmp)
    if "KERNEL CRASH" in d.uart(): raise SystemExit("offline: the kernel crashed")


if __name__ == "__main__":
    book.main(tempfile.mkdtemp(prefix="jt-offline-log-"), film, prep, None, 2048, "hear-kernel8.elf")

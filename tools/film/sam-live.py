#!/usr/bin/env python3
"""Samantha on the Pi's desktop against her real service, a picture a question, for a person to look at.

The desktop is tools/gen/book-shots.py's (QEMU virt, 1920x1080), but the build names turing.jaybulb.com and the clock is the
real one, so every answer, page and program is live. plankc is in the image and not on the card, as a release is. Not a CI
check: a model's words change, and the checks stay off the internet. Each question is typed in a Terminal; the picture is
taken when she is done. An app she builds is then played (Space, a click) and pictured twice more.
Usage: python3 tools/film/sam-live.py OUTDIR [GROUP ...]   (PLANK= as tools/plankapp.sh; needs what book-shots.py needs, uv, mtools)"""
import importlib.util, os, re, subprocess, sys, tempfile, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
spec = importlib.util.spec_from_file_location("book_shots", os.path.join(ROOT, "tools/gen/book-shots.py"))
book = importlib.util.module_from_spec(spec); spec.loader.exec_module(book)
OUT, ONLY = os.path.abspath(sys.argv[1]), sys.argv[2:]
book.KEYS.update({"%": ["shift", "5"], ":": ["shift", "semicolon"], "+": ["shift", "equal"], "=": ["equal"], "\"": ["shift", "apostrophe"], "!": ["shift", "1"]})
GROUPS = {   # name: the questions, in one conversation and one Terminal
    "open": ["open notes", "can you open the calculator for me", "open my calendar please", "play chess", "play some music"],
    "do": ["take a note Buy milk", "remind me to call mom", "turn it up", "what is 17% of 240", "what's the weather", "set a timer for 2 seconds", "set a timer for 5 minutes", "how long is left", "remind me in 20 minutes to check the oven"],
    "code": ["write a python script that counts to ten and save it as count.py", "read count.py", "go to example.com"],
    "talk": ["why is the sky blue", "what can you do", "write me a haiku about rain", "who wrote 1984"],
    "dice": ["build an app called dice that rolls a die", "open dice"],
    "counter": ["make me a counter app called count with a plus and a minus button"],
    "guess": ["build an app called guess where I guess a number from 1 to 10"],
    "snake": ["make me a snake game"],
    "tic": ["can you make a tic tac toe game"],
    "watch": ["make a stopwatch app called watch"],
    "tip": ["build me a tip calculator app"],
    "sky": ["make an app called sky that draws a night sky with stars"],
}

def live(d):
    def ask(q):
        """Type it, wait until she is done, return what the UART said."""
        n = len(d.uart()); d.text("sam " + q + "\n"); end = time.time() + 420
        while time.time() < end:
            out = d.uart()[n:]
            if re.search(r"\(find [\d.]+, tls", out): break                      # the service's answer, every step run
            if re.search(r"^sam: ", out, re.M) and "agent: step" not in out: break   # answered on the Pi
            time.sleep(0.2)
        time.sleep(2.5); out = d.uart()[n:]
        print("=" * 80 + "\nQ: " + q + "\n" + out.strip(), flush=True); return out
    for g, qs in GROUPS.items():
        if ONLY and g not in ONLY: continue
        d.keys("f2", wait=2)
        for i, q in enumerate(qs):
            out = ask(q); d.shot("%s-%d" % (g, i))
            if re.search(r"app: built \S+ on the Pi, opened", out):
                d.keys("spc", wait=1); d.keys("spc", wait=1); d.shot("%s-%d-space" % (g, i))
                d.click(1384, 330); time.sleep(1); d.shot("%s-%d-click" % (g, i)); d.keys("esc", wait=1.5)
                d.keys("f2", wait=1.5)
            elif re.search(r"^pi: opened|^sam: (?:OK|Opening)", out, re.M): d.close(); d.keys("f2", wait=1.5)
        d.close()
    for app in ("notes", "reminders"):
        if not ONLY or "do" in ONLY: d.open_app(app); d.shot("after-" + app); d.close()

if __name__ == "__main__":
    os.environ["SAM_HOSTED_HOST"] = "turing.jaybulb.com"
    os.environ["PLANKC_APP"] = os.path.join(tempfile.mkdtemp(prefix="jt-sam-live-"), "PLANKC.APP")   # arch/arm64/Makefile takes it
    subprocess.run([ROOT + "/tools/plankapp.sh", "--plankc", ROOT + "/user/plankc/plankc.pk", os.environ["PLANKC_APP"]], check=True, timeout=900)
    book.SHOT_UTC = int(time.time())
    book.main(OUT, live)

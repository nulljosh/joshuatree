#!/usr/bin/env python3
"""A picture of every app on the Pi's desktop, each in the same place on the screen, for the trailer's run through them all.
The names come from the kernel's own tables, so a new app is in the next film without a word here.
Usage: tools/film/apps.py OUTDIR [app ...]   (needs what book-shots.py needs; run by landing-shots.yml, [voice])"""
import importlib.util, os, re, shutil, sys, tempfile, time

from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
spec = importlib.util.spec_from_file_location("book_shots", os.path.join(ROOT, "tools/gen/book-shots.py"))
book = importlib.util.module_from_spec(spec); spec.loader.exec_module(book)
OUT = os.path.abspath(sys.argv[1]); W, H = book.W, book.H
CALLED = {"Hamurabi": "Hamurapi", "Vice": "Vancouver Vice", "Hohohorde": "Ho Ho Horde", "Lantern": "Lantern Jack"}   # keys.c spot_name


def names(path, var):
    body = re.search(var + r"\[[^\]]*\] = \{([^}]*)\}", open(os.path.join(ROOT, "arch/arm64", path)).read()).group(1)
    return re.findall(r'"([^"]*)"', body)


APPS = sys.argv[2:] or [a for a in names("crash.c", "dock_names") if a not in ("Apps", "Terminal", "Trash")] + \
    ["Clock", "Music", "Blackcomb", "Books", "Calculator", "Maps"] + [CALLED.get(a, a) for a in names("windows.c", "game_names")]


def film(d):
    os.makedirs(OUT, exist_ok=True); tmp = tempfile.mkdtemp(prefix="jt-apps-")
    for a in APPS:
        d.point(W - 1, H - 1); n = len(d.uart())
        d.keys("meta_l", "spc", wait=.8); d.text(a.lower()); time.sleep(.6); d.keys("ret", wait=4)
        p = "%s/s.ppm" % tmp; d.cmd("screendump", filename=p); time.sleep(.4)
        Image.open(p).convert("RGB").save("%s/%s.jpg" % (OUT, a.lower().replace(" ", "-")), quality=93)
        print("app", a, d.uart()[n:].strip()[-200:].replace("\n", " | "), flush=True)
        d.keys("esc", wait=.4); d.close()
    shutil.rmtree(tmp)
    if "KERNEL CRASH" in d.uart(): raise SystemExit("apps: the kernel crashed")


if __name__ == "__main__":
    book.main(tempfile.mkdtemp(prefix="jt-apps-log-"), film)

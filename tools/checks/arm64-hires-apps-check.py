#!/usr/bin/env python3
"""19.0.0 (Any screen), every app sharp at 2x: each app the Pi image carries opens its window hires.

arch/arm64/Makefile's UAPPS names the apps baked into the Pi image and its rules name each one's source. An app that opens
with jt_window_open_hires() gets a buffer at device pixels on a 1080p screen (scale 2) and draws through libjt/hires.h, so
its edges and text are sharp; one that calls jt_window_open() is a 1x picture the kernel doubles, soft at 2x. This check
reads every app's source and fails when one opens a plain window, unless it is on the list below, which may only shrink:
the apps still to bring across, each with its reason. A source on the list that has since gone hires fails too, so the list
is kept true. Mutants: Coda (user/quotes.c), Photos (user/photos.c) or Movies (user/movies.c) back on
jt_window_open() fails.
Static, no QEMU. Usage: tools/checks/arm64-hires-apps-check.py   (from the repo root)
"""
import os, re, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
MAKE = open(os.path.join(ROOT, "arch", "arm64", "Makefile")).read()
NOT_YET = {   # app: why it is still 1x. Only ever remove from this. Empty since 19.0.0: every windowed app is hires.
}
NO_WINDOW = {"hello", "lua", "qjs", "pith"}   # print to the Terminal, open no window (lua: 22.1.0, qjs: 26.1.0, pith: 30.61.0)


def apps():
    m = re.search(r"^UAPPS = (.+)$", MAKE, re.M)
    return m.group(1).split() if m else []


def source(app):
    m = re.search(r"^uapp_%s\.o: \.\./\.\./user/([\w.]+\.c)" % re.escape(app), MAKE, re.M)
    return os.path.join(ROOT, "user", m.group(1) if m else app + ".c")


def run(override=None):
    fails, sharp = [], []
    names = apps()
    if len(names) < 20: return ["UAPPS in arch/arm64/Makefile lists %d apps, not the 20 or more it should" % len(names)], []
    for app in names:
        if app in NO_WINDOW: continue
        path = source(app)
        if not os.path.exists(path): fails.append("%s: no source at %s" % (app, os.path.relpath(path, ROOT))); continue
        src = override.get(path, None) if override else None
        if src is None: src = open(path).read()
        hi, plain = "jt_window_open_hires(" in src, re.search(r"jt_window_open\(", src) is not None
        if app in NOT_YET:
            if hi and not plain: fails.append("%s opens hires now: take it off NOT_YET" % app)
        elif not hi or plain:
            fails.append("%s (%s) opens a plain 1x window" % (app, os.path.relpath(path, ROOT)))
        else:
            sharp.append(app)
    return fails, sharp


fails, sharp = run()
quotes = os.path.join(ROOT, "user", "quotes.c")
q = open(quotes).read()
if "jt_window_open_hires(&win)" not in q: fails.append("the Coda mutant no longer applies")
else:
    mf, _ = run({quotes: q.replace("jt_window_open_hires(&win)", "jt_window_open(&win)", 1)})
    if not any(f.startswith("coda ") for f in mf): fails.append("Coda back on a plain window passed")
for app, fname in (("photos", "photos.c"), ("movies", "movies.c")):   # 19.0.0
    path = os.path.join(ROOT, "user", fname); src = open(path).read()
    if "jt_window_open_hires(&win)" not in src: fails.append("the %s mutant no longer applies" % app); continue
    mf, _ = run({path: src.replace("jt_window_open_hires(&win)", "jt_window_open(&win)", 1)})
    if not any(f.startswith(app + " ") for f in mf): fails.append("%s back on a plain window passed" % app)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: all %d of the Pi image's windowed apps open hires and draw sharp at 2x (the 1x list is empty and stays so; the Coda, Photos and Movies mutants fail)"
      % len(sharp))

#!/usr/bin/env python3
"""The landing film ends on the current major (15.0.3). It ended on "Joshua Tree 14" for all of 15.0.x because nothing
tied the film to VERSION. tools/film/recut.py now writes landing/film-major.txt ("MAJOR SHA256") after it encodes the
film; this warns (a CI annotation) when that major is not VERSION's, and fails when the film's bytes are not the ones the stamp was written for
(a film swapped in by hand). No ffmpeg needed, so it runs in CI.
Fix: git show ae51775:landing/joshua-tree-ad.mp4 > landing/joshua-tree-ad.mp4, then tools/film/bump.py && tools/film/recut.py.
Usage: tools/checks/film-major-check.py   (from anywhere)"""
import hashlib, os, sys
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
major = open(os.path.join(ROOT, "VERSION")).read().strip().split(".")[0]
film = os.path.join(ROOT, "landing", "joshua-tree-ad.mp4")
try:
    fmajor, fsha = open(os.path.join(ROOT, "landing", "film-major.txt")).read().split()
except (OSError, ValueError):
    sys.exit("FAIL landing/film-major.txt is missing or malformed; rebuild the film (see this file's docstring)")
sha = hashlib.sha256(open(film, "rb").read()).hexdigest()
if fsha != sha:
    sys.exit("FAIL landing/joshua-tree-ad.mp4 is not the film the stamp was written for; rebuild it (see this file)")
if fmajor != major:
    # A warning, not a red CI: a major bump must not fail every PR until someone rebuilds the film on a Mac.
    print("WARN the film ends on Joshua Tree %s, VERSION is %s: rebuild it (see this file's docstring)" % (fmajor, major))
    print("::warning title=Landing film is a major behind::the film ends on Joshua Tree %s, VERSION is %s" % (fmajor, major))
else:
    print("PASS: the landing film ends on Joshua Tree %s, matching VERSION" % major)

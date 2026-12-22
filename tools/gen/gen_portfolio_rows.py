#!/usr/bin/env python3
"""Write user/portfolio_rows.h from Joshua's site's own project list (nulljosh.github.io, projects.json: default
../nulljosh.github.io/projects.json; a second argument names its commit when the file is not in a checkout). The header
is committed, so CI never needs the site. One header row a shelf, one row a project: its name, what the site says about
it (cut at a word to what the window shows) and its address without the scheme. Plain ASCII only: a project whose name
is not ASCII is left out, and a blurb has its curly quotes and dashes made plain."""
import json, subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
SRC = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT.parent / "nulljosh.github.io" / "projects.json"
BLURB = 64   # user/portfolio.c's etext holds 64 characters and cuts the rest to fit the window
def plain(s):
    for a, b in (("\u2018", "'"), ("\u2019", "'"), ("\u201c", '"'), ("\u201d", '"'), ("\u2013", "-"), ("\u2014", ","), ("\u2026", "...")): s = s.replace(a, b)
    return " ".join(s.split())
def cut(s):
    if len(s) <= BLURB: return s
    s = s[:BLURB + 1].rsplit(" ", 1)[0]
    return s.rstrip(" ,:;.&-")
rev = sys.argv[2] if len(sys.argv) > 2 else subprocess.check_output(["git", "-C", str(SRC.parent), "rev-parse", "--short=8", "HEAD"], text=True).strip()
out = ["/* Made by tools/gen/gen_portfolio_rows.py from nulljosh/nulljosh.github.io projects.json at %s; do not edit by hand. */" % rev]
shelves = apps = 0
for shelf in json.loads(SRC.read_text()):
    rows = []
    for it in shelf.get("items", []):
        name, blurb, url = plain(it.get("name", "")), cut(plain(it.get("blurb", ""))), it.get("url", "")
        for scheme in ("https://", "http://"):
            if url.startswith(scheme): url = url[len(scheme):]
        url = url.rstrip("/")
        if not name or not blurb or not (name + blurb + url).isascii() or len(name) > 24 or len(url) > 60 or '"' in name + url or "\\" in name + blurb + url: continue
        rows.append("    {%s, %s, %s, PF_KIND_APP}," % (json.dumps(name), json.dumps(blurb), json.dumps(url)))
    title = plain(shelf.get("shelf", ""))
    if not rows or not title.isascii(): continue
    out += ["", "    {0, %s, \"\", PF_KIND_HEADER}," % json.dumps(title)] + rows
    shelves += 1; apps += len(rows)
assert shelves >= 3 and apps >= 20, (shelves, apps)
(ROOT / "user/portfolio_rows.h").write_text("\n".join(out) + "\n")
print(apps, "projects on", shelves, "shelves from nulljosh.github.io", rev)

#!/usr/bin/env python3
"""30.29.0: the Portfolio app's catalog is the site's own project list, not a hand-kept copy.

The catalog had fallen behind Joshua's site: 25 projects missing, 8 that were gone, Scrounger at its old address. It is
now user/portfolio_rows.h, made by tools/gen/gen_portfolio_rows.py from the site's projects.json. This reads the header
and the app: shelves with projects under each, every field plain ASCII that fits the row, addresses with no scheme,
no project twice, the names that were retired gone and the ones that replaced them here, and user/portfolio.c holding
no project row of its own. No build and no QEMU."""
import pathlib, re, sys
root = pathlib.Path(__file__).resolve().parents[2]
head = (root / "user/portfolio_rows.h").read_text(); app = (root / "user/portfolio.c").read_text()
fails = []
def need(cond, what):
    if not cond: fails.append(what)
row = re.compile(r'^    \{(0|"(?:[^"\\]|\\.)*"), ("(?:[^"\\]|\\.)*"), ("(?:[^"\\]|\\.)*"), PF_KIND_(APP|HEADER)\},$')
shelves, names, last = [], [], None
for line in head.splitlines()[1:]:
    if not line.strip(): continue
    m = row.match(line)
    if not m: need(False, "a row the check could not read: %r" % line[:60]); continue
    name, desc, url, kind = (None if m.group(1) == "0" else eval(m.group(1))), eval(m.group(2)), eval(m.group(3)), m.group(4)
    if kind == "HEADER":
        need(name is None and desc and not url, "a shelf row with a name or an address: %r" % desc); shelves.append([desc, 0]); continue
    need(shelves, "%r comes before any shelf" % name)
    if shelves: shelves[-1][1] += 1
    names.append(name)
    need(name and desc and (name + desc + url).isascii(), "%r is not plain text" % name)
    need(name and len(name) <= 24 and len(desc) <= 64, "%r does not fit its row" % name)
    need(not url.startswith("http") and not url.endswith("/") and " " not in url, "%r keeps a scheme or a slash in its address: %r" % (name, url))
need(head.startswith("/* Made by tools/gen/gen_portfolio_rows.py from nulljosh/nulljosh.github.io projects.json at "), "the header does not say what made it")
need(len(shelves) >= 3 and all(n >= 2 for _, n in shelves), "shelves %r" % shelves)
need(len(names) >= 40 and len(set(names)) == len(names), "%d projects, %d different" % (len(names), len(set(names))))
for gone in ("Tripwire", "Seamark", "Conveyer", "Madobe"): need(gone not in names, "%s is still listed" % gone)
for here in ("Joshua Tree", "Trippy", "Scrounger", "Hamurapi"): need(here in names, "%s is not listed" % here)
need('"Scrounger"' in head and "scrounger.jaybulb.com" in head and "scrounge.jaybulb.com" not in head, "Scrounger is not at its own address")
need('#include "portfolio_rows.h"' in app, "user/portfolio.c does not use the made catalog")
need("PF_KIND_APP}" not in app, "user/portfolio.c still keeps a project row by hand")
need(re.search(r"^user/portfolio\.o:.*user/portfolio_rows\.h", (root / "Makefile").read_text(), re.M), "the Makefile does not rebuild Portfolio when the catalog changes")
if fails: print("FAIL: " + "; ".join(fails[:8])); sys.exit(1)
print("PASS: Portfolio lists %d projects on %d shelves from the site's own list (%s)" % (len(names), len(shelves), ", ".join(s for s, _ in shelves)))

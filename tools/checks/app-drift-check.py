#!/usr/bin/env python3
"""16.2.1: tools/apps-upstream.json is sound and tools/app-drift.py names the stalest app.

Offline: no GitHub. Every entry names an owner/repo, a copied app has a real
file and a 40-hex upstream commit, an app not copied yet has neither, and the
ordering puts the copy furthest behind first with a stubbed GitHub.

30.20.0 (Joshua: "all the apps on our os need to be up to date"): only three of
seventeen copies were listed, and four were listed as not copied while they sat
in user/ under an older name. Now every program in user/ is either a copy with
its row or named in `ours`, a copy says the name it shows and the app's name
today, that shown name is really in the code, and an app that is one folder of
a repo counts only that folder's commits.
"""
import importlib.util
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
spec = importlib.util.spec_from_file_location("app_drift", os.path.join(ROOT, "tools", "app-drift.py"))
drift = importlib.util.module_from_spec(spec)
spec.loader.exec_module(drift)

bad = []
data = drift.load()
apps = data["apps"]
sources = [open(os.path.join(ROOT, f), errors="replace").read() for f in
           ("kernel/kernel.c", "arch/arm64/keys.c", "arch/arm64/windows.c", "arch/arm64/crash.c")]
if not apps:
    bad.append("tools/apps-upstream.json lists no apps")
for name, e in apps.items():
    if not re.fullmatch(r"[\w.-]+/[\w.-]+", e.get("repo") or ""):
        bad.append(f"{name}: repo is not owner/name")
    if e.get("file"):
        if not os.path.isfile(os.path.join(ROOT, e["file"])):
            bad.append(f"{name}: {e['file']} does not exist")
        if not re.fullmatch(r"[0-9a-f]{40}", e.get("synced") or ""):
            bad.append(f"{name}: a copied app needs the 40-hex upstream commit it caught up with")
        if not re.fullmatch(r"\d{4}-\d{2}-\d{2}", e.get("date") or ""):
            bad.append(f"{name}: a copied app needs the date it caught up")
        if not e.get("shown") or not e.get("product"):
            bad.append(f"{name}: a copied app says the name it shows and the app's name today")
        elif not any(f'"{e["shown"]}"' in src for src in sources):
            bad.append(f"{name}: no app is shown as {e['shown']} (kernel/kernel.c, arch/arm64)")
        if e.get("shown") != e.get("product") and not e.get("system"):   # 30.21.0: Quotes was Coda's old name, Thinkpond Melete's
            bad.append(f"{name}: shown as {e.get('shown')} but the app is {e.get('product')} now: rename it, or mark a system app")
        if not isinstance(e.get("pi"), bool):
            bad.append(f"{name}: pi is true or false, whether the copy runs on the Pi too")
        if "path" in e and not re.fullmatch(r"[\w./-]+", e["path"] or ""):
            bad.append(f"{name}: path is the app's folder in its repo")
    elif e.get("synced"):
        bad.append(f"{name}: has an upstream commit but no file")

# Every program in user/ is a copy with a row, or one of ours: a new copy cannot go unlisted.
programs = {f[:-2] for f in os.listdir(os.path.join(ROOT, "user")) if f.endswith(".c")}
copies = {os.path.basename(e["file"])[:-2] for e in apps.values() if e.get("file")}
ours = set(data.get("ours", []))
for n in sorted(programs - copies - ours):
    bad.append(f"user/{n}.c is in neither list: give it a row if it copies an app, or add it to ours")
for n in sorted(copies & ours):
    bad.append(f"user/{n}.c is in both lists")
for n in sorted(ours - programs):
    bad.append(f"ours names {n}, which is not in user/")

# The ordering, against a stubbed GitHub: stalest copy first, unknown next, uncopied last.
fake = {
    "a": {"file": "x", "repo": "o/a", "synced": "1" * 40},
    "b": {"file": "x", "repo": "o/b", "synced": "2" * 40},
    "c": {"file": "x", "repo": "o/c", "synced": "3" * 40},
    "d": {"file": None, "repo": "o/d", "synced": None},
    "e": {"file": "x", "repo": "o/e", "synced": "4" * 40},
}
counts = {"o/a": 3, "o/b": 40, "o/c": None, "o/e": 0}
rows = drift.behind(fake, fetch=lambda repo, sha: None if counts[repo] is None else {"ahead_by": counts[repo]})
order = [r[0] for r in rows]
if order != ["b", "a", "e", "c", "d"]:
    bad.append(f"ordering is {order}, want b a e c d")
if drift.stalest(rows) != "b":
    bad.append(f"stalest is {drift.stalest(rows)}, want b")
if drift.stalest(drift.behind({"e": fake["e"]}, fetch=lambda r, s: {"ahead_by": 0})) is not None:
    bad.append("an app that is caught up was named stalest")

# An app that is one folder of a repo: its own commits, newest first, down to the one it caught up with.
pages = {1: [{"sha": "n3"}, {"sha": "n2"}, {"sha": "n1"}, {"sha": "base"}, {"sha": "older"}]}
real_api, asked = drift.api, []
drift.api = lambda path: (asked.append(path), pages.get(int(path.rsplit("page=", 1)[1]), []))[1]
got = drift.compare_path("o/labs", "base", "fieldbook")
drift.api = real_api
if not got or got["ahead_by"] != 3 or [c["sha"] for c in got["commits"]] != ["n1", "n2", "n3"]:
    bad.append(f"a folder's commits since its baseline: {got}, want 3 (n1 n2 n3)")
if not asked or "path=fieldbook" not in asked[0]:
    bad.append(f"a folder's count did not ask GitHub for that folder: {asked}")
folder = {"f": {"file": "x", "repo": "o/labs", "path": "fieldbook", "synced": "5" * 40}, "a": fake["a"]}
rows = drift.behind(folder, fetch=lambda repo, sha: {"ahead_by": 3}, fetch_path=lambda repo, sha, path: {"ahead_by": 9})
if [(r[0], r[1]) for r in rows] != [("f", 9), ("a", 3)]:
    bad.append(f"a folder app was not counted by its folder: {[(r[0], r[1]) for r in rows]}")

if bad:
    print("FAIL: app drift")
    for b in bad:
        print("  " + b)
    sys.exit(1)
print(f"PASS: tools/apps-upstream.json is sound ({len(copies)} copies, {len(ours)} of ours, every program in user/ in one list) and tools/app-drift.py names the stalest copy first")

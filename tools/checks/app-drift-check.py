#!/usr/bin/env python3
"""16.2.1: tools/apps-upstream.json is sound and tools/app-drift.py names the stalest app.

Offline: no GitHub. Every entry names an owner/repo, a copied app has a real
file and a 40-hex upstream commit, an app not copied yet has neither, and the
ordering puts the copy furthest behind first with a stubbed GitHub.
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
apps = drift.load()["apps"]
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
    elif e.get("synced"):
        bad.append(f"{name}: has an upstream commit but no file")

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

if bad:
    print("FAIL: app drift")
    for b in bad:
        print("  " + b)
    sys.exit(1)
print(f"PASS: tools/apps-upstream.json is sound ({len(apps)} apps) and tools/app-drift.py names the stalest copy first")

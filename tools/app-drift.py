#!/usr/bin/env python3
"""How far behind each Joshua Tree app is from the app it copies (16.2.1).

tools/apps-upstream.json names, for each copied app, its upstream GitHub repo
and the upstream commit the copy last caught up with. This asks GitHub how
many commits the upstream has made since, so the loop always knows which app
is the stalest. It needs no Mac and no clone: only GitHub's public API, through
`gh` when it is installed, else plain HTTPS with $GITHUB_TOKEN if set.

  python3 tools/app-drift.py            every app, stalest first
  python3 tools/app-drift.py --next     the stalest copied app's name, alone
  python3 tools/app-drift.py --log APP  the upstream commit subjects to port
  python3 tools/app-drift.py --bump APP mark APP caught up with upstream now

It only reports: an upstream release must never fail a Joshua Tree merge.
tools/checks/app-drift-check.py checks the manifest and the ordering offline.
"""
import datetime
import json
import os
import shutil
import subprocess
import sys
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANIFEST = os.path.join(ROOT, "tools", "apps-upstream.json")


def load(path=MANIFEST):
    with open(path) as f:
        return json.load(f)


def api(path):
    """One GET against api.github.com, parsed JSON, or None on any failure."""
    if shutil.which("gh"):
        r = subprocess.run(["gh", "api", path], capture_output=True, text=True)
        return json.loads(r.stdout) if r.returncode == 0 else None
    req = urllib.request.Request("https://api.github.com/" + path,
                                 headers={"Accept": "application/vnd.github+json",
                                          "User-Agent": "joshuatree-app-drift"})
    if os.environ.get("GITHUB_TOKEN"):
        req.add_header("Authorization", "Bearer " + os.environ["GITHUB_TOKEN"])
    try:
        with urllib.request.urlopen(req, timeout=20) as r:
            return json.load(r)
    except Exception:
        return None


def compare(repo, sha):
    return api(f"repos/{repo}/compare/{sha}...HEAD")


def behind(apps, fetch=compare):
    """[(name, commits behind or None if unknown, entry)], stalest copied app first,
    then the copies GitHub could not answer for, then apps not copied yet."""
    rows = []
    for name, e in apps.items():
        n = None
        if e.get("synced"):
            c = fetch(e["repo"], e["synced"])
            n = c.get("ahead_by") if c else None
        rows.append((name, n, e))
    def key(row):
        name, n, e = row
        if not e.get("synced"):
            return (2, 0, name)
        if n is None:
            return (1, 0, name)
        return (0, -n, name)
    return sorted(rows, key=key)


def stalest(rows):
    for name, n, e in rows:
        if e.get("synced") and n:
            return name
    return None


def main(argv):
    data = load()
    apps = data["apps"]
    if len(argv) == 2 and argv[0] in ("--log", "--bump"):
        name = argv[1]
        if name not in apps:
            sys.exit(f"app-drift: no app named {name} in tools/apps-upstream.json")
        e = apps[name]
        if argv[0] == "--log":
            if not e.get("synced"):
                sys.exit(f"app-drift: {name} is not copied yet; port it from {e['repo']}")
            c = compare(e["repo"], e["synced"])
            if not c:
                sys.exit(f"app-drift: GitHub did not answer for {e['repo']}")
            for commit in c.get("commits", []):
                print(commit["sha"][:8], commit["commit"]["message"].splitlines()[0])
            if c.get("ahead_by", 0) > len(c.get("commits", [])):
                print(f"... and {c['ahead_by'] - len(c['commits'])} older; see "
                      f"https://github.com/{e['repo']}/compare/{e['synced'][:12]}...HEAD")
            return
        head = api(f"repos/{e['repo']}/commits/HEAD")
        if not head:
            sys.exit(f"app-drift: GitHub did not answer for {e['repo']}")
        e["synced"] = head["sha"]
        e["date"] = datetime.date.today().isoformat()
        with open(MANIFEST, "w") as f:
            json.dump(data, f, indent=2)
            f.write("\n")
        print(f"{name} caught up with {e['repo']} at {head['sha'][:8]}")
        return
    rows = behind(apps)
    if argv == ["--next"]:
        print(stalest(rows) or "")
        return
    if argv:
        sys.exit(__doc__)
    for name, n, e in rows:
        if not e.get("synced"):
            print(f"{name:12} not copied yet   {e['repo']}")
        elif n is None:
            print(f"{name:12} unknown          {e['repo']} (GitHub did not answer)")
        else:
            print(f"{name:12} {n:4} behind      {e['repo']}, last caught up {e['date']}")


if __name__ == "__main__":
    main(sys.argv[1:])

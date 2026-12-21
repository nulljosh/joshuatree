#!/usr/bin/env python3
"""How far behind each Joshua Tree app is from the app it copies (16.2.1).

tools/apps-upstream.json names, for each copied app, its upstream GitHub repo
and the upstream commit the copy last caught up with. This asks GitHub how
many commits the upstream has made since, so the loop always knows which app
is the stalest. It needs no Mac and no clone: only GitHub's public API, through
`gh` when it is installed, else plain HTTPS with $GITHUB_TOKEN if set.

  python3 tools/app-drift.py            every app, stalest first, with where it runs and the name it shows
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


def compare_path(repo, sha, path):
    """The same answer for an app that is one folder of a repo (30.20.0, Fieldbook in labs):
    only the commits that touch the folder, newest first, down to the one it caught up with."""
    commits = []
    for page in range(1, 6):
        got = api(f"repos/{repo}/commits?path={path}&per_page=100&page={page}")
        if got is None:
            return None
        for c in got:
            if c["sha"] == sha:
                return {"ahead_by": len(commits), "commits": commits[::-1]}
            commits.append(c)
        if len(got) < 100:
            break
    return {"ahead_by": len(commits), "commits": commits[::-1]}


def ask(e, fetch=compare, fetch_path=compare_path):
    return fetch_path(e["repo"], e["synced"], e["path"]) if e.get("path") else fetch(e["repo"], e["synced"])


def behind(apps, fetch=compare, fetch_path=compare_path):
    """[(name, commits behind or None if unknown, entry)], stalest copied app first,
    then the copies GitHub could not answer for, then apps not copied yet."""
    rows = []
    for name, e in apps.items():
        n = None
        if e.get("synced"):
            c = ask(e, fetch, fetch_path)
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
            c = ask(e)
            if not c:
                sys.exit(f"app-drift: GitHub did not answer for {e['repo']}")
            for commit in c.get("commits", []):
                print(commit["sha"][:8], commit["commit"]["message"].splitlines()[0])
            if c.get("ahead_by", 0) > len(c.get("commits", [])):
                print(f"... and {c['ahead_by'] - len(c['commits'])} older; see "
                      f"https://github.com/{e['repo']}/compare/{e['synced'][:12]}...HEAD")
            return
        head = api(f"repos/{e['repo']}/commits/HEAD")
        if head and e.get("path"):   # a folder of a repo: the newest commit that touches it
            got = api(f"repos/{e['repo']}/commits?path={e['path']}&per_page=1")
            head = got[0] if got else None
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
            print(f"{name:14} not copied yet   {e['repo']}")
        elif n is None:
            print(f"{name:14} unknown          {e['repo']} (GitHub did not answer)")
        else:
            where = "Pi and PC" if e.get("pi") else "PC only  "
            shown = e.get("shown", name) + ("" if e.get("system") or e.get("shown") == e.get("product") else f", now {e.get('product')}")
            print(f"{name:14} {n:4} behind   {where}  {e['repo']}{'/' + e['path'] if e.get('path') else ''}, last caught up {e['date']}, shown as {shown}")


if __name__ == "__main__":
    main(sys.argv[1:])

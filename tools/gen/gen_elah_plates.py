#!/usr/bin/env python3
"""Write user/elah_plates.h, where each of Dore's engravings goes, from the Elah repo's plates.json (default ../elah; a
second argument names its commit). The pictures themselves stay on elah.jaybulb.com: /api/elah/plate fetches one small."""
import json, subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
ELAH = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT.parent / "elah"
rows = json.loads((ELAH / "app/Sources/Resources/plates.json").read_text())
rev = sys.argv[2] if len(sys.argv) > 2 else subprocess.check_output(["git", "-C", str(ELAH), "rev-parse", "--short", "HEAD"], text=True).strip()
def a(s): return json.dumps(s.replace("\u2019", "'").replace("\u2014", "-").encode("ascii", "ignore").decode())
out = ["/* Made by tools/gen/gen_elah_plates.py from nulljosh/elah at %s: the engravings of Gustave Dore (public domain), each at its verse. */" % rev,
       "static const struct plate { const char *id; unsigned char book, chapter, verse; const char *title; } PLATES[] = {"]
out += ["    {%s, %d, %d, %d, %s}," % (a(p["id"]), p["book"], p["chapter"], p["verse"], a(p["title"])) for p in rows if p["book"] < 66]
(ROOT / "user/elah_plates.h").write_text("\n".join(out + ["};"]) + "\n")
print(len(out) - 2, "engravings from elah", rev)

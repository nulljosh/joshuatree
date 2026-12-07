#!/usr/bin/env python3
"""Write user/quotes_deck.h from the Coda repo's quote bank (default ../coda). The header is committed, so CI never needs
Coda. One line a film, the bank's order (the famous ones first), only lines with a Wikiquote page: those Coda may pass on."""
import json, re, subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
CODA = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT.parent / "coda"
COUNT = 107   # where the lines people know run out; never a multiple of 7: user/quotes.c walks the deck in sevens
CRUDE = re.compile(r"fuck|shit|porn|bitch|whore|slut|cunt|cock|dick\b|pussy|fag|nigg|rape|bastard|\bass(hole)?\b|\bsex|\btits|\bcum\b|\bcame!|retard|suck|goddamn|masturb|penis|vagin|orgasm|suicide|kill myself|jew|nazi|hitler", re.I)   # an OS anyone's kid may open
rows, seen = [], set()
for q in json.loads((CODA / "ios/Quotable/Resources/quotes.json").read_text()):
    line, film, src = q["quote"], q["answer"], q.get("source") or ""
    if q["type"] != "movie" or "wikiquote.org" not in src or film in seen: continue
    if len(line) > 110 or len(film) > 40 or not (line + film).isascii() or film.lower() in line.lower() or CRUDE.search(line): continue
    seen.add(film); rows.append((line, film, src.rsplit("/", 1)[1]))
    if len(rows) == COUNT: break
assert len(rows) == COUNT, len(rows)
rev = subprocess.check_output(["git", "-C", str(CODA), "rev-parse", "--short", "HEAD"], text=True).strip()
out = ["/* Made by tools/gen/gen_quotes_deck.py from nulljosh/coda at %s. The lines are from Wikiquote, CC BY-SA 4.0" % rev,
       "   (creativecommons.org/licenses/by-sa/4.0): each row ends with its page, en.wikiquote.org/wiki/PAGE. */"]
out += ["    {%s, %s}, // %s" % (json.dumps(l), json.dumps(f), s) for l, f, s in rows]
(ROOT / "user/quotes_deck.h").write_text("\n".join(out) + "\n")
print(COUNT, "quotes from coda", rev)

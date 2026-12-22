#!/usr/bin/env python3
"""Write user/quotes_deck.h from the Coda repo's quote bank (default ../coda; a second argument names its commit when the
folder is not a checkout). The header is committed, so CI never needs Coda. Three decks, as Coda has: films, TV and games.
Films: one line a film, the bank's order (the famous ones first), only lines with a Wikiquote page: those Coda may pass on.
TV and games (30.29.0): the bank holds them in no order, so the titles people know are named here, best known first, and
each gives its first line that is short, plain and clean. A named title the bank lacks is left out."""
import json, re, subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
CODA = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT.parent / "coda"
COUNT = 107   # where the lines people know run out; never a multiple of 7: user/quotes.c walks the deck in sevens
CRUDE = re.compile(r"fuck|shit|porn|bitch|whore|slut|cunt|cock|dick\b|pussy|fag|nigg|rape|bastard|\bass(hole)?\b|\bsex|\btits|\bcum\b|\bcame!|retard|suck|goddamn|masturb|penis|vagin|orgasm|suicide|kill myself|jew|nazi|hitler", re.I)   # an OS anyone's kid may open
STAGE = re.compile(r"[()\[\]*]|\.\.\.|quotes are variable|laid|lotus|satan|jackass|tongue|damn|hell\b|corpse|murder|genitals|pants|daddy|chronological", re.I)   # stage directions, trailing off, and what the film rule lets by
TV = """Breaking Bad|Seinfeld|Cheers|Frasier|The Golden Girls|I Love Lucy|Happy Days|The Twilight Zone|Star Trek: The Next Generation|
Lost|The Wire|Mad Men|Twin Peaks|The West Wing|Better Call Saul|Succession|Sherlock|Downton Abbey|Fawlty Towers|Scrubs|
The Big Bang Theory|How I Met Your Mother|Parks and Recreation|30 Rock|Arrested Development|Brooklyn Nine-Nine|
Curb Your Enthusiasm|Everybody Loves Raymond|That '70s Show|Malcolm in the Middle|The Brady Bunch|Married... with Children|
The Nanny|Night Court|MacGyver|Little House on the Prairie|House|Dexter|Firefly|Fringe|Heroes|Severance|The Witcher|
Peaky Blinders|True Detective|Boardwalk Empire|Hannibal|Schitt's Creek|Star Trek: Deep Space Nine|Star Trek: Voyager|
Avatar: The Last Airbender|Adventure Time|Gravity Falls|Steven Universe|Batman: The Animated Series|Animaniacs|
Pinky and the Brain|Rugrats|Hey Arnold!|Dexter's Laboratory|The Powerpuff Girls|Samurai Jack|Johnny Bravo|DuckTales|
The Jetsons|King of the Hill|Teenage Mutant Ninja Turtles|Gargoyles|Cowboy Bebop|Death Note|Fullmetal Alchemist|Naruto|
One Piece|Archer|BoJack Horseman|Six Feet Under|Charmed|Doug"""
GAMES = """Super Mario 64|The Legend of Zelda: Ocarina of Time|Halo: Combat Evolved|Final Fantasy VII|Half-Life|Portal 2|
The Last of Us|The Elder Scrolls V: Skyrim|Red Dead Redemption|Grand Theft Auto: San Andreas|BioShock|Mass Effect 2|
Resident Evil 4|Silent Hill 2|Dark Souls|Bloodborne|Undertale|Disco Elysium|Chrono Trigger|Kingdom Hearts|Persona 5|
Uncharted 2: Among Thieves|God of War|Batman: Arkham City|Metal Gear|Deus Ex|StarCraft|Warcraft|Overwatch|Fallout 4|
Left 4 Dead|Sonic Adventure|Crash Bandicoot|Spyro the Dragon|Donkey Kong Country|Mario Party|Earthworm Jim|Psychonauts|
Monkey Island|Day of the Tentacle|Riven|Prince of Persia|Shenmue|Life Is Strange|Mirror's Edge|Hitman|Destiny 2|
Darkest Dungeon|Detroit: Become Human|Metroid Prime 3: Corruption|The Legend of Zelda: Majora's Mask|Final Fantasy X|
Halo 3|Uncharted 4: A Thief's End|Resident Evil|Alan Wake|Control|Heavy Rain|System Shock|Watch Dogs"""
BANK = json.loads((CODA / "ios/Quotable/Resources/quotes.json").read_text())
def fits(q, strict):
    line, title, src = q["quote"], q["answer"], q.get("source") or ""
    if "wikiquote.org" not in src: return False
    if len(line) > 110 or len(title) > 40 or not (line + title).isascii() or title.lower() in line.lower() or CRUDE.search(line): return False
    return not (strict and (STAGE.search(line) or len(line) < 24 or '"' in line))
def row(q): return (q["quote"], q["answer"], q["source"].rsplit("/", 1)[1])
rows, seen = [], set()
for q in BANK:
    if q["type"] != "movie" or q["answer"] in seen or not fits(q, False): continue
    seen.add(q["answer"]); rows.append(row(q))
    if len(rows) == COUNT: break
assert len(rows) == COUNT, len(rows)
def named(kind, names):
    out = []
    for name in [n.strip() for n in names.replace("\n", "").split("|")]:
        q = next((q for q in BANK if q["type"] == kind and q["answer"] == name and fits(q, True)), None)
        if q: out.append(row(q))
    while len(out) % 7 == 0 or len(out) % 5 == 0: out.pop()   # the walk is in sevens and the wrong answers step in fives
    assert len(out) > 13, (kind, len(out))
    return out
decks = (("QS_FILM", rows), ("QS_TV", named("tv", TV)), ("QS_GAME", named("game", GAMES)))
rev = sys.argv[2] if len(sys.argv) > 2 else subprocess.check_output(["git", "-C", str(CODA), "rev-parse", "--short", "HEAD"], text=True).strip()
out = ["/* Made by tools/gen/gen_quotes_deck.py from nulljosh/coda at %s. The lines are from Wikiquote, CC BY-SA 4.0" % rev,
       "   (creativecommons.org/licenses/by-sa/4.0): each row ends with its page, en.wikiquote.org/wiki/PAGE. */"]
for name, deck in decks:
    out += ["static const QsQuote %s[] = {" % name] + ["    {%s, %s}, // %s" % (json.dumps(l), json.dumps(f), s) for l, f, s in deck] + ["};"]
(ROOT / "user/quotes_deck.h").write_text("\n".join(out) + "\n")
print(", ".join("%d %s" % (len(d), n) for n, d in decks), "from coda", rev)

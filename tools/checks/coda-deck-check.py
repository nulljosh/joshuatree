#!/usr/bin/env python3
"""30.29.0: Coda's three decks (films, TV, games) are sound, and the quiz can walk each one.

Reads user/quotes_deck.h and plays user/quotes.c's own arithmetic over every round of every deck: the line comes from
row (seed + 7 * round) mod n, the right answer sits in slot round mod 4 and the three wrong ones 3, 8 and 13 rows on.
Every line must come up once a lap and the four answers must always be four different titles, from any seed. Also holds
the generator's rules (plain ASCII, a line of at most 110 characters that does not name its own title, one line a title)
and that quotes.c offers all three decks. No build and no QEMU."""
import pathlib, re, sys
root = pathlib.Path(__file__).resolve().parents[2]
head = (root / "user/quotes_deck.h").read_text(); src = (root / "user/quotes.c").read_text()
fails = []
def need(cond, what):
    if not cond: fails.append(what)
decks = {}
for name, body in re.findall(r"static const QsQuote (\w+)\[\] = \{\n(.*?)\n\};", head, re.S):
    decks[name] = [(eval(a), eval(b)) for a, b in re.findall(r'^    \{("(?:[^"\\]|\\.)*"), ("(?:[^"\\]|\\.)*")\}, // \S+$', body, re.M)]
    need(len(decks[name]) == body.count("\n") + 1, "%s: a row the check could not read" % name)
need(list(decks) == ["QS_FILM", "QS_TV", "QS_GAME"], "the header holds %s, not films, TV and games" % list(decks))
need(len(decks.get("QS_FILM", [])) == 107, "the film deck is not its 107 lines")
for name, rows in decks.items():
    n = len(rows)
    need(n > 13 and n % 7 and n % 5, "%s has %d rows: the walk in sevens and the wrong answers in fives need a length over 13 that neither divides" % (name, n))
    titles = [t for _, t in rows]
    need(len(set(titles)) == n, "%s names a title twice" % name)
    for line, title in rows:
        need((line + title).isascii() and len(line) <= 110 and len(title) <= 40, "%s: %r does not fit the window" % (name, title))
        need(title.lower() not in line.lower(), "%s: the line gives %r away" % (name, title))
    if not (n > 13 and n % 7): continue
    for seed in range(n):
        seen = set()
        for rnd in range(n):
            cur = (seed + rnd * 7) % n; right = rnd % 4; seen.add(cur); slots = []
            for slot in range(4):
                if slot == right: slots.append(cur); continue
                k = slot if slot < right else slot - 1; o = (cur + 3 + k * 5) % n
                slots.append((cur + 1) % n if o == cur else o)
            if len({titles[i] for i in slots}) != 4: need(False, "%s: seed %d round %d offers a title twice" % (name, seed, rnd)); break
        need(len(seen) == n, "%s: a lap from seed %d misses lines" % (name, seed))
for name, label in (("QS_FILM", '"Films"'), ("QS_TV", '"TV"'), ("QS_GAME", '"Games"')):
    need(re.search(r"\{%s,\s*QS_ROWS\(%s\),\s*%s" % (name, name, label), src), "user/quotes.c does not offer the %s deck" % label)
need("qs_open((qs_deck + 1) % 3)" in src, "user/quotes.c has no key that changes the deck")
if fails: print("FAIL: " + "; ".join(fails[:8])); sys.exit(1)
print("PASS: Coda's decks hold %s lines, every one comes up once a lap and no round offers a title twice" % ", ".join("%d %s" % (len(r), n[3:].lower()) for n, r in decks.items()))

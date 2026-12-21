#!/usr/bin/env python3
"""Is it Samantha, and does she still know what the model under her knew? Asks the Pi's model code, on this computer, lessons.py's
HELD questions (worded as no lesson was) and its KNOW questions (in no lesson at all). A right answer has what it must and none of
what it must not, in at most 60 words. Every answer is printed to be read.
Usage: tools/llm/samantha-check.py RUN MODEL.LLM [LEAST [KNEW]]      LEAST of the 40 HELD to pass, 34 if not said; and of the
KNOW ones, no more than one fewer than KNEW, the number the model got before its lessons"""
import os, re, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, here)
from lessons import HELD, KNOW
system = re.search(r'SYSTEM\[\] = "(.*)";', open(here + "/../../arch/arm64/llm_card.c").read()).group(1)
def right(rows):
    r = subprocess.run([sys.argv[1], sys.argv[2], system], input="\n".join(x[0] for x in rows) + "\n", capture_output=True, text=True, check=True)
    sizes, answers, good = re.findall(r"\[(\d+): read", r.stderr), r.stdout.encode(), 0; assert len(sizes) == len(rows), (len(sizes), len(rows))
    for (q, need, never), n in zip(rows, map(int, sizes)):
        a, answers = answers[:n].decode(errors="replace"), answers[n + 1:]; ok = bool(re.search(need, a, re.I)) and not (never and re.search(never, a)) and len(a.split()) <= 60; good += ok
        print("%s %s\n     %s" % ("ok  " if ok else "MISS", q, a.replace("\n", "\n     ")))
    return good
least, knew = (int(sys.argv[i]) if len(sys.argv) > i else d for i, d in ((3, 34), (4, 0)))
hers, knows = right(HELD), right([(q, need, "") for q, need in KNOW]); ok = hers >= least and knows >= knew - 1
print("%d of %d are hers, %d of %d known: %s" % (hers, len(HELD), knows, len(KNOW), "PASS" if ok else "FAIL")); sys.exit(not ok)

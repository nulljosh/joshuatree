#!/usr/bin/env python3
"""Is it Samantha? Asks the Pi's model code lessons.py's HELD questions, worded as no lesson was, on this computer.
A right answer has what it must and none of what it must not, in at most 60 words. Every answer is printed to be read.
Usage: tools/llm/samantha-check.py RUN MODEL.LLM [LEAST]      LEAST right answers to pass, 24 of 30 if not said"""
import os, re, subprocess, sys
here = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, here)
from lessons import HELD
system = re.search(r'SYSTEM\[\] = "(.*)";', open(here + "/../../arch/arm64/llm_card.c").read()).group(1)
r = subprocess.run([sys.argv[1], sys.argv[2], system], input="\n".join(h[0] for h in HELD) + "\n", capture_output=True, text=True, check=True)
sizes, answers, right, least = re.findall(r"\[(\d+): read", r.stderr), r.stdout.encode(), 0, int(sys.argv[3]) if len(sys.argv) > 3 else 24
assert len(sizes) == len(HELD), (len(sizes), len(HELD))
for (q, need, never), n in zip(HELD, map(int, sizes)):
    a, answers = answers[:n].decode(errors="replace"), answers[n + 1:]; ok = bool(re.search(need, a, re.I)) and not re.search(never, a) and len(a.split()) <= 60; right += ok
    print("%s %s\n     %s" % ("ok  " if ok else "MISS", q, a.replace("\n", "\n     ")))
print("%d of %d are hers: %s" % (right, len(HELD), "PASS" if right >= least else "FAIL")); sys.exit(right < least)

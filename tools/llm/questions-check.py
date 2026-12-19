#!/usr/bin/env python3
"""Plain questions with known answers, to the Pi's model code on this computer (tools/llm-host/run.sh). A small model misses
some, so most must be right, not all; every answer is printed to be read.
Usage: tools/llm/questions-check.py RUN MODEL.LLM"""
import os, re, subprocess, sys
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
system = re.search(r'SYSTEM\[\] = "(.*)";', open(root + "/arch/arm64/llm_card.c").read()).group(1)
Q = [("what is the capital of france", "Paris"), ("how many legs does a spider have", r"\b(8|eight)\b"), ("who wrote romeo and juliet", "Shakespeare"), ("what do bees make", "honey"), ("what colour is the sky on a clear day", "blue"),
     ("what planet do we live on", "Earth"), ("what is the opposite of hot", "cold"), ("how many days are in a week", r"\b(7|seven)\b"), ("what is water made of", "hydrogen|oxygen|H2O"), ("what is the largest ocean", "Pacific"),
     ("who are you", "Samantha"), ("tell me a short joke", "."), ("why is the sky blue", "light|scatter"), ("how do i boil an egg", "water"), ("write a haiku about the desert", "."), ("thank you", ".")]
r = subprocess.run([sys.argv[1], sys.argv[2], system], input="\n".join(q for q, _ in Q) + "\n", capture_output=True, text=True, check=True)
speeds, answers = re.findall(r"\[(\d+): read (\d+), wrote (\d+), (\d+) ms, ([\d.]+)", r.stderr), r.stdout
right = 0
for (q, need), s in zip(Q, speeds):
    n = int(s[0]); a, answers = answers.encode()[:n].decode(errors="replace"), answers.encode()[n + 1:].decode(errors="replace"); ok = bool(re.search(need, a, re.I)); right += ok
    print("%s %s?\n     %s   [%s tokens, %s a second]" % ("ok  " if ok else "MISS", q, a.replace("\n", "\n     "), s[2], s[4]))
print("%d of %d right: %s" % (right, len(Q), "PASS" if right >= 13 else "FAIL")); sys.exit(right < 13)

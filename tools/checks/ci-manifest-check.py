#!/usr/bin/env python3
"""Every row of the ci-suite.sh manifest splits into exactly mode|shard|name|command.

A `|` inside a check's name (8.3.0's `userrun gen | userrun wc`) cut the name short and handed
the rest of the sentence to bash as the command, which died on an unmatched backtick. Each row's
command must start with a runner the suite uses, and each name must have its backticks paired.
13.28.2: and every row is `once`. A retry hid a real race (pdesync, about one run in 66); a check that needs one has a bug.
30.15.1: and shards 0 to 4, which run three checks at a time, have at most one that builds in arch/arm64. Three shared shard 4,
all writing kernel8.elf, and the long article was tried on a neighbour's kernel, with a smaller heap.
"""
import pathlib
import re
import sys

src = pathlib.Path(__file__).with_name("ci-suite.sh").read_text()
body = re.search(r"^manifest\(\) \{\ncat <<'EOF'\n(.*?)\nEOF$", src, re.S | re.M).group(1)
RUNNERS = ("python3 ", "node ", "sh ", "bash ", "cc ", "./")
bad = []
for line in body.splitlines():
    if not line.strip() or line.lstrip().startswith("#"):
        continue
    parts = line.split("|", 3)
    if len(parts) < 4:
        bad.append(f"too few fields: {line[:80]}")
        continue
    name, command = parts[2], parts[3].lstrip()
    if parts[0].strip() != "once":
        bad.append(f"mode is {parts[0].strip()!r}, not 'once' (no retries: fix the flake): {name[:80]}")
    if name.count("`") % 2:
        bad.append(f"unpaired backtick in the name (a | inside it?): {name[:80]}")
    if not command.startswith(RUNNERS):
        bad.append(f"command does not start with a runner: {command[:80]}")
pi = {}
for line in body.splitlines():
    parts = line.split("|", 3)
    if len(parts) < 4 or not parts[1].strip().isdigit() or int(parts[1]) >= 5: continue   # check.yml: SUITE_JOBS is 3 under shard 5, 1 from there on
    f = re.search(r"tools/checks/([\w.-]+)", parts[3]); path = f and pathlib.Path(__file__).with_name(f.group(1))
    text = path.read_text(errors="replace") if path and path.exists() and path.name != pathlib.Path(__file__).name else ""
    if "arch/arm64" in text and re.search(r'"make"|make -', text): pi.setdefault(int(parts[1]), []).append(f.group(1))
bad += [f"shard {k} runs these at once and each builds arch/arm64/kernel8.elf; leave one, move the rest to shard 5 or up: {', '.join(v)}" for k, v in pi.items() if len(v) > 1]
for b in bad:
    print("FAIL:", b)
if bad:
    sys.exit(1)
print(f"PASS: all {sum(1 for l in body.splitlines() if l.strip() and not l.lstrip().startswith('#'))} ci-suite rows split into mode, shard, name and a runnable command")

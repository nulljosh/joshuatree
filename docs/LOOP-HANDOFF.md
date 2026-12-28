# Joshua Tree loop handoff (2026-12-28, 08:10)

## What the loop is

Joshua's loop: work Joshua Tree towards 40, 50 and on to 100 (the eras are in `docs/ROADMAP.md`, Version plan). One PR at a time, auto-merged on green; each merge cuts a release the Pi pulls. It sets its own wakeups and stops only at 95% of the weekly limit (`~/.claude/usage.json`), when blocked on Joshua, or when told. Never pause early.

## Where things stand

- 30.68.0 is released: every copied app caught up. 30.69.0 (Davey and Echo, PR 1585) and 30.70.0 (Mailbag, branch `mailbag`) follow it, in that order.
- 40.0.0 is committed on local branch `release-40` (a6722ab9), not pushed. It waits until no copied app is behind and no app is missing.

## Next, in order

1. Merge 1585, then push `mailbag` and merge it. Check `/api/elah/plate?id=001` and `/api/davey` answer on the live site.
2. Rebase `release-40`, run `python3 tools/app-drift.py` (zero behind), push, PR, auto-merge, check the release and the live landing.
3. After 40: 37 to 39 when their gates pass, then 41 to 50.

## Restart prompt

```
/loop towards version 40-50 and 100 in joshuatree. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 95% stop (Joshua, 2026-12-20). Start from "Resume here" in docs/LOOP-HANDOFF.md, then Next, in order. Do the list under Next, starting at item 1. One PR at a time, every check from CLAUDE.md before it, auto-merge, then the release and the live landing checked. Majors (40, 50, 100) are Joshua's call: stop at a major gate and report. Never pause early; start the next item straight after a release. ultrathink
```

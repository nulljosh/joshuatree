# Joshua Tree loop handoff (2026-12-28, 02:10)

## What the loop is

Joshua's loop: work Joshua Tree towards 40, 50 and on to 100 (the eras are in `docs/ROADMAP.md`, Version plan). One PR at a time, auto-merged on green; each merge cuts a release the Pi pulls. It sets its own wakeups and stops only at 95% of the weekly limit (`~/.claude/usage.json`), when blocked on Joshua, or when told. Never pause early.

## Where things stand

- 30.67.0 is released. 40.0.0 is committed on local branch `release-40` (a6722ab9), not pushed.
- Joshua, 2026-12-28: catch up every copied app before 40 ships. Do not push `release-40` until then.
- Branch `app-catchup` (local, e4413ce4): nine of the 32 behind apps had nothing to port and are bumped. Airwell is ported (e28d78d3), PC screenshots passed; screenshot it in Pi dark mode before the PR. Comfrey and Melete are bumped too.

## Next, in order

1. Port what is left, content first, several apps a PR (jt-sync), with QEMU screenshots looked at, ship only A+: elah (engravings), talli, sighting, epiphany, kernel, nimble, scrounger, tocks, doorstock, jmux, portfolio, trippy, ringtails, vancouvervice, hohohorde, then whatever `python3 tools/app-drift.py` still names (fieldbook).
2. Davey and Echo (PR 1564, conflicting) and Mailbag (local branch `pi-mailbag`).
3. Rebase `release-40`, push, PR, auto-merge, check the release and the live landing.
4. After 40: 37 to 39 when their gates pass, then 41 to 50.

## Restart prompt

```
/loop towards version 40-50 and 100 in joshuatree. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 95% stop (Joshua, 2026-12-20). Start from "Resume here" in docs/LOOP-HANDOFF.md, then Next, in order. Do the list under Next, starting at item 1. One PR at a time, every check from CLAUDE.md before it, auto-merge, then the release and the live landing checked. Majors (40, 50, 100) are Joshua's call: stop at a major gate and report. Never pause early; start the next item straight after a release. ultrathink
```

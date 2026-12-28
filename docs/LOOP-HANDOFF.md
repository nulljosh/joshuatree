# Joshua Tree loop handoff (2026-12-28, 08:10)

## What the loop is

Joshua's loop: work Joshua Tree towards 40, 50 and on to 100 (the eras are in `docs/ROADMAP.md`, Version plan). One PR at a time, auto-merged on green; each merge cuts a release the Pi pulls. It sets its own wakeups and stops only at 95% of the weekly limit (`~/.claude/usage.json`), when blocked on Joshua, or when told. Never pause early.

## Where things stand

- Every app is on the Pi and every copy is current. 30.70.0 is released; 40.0.0 (talk first) is in its PR.

## Next, in order

1. Merge the 40.0.0 PR, then check the release, the live landing page and the major film.
2. 37 to 39 when their gates pass, then 41 to 50. 100 and the next major are Joshua's call.
3. Board tests are Joshua's: TESTING 201 to 208.

## Restart prompt

```
/loop towards version 40-50 and 100 in joshuatree. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 95% stop (Joshua, 2026-12-20). Start from "Resume here" in docs/LOOP-HANDOFF.md, then Next, in order. Do the list under Next, starting at item 1. One PR at a time, every check from CLAUDE.md before it, auto-merge, then the release and the live landing checked. Majors (40, 50, 100) are Joshua's call: stop at a major gate and report. Never pause early; start the next item straight after a release. ultrathink
```

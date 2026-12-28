# Joshua Tree loop handoff (2026-12-28, 12:20)

## What the loop is

Joshua's loop: work Joshua Tree towards 40, 50 and on to 100 (the eras are in `docs/ROADMAP.md`, Version plan). One PR at a time, auto-merged on green; each merge cuts a release the Pi pulls. It sets its own wakeups and stops only at 95% of the weekly limit (`~/.claude/usage.json`), when blocked on Joshua, or when told. Never pause early.

## Where things stand

- 40.0.0 (talk first) is released. After it: Cmd+F6 reads the front window (40.1.0), Notes draws Markdown (40.2.0) with Bold and Heading buttons (40.3.0), and Sheets is in (40.4.0, in its PR). 40.4.0 also fixes Notes, which stops on any note over about 100 bytes in 40.2.0 and 40.3.0.

## Next, in order

1. Merge 40.4.0, then check the release.
2. Charts for Sheets, then 43, Slides. Left for 41: heading sizes, italics, links, tables.
3. 37 to 39 when their gates pass. 100 and the next major are Joshua's call.
4. Board tests are Joshua's: TESTING 201 to 213.

## Restart prompt

```
/loop towards version 40-50 and 100 in joshuatree. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 95% stop (Joshua, 2026-12-20). Start from "Resume here" in docs/LOOP-HANDOFF.md, then Next, in order. Do the list under Next, starting at item 1. One PR at a time, every check from CLAUDE.md before it, auto-merge, then the release and the live landing checked. Majors (40, 50, 100) are Joshua's call: stop at a major gate and report. Never pause early; start the next item straight after a release. ultrathink
```

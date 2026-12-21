# Joshua Tree loop handoff (2026-12-21)

## What the loop is

Joshua's loop: work Joshua Tree towards 35, 40, 45, 50 and on to 100 (the eras are in `docs/ROADMAP.md`, Version plan). One PR at a time, auto-merged on green; each merge cuts a release the Pi pulls. It sets its own wakeups and stops only at 95% of the weekly limit (`~/.claude/usage.json`), when blocked on Joshua, or when told. Never pause early.

## Where things stand

**Resume here (2026-12-21).** Live: 30.19.2. Today: Samantha's own lips and blinks (30.18.0), voice mode, where she answers out loud (30.19.0), the trailer cut again (30.19.1), the mouse while her model comes (30.19.2), 30.19.3, which sends what you said beside the desktop, and 30.20.0, where the screen reader keeps each line of her voice on the card. Joshua tests on the board the same day and a second session takes his reports (its PRs are named for what he said: windows under the dock, full screen). So before starting an item, look at the open PRs and `git branch -r --sort=-committerdate`, and take one nobody has. One PR at a time still holds across sessions: wait for an open one to merge, or go first only if it has stood red with no new push. Next, in order, is the list in `docs/ROADMAP.md`: 40's talk first (the reader learning the whole dock ahead, then the voice walk of every app), then the phone build. Joshua (2026-12-21) wants every copied app up to date for each major: run `python3 tools/app-drift.py` and follow item 2 of the roadmap, one app a release. Her voice is ElevenLabs only: a synth built on 2026-12-21 was turned down by ear and is not in the tree, so do not build one again.

Turing runs 10.22.1 (`[[set NAME VALUE]]`, plans). Its worktree `~/Documents/turing-31-wt` can go once nothing is left on it.

Not tested on a real Pi: everything since 30.4.0, her own offline model, update over Wi-Fi, a real mail server. `docs/TESTING.md` 119 to 154 are owed.

Lessons from today:
- A serial line printed without `con_quiet` is drawn by the Console window: under Spotlight that changed the desktop (the Launchpad check caught it). Every new `uart_puts` that is not for the person starts with `con_quiet = 1`.
- An i386 check (`pdesync`) failed once on a PR that did not touch i386 and passed on rerun: a runner flake; `gh run rerun --failed` after the run ends.
- The Terminal closes Settings and Blackcomb, so a typed `sam` question never sees them. Anything for them by voice needs the voice-mode stand-in in its check.
- `read-long-files-check.py` and `auth-flow-check.py` failed together twice on GitHub because QEMU never answered, and passed on a rerun. The cause is not known; the next failure prints QEMU's own words.
- A film made from RGB must say which colours it uses, or browsers draw it greener than the page beside it (`TAG` in `hero.py`).
- A rendered brand kit must be looked at whole before it is sent: print-to-PDF drops backgrounds; `~/.local/bin/pagepdf` draws one tall page as the screen does.

## Next, in order

The list is in `docs/ROADMAP.md`, Next, in order. In short: 40's next slices (an offline voice for a screen reader, then its gate); the phone build in QEMU (Joshua: "mobile OS next"); 37 and 38 when the board can run `gpu test`; 39 once Joshua gives a token; then 41 to 50.

Worktrees to remove once merged: `jt-30`, `jt-301`, `jt-hear30`, `jt-tools31`, `jt-mem32`, `jt-see33`, `jt-plan34`, `jt-set35` (`jt-sam29` has uncommitted files: look first).

## Restart prompt

```
/loop joshuatree towards version 35, 40, 45, 50 and on to 100. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 95% stop (Joshua, 2026-12-20). Start from "Resume here" in docs/LOOP-HANDOFF.md, then Next, in order in docs/ROADMAP.md. One PR at a time, every check from CLAUDE.md before it, auto-merge, then the release and the live landing checked. Never pause early; start the next item straight after a release. ultrathink
```

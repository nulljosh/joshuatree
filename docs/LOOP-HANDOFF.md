# Joshua Tree loop handoff (2026-12-28, 00:19)

## What the loop is

Joshua's loop: work Joshua Tree towards 40, 50 and on to 100 (the eras are in `docs/ROADMAP.md`, Version plan). One PR at a time, auto-merged on green; each merge cuts a release the Pi pulls. It sets its own wakeups and stops only at 95% of the weekly limit (`~/.claude/usage.json`), when blocked on Joshua, or when told. Never pause early.

## Where things stand

**Resume here (2026-12-28, 00:19).** Live: 30.63.0 (your words show while you talk, the USB microphone stays, Restart works with her window open). Not yet confirmed on the real board. 30.64.0, the screen reader learning the dock ahead, is PR 1578: auto-merge on, CI queued, not merged or released yet. A bug found in review (half a voice clip could be kept for good) was fixed before merge. 30.65.0, hold F5 to talk over any app (a tap still reloads in Blackcomb), is committed on local branch `talk-key`, checks pass, not pushed. It goes up after 1578 merges. Turing's speech-to-text limit was raised to 30 a minute and deployed (not a joshuatree change). `docs/TESTING.md` opens with tonight's board list. PR 1564 (Davey and Echo, another session's) conflicts and needs a version above 30.64.0. 40, 50 and 100 are majors: Joshua decides them, and their gates need the board.

Lessons:
- A fetch stopped part-way (`nettask_stop`) or a dropped connection comes back from `tls_ask` as a short reply that looks fine. Check `net_abort` and `Content-Length` before keeping anything from it (30.64.0).
- A half-finished voice clip must never be kept. Fetch quietly in a small task, and save only a whole clip (30.64.0).
- A serial line printed without `con_quiet` is drawn by the Console window: under Spotlight that changed the desktop (the Launchpad check caught it). Every new `uart_puts` that is not for the person starts with `con_quiet = 1`.
- An i386 check (`pdesync`) failed once on a PR that did not touch i386 and passed on rerun: a runner flake; `gh run rerun --failed` after the run ends.
- The Terminal closes Settings and Blackcomb, so a typed `sam` question never sees them. Anything for them by voice needs the voice-mode stand-in in its check.
- `read-long-files-check.py` and `auth-flow-check.py` failed together twice on GitHub because QEMU never answered, and passed on a rerun. The cause is not known; the next failure prints QEMU's own words.
- A film made from RGB must say which colours it uses, or browsers draw it greener than the page beside it (`TAG` in `hero.py`).
- A rendered brand kit must be looked at whole before it is sent: print-to-PDF drops backgrounds; `~/.local/bin/pagepdf` draws one tall page as the screen does.

## Next, in order

1. Once 1578 has merged and released: push 30.65.0 as its own PR with all its commits, one push, then auto-merge.
2. 40's gate: a check that walks every app by spoken commands alone, through the voice-mode stand-in (`arm64-voicemode-check.py`). Fix what it cannot drive. The talk key it needs (F5 held) is 30.65.0. 40 itself is Joshua's call.
3. The reader reads more than the dock.
4. 41 to 50, the table order in `docs/ROADMAP.md`, one MINOR a slice.

## Restart prompt

```
/loop towards version 40-50 and 100 in joshuatree. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 95% stop (Joshua, 2026-12-20). Start from "Resume here" in docs/LOOP-HANDOFF.md, then Next, in order. Check the state of PR 1578 and branch talk-key first: merge and release 1578 before pushing 30.65.0. One PR at a time, every check from CLAUDE.md before it, auto-merge, then the release and the live landing checked. Majors (40, 50, 100) are Joshua's call: stop at a major gate and report. Never pause early; start the next item straight after a release. ultrathink
```

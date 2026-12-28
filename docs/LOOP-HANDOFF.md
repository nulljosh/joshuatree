# Joshua Tree loop handoff (2026-12-27)

## What the loop is

Joshua's loop: work Joshua Tree towards 35, 40, 45, 50 and on to 100 (the eras are in `docs/ROADMAP.md`, Version plan). One PR at a time, auto-merged on green; each merge cuts a release the Pi pulls. It sets its own wakeups and stops only at 95% of the weekly limit (`~/.claude/usage.json`), when blocked on Joshua, or when told. Never pause early.

## Where things stand

**Resume here (2026-12-27).** Live: 30.63.0 (your words show while you talk, the USB microphone stays, Restart works with her window open). 30.64.0, the screen reader learning the dock ahead, is PR 1578. Nothing after 30.28.0 has been judged on the board; `docs/TESTING.md` opens with tonight's list. PR 1564 (Davey and Echo, another session's) conflicts and needs a version above 30.64.0. 40 and 50 are majors: Joshua decides them, and their gates need the board.

Lessons:
- A fetch stopped part-way (`nettask_stop`) or a dropped connection comes back from `tls_ask` as a short reply that looks fine. Check `net_abort` and `Content-Length` before keeping anything from it (30.64.0).
- A serial line printed without `con_quiet` is drawn by the Console window: under Spotlight that changed the desktop (the Launchpad check caught it). Every new `uart_puts` that is not for the person starts with `con_quiet = 1`.
- An i386 check (`pdesync`) failed once on a PR that did not touch i386 and passed on rerun: a runner flake; `gh run rerun --failed` after the run ends.
- The Terminal closes Settings and Blackcomb, so a typed `sam` question never sees them. Anything for them by voice needs the voice-mode stand-in in its check.
- `read-long-files-check.py` and `auth-flow-check.py` failed together twice on GitHub because QEMU never answered, and passed on a rerun. The cause is not known; the next failure prints QEMU's own words.
- A film made from RGB must say which colours it uses, or browsers draw it greener than the page beside it (`TAG` in `hero.py`).
- A rendered brand kit must be looked at whole before it is sent: print-to-PDF drops backgrounds; `~/.local/bin/pagepdf` draws one tall page as the screen does.

## Next, in order

1. A talk key that works over any app. Voice only hears with her window in front (`boot.c` sends Space to the app in front), so after "open Notes" a voice-only person is stuck until F2. Proposed: hold F5, the microphone key on a Mac keyboard (Cmd+F5 stays the reader).
2. 40's gate: a check that walks every app by spoken commands alone, through the voice-mode stand-in (`arm64-voicemode-check.py`). Fix what it cannot drive.
3. The reader reads more than the dock.
4. 41 to 50, the table order in `docs/ROADMAP.md`, one MINOR a slice.

## Restart prompt

```
/loop joshuatree towards version 35, 40, 45, 50 and on to 100. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 95% stop (Joshua, 2026-12-20). Start from "Resume here" in docs/LOOP-HANDOFF.md, then Next, in order in docs/ROADMAP.md. One PR at a time, every check from CLAUDE.md before it, auto-merge, then the release and the live landing checked. Never pause early; start the next item straight after a release. ultrathink
```

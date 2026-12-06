# Joshua Tree loop handoff (2026-12-06, 6 AM)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. PRs merge themselves on green (`gh pr merge --auto --squash`), no reruns of real failures. Two Haiku agents at most, only when Joshua asks.

## Where things stand

Released: 15.6.0 (PR 1262), v16 step 3: `[[say]]` speaks from Turing. Turing 10.5.0 is live with `/api/spotify/page`.

In flight, branch `v16/spotify` in `../jt-btfix`: 15.7.0, v16 step 4, Spotify from the Pi through Turing.

## Next, in order

1. Land 15.7.0.
2. Version 16, step 7: delete `tools/claude-relay/` and the i386 Claude app, rewrite the 26 relay checks against a stand-in for Turing. YouTube (step 6) waits on Joshua's pick.
3. Board-night queue: weather and stock fetches off the syscall path, Blackcomb scroll lag, Wi-Fi frames over 2048 bytes, two LE devices at once.
4. Version 17: every core.

Known CI flake: samantha-fullscreen-check.py's caption fade is wall-clock stepped, so a loaded runner sees fewer frames. Fix with a guest-side fade marker, not a retry.

## Restart prompt

```
/loop joshuatree to v20. Each tick: check usage from the hook line; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan toward 20 (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 poster redesign and themes). One PR at a time, auto-merged on green, no reruns of real failures. A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. Update docs/LOOP-HANDOFF.md as state changes.
```

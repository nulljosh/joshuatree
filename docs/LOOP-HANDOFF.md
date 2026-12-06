# Joshua Tree loop handoff (2026-12-06, morning)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. PRs merge themselves on green (`gh pr merge --auto --squash`), no reruns of real failures. Two Haiku agents at most, only when Joshua asks.

## Where things stand

Released: 15.2.2 (a Pi's update fetches a kernel up to 5.9 MiB). PR 1258 carries 15.2.3 to 15.3.0 and merges itself on green: the house blue accent, `sam` asking Turing before any LAN relay search, and a first-boot welcome plus admin account on the Pi.

Next PR, branch `v15/bt-wake` in `../jt-btfix`, waits for 1258: 15.3.1 (the 15.1.2 code review's fixes: a Bluetooth-only Pi never stays dark, a sleeping Pi naps, a dead radio wakes nothing, wallpapers kept, `temp` reads the measured clock, brand marks blue), 15.4.0 (`perf`, the kernel benchmark on ARM), and this docs refresh.

Turing 10.3.0: Samantha's hosted model emits `[[open]]`, `[[calc]]` and `[[browse]]` for the Pi, not just notes and the light.

## Next, in order

1. Land `v15/bt-wake` after 1258: rebase on main (generated files take ours, then regenerate), PR, auto-merge.
2. Headline sync check (#1245), being root-caused on branch `fix/headline-sync` in `../jt-headline`.
3. Live smoke (#1238): `wallfx-check.py rain` never reaches the shell; WIP on `fix/live-smoke` in `../jt-flash`.
4. Version 16: speech to text and Spotify on the Pi, then delete `tools/claude-relay/`.
5. Board-night queue: weather and stock fetches off the syscall path, Blackcomb scroll lag, Wi-Fi frames over 2048 bytes, two LE devices at once.
6. Version 17: every core.

Known CI flake: samantha-fullscreen-check.py's caption fade is wall-clock stepped, so a loaded runner sees fewer frames. Fix with a guest-side fade marker, not a retry.

## Restart prompt

```
/loop joshuatree to v20. Each tick: check usage from the hook line; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan toward 20 (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 poster redesign and themes). One PR at a time, auto-merged on green, no reruns of real failures. A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. Update docs/LOOP-HANDOFF.md as state changes.
```

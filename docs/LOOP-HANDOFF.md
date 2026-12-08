# Joshua Tree loop handoff (2026-12-07, evening)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). Joshua confirms each major. Nothing may need the Mac. Headless only, replies of a line or two. PRs merge themselves on green (`gh pr merge --auto --squash`), no reruns of real failures. Agents only when Joshua asks.

## Where things stand

16.0.0 is the pull request this file ships in (branch `v16/no-relay`). Joshua said to release it on 2026-12-07 and will do the board test afterwards (TESTING.md step 49, Samantha with the Mac off). Before it: 15.13.2 (the book's word list and bookmarks) and 15.13.3, PR 1298 (today's desktop on the Nimbus photo).

In 16: the Mac relay, its tools and the PC's Claude app are gone, and the checks run against `tools/checks/turing_stub.py`. The landing film is new, shot on the Pi's desktop by `tools/film/shoot.py` (needs QEMU) and cut by `tools/film/build.py` from `tools/film/clips`. Hints in Depths, Bricks and Chess fit their line (`jt_text_hints`). The starter contact has a made-up number; the real one is still in the git history. There is no 15.13.4: its fixes are here.

The card in the Pi is a 16.0.0 test build off 15.9.2, not the release. `update` only takes a higher number (`newer()` in `update.c`), so that card refuses 16.0.0: it needs 16.0.1 or later, or one more flash.

## Built, waiting its turn: the cores share work

Branch `cores-share`, pushed, no pull request. `kernel/smpwork.h` splits one kernel job between every core behind a lock on all three ports, the wallpaper first, and `smp test` proves it. On GitHub the i386, x86-64, UEFI, desktop and Pi core checks passed on the same code. Its VERSION says 15.14.0 and its code comments too: after 16 is live, put its three newest commits on main as 16.1.0 (the two commits below them, 15.13.4, are already in 16), change those numbers, and run the generators.

## Next, in order

1. See 16 live: the release, `landing/version.txt`, the film, the book, the README badges.
2. 16.1.0, the cores share work (above). The Pi's card can take it with `update`.
3. The rest of 17: the PC's cores take app threads; the Pi's USB, Bluetooth and Wi-Fi polling on core 1 behind locks; a check that a busy app does not slow a key's echo. Then `smp test` on the board.
4. Samantha's own window: chat bubbles, a text box, a mic button, opened from her dock icon.
5. Our apps on the Pi (`/jt-sync`): Patois needs `JT_SYS_HTTP_GET` on arm64 and more than the 54 courses `worker.js` lets through. Then Keyrate, Clock and Toroid; then Melete, Scrounger, Airwell and Epiphany.
6. Sign-in shows the account names to pick from, then the password.
7. Windows: app windows slide their pixels when dragged, and can go under the dock.
8. Wi-Fi after a warm restart, gone once in several on 2026-12-06, cause unknown. The mouse too: `bt status` says whether the reconnect run gave up. Do not dial forever (PR 1272).
9. The Brick app has the Apps icon in Launchpad: give it its own.
10. Board list (TESTING.md 49 to 55), when Joshua has the Pi in front of him.
11. Clean up: remote branches `ci/v16-quick`, `ci/book-pdf`, `ci/icons`, `ci/film` and `ci/cores` are throwaways.

## Restart prompt

```
/loop joshuatree to v20. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan toward 20 (17 every core; 18 files anywhere; 19 any screen; 20 poster redesign and themes). One PR at a time, auto-merged on green, no reruns of real failures. Joshua confirms each major. Nothing may need the Mac, headless only, one-line replies, few background tasks. Update docs/LOOP-HANDOFF.md as state changes.
```

# Joshua Tree loop handoff (2026-12-07)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. PRs merge themselves on green (`gh pr merge --auto --squash`), no reruns of real failures. Two Haiku agents at most, only when Joshua asks.

## Where things stand

15.12.0 is the pull request this file ships in. It holds Samantha answering weather, time, date and "open X" on the Pi (`samlocal.h`), quieter answers, `echo`, held keys and drags in games (`JT_SYS_HELD`, `JT_EV_DRAG`), a Bluetooth link asked down to 11.25 to 15 ms, resizing from 5 px outside a window's edge, the Calendar tile centred, Coda, and a scheduler fix: an app that spends its turn drawing now gives the desktop its turn (`JT_SYS_WINDOW_POLL` in `arch/arm64/main.c`). Before, a game whose frame took 10 ms kept the Pi from reading any key. Waiting behind it: 15.12.1, branch `x86-64-uefi-cores` (a PC that boots through UEFI wakes every core, proven in QEMU), then 15.12.2, the plain-words book (PR 1247).

The card in the Pi is a 16.0.0 test build off 15.9.2, not a release. `update` only takes a higher number (`newer()` in `update.c`), so that card refuses every 15.x and 16.0.0 itself: it needs 16.0.1, or one more flash. Joshua was told not to run `update` yet.

Board night, 2026-12-06. Passed: hosted Samantha by voice (0.3 to 1.6 s, no Mac), the mouse after restarts, Notes saving, copy and paste, screen sleep, a wrong password, resizing by the inside corner. Wi-Fi was gone after one restart in several and back after the next, cause unknown: ask for a photo of `wifi` if it happens again. Window dragging lagged on a 48.7 ms link, and `gpu present on` did not help. Not reported yet: the cold start, sound from the jack, a real site in Blackcomb, the night left on.

Issues: 88 folded to about 20, one checklist issue per roadmap area plus the version-plan issues. PR 1272 (dial a lost mouse once a minute forever) was closed unmerged: review found it holds Wi-Fi every minute and stalls Wi-Fi rejoin and calendar sync.

## 16.0.0 in progress (branch `v16/no-relay`, worktree `../jt-v16`, local commits only)

Done and building clean: the bench, Mac backup and restore, YouTube and the in-page video player, the relay transport,
token, `/model` and `/effort` out of `arch/arm64/ask.c` (1251 lines); Spotify, voice and hearing on the service only;
[[app]] builds with plankc on the card or says it cannot; tls.c has no private anchor; `cardkeys.h` gone; card-keys.py
writes Wi-Fi, Samantha and Spotify only; `tools/spotify-login.py` replaces `spotify.py --login`.

Left, in order: `claude_cfg.sh` down to SAM_HOSTED_HOST/PORT (and the Makefile, .gitignore, flash-pi.sh lines);
`kernel/` (settings.c, settings_ui.c, syscall.c, kernel.c, kmain.c) and `user/claude.c`; delete `tools/claude-relay/`,
`tools/pi-bench.py` and the relay-only checks (backup, bench, cardkeys, claude-console, relay-discovery, youtube,
claude-relay, relay-api, relay-tts, ring3claude, spotify, stt, yt-fit, token-gate, pi-release-notoken) with their
ci-suite lines; move arm64-voice, arm64-voicemode, pi-actions, arm64-samfast and arm64-spotify onto a stub service
(the way arm64-sam-direct builds with SAM_HOSTED_HOST and TLS_TA) and cut the relay halves of sam-direct and
hear-direct; docs (ARCHITECTURE, ROADMAP, TESTING, book, CLAUDE.md); VERSION 16.0.0; refilm Samantha. Push once,
auto-merge off until Joshua's step 49 passes.

## Next, in order

1. Merge 15.12.0, then 15.12.1, then 15.12.2, each brought up to date with main first. 15.12.2 also needs `landing/book/joshua-tree-book.pdf` rebuilt.
2. Tell Joshua when and how to update the Pi.
3. Samantha's own window: chat bubbles, a text box, a mic button, opened from her dock icon. She talks back when spoken to.
4. Our apps on the Pi (`/jt-sync`): Patois needs `JT_SYS_HTTP_GET` on arm64 and more than the 54 courses `worker.js` lets through (151 on GitHub). Then Keyrate, Clock and Toroid; then Melete, Scrounger, Airwell and Epiphany, which only the PC has.
5. Sign-in shows the account names to pick from, then the password.
6. Once the book is live, send Joshua https://joshuatree.jaybulb.com/book/.
7. Windows: app windows slide their pixels when dragged, and can go under the dock.
8. Wi-Fi after a warm restart. The mouse too, if it goes again: `bt status` says whether the reconnect run gave up. Do not dial forever (PR 1272).
9. 16.0.0: the Pi can already write code, build apps, read a page and list files (`[[save]]`, `[[app]]`, `[[browse]]`, `[[list]]`, `[[read]]`); hosted Samantha never used them. The fix is in the Turing repo, and 16 needs it live first. Then merge `v16/no-relay` forward, the i386 half (the Claude app at slot 29 and its 41 indexes, relay rows in settings, `JT_POST_CLAUDE`, the relay-only checks and their ci-suite lines), step 49 on the board, refilm Samantha, VERSION 16.0.0, push once with auto-merge off.
10. 17: UEFI cores are 15.12.1. Left: the PC cores take work behind a lock, and `smp test` on all three ports.
11. Board-night queue (TESTING.md 51 to 53): two LE devices at once, Blackcomb scroll lag, Wi-Fi frames over 2048 bytes.

## Restart prompt

```
/loop joshuatree to v20. Each tick: check usage from the hook line; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan toward 20 (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 poster redesign and themes). One PR at a time, auto-merged on green, no reruns of real failures. A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. Update docs/LOOP-HANDOFF.md as state changes.
```

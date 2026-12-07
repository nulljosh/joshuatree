# Joshua Tree loop handoff (2026-12-06, night)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. PRs merge themselves on green (`gh pr merge --auto --squash`), no reruns of real failures. Two Haiku agents at most, only when Joshua asks.

## Where things stand

Released: 15.11.2. Being finished: 15.12.0, in `../jt-sam`, branch `sam/quiet-local`, rebased on 15.11.2 and pushed. It holds Samantha answering weather, time, date and "open X" on the Pi (`samlocal.h`), quieter answers, `echo`, held keys and drags in games (`JT_SYS_HELD`, `JT_EV_DRAG`), a Bluetooth link asked down to 11.25 to 15 ms, resizing from 5 px outside a window's edge with a double arrow, no per-call serial logging on the board, the Calendar tile centred, Coda (`user/quotes.c`, 107 lines from `tools/gen/gen_quotes_deck.py`) and the blue and silver Movies icon.

The card in the Pi is a 16.0.0 test build off 15.9.2, not a release. No more flashing: the board updates from GitHub with `update`. Joshua was told not to run it until we say when and how; `update` may see 15.12.0 as older than the card's 16.0.0, so check that first.

Board night, 2026-12-06. Passed: hosted Samantha by voice (0.3 to 1.6 s, no Mac), the mouse after restarts, Notes saving, copy and paste, screen sleep, a wrong password, resizing by the inside corner. Wi-Fi was gone after one restart in several and back after the next, cause unknown: ask for a photo of `wifi` if it happens again. Window dragging lagged on a 48.7 ms link, and `gpu present on` did not help. Not reported yet: the cold start, sound from the jack, a real site in Blackcomb, the night left on.

Issues: 88 folded to about 20, one checklist issue per roadmap area plus the version-plan issues. PR 1272 (dial a lost mouse once a minute forever) was closed unmerged: review found it holds Wi-Fi every minute and stalls Wi-Fi rejoin and calendar sync.

## Next, in order

1. Ship 15.12.0. Run games, bt, both calicon checks, ring3quotes and agent, and look at the Calendar tile on the Pi and the PC. Commit `arch/arm64/bt.c`, `tools/checks/arm64-bt-check.py`, `art/icons/movies.png` and `kernel/icon_art.h`. Then VERSION, the book lines, GUIDE ("What to ask her"), TESTING, the generators, and new README and landing shots with the new Movies icon.
2. Tell Joshua when and how to update the Pi.
3. Samantha's own window: chat bubbles, a text box, a mic button, opened from her dock icon. She talks back when spoken to.
4. Our apps on the Pi (`/jt-sync`): Patois needs `JT_SYS_HTTP_GET` on arm64 and more than the 54 courses `worker.js` lets through (151 on GitHub). Then Keyrate, Clock and Toroid; then Melete, Scrounger, Airwell and Epiphany, which only the PC has.
5. Sign-in shows the account names to pick from, then the password.
6. The book in plain words, PR 1247, in `../jt-book` (rebased, not pushed): fix chapter 8's weather example and its follow-up claim, push, check it is live, send Joshua https://joshuatree.jaybulb.com/book/.
7. Windows: app windows slide their pixels when dragged, and can go under the dock.
8. Wi-Fi after a warm restart. The mouse too, if it goes again: `bt status` says whether the reconnect run gave up. Do not dial forever (PR 1272).
9. 16.0.0: hosted Samantha has to cover what the relay did (write code, build apps, read a page, list files) and step 49 has to pass on the board. Then the i386 half (the Claude app at slot 29 and its 41 indexes, relay rows in settings, `JT_POST_CLAUDE`, the relay-only checks and their ci-suite lines), refilm Samantha, VERSION 16.0.0, push once with auto-merge off.
10. 17: `smp test` on all three ports, then efi.c saves the RSDP into handoff.h and arch/x86_64/smp.c follows the XSDT.
11. Board-night queue (TESTING.md 51 to 53): two LE devices at once, Blackcomb scroll lag, Wi-Fi frames over 2048 bytes.

## Restart prompt

```
/loop joshuatree to v20. Each tick: check usage from the hook line; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan toward 20 (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 poster redesign and themes). One PR at a time, auto-merged on green, no reruns of real failures. A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. Update docs/LOOP-HANDOFF.md as state changes.
```

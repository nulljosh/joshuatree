# Joshua Tree loop handoff (2026-12-06, afternoon)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. PRs merge themselves on green (`gh pr merge --auto --squash`), no reruns of real failures. Two Haiku agents at most, only when Joshua asks.

## Where things stand

Released: 15.9.3 (PR 1271), the Bluetooth and update clips on the wave wallpaper. The card holds `v16/no-relay` rebased on 15.9.2, ready for TESTING.md step 49. After this card, no more flashing: the board updates from GitHub releases with `update` (Joshua, 2026-12-06).

Issues: 88 folded to about 20, one checklist issue per roadmap area plus the version-plan issues. PR 1272 (dial a lost mouse once a minute forever) was closed unmerged: review found it holds Wi-Fi every minute and stalls Wi-Fi rejoin and calendar sync.

## Next, in order

1. The mouse gone after warm reboots, and the saver with it (ROADMAP, Next 1). Find whether the radio failed (`FAILED`, the 10 ms `BT_ON` low) or the reconnect run gave up, from code and QEMU, before changing the run.
2. 16.0.0: step 49 on the board, then the i386 half (the Claude app at slot 29 and its 41 indexes, relay rows in settings, `JT_POST_CLAUDE`, the relay-only checks and their ci-suite lines), refilm Samantha, VERSION 16.0.0, push once with auto-merge off, merge after step 49.
3. 17: `smp test` on all three ports, then efi.c saves the RSDP into handoff.h and arch/x86_64/smp.c follows the XSDT.
4. Board-night queue (TESTING.md 51 to 53): two LE devices at once, Blackcomb scroll lag, Wi-Fi frames over 2048 bytes.

## Restart prompt

```
/loop joshuatree to v20. Each tick: check usage from the hook line; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan toward 20 (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 poster redesign and themes). One PR at a time, auto-merged on green, no reruns of real failures. A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. Update docs/LOOP-HANDOFF.md as state changes.
```

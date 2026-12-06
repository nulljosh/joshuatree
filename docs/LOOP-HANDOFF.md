# Joshua Tree loop handoff (2026-12-05, 23:10 MST)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. Merge on green, no reruns of real failures. Two Haiku agents at most, only when Joshua asks.

## Where things stand

- 15.1.2 shipped 2026-12-06 06:04 UTC (PR 1250): the saver with Bluetooth-only input, Dunes on pre-15.1 cards, `gpu test` repaints, full CPU speed at boot (`temp` ends with `cpu N MHz`), the blue accent `#0062cc`. Joshua runs `update` on the board.
- 15.2.0, PR 1251 from `v16/sam-direct` (worktree `../jt-samdirect`): Samantha with no Mac. Step 1 of v16. HELD, not merged: the code review found it sends the Pi's status and history to the public Worker, loses [[actions]] on a dev card with a relay (the Worker is tried first), wipes the history on one failed turn, ignores /model and /effort, cuts her own answers to 1500 characters, and drops a bad SAMANTHA.TXT silently. Fix those on the branch, push once, then merge.
- 15.1.3, PR from branch `board-polish` (worktree `joshuatree/.claude/worktrees/agent-a99dc6c817e5b81d5`), shipped before 15.2.0 so Joshua's reflash gets a working `update`:
  - the Pi trusts Let's Encrypt's Root YR and Root YE (`arch/arm64/certs/isrg-root-y*.pem`). GitHub's release downloads moved to a chain ending at Root YR, so `update` said "the release could not be reached" on the board. `tls-roots-check.py` fails without them. Old cards cannot update over the air past this: Joshua reflashes once with 15.1.3;
  - Stocks' row and detail both show the day change (`arm64-stocks-check.py`);
  - Launchpad lists Files once, 29 cells (`arm64-launchpad-check.py`).
- Turing 10.1.6 shipped: small talk answers again, chat cached 5 minutes.
- Launchpad clipped off the left edge on the board: QEMU at 1920x1080 centres it, so it needs the Pi's boot log (framebuffer mode).
- After a Haiku agent hands back, `pgrep -x sleep` and kill strays (one left 32 sleep shells, 2026-12-05).

## Board night, 2026-12-05 (15.1.1 card)

Passed: GPU `gpu test` 6 of 6 (cpu 7.1 ms, V3D 6.3 ms a frame), the saver (USB keyboard), Bluetooth mouse re-paired, Weather, Notes across a restart, Spaces, Calculator, Sleep, Photos' empty state, Stocks, Launchpad, `update` reaching the release, `temp` 52.5 C, Dunes after a restart, nimble.
Found, queued in this order:
1. Lag everywhere: the 600 MHz clock (fixed in 15.1.2). `sched` said 808 ms: Weather and Stocks fetch over HTTPS inside the `jt_feed` syscall (`arch/arm64/feeds.c`, `browser_get`), so the whole Pi waits on the TLS handshake. Make feed fetches run from the main loop, not the syscall.
2. Blackcomb's scroll on en.wikipedia.org lags and once froze the Pi (with `gpu present on`; still slow with it off). Recheck at full speed, then profile the scroll redraw.
3. Wi-Fi drops frames over 2048 bytes (`wifi: dropped a frame of 2208 bytes`, `F2_FRAME_MAX` in `arch/arm64/wifi_proto.h`, `frame[2048]` in wifi.c). Likely why `sam` sometimes "did not answer". Probably A-MSDU or a glom: read brcmfmac before raising the cap.
4. Two Bluetooth LE devices at once: the Pi holds one LE link, so a Logitech LE keyboard cannot pair while the LE mouse is up. `bt find` (classic) only saw the TV.
5. Launchpad's seven terracotta tiles: ask Joshua whether they go blue (he said "no more reds, only blues" for the landing).
6. nimble cited the wrong source for "capital of France" (nimble repo, not the OS).
7. Samantha fully offline (a small model read from the card), after v16.

## Restart prompt

```
/loop joshuatree to v20. Each tick: check usage from the hook line; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: 15.1.3 (board-polish) merged, then fix and merge 15.2.0 (PR 1251, review findings in the handoff) and flash Joshua's card when he says it is in, then docs/LOOP-HANDOFF.md's board-night queue, then the Version plan toward 20. One PR at a time, merged on green, no reruns of real failures. Never the Mac relay, never ask Joshua to test, headless only, one-line replies.
```

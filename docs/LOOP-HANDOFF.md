# Joshua Tree loop handoff (2026-12-05, 23:10 MST)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. Merge on green, no reruns of real failures. Two Haiku agents at most, only when Joshua asks.

## Where things stand

- PR 1250, 15.1.2, branch `saver-blue`: a background job merges it on green, then waits for the signed release. Then tell Joshua he can run `update` and `update install` on the Pi (his card is 15.1.1 and trusts CI's key). It holds:
  - the saver with Bluetooth-only input (`bt_can_wake`: mouse connected or redialling, or the saved classic keyboard);
  - pre-15.1 cards start on Dunes (`look=1` in SETTINGS.TXT and ~/WALL.TXT);
  - `gpu test` repaints (`desk_redraw`), it tore a title bar on the board;
  - full CPU speed: `heat_full_speed` sets the ARM clock to its maximum at boot (the Pi ran at 600 MHz); `temp` ends with `cpu N MHz`;
  - the brand accent is blue `#0062cc` (`#4da3ff` dark), `TILE_ACCENT = #b5502c` for the kernel tiles.
- Next PR, 15.2.0, worktree `../jt-samdirect`, branch `v16/sam-direct` (not pushed): Samantha with no Mac, rebased on 15.1.1 with host and QEMU checks green. After 1250 merges: rebase on main, take main's generated files, set VERSION 15.2.0, run `tools/gen/inject-landing-facts.py`, `tools/gen/testing-doc.py`, `tools/gen/gen-book.py`, push once, open ready, merge on green. Step 1 of v16.
- Agents running (Haiku, worktrees): `board-polish` in joshuatree (Stocks row vs detail percent, Launchpad off the left edge, Files and Finder listed twice; no VERSION change, no PR) and `fix/chat-lookup` in turing (every real /api/chat question answers "couldn't find anything"; chat answers cached 24 h). Review each, then ship: board-polish as the PR after 15.2.0; Turing deployed with `wrangler deploy` after review.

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
/loop joshuatree to v20. Each tick: check usage from the hook line; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: PR 1250 (15.1.2) merged and released, then tell Joshua to run update. Then 15.2.0 from ../jt-samdirect, then review the board-polish and turing agents' branches, then docs/LOOP-HANDOFF.md's board-night queue, then the Version plan toward 20. One PR at a time, merged on green, no reruns of real failures. Never the Mac relay, never ask Joshua to test, headless only, one-line replies.
```

# Joshua Tree loop handoff (2026-12-05, 23:10 MST)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. Merge on green, no reruns of real failures. Two Haiku agents at most, only when Joshua asks.

## Where things stand (2026-12-06, 00:05 MST)

Shipped tonight: 15.1.3 (PR 1252, Root YR/YE so `update` reaches GitHub), 15.1.4 (PR 1253, ARM shards MAKEFLAGS=-j$(nproc), Stocks hint, landing "Its own HTTPS" tile). The dev card holds 15.1.4 (flashed 2026-12-06). Turing 10.1.7 (PR 148) merged. QA of 15.1.4 in QEMU passed: Launchpad one Files, `update` reads the real release, Stocks day change, arm64-samapp and arm64-sambuild.

Ship order, one PR at a time, merge on green:
1. Roadmap, PR 1254 (`docs/roadmap-tidy`, worktree `../jt-roadmap`): tidy plus 21 to 100 as ten eras with a gate each. A watcher merges it on green.
2. 15.2.0, PR 1251 (`v16/sam-direct`, worktree `../jt-samdirect`): review fixes committed, not pushed. Rebase on main after 1254 (ROADMAP.md conflicts: take main, re-add 1251's lines), VERSION 15.2.0, regenerate, push once.
3. Blue sweep (a Haiku agent is on it in worktree `../jt-blue`, branch `ui/blue-accent`, local commits only): Joshua said "blues over reds". The Pi's default terracotta #b5502c (about 40 uses: Launchpad selection and tiles, Settings tiles, Calendar band, game art) goes blue. The landing is already blue.
4. Then the caption-fade flake, the demo-job retries, ccache seeding, the board-night queue below, then the Version plan.

Known CI flake: samantha-fullscreen-check.py's caption fade ("went from full to nothing in 1 in-between polls") failed once on 1251's shard 4 (three checks at once). Its QMP cont/stop stepping is wall-clock, so a loaded runner gets coarse steps and the guest draws fewer fade frames. Fix with a guest-side fade marker, not a retry.

Turing: 10.1.6 shipped (small talk). 10.1.7, PR 148: "hi, I am Josh" gets "Nice to meet you, Josh." A watcher merges it on green; deploy.yml deploys.

QA 2026-12-05 (sheet sent to Joshua): desktop, Launchpad, `update` in QEMU, Stocks, live landing all pass.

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
/loop joshuatree to v20. Each tick: check usage from the hook line; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the ship order in docs/LOOP-HANDOFF.md (15.1.3, 15.1.4 CI speedup, roadmap tidy, 15.2.0 with its review fixes, the blue sweep), then docs/LOOP-HANDOFF.md's board-night queue, then the Version plan toward 20. One PR at a time, merged on green, no reruns of real failures. Never the Mac relay, never ask Joshua to test, headless only, one-line replies.
```

### Queued after the blue sweep (found 2026-12-06 00:15)
- Live smoke (#1238): `wallfx-check.py rain` types `weatherfx rain` but it never reaches the shell (no `weatherfx:` on serial). WIP on branch `fix/live-smoke` in `../jt-flash` (local): a `weather_fx_force` so a live fetch cannot undo the knob. `satellite-wallpaper-check.py`: kernel JPEG hash differs from PIL's, likely the runner's libjpeg moved.
- Code review of 15.1.2 (all real, all board-visible):
  1. `arch/arm64/boot.c:542`: with a saved BT keyboard the dark screen never naps and runs at full clock. Use `bt_can_wake()` only in `input_present()`.
  2. `arch/arm64/bt.c:952`: BT-mouse-only Pi can go dark for good once RETRY gives up after 30 tries. Wake the screen when the run gives up.
  3. `arch/arm64/gpu.c:329`: `gpu test` leaves Settings, Spotlight, Calculator etc. open but undrawn.
  4. `arch/arm64/settings.c:195`: a Park wallpaper picked on 15.1.0/15.1.1 resets to Dunes.
  5. Nits: `temp` reads the asked clock (use 0x00030047), no check for bt_can_wake or the gpu repaint, landing marks still #b5502c.

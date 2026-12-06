# Joshua Tree loop handoff (2026-12-05, 23:10 MST)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. Merge on green, no reruns of real failures. Two Haiku agents at most, only when Joshua asks.

## Where things stand (2026-12-05, 23:45 MST)

Ship order, one PR at a time, merge on green:
1. 15.1.3, PR 1252 (branch `board-polish`, worktree `joshuatree/.claude/worktrees/agent-a99dc6c817e5b81d5`): the Pi trusts Let's Encrypt Root YR and YE (`update` reaches GitHub again, proven in QEMU against the real release), Stocks day change, Launchpad lists Files once. A background watcher merges it on green and waits for the release. Then tell Joshua the card can go in, and flash with the flash-card skill only when he says it is in (one last reflash; after it `update` works over the air).
2. 15.1.4, branch `ci/parallel-arm-make` (worktree `../jt-ci`, committed, not pushed): ARM shards build with MAKEFLAGS=-j$(nproc) (locally 32 s to 12 s a check) and the Stocks hint fits at 800x600. Rebase on main, VERSION 15.1.4, regenerate, push, measure with `~/.claude/skills/ci/scripts/audit.py --branch ci/parallel-arm-make --runs 5 --compare ~/.claude/ci-audits/nulljosh__joshuatree/before-2026-12-06.json`. Baseline: PR result p50 16.2 min, p95 26.2 min; ARM shards run about 170 checks one at a time, most cleaning and rebuilding arch/arm64.
3. Roadmap tidy, branch `docs/roadmap-tidy` (worktree `../jt-roadmap`, committed, not pushed): docs/ROADMAP.md 550 to 238 lines, version plan on top, CLAUDE.md pointer fixed. Prose only, no VERSION bump.
4. 15.2.0, PR 1251 (`v16/sam-direct`, worktree `../jt-samdirect`): review fixes committed (e77eee46), not pushed. No Pi status to the public default; a dev card with a relay token and no SAMANTHA.TXT keeps the relay first; a failed turn pops only itself; answers kept whole to 4 KB; bad SAMANTHA.TXT said and never falls back to the public host; /model and /effort say relay only; per-session /status. sam-direct-check, arm64-sam-direct-check (new scenarios d and 4), model, samtui, console, samfast, cardkeys, llm, pi-actions and notoken checks pass locally. Rebase on main (take main for generated files, regenerate), push once, merge on green.
5. Blue sweep: Joshua said "blues over reds". The Pi's default terracotta #b5502c (about 40 uses: Launchpad selection and tiles, Settings tiles, Calendar band, game art) goes blue. The landing is already blue.
6. Then the board-night queue below, then the Version plan.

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

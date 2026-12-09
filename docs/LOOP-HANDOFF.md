# Joshua Tree loop handoff (2026-12-09)

## What the loop is

Joshua's current target is 18 (2026-12-08). Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). Joshua confirms each major. Nothing may need the Mac. Headless only, replies of a line or two. PRs merge themselves on green (`gh pr merge --auto --squash`), no reruns of real failures. Agents only when Joshua asks.

## Where things stand

Saved 2026-12-09, 14:15 MST. Joshua asked for 17 (`/loop to v17`) and left the call to Claude: 17.0.0 ships the gate's QEMU half (every core awake and sharing kernel work on all three ports, the Pi's cores 1 to 3 running apps), before the board half, as 16 did. 16.6.0 (PR 1307: Epiphany Autopilot, Keyrate, Toroid, the drift tracker) merges first, then 17.0.0 from branch `v17-every-core`. Turing is at 10.7.2.

Owed for 17, on a runner (this Mac has no Pillow or numpy, and headless Chrome hangs here): the landing film for 17 (`tools/film/build.py`; `film-major-check.py` only warns) and the book PDFs (`gen-book.py --pdf`). Both are 17.0.1.

In 16: the Mac relay, its tools and the PC's Claude app are gone, and the checks run against `tools/checks/turing_stub.py`. `tools/film/build.py` cuts the landing film; 16.0.1 replaced 16's. Hints in Depths, Bricks and Chess fit their line (`jt_text_hints`). The starter contact has a made-up number; the real one is still in the git history. There is no 15.13.4: its fixes are here.

The card in the Pi is a 16.0.0 test build off 15.9.2, not the release. `update` only takes a higher number (`newer()` in `update.c`), so that card refuses 16.0.0 but takes 16.0.1 or later with `update`.

## In 16.1.0: the cores share work

`kernel/smpwork.h` splits one kernel job between every core behind a lock on all three ports, the wallpaper first, and `smp test` proves it. The Pi's 16.0.0 test card can take this one with `update`.

## In 16.2.0: Samantha does it

Joshua asked for a QA of her with screenshots until A+. Plain speech, notes, reminders and the volume are handled on the Pi (`samlocal.h`), the release image carries plankc, and Turing 10.7.x writes the apps with a drawing kit and five examples (`web/plank_kit.js` there). `tools/film/sam-live.py` takes the pictures against the live service: run it in a throwaway workflow, look at every picture. Board step: TESTING.md 58.

## In 16.3.0 to 16.5.0: our apps, kept current

`tools/apps-upstream.json` records the upstream commit each copied app caught up with; `python3 tools/app-drift.py` counts the commits since, stalest first, `--log APP` lists them and `--bump APP` marks one caught up. Epiphany's Simulator is Autopilot (`/api/trend` in `worker.js`, SSO or BIL by SPY's 200-day average). Keyrate scores by the real app's `tests/vectors.json` (copied as `tools/checks/keyrate-vectors.json`) and shows the five worst keys. Toroid has the real one's six patterns and speed, and is caught up.

## Next, in order

1. Ship 16.6.0 (PR 1307), then 17.0.0 (`v17-every-core`: merge main, regenerate, PR, auto-merge). Then 17.0.1: the film and the book PDFs on a runner. Check the release image carries plankc.
   - Samantha from A- to A+, in Turing 10.7.3 (`web/plank_kit.js`), not written: add the example helpers a program forgot to define (field, has, two, now, money), join lines that end mid-expression, no dark digits on a dark window, no touching buttons or words, a colon in M:SS, capital titles, "$" only for money, a Pong example.
   - No check builds her app while an account is signed in.
2. 17.x, every core takes apps: the PC's cores take app threads (each AP its own GDT, TSS and LAPIC timer; a lock around syscalls); per-core run queues; the Pi's USB, Bluetooth and Wi-Fi polling on core 1 behind locks; a check that a busy app does not slow a key's echo. Without QEMU or ld.lld on this Mac, iterate on a throwaway `ci/` branch. Then `smp test` on the board.
3. Samantha's own window: chat bubbles, a text box, a mic button, opened from her dock icon.
4. Our apps: run `python3 tools/app-drift.py` and port the stalest (Epiphany: alerts, then the map as a list; Keyrate: the 1,000-word list and quotes). On the Pi (`/jt-sync`): Patois needs `JT_SYS_HTTP_GET` on arm64 and more than the 54 courses `worker.js` lets through; then Clock; then Melete, Scrounger, Airwell. Each new copy gets a row in `tools/apps-upstream.json`.
5. Sign-in shows the account names to pick from, then the password.
6. Windows: app windows slide their pixels when dragged, and can go under the dock.
7. Wi-Fi after a warm restart, gone once in several on 2026-12-06, cause unknown. The mouse too: `bt status` says whether the reconnect run gave up. Do not dial forever (PR 1272).
8. The Brick app has the Apps icon in Launchpad: give it its own.
9. Board list (TESTING.md 49 to 55), when Joshua has the Pi in front of him.

## Restart prompt

```
/loop joshuatree to version 18. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan toward 20 (17 every core; 18 files anywhere; 19 any screen; 20 poster redesign and themes). One PR at a time, auto-merged on green, no reruns of real failures. Joshua confirms each major. Nothing may need the Mac, headless only, one-line replies, few background tasks. Update docs/LOOP-HANDOFF.md as state changes.
```

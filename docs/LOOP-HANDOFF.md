# Joshua Tree loop handoff (2026-12-09)

## What the loop is

Joshua's current target is 18 (2026-12-08). Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (17 every core; 18 files anywhere; 19 any screen; 20 themes; the poster redesign was dropped on 2026-12-09). Joshua confirms each major. Nothing may need the Mac. Headless only, replies of a line or two. PRs merge themselves on green (`gh pr merge --auto --squash`), no reruns of real failures. Agents only when Joshua asks.

## Where things stand

Saved 2026-12-09, 19:15 MST. Joshua's loop: `/loop to v20`, watching usage (stop at 75% weekly). Merged: 17.0.0 every core (PR 1308), 17.0.1 CI's apt cache keyed by the installed set (PR 1309). The queue, each its own PR, auto-merged on green, replayed onto main by cherry-picking each branch's own commits and regenerating the version files; the roadmap's **Latest** line must stay within 20 characters (`landing-headline-check.sh`, the phone's hero readout), which 17.1.0's first run missed:
17.1.0 `board`, the board checks in one word (PR 1310). 17.2.0 `stick run`, an app from a stick a Mac formatted. 18.0.0 files anywhere. 18.1.0 a second monitor mirrors the first (`screens`). 18.2.0 Poster, a wallpaper of flat shapes, the first step of 20. 18.2.1 the daily smoke test asks the real Turing the Pi's way (`arm64-sam-direct-check.py --live`: HTTPS to `turing.jaybulb.com`, "what is 2 plus 2", the 4 from her words or her calc tool), so Turing's daily changes cannot break the Pi unseen. 18.3.0 Keyrate's drill. 18.4.0 Epiphany's price and move alerts. 18.5.0 Keyrate's lessons, home row first, the next key lit and its finger named. 18.6.0 Epiphany's map as a list: the past day's earthquakes near the machine (`/api/quakes`). 18.7.0 its weather warnings, Environment Canada's or the US Weather Service's (`/api/wxalerts`). 18.8.0 Keyrate's lengths: 15, 30 or 60 seconds, 25 or 50 words, a best for each. 18.9.0 its punctuation and numbers (up). 18.10.0 its 200 list (down). 18.11.0 your own text, pasted (Ctrl+V). 18.11.1 Epiphany's fired alerts in its own window; TESTING 63 to 65 in the web demo. 18.11.2 the second screen keeps mirroring while the GPU presents. 18.12.0 Themes, the first: Settings, Display, Theme, Light or Dark, the menu bar first (`arch/arm64/theme.h`). 18.12.1 the guide and README brought up to 18.12. 18.13.0 dark window frames and Auto (Dark from 19:00 to 07:00). 18.14.0 the dark dock. 18.15.0 JT_SYS_THEME (418) and dark Stocks, the first app. 18.16.0 dark Reminders. 19.0.0 Any screen, released before the two-monitor board test on Joshua's word (2026-12-09): Settings' Second screen (Mirror or Off), every Pi app opens hires (Coda, Photos and Movies were the last; `arm64-hires-apps-check.py`), and dark Mail. 19.1.0 dark Notes and its phone keyboard (`jt_osk_draw_dark`; on i386 Notes stays Light, the PC has no JT_SYS_THEME). 19.2.0 dark Calendar and Weather (a night sky; Calendar stays Light on i386). 19.3.0 dark Music (the playing song in a lighter accent; Light on i386). 19.4.0 dark Books, the library and the reader. 19.5.0 dark Photos, the grid (the viewer was dark already). 19.6.0 dark Files (document icons keep their white page). 19.7.0 dark Coda (a deep green right answer, a deep red miss). 19.8.0 dark Movies, the list and the bar (full screen stays the black stage). 2026-12-10: a session's kernel panic (WindowServer watchdog, nothing lost); PR 1319 failed twice on arm64-stocks-check.py's dark steps because Settings closes every app when it opens (`app_kill("closed for Settings")`), so Stocks was never open behind it; the check now reopens Stocks in Dark (aab29897). Versions now: a major per roadmap milestone, a minor per feature, a patch per fix; one release can carry several features. 18.14.1 rebalanced the 11 CI shards from three green runs (the slowest went from 1268 s of checks to 996 s); never dispatch a full tip run or tile retakes while a PR is in CI, the account has about 20 runners and one Boot check run takes 15 of them. Also queued first: 18.3.1, the map redrawn, `docs/timeline.svg`, `docs/MONEY.md` back, 20 is themes only. 18.4.0's alert examples use AAPL, a ticker in Epiphany's pool of 40 (SPY is not, so `SPY ABOVE 600` answered unknown_ticker and failed CI).

Before shipping, every check the suite lists was run on this Mac against the tip: all that can run here pass; the rest need Pillow, `ld.lld`, QEMU or Playwright, and fail the same way on main.

Owed on the board, Joshua's: TESTING.md 49 to 70, above all 59 (`board`), 60 (a Mac stick), 61 (two monitors, the 19 gate), 62 (Poster), 66 (Keyrate's lengths), 67 (its punctuation), 68 (its 200 list) and 69 (your text). 70 to 87 (the dark menu bar, dark windows and Auto, the dark dock, dark Stocks, dark Reminders, the second screen off, Coda, Photos and Movies at 2x, dark Mail, dark Notes, dark Calendar and Weather, dark Music, dark Books, dark Photos, dark Files, dark Coda, dark Movies). 63 to 65 (Epiphany's alerts, earthquakes and weather warnings) are in the web demo, not the board: Epiphany is in the PC build only, since the Pi has no HTTP call for apps (18.11.1 found this; its alerts now show in its own window).

In 16: the Mac relay, its tools and the PC's Claude app are gone, and the checks run against `tools/checks/turing_stub.py`. `tools/film/build.py` cuts the landing film; 16.0.1 replaced 16's. Hints in Depths, Bricks and Chess fit their line (`jt_text_hints`). The starter contact has a made-up number; the real one is still in the git history. There is no 15.13.4: its fixes are here.

The card in the Pi is a 16.0.0 test build off 15.9.2, not the release. `update` only takes a higher number (`newer()` in `update.c`), so that card refuses 16.0.0 but takes 16.0.1 or later with `update`.

## In 16.1.0: the cores share work

`kernel/smpwork.h` splits one kernel job between every core behind a lock on all three ports, the wallpaper first, and `smp test` proves it. The Pi's 16.0.0 test card can take this one with `update`.

## In 16.2.0: Samantha does it

Joshua asked for a QA of her with screenshots until A+. Plain speech, notes, reminders and the volume are handled on the Pi (`samlocal.h`), the release image carries plankc, and Turing 10.7.x writes the apps with a drawing kit and five examples (`web/plank_kit.js` there). `tools/film/sam-live.py` takes the pictures against the live service: run it in a throwaway workflow, look at every picture. Board step: TESTING.md 58.

## In 16.3.0 to 16.5.0: our apps, kept current

`tools/apps-upstream.json` records the upstream commit each copied app caught up with; `python3 tools/app-drift.py` counts the commits since, stalest first, `--log APP` lists them and `--bump APP` marks one caught up. Epiphany's Simulator is Autopilot (`/api/trend` in `worker.js`, SSO or BIL by SPY's 200-day average). Keyrate scores by the real app's `tests/vectors.json` (copied as `tools/checks/keyrate-vectors.json`) and shows the five worst keys. Toroid has the real one's six patterns and speed, and is caught up.

## 20's film

Prepared 2026-12-10: `tools/film/shoot.py` has a `dark` scene (Settings turns Theme to Dark on camera, then Notes, Reminders and Stocks open dark, then Mission Control). After 20.0.0 is on main, push a commit with `[film]` (landing-shots.yml) to shoot and cut it on a runner, never QEMU on this Mac. The cut, per Joshua's direction: full screen, quick shots, all current; light to dark match cuts on the beat; it ends on "Joshua Tree 20". Swap the old `notes` and `weather` shots in `tools/film/build.py`'s SHOTS for `dark@...` cuts once the clip exists.

## Next, in order

0. Settings beside apps, as on macOS, Windows and GNOME: today Settings, the Clock, the Browser and Brick are kernel-drawn and close every app when they open (`app_kill`). Let Settings open over app windows so a theme change repaints open apps live.
1. Ship the queue above in order. Then 19, Any screen: its gate is two monitors on the Pi (board only), so the QEMU half to build first is every app sharp at 2x on a bigger virt screen; then the Pi's second HDMI port (the HVS's second output). 20 is themes only: three to five whole-system themes in Settings and a dark mode (Joshua dropped the poster redesign on 2026-12-09). 18.12.0 started it with the menu bar, 18.13.0 the window frames and Auto, 18.14.0 the dock, 18.15.0 the first app (Stocks, through `jt_dark()`), 18.16.0 Reminders, 19.0.0 Mail; next the other Pi apps one per release, each with its palette added to arm64-theme-check.py's APPS through a syscall like JT_SYS_ACCENT.
2. 17.x, every core takes apps: the PC's cores take app threads (each AP its own GDT, TSS and LAPIC timer; a lock around syscalls); per-core run queues; the Pi's USB, Bluetooth and Wi-Fi polling on core 1 behind locks; a check that a busy app does not slow a key's echo. Without QEMU or ld.lld on this Mac, iterate on a throwaway `ci/` branch. Then `smp test` on the board.
3. Samantha's own window: chat bubbles, a text box, a mic button, opened from her dock icon.
4. Our apps: run `python3 tools/app-drift.py` and port the stalest (Epiphany: the map's wildfires next; Keyrate: caught up but for accounts). On the Pi (`/jt-sync`): Patois and Epiphany need `JT_SYS_HTTP_GET` on arm64 and more than the 54 courses `worker.js` lets through; then Clock; then Melete, Scrounger, Airwell. Each new copy gets a row in `tools/apps-upstream.json`.
5. Sign-in shows the account names to pick from, then the password.
6. Windows: app windows slide their pixels when dragged, and can go under the dock.
7. Wi-Fi after a warm restart, gone once in several on 2026-12-06, cause unknown. The mouse too: `bt status` says whether the reconnect run gave up. Do not dial forever (PR 1272).
8. The Brick app has the Apps icon in Launchpad: give it its own.
9. Board list (TESTING.md 49 to 55), when Joshua has the Pi in front of him.

## Restart prompt

```
/loop joshuatree to version 18. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan toward 20 (17 every core; 18 files anywhere; 19 any screen; 20 themes). One PR at a time, auto-merged on green, no reruns of real failures. Joshua confirms each major. Nothing may need the Mac, headless only, one-line replies, few background tasks. Update docs/LOOP-HANDOFF.md as state changes.
```

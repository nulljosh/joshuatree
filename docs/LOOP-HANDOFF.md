# Joshua Tree loop handoff (2026-12-19)

## What the loop is

Joshua's loop: work Joshua Tree towards versions 40 to 50, and suggest what Joshua can test on the Pi meanwhile. One PR at a time, auto-merged on green. It sets its own wakeups.

## Where things stand

**Resume here (2026-12-19, 23:40).** 30.1.0 is PR 1409 (`login-list`, worktree `jt-login`), auto-merge on. `suite (3)` failed because the landing film's Samantha, Weather and Spaces scenes were older than their code; they are filmed again and pushed to the PR. If it is not merged, read its failed checks first. The PC wallpaper check failed once on GitHub and passed twice here: flaky.

After the merge: check the release and the live landing, then have Joshua update from Settings, About and do TESTING 125 to 130. 30.1.1 is branch `stormy-samantha` (worktree `jt-301`, on Joshua's shared iMac) and goes next: Music takes songs to 48 MB, `offline.mp4` and the trailer's shot of her show her full window, and the landing gives her its width. Do not film those again. Then 31: of its eight apps, her actions reach Notes (`[[note]]`), Files (`[[save]]`, `[[read]]`, `[[list]]`) and Reminders (`[[remind]]`). Still to write: Calendar (`EVENTS.TXT`), Stocks (`WATCH.TXT`), Weather's place (`WEATHER.TXT`), Mail (`MAIL.TXT`) and Music. They fit the `plugins` table in `arch/arm64/ask.c`, and Turing's `piAction` has to learn each one. Two sessions were on this loop tonight: look at the open PRs and `origin/stormy-samantha` before starting a piece.

**The board, 2026-12-19, late.** 30.0.1 was flashed by card and booted. Passed: the Bluetooth mouse, online Samantha, the beep, the screen saver. Her hearing file is on the card; her model is not yet, since 30.0.1 starts its download over when a connection breaks. 30.1.0 (`login-list`, worktree `jt-login`) fixes what was found, and is the first real test of updating from Settings, About. Open on the board: TESTING 125 to 128, and the mouse wheel, which needs the "basic mode" line of `bt status`. It also has Samantha across the whole screen and Weather like Stormy, from `stormy-samantha`, started on Joshua's other computer. Next: 31 in the roadmap's table.

**Now (2026-12-19, night). This comes before anything older below.** 30.0.0 is out (Samantha answers, and hears, with no network), on Joshua's word and simulated tests; the releases `model-1` and `hearing-1` hold her files. 30.0.1 is the film of 30, with the test and window fixes in the roadmap. TESTING 119 to 124 are still to do on the Pi, after the update from 26.20.0 (it works in QEMU; it has never passed on the board). **Joshua, 2026-12-19, what comes after 30: "Let's work on the mobile version, mobile OS next."** That moves the phone up from 2027. **Joshua, 2026-12-19: the apps look done. Spare time goes to testing and QA, not redesigns.** Next major: 31 in the roadmap's table. Also ready: fourteen new hero scenes (branch `film-all`, worktree `jt-grid`, `tools/film/hero.py`). Blackcomb still lacks positioned boxes, SVG and named grid areas.

Earlier that day: The Pi runs 26.20.0, by card. 26.24.0 is the PR from `auto-login` (#1378, worktree `~/.local/src/jt-login`): automatic login, the Mouse page, Samantha beside the desktop, sums in words, weather by town, the clock without lines. Once it is released, Joshua installs it over Wi-Fi from Settings, About. That is the board test of updating, which has not passed yet.

Branch `samantha-drives`: Samantha works an app's window, asked from Spotlight or the prompt. `arm64-drive-check.py` passes there. What is left is the model: Turing's `worker.js` holds the matching change, tested but not deployed, and the trial with the real model still misses some tasks. Deploy Turing before the Pi's version ships. An older Pi sees no change from it.

After that: a tidy of `tools/` and a split of `main.c`, `samantha.c`, `browser.c` and `ask.c`, in a PR of their own. Still open on the board: a mouse that slept needs `bt reconnect`; ask for `bt status` from before it.

The Pi runs 26.17.1, flashed on 2026-12-13. Passed there that night: `board` 4 of 4, the Bluetooth mouse paired from Settings, windows dragged and resized with no lag, the icons and Launchpad, dark mode. On 2026-12-14 Vice, Depths, the themes, Keyrate, Activity and `bt reconnect` passed too. Failed: the update download (it never landed), name lookups after the first, and the mouse coming back after it slept. 26.20.0 is written to fix all three.

Every setup step needs a button in Settings or the app, never the Terminal alone (Joshua, 2026-12-13). Each item below gets a check in `tools/checks/ci-suite.sh` and a step in `docs/TESTING.md`, so nothing has to be remembered.

Still owed on the board: the steps of `docs/TESTING.md` from 49 that Joshua has not called.

26.18.0 put Software Update and classic Bluetooth in Settings (TESTING.md 103 and 104). 26.19.0 loads Blackcomb's pages beside the desktop and fixes the kernel crash the board had on closing Brick (107 and 108).

`arm64-browser-check.py` fails one line on the Mac Mini (the second connection resuming its TLS session), on 26.18.0 too, though CI passed that version. The Mac has Python 3.15.2 with OpenSSL 4.1.1; whether that is the cause is not known.

## Shipped: 26.21.0 (2026-12-18, PR #1382)

jmux, Depths hits, the calmer desktop. CI found and fixed on the way: wind sway on the photo wall (Dunes, now the PC default) cost 24 ticks a frame (idle 30 ms to 240 ms), so it is off there; Samantha's app list says jmux; checks that still expected Panes, Grey or the menu bar's name. The landing's boot fade is in by 2.1 s. Flaky on one run each, passed on the next: `ring3bookrank-check` (one serial line missing) and the Pi card flasher (kernel8.img missing mid-build). The old `qa-loop` branch on GitHub can be deleted. #1378 claimed 26.21.0 too and needs a new number; #1373 still conflicts in `desk.c`.

Later: `sam` from a jmux pane, jmux's own icon, Dunes on `run-desktop` and x86-64.

## 26.22.0 done: Nimbus body two, a keyboard and a mouse

`docs/hardware/`: three CAD scripts, `nimbus_pack.py` (blueprints, print files, parts lists) and `render_family.py` (pictures). Joshua's colour call: silver computer and mouse like an iMac, colour only on the keycaps like a NuPhy; a blue shell was "too much". Nothing has been printed, and the keyboard and mouse have no firmware yet.

## 26.23.0: three.js in Blackcomb (PR #1393)

WebGL in software, live frames and the mouse, held to Chrome's picture. Its first CI run failed in places that were not the feature: gcc has no `ext_vector_type` (host builds of `webgl.c` use clang now), and the fuzzers lacked stubs for the live page's calls. The review before release found ways a page could crash the kernel; they are closed, and `tools/fuzz-host/jsdom/gl.html` and `tall()` in `fuzz_web.c` hold them. Left: image textures, 2D canvas, WebGL 2 and module builds.

After #1378: #1373 (the person icon, conflicts in `desk.c`) and #1380 (roadmap notes).

29 to 34, his aim: a model running on the Pi itself, and computer use, so you talk to the computer and it does what you ask.

## Next, in order

0. The mobbin pass on the apps (Joshua, 2026-12-18), as the games had in 26.21.1 to 26.21.8: one app at a time against the best in its class, its scene in the landing's hero film shot again with it (`tools/film/hero.py`). Order: Notes, Files, Calendar, Reminders, Mail, Music, Photos, Stocks, Epiphany, Calculator, Clock, Contacts, Scrounger, Patois, Kernel, Keyrate, Books, Quotes, Thinkpond, Fieldbook, Portfolio, Search, Activity, Movies, then Weather, Airwell, Samantha, Terminal and jmux, which are further along.
   Notes and Files are done (26.25.0), and Calendar (27.0.0). A redesign changes pixels other checks read: before the push, run every check that names the app (`grep -l` in `tools/checks`), not just its own. After each push that changes the landing page goes live, QA the live page, then open it for Joshua in a new Safari tab (his ask, 2026-12-18).
1. Blackcomb, what 26.20.0 left out: `display: grid` (Wikipedia from 1120 CSS px), positioned boxes, SVG icons, `::before` and `::after`, dark pages. `tools/web/jtlayout.c` draws a saved page on the Mac in a second; `tools/web/record-refs.py` records what Chrome does with it.
2. Paddle, our pong: a UI and UX pass.
   The hero film still wants Blackcomb's knot (its window opened wide and covered the headline). The scenes are: written in `tools/film/hero.py` and `players.py`, to film and add to `CUES`. Seen while filming the hero (26.27.1), for each app's own pass: Epiphany's Markets hint lines overlap on half a screen and its price chart is one straight line; the PC's Stocks runs off the right of a half-screen window; Solitaire's hint line and Chess's side text are cut at the right.
3. Windows slide behind the dock, as on a Mac. They stop above it now (`win_move_to`, `win_resize_to`, `win_zoom` in `arch/arm64/windows.c`), and a window must not paint over the dock.
4. A short welcome film on first boot when the card has no account: our own drawing, before the welcome cards in `arch/arm64/login_ui.h`.
5. 27: the `browser-27` branch (worktree `jt-27`) has one local, untested commit, comment nodes for page scripts. Then module scripts, `fetch` and MDN search. Ask Joshua before calling it 27.0.0. After it: 28 sound in and out, 29 Samantha on the device, 30 speech to text.
6. 17.x, every core takes apps: the PC's cores take app threads (each AP its own GDT, TSS and LAPIC timer; a lock around syscalls); per-core run queues; the Pi's USB, Bluetooth and Wi-Fi polling on core 1 behind locks; a check that a busy app does not slow a key's echo. Without QEMU or ld.lld on this Mac, iterate on a throwaway `ci/` branch. Then `smp test` on the board.
7. Samantha's own window: chat bubbles, a text box, a mic button, opened from her dock icon.
8. Our apps: run `python3 tools/app-drift.py` and port the stalest (Epiphany: the map's wildfires next; Keyrate: caught up but for accounts). On the Pi (`/jt-sync`): Patois and Epiphany need `JT_SYS_HTTP_GET` on arm64 and more than the 54 courses `worker.js` lets through; then Clock; then Melete, Scrounger, Airwell. Each new copy gets a row in `tools/apps-upstream.json`.
9. Sign-in shows the account names to pick from, then the password.
10. Wi-Fi after a warm restart, gone once in several on 2026-12-06, cause unknown. Do not dial the mouse forever (PR 1272): since 26.20.0 it is listened for instead.
11. The Brick app has the Apps icon in Launchpad: give it its own.
12. Weather: bring over what Stormy has and this lacks, and its looks.
13. Developer tools: a stack trace with function names on a crash, then a way to read the last one after a restart.

## Restart prompt

```
/loop joshuatree towards version 30, then 50, then 100. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 90% stop (Joshua, 2026-12-19). First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan from 22 (22 a network you can lean on; 23 ports; 24 locked memory; 25 verified boot). One PR at a time, auto-merged on green, no reruns of real failures. Joshua confirms each major. Nothing may need the Mac, headless only, one-line replies, few background tasks. Update docs/LOOP-HANDOFF.md as state changes.
```

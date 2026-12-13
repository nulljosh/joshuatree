# Joshua Tree loop handoff (2026-12-13, night)

## What the loop is

Joshua's loop: work Joshua Tree towards version 30, and suggest what Joshua can test on the Pi meanwhile. One PR at a time, auto-merged on green. No wakeup is set: it was left off on 2026-12-13 to save usage.

## Where things stand

The Pi runs 26.17.1, flashed on 2026-12-13. Passed there that night: `board` 4 of 4, the Bluetooth mouse paired from Settings, windows dragged and resized with no lag, the icons and Launchpad, dark mode. Vice and Depths work in QEMU; Joshua was about to try them on the board.

Every setup step needs a button in Settings or the app, never the Terminal alone (Joshua, 2026-12-13). Each item below gets a check in `tools/checks/ci-suite.sh` and a step in `docs/TESTING.md`, so nothing has to be remembered.

Still owed on the board: the steps of `docs/TESTING.md` from 49 that Joshua has not called.

## Next, in order

1. Finish this branch, `settings-update`: Software Update in Settings, About (a button, a progress bar, the pointer moves meanwhile), and headphones and classic keyboards in Settings, Bluetooth. Run `arm64-update-check.py`, `arm64-settings-check.py`, `arm64-bt-check.py` and `arm64-btclassic-check.py`. Still owed: a check that pairs a classic device from Settings, the `update.h` row in ARCHITECTURE.md, GUIDE, TESTING and the book saying Settings first, the roadmap, and the MINOR bump.
2. Blackcomb: a page load stops the whole desktop (`browser_get` waits on the network inside the main loop), and Wikipedia draws badly. The window lays out at 434 px at 2x, the top of the page is mostly blank, then the menu as big blue links, and the article is far down. Seen on the Pi and in QEMU.
3. Paddle, our pong: a UI and UX pass.
4. Windows slide behind the dock, as on a Mac. They stop above it now (`win_move_to`, `win_resize_to`, `win_zoom` in `arch/arm64/windows.c`), and a window must not paint over the dock.
5. A short welcome film on first boot when the card has no account: our own drawing, before the welcome cards in `arch/arm64/login_ui.h`.
6. 27: the `browser-27` branch (worktree `jt-27`) has one local, untested commit, comment nodes for page scripts. Then module scripts, `fetch` and MDN search. Ask Joshua before calling it 27.0.0. After it: 28 sound in and out, 29 Samantha on the device, 30 speech to text.
7. 17.x, every core takes apps: the PC's cores take app threads (each AP its own GDT, TSS and LAPIC timer; a lock around syscalls); per-core run queues; the Pi's USB, Bluetooth and Wi-Fi polling on core 1 behind locks; a check that a busy app does not slow a key's echo. Without QEMU or ld.lld on this Mac, iterate on a throwaway `ci/` branch. Then `smp test` on the board.
8. Samantha's own window: chat bubbles, a text box, a mic button, opened from her dock icon.
9. Our apps: run `python3 tools/app-drift.py` and port the stalest (Epiphany: the map's wildfires next; Keyrate: caught up but for accounts). On the Pi (`/jt-sync`): Patois and Epiphany need `JT_SYS_HTTP_GET` on arm64 and more than the 54 courses `worker.js` lets through; then Clock; then Melete, Scrounger, Airwell. Each new copy gets a row in `tools/apps-upstream.json`.
10. Sign-in shows the account names to pick from, then the password.
11. Wi-Fi after a warm restart, gone once in several on 2026-12-06, cause unknown. The mouse too: `bt status` says whether the reconnect run gave up. Do not dial forever (PR 1272).
12. The Brick app has the Apps icon in Launchpad: give it its own.

## Restart prompt

```
/loop joshuatree towards version 30, then 50, then 100. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan from 22 (22 a network you can lean on; 23 ports; 24 locked memory; 25 verified boot). One PR at a time, auto-merged on green, no reruns of real failures. Joshua confirms each major. Nothing may need the Mac, headless only, one-line replies, few background tasks. Update docs/LOOP-HANDOFF.md as state changes.
```

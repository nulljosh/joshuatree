# Joshua Tree loop handoff (2026-12-13, night)

## What the loop is

Joshua's loop: work Joshua Tree towards version 30, and suggest what Joshua can test on the Pi meanwhile. One PR at a time, auto-merged on green. No wakeup is set: it was left off on 2026-12-13 to save usage.

## Where things stand

The Pi runs 26.17.1, flashed on 2026-12-13. Passed there that night: `board` 4 of 4, the Bluetooth mouse paired from Settings, windows dragged and resized with no lag, the icons and Launchpad, dark mode. Vice and Depths work in QEMU; Joshua was about to try them on the board.

Every setup step needs a button in Settings or the app, never the Terminal alone (Joshua, 2026-12-13). Each item below gets a check in `tools/checks/ci-suite.sh` and a step in `docs/TESTING.md`, so nothing has to be remembered.

Still owed on the board: the steps of `docs/TESTING.md` from 49 that Joshua has not called.

26.18.0 put Software Update and classic Bluetooth in Settings (TESTING.md 103 and 104). 26.19.0 loads Blackcomb's pages beside the desktop and fixes the kernel crash the board had on closing Brick (107 and 108).

`arm64-browser-check.py` fails one line on the Mac Mini (the second connection resuming its TLS session), on 26.18.0 too, though CI passed that version. The Mac has Python 3.15.2 with OpenSSL 4.1.1; whether that is the cause is not known.

## In progress: branch `qa-loop` (2026-12-14)

Joshua, at the PC desktop on the iMac (`qemu-system-x86_64 -accel hvf -kernel kernel.elf`, near native; `run-desktop` emulates ARM there and lags). Written on the branch, not merged, VERSION not bumped (it wants 26.20.0):
- Dock icons: no pale line between an icon and its shadow (`gui_blit_tile`). Seen on screen before and after.
- The menu bar shows the mark without the name, on all three builds. The PC starts on Dunes, not flat blue, and night is 25 percent, not 65.
- The PC's menu bar weather is off until Settings, Weather, Show in menu bar. The Calendar tile's month has room.

Still to do on it: run the checks the branch edits (`iconlight`, `arm64-m1c`, `menubar-persist`, `arm64-login`, `x86_64-desk`, `walldefault`, `calicon`, `settingsclick`); `wallboot-check.sh` and `wallboot-v86-check.mjs` still expect the plain wall; `DEFAULT_WALLPAPER` in ARCHITECTURE is now WALL_PHOTO; `run-desktop` and x86-64 still start on flat blue; roadmap entry, version, then the book (`gen-book.py`).

Then, Joshua's order:
- **Depths, shots and deaths you can see.** A creature goes from standing to a stain in one frame. Add a `die` counter to `struct foe`: it is knocked back, falls and fades into the stain over about half a second, with a spray of bits; the gun gets a longer recoil and a pump, and a shot that hits a wall leaves a puff. `depths-host-check.sh` holds the rules.
- **jmux on Joshua Tree.** The Mac app is Swift and AppKit, so this is a new app, not a port: first slice is workspaces in a sidebar, each with its own shell, split panes, and a mark on the one that needs you.

## Next, in order

1. Blackcomb draws Wikipedia badly: the engine has no flexbox, no CSS variables (`var()`) and no `calc()`, so every menu is a tall list of blue links. `tools/web/jtlayout.c` draws the page on the Mac in a second. Then a page zoom that matches the interface text (16 CSS px is 32 device px at 1080p, the interface is 24) and a larger first window.
2. Paddle, our pong: a UI and UX pass.
3. Windows slide behind the dock, as on a Mac. They stop above it now (`win_move_to`, `win_resize_to`, `win_zoom` in `arch/arm64/windows.c`), and a window must not paint over the dock.
4. A short welcome film on first boot when the card has no account: our own drawing, before the welcome cards in `arch/arm64/login_ui.h`.
5. 27: the `browser-27` branch (worktree `jt-27`) has one local, untested commit, comment nodes for page scripts. Then module scripts, `fetch` and MDN search. Ask Joshua before calling it 27.0.0. After it: 28 sound in and out, 29 Samantha on the device, 30 speech to text.
6. 17.x, every core takes apps: the PC's cores take app threads (each AP its own GDT, TSS and LAPIC timer; a lock around syscalls); per-core run queues; the Pi's USB, Bluetooth and Wi-Fi polling on core 1 behind locks; a check that a busy app does not slow a key's echo. Without QEMU or ld.lld on this Mac, iterate on a throwaway `ci/` branch. Then `smp test` on the board.
7. Samantha's own window: chat bubbles, a text box, a mic button, opened from her dock icon.
8. Our apps: run `python3 tools/app-drift.py` and port the stalest (Epiphany: the map's wildfires next; Keyrate: caught up but for accounts). On the Pi (`/jt-sync`): Patois and Epiphany need `JT_SYS_HTTP_GET` on arm64 and more than the 54 courses `worker.js` lets through; then Clock; then Melete, Scrounger, Airwell. Each new copy gets a row in `tools/apps-upstream.json`.
9. Sign-in shows the account names to pick from, then the password.
10. Wi-Fi after a warm restart, gone once in several on 2026-12-06, cause unknown. The mouse too: `bt status` says whether the reconnect run gave up. Do not dial forever (PR 1272).
11. The Brick app has the Apps icon in Launchpad: give it its own.
12. The dock's "Apps" label was cut off at the bottom on the board (26.17.1, 2026-12-13): find why.
13. Weather: bring over what Stormy has and this lacks, and its looks.
14. Developer tools: a stack trace with function names on a crash, then a way to read the last one after a restart.

## Restart prompt

```
/loop joshuatree towards version 30, then 50, then 100. Each tick: check ~/.claude/usage.json; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan from 22 (22 a network you can lean on; 23 ports; 24 locked memory; 25 verified boot). One PR at a time, auto-merged on green, no reruns of real failures. Joshua confirms each major. Nothing may need the Mac, headless only, one-line replies, few background tasks. Update docs/LOOP-HANDOFF.md as state changes.
```

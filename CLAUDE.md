# Joshua Tree

A from-scratch OS: an i386 kernel, an ARM64 build for the Raspberry Pi 4 and an x86-64 build on UEFI. No libc. Needs clang, ld.lld and qemu. "Joshua Tree" is the name; "Leopard Gecko" is dropped, and it is not to be confused with gato, a separate macOS voice app.

Docs: `docs/GUIDE.md` (use, Pi, hardware), `docs/ARCHITECTURE.md` (design, syscalls, tests), `docs/ROADMAP.md` (plan), `docs/TESTING.md` (board list), `docs/LOOP-HANDOFF.md` (loop state). Add to these. No new .md files.
## Build and test
- `make` links `kernel.elf`. `make run` boots it. `./check.sh` proves only that the kernel boots.
- Use stock Apple clang (`-target i386-unknown-none`). No cross-toolchain.
- Check paging, disk and task switches against real artifacts.
- `.github/workflows/check.yml` is the merge gate. Keep it current.
- Run only targeted checks locally, one at a time. `tools/ci-local.sh` is the full run, only when nothing else is running.
- After any landing tour change, QA the whole tour in real Chrome before merging.
- Push a PR once, with all its commits. Each extra push cancels the running workflow.
- Batch small fixes: one PR per session, not one per fix. Every merge cuts a release the Pi pulls (13.21.4 to 13.22.0 made five releases on 2026-11-21).
- Every shipped feature gets a permanent test that fails if the fix is reverted: a command in `kernel/kernel.c` (like `heaptest`) or a `tools/checks/` script.
- After any rename, move or delete, run `bash tools/checks/check-refs.sh`. `make hooks` installs the pre-push hook once per clone.
- Never open a QEMU window or a browser to verify. A real screenshot needs the Mac display: `-display cocoa`, frontmost, then `screencapture`.
- `make -C arch/arm64 run-desktop` opens the desktop in a window for Joshua to use; checks run it with `DESKTOP_DISPLAY=none`. A Mac with no Homebrew gets QEMU from `tools/mac-qemu.sh` (into `~/.local`).
- The monitor's `sendkey ret` is unreliable; letters work. To see a command's output, call it from `kmain` before `clear()`, dump VGA memory, then revert.
- A QEMU run with `-d` and `-D <file>` gets `timeout` in front (`timeout 60 qemu-system-i386 ... -d int -D /tmp/x.log`). Delete the log after.
## Docs
- Docs stay at 100 percent: every source file the progress graph counts has a row in the Architecture section of `docs/ARCHITECTURE.md`, in the same PR.
- The book (`docs/book/`) keeps up: a MINOR worth a reader's time gets its lines in the matching chapter, and a new MAJOR gets its chapter and the preface's edition line in the same PR (`gen-book.py --check` fails otherwise). Then `python3 tools/gen/gen-book.py`.
- Plain words, short sentences. A roadmap entry says what changed and why in two or three lines, then names its check. Long stories go in the commit or PR.
## Versioning
- `VERSION` is semver. A code PR must bump it. The merge cuts a release (bare `X.Y.Z` tag).
- MINOR: a new user-visible capability. Its first slice is the MINOR; follow-ups are PATCHes until it is complete.
- PATCH: a fix, docs, tests, refactors, or polish of something shipped.
- MAJOR: a break (syscall or app ABI, on-disk format, removed feature) or a milestone Joshua names. Joshua decides, and it waits on the roadmap gate (8.0: someone other than Joshua follows the SDK page and runs their own app). Never per PR or per loop.
- Do not renumber or delete shipped tags. Release notes say what shipped, the root cause and how it was checked.
- Before a MINOR: rerun the full suite, review any security edge the code touches, take one screenshot.
## Theme
- Pi wallpaper: Dunes, glass ridges at dusk in the macOS manner, HD: 1920 x 1080 full colour from a JPEG (`arch/arm64/dunes_wall.h`, 15.1.0). QEMU starts on flat blue `#3B6EA5`. Settings offers Blue, Terracotta, Clay, Ink, Park, Studio and Dunes. Dock icons: macOS 26-style glass tiles (`art/icons/*.png`, 15.1.0). Brand accent: blue `#0062cc` (dark `#4da3ff`; the Pi's Blue `#007AFF` deepened for AA, 15.1.2). No reds in brand or landing. UI face: Tree Sans.
- Mark: a painted Joshua tree (`docs/brand/tree.png`), a flat traced glyph at 32 px and under, every copy from `tools/gen/gen_brand_art.py`. Boot splashes and menu bars show the glyph in one ink (`tools/gen/gen_boot_mark.py`).
- Landing: paper `#f4f3ec`, bark ink `#261a13`, one blue accent, rounded cards. No teal, purple or gradients. Dark mode `#15110e`.
- More in `docs/ARCHITECTURE.md` (Design rules).
## ARM64 and the Pi
Read this section before touching `arch/arm64/`.
- `arch/arm64/` is a separate build. `make -C arch/arm64 run` boots it; `tools/checks/arm64-m0-check.py` proves it. The i386 Makefile stays untouched.
- Flash with `tools/flash-pi.sh`. Only the dev card carries the Wi-Fi key. Keys live in `~/.config/joshuatree/`. Never print or commit one.
- `sam QUESTION` asks Turing's hosted Samantha (`turing.jaybulb.com/api/chat`) over the Pi's own HTTPS, no Mac. The Mac relay is gone (16.0.0): never build a feature that needs the Mac.
- Samantha's actions (`[[note]]`, `[[led blink]]`, `[[open]]`, `[[calc]]`, `[[browse]]` and more) run in `arch/arm64/ask.c`; Turing's `piAction` emits them. A new action goes in Turing, `ask.c` and `tools/checks/pi-actions-check.py`.
- The green light is GPIO 42, never driven at boot. Never wait on `ticks` in `arch/arm64/main.c`: it stops counting and hangs the boot loop.
- The SD card drops off the Mac for a second or two. Flash with a loop that waits for the card, then mounts and writes in one step.
- New arm64 checks must be wired into `tools/checks/ci-suite.sh`.
## Loop
- Where the loop stands and its restart prompt: `docs/LOOP-HANDOFF.md`. What keeps going wrong: the Lessons section of `docs/ARCHITECTURE.md`.
- Run targeted checks, open the PR, then `gh pr merge N --auto --squash`: GitHub merges it on green. One PR at a time (the repo requires up-to-date branches). Fold several versions into one PR to save CI cycles.
- A check that builds with new `MAINFLAGS` runs `make clean` first: make does not see a flag change, so it would test a stale kernel.
- On a conflict in a generated file (`VERSION`, `landing/index.html`, `landing/version.txt`, generated blocks in `docs/ARCHITECTURE.md`), take main's side, then regenerate.
- Never resolve a Makefile conflict by taking one side blindly. Never push conflict markers.

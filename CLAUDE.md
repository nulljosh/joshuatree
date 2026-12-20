# Joshua Tree

A from-scratch OS: an i386 kernel, an ARM64 build for the Raspberry Pi 4 and an x86-64 build on UEFI. No libc. Needs clang, ld.lld and qemu. "Joshua Tree" is the name; it is not gato, a separate macOS voice app.

Docs: `docs/GUIDE.md` (use, Pi, hardware), `docs/ARCHITECTURE.md` (design, syscalls, tests, lessons), `docs/ROADMAP.md` (plan), `docs/TESTING.md` (board list), `docs/LOOP-HANDOFF.md` (where the loop stands, its restart prompt). Add to these. No new .md files.
## Build and test
- `make` links `kernel.elf` with stock Apple clang, no cross-toolchain. `make run` boots it. `./check.sh` proves only that it boots. `make -C arch/arm64 run` boots the Pi build in QEMU, `run-desktop` opens it in a window for Joshua (checks set `DESKTOP_DISPLAY=none`). No Homebrew: `tools/mac-qemu.sh`.
- `.github/workflows/check.yml` is the merge gate. Locally run only targeted checks, one at a time; `tools/ci-local.sh` is the full run, only when nothing else is running.
- Every shipped feature gets a permanent test that fails if the fix is reverted: a script in `tools/checks/`, wired into `tools/checks/ci-suite.sh`. Check paging, disk and task switches against real artifacts.
- A check that types at the PC's text shell calls `tools/checks/textshell.py` first, never a fixed sleep: a slow runner loses the letters. The monitor's `sendkey ret` is unreliable.
- A check that builds with new `MAINFLAGS` runs `make clean` first: make does not see a flag change, so it would test a stale kernel.
- Never open a QEMU window or a browser to verify. A QEMU run with `-d` and `-D <file>` gets `timeout` in front; delete the log after.
- Samantha's real models (`JT/SAMANTHA.LLM`, `JT/HEARING.STT`) never load on an 8 GB Mac. `.github/workflows/model.yml` and `hearing.yml` run them.
- After a landing tour change, QA the whole tour in real Chrome, headless. After a rename, move or delete, run `bash tools/checks/check-refs.sh`. `make hooks` installs the pre-push hook once per clone.
## Docs
- Every source file the progress graph counts has a row in the Architecture section of `docs/ARCHITECTURE.md`, in the same PR.
- The book (`docs/book/`): a MINOR worth a reader's time gets its lines in the matching chapter, a MAJOR its chapter and the preface's edition line. Then `python3 tools/gen/gen-book.py`. A MAJOR also gets a new landing film (`tools/film/build.py`) and a look at the README and this file.
- Plain words, short sentences. A roadmap entry says what changed and why in two or three lines, then names its check. Long stories go in the commit or PR.
## Versions and PRs
- `VERSION` is semver, and a code PR must bump it: the merge cuts a release the Pi pulls. MINOR: a new capability the user can see. PATCH: a fix, docs, tests, polish. MAJOR: a break or a milestone, when its gate in the roadmap's table passes. Joshua decides it, never a PR or a loop.
- One PR at a time, one per session and not per fix, pushed once with all its commits (each push restarts about 20 minutes of checks). Then `gh pr merge N --auto --squash`.
- Before a MINOR: the full suite, a review of any security edge the code touches, one screenshot. Release notes say what shipped, the root cause and how it was checked. Never renumber or delete a shipped tag.
- A conflict in a generated file (`VERSION`, `landing/index.html`, `landing/version.txt`, generated blocks in `docs/ARCHITECTURE.md`): take main's side, then regenerate. Never take one side of a Makefile conflict blindly, and never push conflict markers.
## Design
- Wallpaper Dunes (`arch/arm64/dunes_wall.h`); the checks' QEMU build starts on flat blue `#3B6EA5`. Dock icons are glass tiles (`art/icons/*.png`). UI face: Tree Sans. Accent blue `#0062cc`, dark `#4da3ff`, the Pi's own `#007AFF`. No reds in the brand or on the landing.
- Mark: a painted Joshua tree (`docs/brand/tree.png`), a flat glyph at 32 px and under, every copy from `tools/gen/gen_brand_art.py`; boot splashes and menu bars from `tools/gen/gen_boot_mark.py`.
- Landing: paper `#f4f3ec`, bark ink `#261a13`, one blue accent, rounded cards. No teal, purple or gradients. Dark mode `#15110e`. More in `docs/ARCHITECTURE.md` (Design rules).
## The Pi (read before touching `arch/arm64/`)
- `arch/arm64/` is a separate build, and the i386 Makefile stays untouched by it. `tools/checks/arm64-m0-check.py` proves it boots.
- Flash with `tools/flash-pi.sh`, in a loop that waits for the card, then mounts and writes in one step: the card drops off the Mac for a second or two. Only the dev card carries the Wi-Fi key. Keys live in `~/.config/joshuatree/`. Never print or commit one.
- Nothing needs the Mac, and every setup step has a button in Settings. `sam QUESTION` asks Turing's hosted Samantha (`turing.jaybulb.com/api/chat`) over the Pi's own HTTPS; with no network she answers from the card (`arch/arm64/llm.c`) and hears there too (`arch/arm64/stt.c`).
- Her actions (`[[note]]`, `[[open]]`, `[[calc]]`, `[[browse]]` and more) run in `arch/arm64/ask.c`; Turing's `piAction` emits them. A new one goes in Turing, `ask.c` and `tools/checks/pi-actions-check.py`.
- The green light is GPIO 42, never driven at boot. Never wait on `ticks` in `arch/arm64/main.c`: it stops counting and hangs the boot loop.

# Joshua Tree

A from-scratch OS with no libc: an i386 kernel, an ARM64 build for the Raspberry Pi 4 and an x86-64 build on UEFI. Needs clang, ld.lld and qemu. It is not gato, a separate macOS voice app.

Docs: `docs/GUIDE.md` (use, Pi), `docs/ARCHITECTURE.md` (design, syscalls, lessons), `docs/ROADMAP.md` (plan), `docs/TESTING.md` (board list), `docs/LOOP-HANDOFF.md` (where the loop stands), `docs/CREDITS.md` (what it borrows). Add to these. No new .md files.
## Build and test
- `make` links `kernel.elf` with Apple clang, `make run` boots it. `make -C arch/arm64 run` boots the Pi build in QEMU, `run-desktop` shows it in a window for Joshua. No Homebrew: `tools/mac-qemu.sh`.
- `.github/workflows/check.yml` is the merge gate. Locally run only the checks you need, one at a time.
- Every feature gets a check in `tools/checks/`, wired into `ci-suite.sh`, that fails if the fix is reverted. Test paging, disk and task switches against real artifacts.
- Run `make clean` before building with new `MAINFLAGS`: make does not see a flag change and would test a stale kernel.
- A check that types at the PC's text shell calls `textshell.py` first, never a fixed sleep. The monitor's `sendkey ret` is unreliable.
- Never open a QEMU window or a browser to verify. A QEMU run with `-d` and `-D <file>` gets `timeout` in front; delete the log after.
- Samantha's real models never load on an 8 GB Mac: `model.yml` and `hearing.yml` run them on GitHub.
- The website is `landing/` and its server `worker.js` (the waitlist's email is in there). A PR that touches only those skips the OS suite. Look at the page in a tall window and a wide one: the hero is laid out differently in each.
- After a landing tour change, test the whole tour in headless Chrome. After a rename, move or delete, run `bash tools/checks/check-refs.sh`.
## Docs
- Plain words, short sentences. A roadmap entry is two or three lines and names its check. Long stories go in the PR.
- Every source file the progress graph counts has a row in `docs/ARCHITECTURE.md`, in the same PR.
- The book (`docs/book/`, then `python3 tools/gen/gen-book.py`): a MINOR worth a reader's time gets its lines, a MAJOR its chapter and the preface's edition line. A MAJOR also gets a new film (`tools/film/build.py`), a look at the README and this file, and no copied app left behind (`python3 tools/app-drift.py`).
## Versions and PRs
- A code PR bumps `VERSION`, and the merge cuts a release the Pi pulls. MINOR: something new the user can see. PATCH: a fix, docs, polish. MAJOR: a break, or a milestone whose roadmap gate passes; only Joshua decides it.
- One PR at a time, one per session, pushed once with all its commits: each push restarts about 20 minutes of checks. Then `gh pr merge N --auto --squash`.
- Before a MINOR: the full suite, a review of any security edge, one screenshot. Release notes say what shipped, the cause and how it was checked. Never renumber or delete a shipped tag.
- On a conflict in a generated file (`VERSION`, `landing/index.html`, `landing/version.txt`, generated blocks in `docs/ARCHITECTURE.md`), take main's side, then regenerate. Never take one side of a Makefile conflict blindly, and never push conflict markers.
## Design
- Accent blue `#0062cc`, dark `#4da3ff`, the Pi's own `#007AFF`. No reds in the brand or on the landing. UI face: Tree Sans. Wallpaper: Dunes; the checks' QEMU build starts on flat blue `#3B6EA5`.
- The mark is a painted Joshua tree, a flat glyph at 32 px and under. Copies come from `tools/gen/gen_brand_art.py`, boot and menu bar marks from `gen_boot_mark.py`.
- Landing: white `#ffffff`, ink `#1d2024`, dark mode `#121417`, rounded cards. Type sizes are rem, so the browser's text size setting scales them. No teal, purple or gradients. More in `docs/ARCHITECTURE.md` (Design rules).
## The Pi (read before touching `arch/arm64/`)
- It is a separate build: the i386 Makefile stays untouched. `tools/checks/arm64-m0-check.py` proves it boots.
- Flash with `tools/flash-pi.sh`, in a loop that waits for the card, then mounts and writes in one step: the card drops off the Mac for a second or two. Only the dev card carries the Wi-Fi key. Keys live in `~/.config/joshuatree/`. Never print or commit one.
- Nothing needs the Mac, and every setup step has a button in Settings. Samantha asks Turing (`turing.jaybulb.com/api/chat`) over the Pi's own HTTPS; with no network she answers (`llm.c`) and hears (`stt.c`) from the card.
- A new action for her (`[[note]]`, `[[open]]`) goes in Turing's `piAction`, `ask.c` and `tools/checks/pi-actions-check.py`.
- The green light is GPIO 42, never driven at boot. Never wait on `ticks` in `arch/arm64/main.c`: it stops counting and hangs the boot loop.

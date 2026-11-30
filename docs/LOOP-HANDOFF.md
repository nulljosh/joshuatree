# Joshua Tree loop handoff (2026-11-29, afternoon)

## What the loop is

Claude works the roadmap's goals one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Each step is a minor version, each fix a patch. A goal becomes the next major only when its gate truly passes; a gate that needs the board waits for Joshua's board test. The goals and gates are in `docs/ROADMAP.md`, under Version plan.

## Where things stand

- PR 1194 (13.27.8, branch `polish-landing-docs`) is open with CI running and is not merged. It shows a bare desktop in the README and landing hero (no apps open, the Weather shot is gone, `docs/brand/readme-desktop.png` replaces `readme-weather.png`), a landing footer with one tagline, one version line and four link columns, and the duplicate hardware photos and unused images are deleted from `docs/`.
- The landing trailer is re-cut: silent, 17 seconds, no hardware photos, renders or blueprints, renamed `landing/joshua-tree-ad.mp4`.
- AGENTS.md is deleted and its section is dropped from CLAUDE.md.
- Main is 13.23.1 until PR 1194 merges.
- The roadmap lost its checked items (they live in git history now), and 20 open roadmap items were mirrored to issues.
- Still open from before: the GPU work for v14: `gpu` bring-up is confirmed on the board (Joshua, 2026-11-15); `gpu clear`, `fill`, `copy`, `bench` and `present` have not run on the board yet, and the 64-bit PC (v15) needs a spare PC that boots from USB.

## 2026-11-29 night

- 13.28.0 (branch `bt-keyboard-reconnect`): a classic Bluetooth keyboard stays paired. Boot dials it, page scan listens for it, its own call is accepted, and it may open its own HID channels. On a link nobody typed for, only the saved key passes. Checked by boots 6 to 8 of `arm64-btclassic-check.py` in CI (this Mac has no ld.lld, QEMU or mtools). Board proof: `docs/TESTING.md` step 46.
- Also in 13.28.0: `gpu bench` (v14, slice 3) and a 720-tile cap on a GPU list, the old `gpu_cl` overflow. Host part of `arm64-gpu-check.py` passes here with every mutation failing.
- Next for v14: Joshua's `gpu bench` lines from the board pick slice 4 (ROADMAP, Session task queue, item 1).
- Next for Bluetooth: several saved devices and two LE links (ROADMAP, Raspberry Pi and ARM64).

## 2026-11-30

- 14.0.0, graphics acceleration, at Joshua's call ("test it yourself"): 13.29.0's `gpu present` and the on-Pi `gpu test`. No V3D job has run on the board yet; presenting is opt-in, so the default boot never touches the GPU. The first board run is `gpu test`.
- Nothing may need the Mac relay (ROADMAP, Next few weeks: delete the relay).
- Next: 15.0, x86-64 slices 4 and 5.

## Next, in order

1. Land PR 1194 once CI is green.
2. Joshua's weekend board test: `docs/TESTING.md`, steps 37 (the bench) and 30 to 36.
3. v14, graphics acceleration: the V3D drawing the desktop, step by step, each proven on the board.
4. v15, the 64-bit PC: x86-64 slices 2 to 5 (the Raspberry Pi and ARM64 section of `docs/ROADMAP.md`).
5. Carried over from 2026-11-21, not rechecked in this checkpoint: the reverted 13.22.0 fixes (the park as its own PC wall theme, the gpu_cl overflow), the accent repaint on an already drawn desktop, and refilming the Bluetooth, update and Samantha landing clips on the park.

## Restart prompt

```
/loop joshuatree: land PR 1194 once CI is green, then GPU steps toward v14 and x86-64 slice 2 toward v15; stop at 75% weekly usage
```

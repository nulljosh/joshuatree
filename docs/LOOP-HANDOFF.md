# Joshua Tree loop handoff (2026-12-01, night)

## What the loop is

Claude works the roadmap's goals one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Each step is a minor version, each fix a patch. A goal becomes the next major only when its gate truly passes; a gate that needs the board waits for Joshua's board test. The goals and gates are in `docs/ROADMAP.md`, under Version plan.

## Where things stand

- Main is on 14.1.0 (PR 1226): x86-64 user programs run in ring 3 with their own address space, a one-image landing hero, and CI that no longer hides flaky checks. CI is green and no PR from this loop is open.
- 14.0.0 (graphics acceleration) shipped on 2026-11-30 at Joshua's call, before any GPU job ran on the Pi. No V3D job has run on the board yet. Presenting is opt-in, so the default boot never touches the GPU.
- The SD card reader on the Mac (a generic Super Top USB2 reader) is dead. It sees the 32 GB card, but every data read stalls. The card is fine, since the Pi booted from it. Flashing now goes through the Pi's own `update install`.
- Bluetooth on the Pi: the Bluetooth mouse and the spare Bluetooth keyboard still need pairing. The NuPhy is wired in by USB and types the commands.
- Branch `samantha-direct` (fe97524a, 816 lines, with its own check `tools/checks/sam-direct-check.py`) lets Samantha answer on the Pi with no Mac. It is the first step toward deleting the relay. It has no PR yet. It touches `tools/gen/card-keys.py`, so its key handling needs a review before merge.
- About 15 stale remote branches are left over from the v13, v14 and v15 slices. Nothing here is deleted yet.
- 15.0 needs the desktop running in the x86-64 emulator (`qemu-system-x86_64`) first, then a real UEFI PC.
- Still open from 2026-11-21, not rechecked: the accent repaint on an already drawn desktop, and refilming the Bluetooth, update and Samantha landing clips on the park.
- The loop is paused. Weekly usage is past its 75% stop line, so it resumes after the Saturday 2026-12-05 22:00 reset.

## Next, in order

1. Joshua's board test: `update install` on the Pi, then `gpu test` (`docs/TESTING.md` step 47). Step 46 covers the keyboard. Joshua sends back the lines word for word.
2. Open a PR for `samantha-direct`, with a review of its key handling in `tools/gen/card-keys.py` before anything merges.
3. 15.0: the desktop in `qemu-system-x86_64`, then the real UEFI PC (needs a spare PC that boots from USB).
4. Prune the stale remote branches, after checking each one is merged or dead.

## Restart prompt

```
/loop joshuatree: board results first, then the x86-64 desktop in QEMU toward 15.0; stop at 75% weekly usage
```

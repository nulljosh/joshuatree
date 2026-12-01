# Joshua Tree loop handoff (2026-12-01, night)

## What the loop is

Claude works the roadmap's goals one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Each step is a minor version, each fix a patch. A goal becomes the next major only when its gate truly passes; a gate that needs the board waits for Joshua's board test. The goals and gates are in `docs/ROADMAP.md`, under Version plan.

## Where things stand

- Main is on 14.1.0 (PR 1226): 14.0.0 brought graphics acceleration, 14.0.1 fixed the film's title, and 14.1.0 adds 64-bit (x86-64) user programs that run in ring 3 with their own address space check, a one-image landing hero, and a CI cleanup that stops hiding flaky checks.
- v14 still needs its first board run: `gpu test` on the Pi, which Joshua runs. Presenting is opt-in, so the default boot never touches the GPU.
- v15, the 64-bit PC: slice 4 (apps) is partly done. `user/libjt` for 64-bit and the ring-3 apps are left. Slice 5 (a real UEFI PC) needs a spare PC that boots from USB.

## Next, in order

1. Joshua's board test for graphics acceleration: `gpu test` on the Pi, with `docs/TESTING.md` for the steps. Nothing else in v14 moves until that comes back.
2. x86-64 slice 4 (apps): 64-bit `user/libjt` and the ring-3 apps rebuilt for it, with the 32-bit app ABI kept on i386.
3. x86-64 slice 5, a real PC: UEFI boot from USB, the GOP framebuffer, USB input and a disk. Needs Joshua's spare PC.
4. Carried over: the accent repaint on an already drawn desktop, and refilming the Bluetooth, update and Samantha landing clips on the park.

## Restart prompt

```
/loop joshuatree: x86-64 slice 4 (64-bit libjt and the ring-3 apps) toward v15, and wait on Joshua's gpu test for v14; stop at 75% weekly usage
```

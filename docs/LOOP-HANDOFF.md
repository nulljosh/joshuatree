# Joshua Tree loop handoff (2026-12-03)

## What the loop is

Claude works the roadmap's goals one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Each step is a minor version, each fix a patch. A goal becomes the next major only when its gate passes. The goals and gates are in `docs/ROADMAP.md`, under Version plan. Joshua's rules: nothing may need the Mac relay, never ask Joshua to test, headless only, no reruns of a real failure.

Weekly usage was 85% on 2026-12-03. It resets Monday 2026-12-07 at 11:00 MST. Until then the loop only finishes the PRs already open.

## Where things stand

- Main is 15.0.1 (PR 1239): the landing catches up with 15.0, and Try it zooms into the OS.
- Shipped since 2026-12-01:
  - 14.2.0 (PR 1234): the x86-64 kernel boots to the Pi's desktop in `qemu-system-x86_64`.
  - 14.2.1 (PR 1237): the README opens on one real desktop shot; landing keys stay on the page during the tour.
  - 15.0.0 (PR 1236): the x86-64 desktop boots through UEFI firmware (OVMF) on a GOP framebuffer (`x86_64-uefi-check.py`).
- In flight, merge one at a time (the repo wants up-to-date branches):
  - PR 1240, 15.0.2: the book catches up with 14 and 15 and is linked from the landing.
  - Branch `film-15`, 15.0.3: the landing film ends on "Joshua Tree 15", with `tools/checks/film-major-check.py`.
  - 15.0.4: a repo cleanup PR, made by another agent.
  - 15.0.5: a brand kit and design system PR, made by another agent.
  - 15.0.6: this handoff refresh (docs only).
- Still open:
  - PR 1233 is now 15.1.0: glass icons plus the bug hunt (Bluetooth key spoofing, no user bit on the low PDE, an honest `gpu bench`, release.yml red on an unsigned release, CI's public release key, the X banner from 1231). It is red on a real FAT and heap race in ring3stress and fatcycle. Find the root cause first. Clues: every `drivers/vfs.c` entry already runs under `irq_save`, and FAT reuses deleted (0xE5) slots, so neither plain preemption nor a full root directory explains it. Check whether anything under `drivers/fat.c` or the disk driver turns interrupts back on. The short read-back also happened once on main (run 46612101782, shard 3). fatcycle types with `sendkey`, so check whether it fails only next to heavy checks.
  - PR 1231: close it once 1233 lands.
  - PR 1235: CI on 16 shards, a draft from a stopped agent, not reviewed.
  - Issue 1238: live smoke is red. Chat goes to turing.jaybulb.com over plain HTTP.
- Release signing: no release since 13.19.1 has `kernel8.sig`, so every Pi refuses `update`. Once 1233 ships the public key, CI signs each release. A Pi on an older kernel still needs one release signed with the app key: run `tools/update-sign.sh TAG` on the Mac Mini, which holds `~/.config/joshuatree/app-signing.pem`.
- `samantha-direct` still has no PR. Its key handling in `tools/gen/card-keys.py` needs a review first.
- Branches with no PR that still differ from main: ci-no-third-party-gate, hero-one, pi/wall-anime, v14/gpu-desktop, v15/x64-mem, x86-64-address-spaces and polish-landing-docs. Check each before deleting.
- Still open from 2026-11-21: the accent repaint on an already drawn desktop, and refilming the Bluetooth, update and Samantha clips on the park.

## Next, in order

1. Merge PR 1240 (15.0.2, the book).
2. Ship the film from `film-15` as 15.0.3.
3. Merge the cleanup PR (15.0.4), then the brand kit PR (15.0.5).
4. Fix the FAT and heap race behind ring3stress and fatcycle, land 1233 as 15.1.0, then close 1231.
5. Get the live smoke green again (issue 1238).
6. One release signed with the app key from the Mac Mini, so Pis can `update` again.
7. 15.1: a 64-bit `user/libjt` and every app at ring 3 (slice 4b).
8. 15.2: a real UEFI PC from a USB stick (slice 5).
9. 16, on its own: nothing needs the Mac relay. Gate in the ROADMAP.
10. 17, every core (SMP). Gate in the ROADMAP.
11. 18, your files anywhere: USB storage and ELF apps loaded from disk. Gate in the ROADMAP.

19 and 20 need the board and Joshua's sign-off. The loop stops at 18.

## Restart prompt

```
/loop joshuatree to v18. Each tick: read ~/.claude/usage.json; if five_hour >= 95% wait until resets_at; if seven_day >= 75% stop. Work docs/LOOP-HANDOFF.md "Next, in order", one PR at a time, merged on green, no reruns of real failures. Never the Mac relay, never ask Joshua to test, headless only, terse replies.
```

# Joshua Tree loop handoff (2026-12-01, 15:45 MST)

## What the loop is

Claude works the roadmap's goals one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Each step is a minor version, each fix a patch. A goal becomes the next major only when its gate passes. The goals and gates are in `docs/ROADMAP.md`, under Version plan. Joshua's rules: nothing may need the Mac relay, never ask Joshua to test, headless only, no reruns of a real failure. On 2026-12-01 the loop runs for that day only.

## Where things stand

- Main is 14.1.1 (PR 1232): the landing film has its music back and ends once, on "Joshua Tree 14". 14.1.0 (PR 1226) gave x86-64 ring 3, an address space per program and the one-image hero.
- Open PRs. Merge one at a time: the repo wants up-to-date branches, so every merge reruns the others.
  - 1234, 14.2.0: the x86-64 kernel boots to the Pi's desktop in `qemu-system-x86_64` (`x86_64-desk-check.py`). Every shard passed except suite (2), whose runner died before checkout; only that job was rerun. Merge it next.
  - 1233, to become 14.2.1. It holds:
    - a spoofed Bluetooth keyboard can no longer type before its key is checked (`btc-spoof-check.py`);
    - no user bit on the low PDE;
    - an honest `gpu bench`;
    - release.yml goes red on an unsigned release;
    - CI's public release key (`arch/arm64/release_key.h`);
    - the X banner from PR 1231;
    - fixes for ring-3 checks that read the screen before the app drew it.

    It is red on real races: ring3stress (a FAT write reads back short and the file misses the root; on main, once, a heap block was handed to two owners) and fatcycle ("mkdir cyc did not report created"). Find the root cause before it merges.
  - 1235 (CI on 16 shards) comes from a stopped agent and has not been reviewed. Close 1231 once 1233 merges. 1230 is this file.
- The 15.0 gate was decided on 2026-12-01 (Joshua: "U decide"): the x86-64 desktop booting through UEFI firmware (OVMF) in `qemu-system-x86_64`. A real PC booting from USB becomes a 15.x step. Branch `x86-64-uefi` is building it as 15.0.0.
- The film: branch `film-15` fixes the pop on the end card (its dissolves blended two frozen frames). It also makes `tools/film/bump.py` able to say 15, corrects the caption, aria text and poster, and adds `tools/checks/film-check.py`. Ship it alone right after 15.0, built with `--major 15`.
- Release signing: the JT_RELEASE_KEY secret was set on 2026-12-01; the private key is `~/.config/joshuatree/release-signing.pem` on Dad's Mac. No release since 13.19.1 has `kernel8.sig`, so every Pi refuses `update`. Once 1233 ships the public key, CI signs each release. A Pi still on an older kernel needs one release signed with the app key: run `tools/update-sign.sh TAG` on the Mac that holds `~/.config/joshuatree/app-signing.pem` (the Mac Mini). The Mac's SD reader is dead, so until then a Pi can't be updated at all.
- `samantha-direct` still has no PR. Its key handling in `tools/gen/card-keys.py` needs a review first.
- On 2026-12-01, 9 dead branches were deleted (closed PRs, restorable from each PR). Still without a PR, and each still differs from main: ci-no-third-party-gate, hero-one, pi/wall-anime, v14/gpu-desktop, v15/x64-mem, x86-64-address-spaces and polish-landing-docs. Check each before deleting.
- Still open from 2026-11-21: the accent repaint on an already drawn desktop, and refilming the Bluetooth, update and Samantha clips on the park.

## Next, in order

1. Merge 1234 (14.2.0).
2. Fix the FAT and heap race behind ring3stress and fatcycle, merge 1233 as 14.2.1, then close 1231.
3. Release 15.0.0 from `x86-64-uefi`, with the gate decision written into the ROADMAP.
4. Release the film from `film-15`, built with `--major 15`, as 15.0.1.
5. Then the 15.x steps: the real UEFI PC, a 64-bit `user/libjt` with the apps (slice 4b), then the ROADMAP's next slices up to 15.5.

## Restart prompt

```
/loop joshuatree to v15.5. Each tick: read ~/.claude/usage.json; if five_hour >= 95% wait until resets_at; if seven_day >= 75% stop. Work docs/LOOP-HANDOFF.md "Next, in order", one PR at a time, merged on green, no reruns of real failures. Never the Mac relay, never ask Joshua to test, headless only, terse replies.
```

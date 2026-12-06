# Joshua Tree loop handoff (2026-12-06, 6 AM)

## What the loop is

Claude works toward v20 one pull request at a time until weekly usage reaches 75% or nothing an emulator can prove is left. Goals and gates: `docs/ROADMAP.md`, Version plan (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 the poster redesign and themes). A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. PRs merge themselves on green (`gh pr merge --auto --squash`), no reruns of real failures. Two Haiku agents at most, only when Joshua asks.

## Where things stand

Released: 15.9.0 (PR 1268), version 17's first i386 step: the PC wakes every core the MADT names and parks it. Every check that can leave the relay has; the rest test relay-only features and go with it in 16.0.0.

In flight, branch `v17/next` in `../jt-btfix`: 15.9.1, the same for x86-64 (arch/x86_64/smp.c, `x86_64-smp-check.py`).

## Next, in order

1. Land 15.9.1, then 15.9.2 (first-frame line for the checks, the Picasso line gone, diagram and landing clips on the current desktop, today's board steps 49 to 53 in docs/TESTING.md).
2. 16.0.0 is roadmap step 7: delete `tools/claude-relay/`, the relay fallbacks in `arch/arm64/ask.c` and `hear.h`, YouTube in Blackcomb, the i386 Claude app, and the 24 relay checks or their relay halves (2026-12-06: Joshua said "Decide", Claude picked drop YouTube and delete all relay-only features). It removes features, so it is the major itself: build it as one PR and merge it only after Joshua's TESTING.md step 49 (`sam` with the Mac off) passes. Nothing of it lands in a 15.x release. The landing's Samantha clip shows `sam make me an app`, a relay feature: refilm it on a timer or weather question in the same PR.
3. 17 meanwhile: `smp test` on all three ports (the gate names it; no port has it yet), then the i386 and x86-64 cores take app threads (per-core run queues, a scheduler spinlock). x86-64 under UEFI: efi.c saves the RSDP into handoff.h, arch/x86_64/smp.c follows the XSDT.
4. Board-night queue (TESTING.md 51 to 53): two LE devices at once, Blackcomb scroll lag, Wi-Fi frames over 2048 bytes.

## Restart prompt

```
/loop joshuatree to v20. Each tick: check usage from the hook line; if the session is past 95% wait for its reset; if weekly is past 75% stop. First: the Next, in order list in docs/LOOP-HANDOFF.md, then the Version plan toward 20 (16 on its own: no Mac relay; 17 every core; 18 files anywhere; 19 any screen; 20 poster redesign and themes). One PR at a time, auto-merged on green, no reruns of real failures. A major only when its gate passes; board-only gates wait for Joshua's board test. Never the Mac relay, never ask Joshua to test, headless only, one-line replies. Update docs/LOOP-HANDOFF.md as state changes.
```

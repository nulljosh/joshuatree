# 10. New ground

Two majors came after the book's first edition. Joshua Tree 14 gave the Pi's graphics chip work to do. Joshua Tree 15 boots a third machine, a 64-bit PC, through the same firmware a real PC uses.

## The GPU draws the desktop

Until 14.0 the Pi's CPU drew every pixel. The Pi 4 has a graphics core of its own, the V3D, and `arch/arm64/gpu.c` now drives it: it brings the chip up, fills rectangles and copies the finished frame to the screen.

It is opt-in. Type `gpu present on` in the Console and the V3D presents each frame. If any step fails, the desktop goes back to the CPU and keeps drawing, so a bad GPU can slow the Pi down but never blank it. `gpu test` runs every step on the Pi itself and says which one broke, and `gpu bench` times a present both ways.

> **Note** On a machine with no V3D, every `gpu` call answers "gpu: no V3D on this machine" and returns. The PC build and QEMU share the same desktop code without a single `#ifdef` in it.

## A 64-bit kernel

The PC in Chapter 2 runs in 32-bit protected mode. `arch/x86_64/` is the start of its successor: a kernel that runs in long mode with 64-bit pointers. It came in slices. First a machine (interrupts, the timer, memory, a keyboard and mouse), then ring 3 with an address space per program, then the desktop.

The desktop is not a copy. `arch/x86_64/desk.c` builds the Pi's own painters, wallpaper and text code for x86-64, so the menu bar, dock and Console look the same on all three machines.

**Try it yourself** Build the 64-bit kernel and boot it in QEMU:

```shell
make -C arch/x86_64 run
```

The serial log ends on `JT64 desk up`.

## Booting through UEFI

That `run` target cheats a little: QEMU loads the kernel itself, the way a multiboot loader would. A real PC does not. Its firmware is UEFI, and UEFI only starts a program called `BOOTX64.EFI` from a FAT partition.

`arch/x86_64/efi.c` is that program. It carries the kernel inside it, and when the firmware calls it, it does four things in order:

1. copies the kernel to the address it was linked for, 1 MiB, and zeroes its memory;
2. asks the firmware's graphics output for a 1024 by 768 screen, the desktop's own size;
3. reads the memory map and tells the firmware it is done (ExitBootServices);
4. writes the map and the screen into a small block the kernel already understands (`handoff.h`) and jumps. It never comes back.

![UEFI loads BOOTX64.EFI, which hands the kernel a screen and a memory map.](art/boot.svg)

Every refusal prints its reason on the firmware's console and returns, so a PC that will not boot says why.

**Try it yourself** Build the loader:

```shell
make -C arch/x86_64 efi
```

`tools/checks/x86_64-uefi-check.py` does the rest: it puts `BOOTX64.EFI` on a FAT disk, boots OVMF, the open source UEFI firmware, in `qemu-system-x86_64` with no shortcut at all, and checks the desktop on screen. Like every check in Chapter 9, it is discriminating: a kernel that ignores the screen the loader handed it must fail.

## What is next

The 64-bit apps still need their own `user/libjt`, and the next step after that is a real PC booting from a USB stick, closed by a photograph of the screen. `docs/ROADMAP.md` keeps the order. When they land, this chapter grows with them.

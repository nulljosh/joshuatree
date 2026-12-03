# 10. New ground

Two major versions came after this book's first edition. Joshua Tree 14 put the Pi's graphics chip to work. Joshua Tree 15 starts a third kind of machine, a modern 64-bit PC, the same way a real PC starts.

## The GPU draws the desktop

Until 14.0, the Pi's main processor, the **CPU**, drew every pixel itself. But the Pi 4 has a graphics core of its own, the **V3D**, and `arch/arm64/gpu.c` now drives it. It switches the chip on, fills rectangles, and copies each finished picture, or **frame**, to the screen.

You choose to turn it on. Type `gpu present on` in the Console and the V3D shows each frame. If any step fails, the desktop hands the work back to the CPU and keeps drawing. A faulty GPU can slow the Pi down, but it can never leave you with a blank screen. `gpu test` runs every step on the Pi itself and tells you which one broke, and `gpu bench` times the work both ways.

> **Note** On a machine with no V3D, every `gpu` command answers "gpu: no V3D on this machine" and stops. The PC version and QEMU share the same desktop code, without a single special case for them.

## A 64-bit kernel

The PC in Chapter 2 runs in 32-bit protected mode. `arch/x86_64/` is the start of what comes next: a kernel that runs in **long mode**, where every memory address is 64 bits wide, so it can reach far more memory.

It was built in slices. First the machine itself: interrupts, the timer, memory, a keyboard and mouse. Then ring 3, with each program in its own separate memory. Then the desktop.

The desktop is not a copy. `arch/x86_64/desk.c` takes the Pi's own drawing, wallpaper and text code and builds it for the 64-bit PC, so the menu bar, the dock and the Console look the same on all three machines.

> **Try it yourself** Build the 64-bit kernel and boot it in QEMU:
>
> ```shell
> make -C arch/x86_64 run
> ```
>
> The serial log ends with `JT64 desk up`.

## Booting through UEFI

That `run` command cheats a little: QEMU loads the kernel itself. A real PC doesn't. Its firmware is **UEFI**, and UEFI will only start a program called `BOOTX64.EFI` from a FAT disk.

`arch/x86_64/efi.c` is that program. It carries the kernel inside it. When the firmware starts it, it does four things, in order:

1. It copies the kernel to the place in memory it was built for, the 1 MiB mark, and clears the memory the kernel will use.
2. It asks the firmware for a screen of 1024 by 768 pixels, the desktop's own size.
3. It reads the **memory map**, the firmware's list of which memory is free, and tells the firmware it is finished with it.
4. It writes the map and the screen's details into a small block the kernel already knows how to read (`handoff.h`), and jumps into the kernel. It never comes back.

![UEFI loads BOOTX64.EFI, which hands the kernel a screen and a memory map.](art/boot.svg)

If any step fails, it prints the reason on the screen and stops. A PC that won't start tells you why.

> **Try it yourself** Build the loader:
>
> ```shell
> make -C arch/x86_64 efi
> ```

`tools/checks/x86_64-uefi-check.py` does the rest. It puts `BOOTX64.EFI` on a pretend FAT disk, starts OVMF, a free UEFI firmware, in `qemu-system-x86_64` with no shortcuts at all, and checks that the desktop appears. Like every check in Chapter 9, it is discriminating: a kernel that ignores the screen the loader handed it must fail.

## What's next

The 64-bit PC still needs its own `user/libjt` before the apps can run on it. After that comes a real PC starting from a USB stick, and the proof will be a photograph of its screen. `docs/ROADMAP.md` keeps the order. When those land, this chapter grows with them.

# 1. Your first boot

In this chapter you build the kernel and boot it, first in QEMU and then on a real Raspberry Pi 4.

## Building it

From the top of the repository:

```shell
make
```

`make` compiles every file under `kernel/`, `drivers/` and `lib/` with clang for a bare i386 machine and links them into one file, `kernel.elf`. Nothing in it calls an operating system, because there is none: the kernel is the first code that runs after the firmware.

## Booting it

```shell
make run
```

QEMU starts a virtual PC, loads `kernel.elf` and jumps to it. A few seconds later you see the desktop: a menu bar, the dock and the flat blue wallpaper the PC starts on.

> **Note** `./check.sh` boots the same kernel without a window and proves it reached the desktop. Every change to this repository is checked that way, and by about four hundred other checks, before it can merge.

## On a Raspberry Pi

The Pi build lives in `arch/arm64/`. Put a micro SD card in your Mac and run:

```shell
tools/flash-pi.sh
```

It builds `kernel8.img`, writes it and the Pi's firmware to the card, and keeps whatever was there as a backup. Put the card in the Pi, connect a screen, a keyboard and a mouse, and turn it on. The Pi boots on its own painting, Joshua Tree at dusk.

> **Try it yourself** Open the Terminal from the dock and type `mem`, then `cores`. The first shows how much memory the kernel has handed out; the second lists the Pi's four cores. Both answers come from code you just built.

## What just happened

Two builds came out of one repository. The PC kernel is 32-bit x86 and boots under QEMU or from a USB stick. The Pi kernel is 64-bit ARM and boots from the card. They share drivers, fonts and the look, and each has its own way of starting, which is the next chapter.

## Summary

You built a kernel with one command and booted it twice, once in a virtual PC and once on real hardware. The next chapter follows it through its first second: from the firmware's jump to the first pixel.

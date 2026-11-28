# 2. From power to pixel

This chapter follows the kernel through its first second, from the firmware's jump to the first pixel on the screen.

## Two machines, one desktop

Joshua Tree runs on two kinds of computer. On a PC the firmware loads `kernel.elf` and jumps into it in 32-bit protected mode; the code under `kernel/` and `drivers/` takes it from there. On the Raspberry Pi 4 the GPU's firmware reads `kernel8.img` from the card's first partition and starts it on an ARM core; that build lives in `arch/arm64/`, beside its own `main.c`.

The two share a lot: the FAT driver, the PNG, JPEG and inflate decoders in `drivers/`, the fonts and the look. They do not share a boot.

![The PC and the Pi boot differently and meet at the same desktop.](art/boot.svg)

## The first instructions

On the PC, `boot/` holds the few lines of assembly the firmware jumps to. They set up a stack and call `kmain`, the kernel's C entry point. From there every subsystem starts in turn: memory, interrupts, the timer, the keyboard and mouse, the disk, then the screen.

On the Pi the firmware starts the kernel on core 0 and parks the other three. `arch/arm64/main.c` turns on the MMU and the caches, wakes the other cores, finds the framebuffer through the firmware's mailbox and starts drawing.

## The splash

On the Pi the first thing you see is a grey screen with the tree drawn in one ink. `arch/arm64/crash.c` draws it, `splash_mark`, from a 400 pixel coverage map in `splash_mark.h`. The map ships deflated and is unpacked the first time it is needed, by the same `drivers/inflate.c` that reads PNG files.

> **Note** Why compress a picture inside a kernel? Because a Pi updates itself over the network into a buffer of about 4 MB, and every byte of the image counts. Chapter 7 tells that story.

## The wallpaper

`arch/arm64/wall.c` paints the desktop's background. The default on the Pi is a painting, Joshua Tree at dusk, kept as 960 by 540 pixels in 256 colours and scaled up to the screen. `wall_span` works out one row at a time with a fixed-point step, because dragging a window repaints wallpaper every frame and a division per pixel would show.

> **Try it yourself** Open Settings and pick a flat colour for the wallpaper, then pick Park again. The flat colours cost almost nothing to draw; the painting costs one table lookup a pixel.

## Summary

The firmware hands over, the kernel draws a splash, then the wallpaper, then the desktop on top. The next chapter is that desktop.

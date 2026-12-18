# 1. Your first boot

In this chapter you build Joshua Tree and start it twice: first on a pretend computer inside your Mac, then on a real Raspberry Pi 4.

## Building it

In Terminal, inside the `joshuatree` folder, type:

```shell
make
```

`make` is a tool that follows a recipe. Joshua Tree's recipe, the `Makefile`, tells it to compile every file under `kernel/`, `drivers/` and `lib/` for an i386 processor (the 32-bit Intel family) and join them into one file called `kernel.elf`.

The **kernel** is the heart of an operating system. It is the first program to run after the computer's built-in startup code, the **firmware**, has finished. That means the kernel has no one to ask for help. There is no operating system underneath it to open files or draw text. The kernel has to do all of that itself.

## Booting it

**Booting** means starting a computer and its operating system. Type:

```shell
make run
```

QEMU starts a pretend PC, loads `kernel.elf` and jumps to its first instruction. A few seconds later you see the desktop: a menu bar along the top, the dock along the bottom, and Dunes, the same picture of ridges at dusk the Pi starts with.

> **Note** `./check.sh` boots the same kernel without opening a window and checks that it reached the desktop. Every change to Joshua Tree has to pass that check, and about four hundred others, before it is allowed in.

## On a Raspberry Pi

The Pi version lives in its own folder, `arch/arm64/`. Put a micro SD card in your Mac and type:

```shell
tools/flash-pi.sh
```

This builds `kernel8.img`, the Pi's version of the kernel, and copies it to the card along with the Pi's own startup files. Anything already on the card is saved as a backup first. Put the card in the Pi, plug in a screen, a keyboard and a mouse, and switch it on. The Pi starts on a wallpaper called Dunes: glass hills at sunset, with one tiny Joshua tree on the far ridge. The first time, it says hello and helps you make your account.

> **Try it yourself** Open Terminal from the dock and type `mem`, then `cores`. `mem` shows how much memory the kernel has handed out so far. `cores` lists the Pi's four **cores**, the parts of its processor that can each run a program at the same time. Both answers come from code you just built.

## What just happened

One project made two different systems. The PC kernel is written for **32-bit x86**, the kind of processor in older PCs, and runs in QEMU or from a USB stick. The Pi kernel is written for **64-bit ARM**, the kind of processor in phones and in the Pi, and runs from the card.

Because the processors are different, the two kernels start up in different ways. But they share a lot: the **drivers** (code that talks to one piece of hardware, like the disk or the keyboard), the fonts and the look. How each one starts is the next chapter.

## Summary

You built a kernel with one command and booted it twice: once on a pretend PC and once on a real computer. Next, you follow it through its first second, from the moment the firmware lets go to the first dot of colour on the screen.

# Preface

This book is about one computer system, built from nothing, and how every part of it works.

The system is called Joshua Tree. It is an **operating system**: the program that starts when you switch a computer on, draws the screen, listens to the keyboard and runs every other app. Windows, macOS and Android are operating systems too. Joshua Tree is much smaller, and that is the point. It is small enough to read all the way through.

Joshua Tree runs on three kinds of computer: an older 32-bit PC, the Raspberry Pi 4 (a whole computer about the size of a deck of cards), and, since version 15, a modern 64-bit PC. It has its own desktop, its own apps, and Samantha, a voice that answers when you talk to it. Nothing underneath it was borrowed from another operating system. It doesn't even use libc, the standard toolbox almost every C program leans on. When something happens on the screen, a file in the Joshua Tree project made it happen, and this book shows you which one.

## Who this book is for

You don't need to have built an operating system before. It helps to have written a little code in any language: Python, Scratch, Swift or C. More than that, you need to be curious about what happens between pressing the power button and seeing a desktop.

Every new word is explained the first time it appears, in **bold**. Code comes in short pieces, and every piece is explained.

This edition covers Joshua Tree 16.

## How to read it

Read the chapters in order the first time. Each one builds on the one before and ends with something you can run. Type the commands yourself instead of copying them. You learn a machine through your fingers.

> **Note** This book is built from the same files as the system. When the code changes, the chapter that describes it changes with it.

When you see a block like this one, it is something to type into the Terminal app on a Mac:

```shell
make run
```

## Getting Joshua Tree

Open Terminal and type these three lines. The first copies the project onto your computer, the second steps into its folder, and the third installs the two tools it needs:

```shell
git clone https://github.com/nulljosh/joshuatree
cd joshuatree
brew install lld qemu
```

If Terminal says it can't find `brew`, install Homebrew first from brew.sh.

`lld` is a **linker**: it joins the pieces of the system into one file a computer can start. QEMU is an **emulator**: a pretend computer that runs inside your Mac, so you can start Joshua Tree without touching real hardware. The **compiler**, which turns code into instructions the processor understands, is already on your Mac. It's called clang.

## Pictures

Most pictures in this book are screenshots of Joshua Tree itself, taken by a script (`tools/gen/book-shots.py`) that starts the real system and presses the keys. A few are printed in blue dots and lines, like an old book. Two of those began as photographs on Wikimedia Commons:

- Chapter 1: *Raspberry Pi 4 Model B - Side* by Laserlicht, CC BY-SA 4.0. The plate made from it is shared under the same licence.
- Chapter 2: *Intel 80386 DX die* by Pauli Rautakorpi, CC BY 3.0.

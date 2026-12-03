# Preface

This book builds a whole computer from nothing and shows you every part of it. Joshua Tree is a kernel for the PC, the Raspberry Pi 4 and, since 15, a 64-bit PC that boots through UEFI, the desktop it draws, the apps that run on it and Samantha, who answers when you talk to it. There is no libc and no borrowed operating system underneath. When something happens on the screen, some file in this repository made it happen, and this book shows you which one.

You do not need to have written a kernel before. You need to have written a little code in something, C or Python or Swift, and to be curious about what happens between pressing the power button and seeing a desktop.

This edition covers Joshua Tree 15.

## How to read it

Read the chapters in order the first time. Each one builds on the last and ends with something you can boot. Type the commands in yourself; you learn a machine through your fingers.

> **Note** The book is built from the same repository as the system, so a chapter and the code it describes change together.

When you see a block like this one, it is something to type in a terminal on your Mac:

```shell
make run
```

## Getting Joshua Tree

Clone the repository and install the two tools it needs:

```shell
git clone https://github.com/nulljosh/joshuatree
cd joshuatree
brew install lld qemu
```

That is all. Stock Apple clang builds the kernel; QEMU runs it.

## Pictures

The chapter plates are dithered, with scanlines, from Joshua Tree's own painting and screenshots, and from two photographs on Wikimedia Commons:

- Chapter 1: *Raspberry Pi 4 Model B - Side* by Laserlicht, CC BY-SA 4.0. The plate made from it is shared under the same licence.
- Chapter 2: *Intel 80386 DX die* by Pauli Rautakorpi, CC BY 3.0.

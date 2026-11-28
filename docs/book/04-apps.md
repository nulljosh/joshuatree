# 4. Apps

An app on Joshua Tree is a small program that runs in user mode, ring 3, with its own window. If it crashes, the kernel ends that app and the desktop keeps going.

## Where they live

Each app is one C file under `user/`: Notes, Calculator, Mines, Hamurabi and the rest. They link against `user/libjt`, a tiny library that draws, reads keys and talks to the kernel through system calls. There is no libc here either.

![Apps run in ring 3 and reach the hardware only through the kernel.](art/layers.svg)

## System calls

An app cannot touch the screen, the card or the network directly. It asks the kernel with a system call: draw this rectangle, read this file, what key was pressed. The kernel checks the request, does the work and hands back the answer. That boundary is why one app crashing never takes the others with it.

## Building one

The Makefile compiles each app, compresses it and embeds it in the kernel, so a fresh card already has every app. Apps you add later come as signed bundles from the store.

## Signed apps

A store app comes with a signature, an ECDSA P-256 signature over the app's name and its bytes. `arch/arm64/appsig.c` checks it with BearSSL before a single byte is written to the card. An app signed as one name will not verify under another.

> **Try it yourself** Open Hamurabi and rule your city for a few years. Then look at `user/hamurabi.c`: the whole game, its window and its rules, in one file you can read in an evening.

## Summary

Apps are ordinary C programs held at arm's length by the kernel. Next, where they keep their files.

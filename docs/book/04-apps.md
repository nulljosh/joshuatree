# 4. Apps

An app on Joshua Tree is a small program with its own window. It runs in **user mode**, also called **ring 3**: a fenced-off area where a program can only do what the kernel allows. If an app crashes, the kernel closes that app and the desktop carries on.

## Where they live

Each app is one C file in the `user/` folder: Notes, Calculator, Mines, Hamurabi and the rest. They all use `user/libjt`, a tiny **library** (a shared set of ready-made functions) that draws, reads keys and talks to the kernel. There is no libc here either. The biggest of the games is Depths, the first 3D game on Joshua Tree, a maze shooter like the old Doom: two levels of brick and mossy stone lit by flickering torches, three kinds of creature, a key to find for each locked door, and a map of what you have seen. Every texture is worked out from noise when a level starts, so none is stored, and all of it is one C file.

The newest is Sheets, a **spreadsheet**: a grid where a cell can hold a sum of other cells. Apps here are built with no decimal arithmetic in the chip, so Sheets counts in ten-thousandths, whole numbers only, which is also why money adds up to the cent.

![Apps run in ring 3 and reach the hardware only through the kernel.](art/layers.svg)

## System calls

An app can't touch the screen, the card or the network itself. It has to ask the kernel, with a **system call**: "draw this rectangle", "read this file", "which key was pressed?" The kernel checks the request, does the work and hands back the answer. Think of a bank counter: you never walk into the vault, you ask the teller. That wall between apps and hardware is why one app crashing never takes the others down with it.

The smallest real app in the project is `user/hello.c`. It exists to prove that system calls work, and it's worth reading all of it. Here is how it begins:

**Listing 4-1:** An app with no libc and no crt0, from `user/hello.c` (abridged)

```c
#include "jtsys.h"

__attribute__((section(".text.start"), used))
void _start(void) {
    put("jt-hello: start\n");

    int fd = jt_open("HELLO.TXT", 0);
    if (fd < 0) {
        put_num("jt-hello: open failed ", fd);
        jt_exit(1);
    }
    put_num("jt-hello: fd=", fd);

    char buf[64];
    int n = jt_read(fd, buf, sizeof buf);
    ...
```

Most C programs start at a function called `main`. This one has none. The kernel jumps straight to the start of the program, so `_start` must be the very first thing in the file the compiler produces. The `section(".text.start")` line makes sure it is.

`_start` can never `return`, because nothing called it, so there is nowhere to return to. It finishes with `jt_exit` instead. Each `jt_` function is one system call, and each system call has a number. This program uses the first eight, written down in `docs/ARCHITECTURE.md`. If one of those numbers changed, every app would break. Protecting you from that kind of change is exactly what a major version number is for.

## Building one

The Makefile compiles each app, squeezes it and packs it inside the kernel, so a fresh card already has every app on it. Apps you add later come from the store as **signed** bundles.

## Signed apps

A store app arrives with a **digital signature**: a number that only the holder of a secret key can make, but that anyone with the matching public key can check. Joshua Tree uses a kind called ECDSA P-256. Before a single byte is written to the card, `arch/arm64/appsig.c` checks the signature with BearSSL, a small security library. An app signed under one name won't pass under another.

**Listing 4-2:** Checking a signature, from `arch/arm64/appsig.c`

```c
static int signed_by(const unsigned char *key,
                     const char *name, unsigned n,
                     const void *img, unsigned long len,
                     const unsigned char *sig, unsigned siglen) {
    if (!n || n > 8 || siglen < APPSIG_MIN || siglen > APPSIG_MAX
        || key[0] != 0x04) return 0;
    br_sha256_context h;
    unsigned char d[32];
    br_sha256_init(&h);
    br_sha256_update(&h, "JTAPP1", 7);   /* the NUL too */
    br_sha256_update(&h, name, n);
    br_sha256_update(&h, "", 1);
    br_sha256_update(&h, img, len);
    br_sha256_out(&h, d);
    br_ec_public_key pk = { BR_EC_secp256r1, (unsigned char *)key, 65 };
    return br_ecdsa_i31_vrfy_asn1(&br_ec_all_m31, d, sizeof d,
                                  &pk, sig, siglen) == 1;
}
```

The first line throws out anything the wrong size: no name, a name longer than eight letters, or a signature too short or too long. It also refuses a key that isn't written the usual way, which always starts with the byte 4.

Next comes a **hash**. SHA-256 boils any amount of data down to a 32-byte fingerprint. Change one byte of the input and the fingerprint changes completely. This fingerprint covers more than the app. It starts with the word `JTAPP1` and a zero byte, so a signature made for apps can't be reused anywhere else. Then comes the app's name, so a signed `SUN.APP` renamed to something else no longer passes. Only then come the app's own bytes.

The last line asks BearSSL whether the signature matches that fingerprint and the public key it was given. For an app, `appsig_ok` always passes the app key built into the system. BearSSL does the heavy maths. This function decides exactly what is being signed.

Two apps show how far one file can go. jmux is a terminal with a list of workspaces down its left side. Each is a separate shell with its own name and folder, and its row turns orange when a job there has finished or something asks for you. Depths draws its whole maze with rays, one for every two columns of the window. Until 26.20 a creature you shot became a stain in a single frame. Now each one keeps a small clock that counts down from 50, and the number says how far it has fallen. Most animation is like that: a number that changes a little every tick, and a drawing that reads it.

Vancouver Vice, since 30.17, is a whole city you walk through and see in 3D. There is no graphics chip doing the work. The program turns every wall, tree and car into flat shapes with three or more corners, works out where each corner lands on the screen, and paints the shapes one row of dots at a time. Near things must hide far ones, so beside the picture it keeps a second grid of numbers that says how far away each dot is, and a new dot is painted only when it is nearer than the old one. The Pi has four cores, so they share the rows between them and all paint at once.

> **Try it yourself** Open Vice on the Pi, press any key, then press `b`. The game now plays itself: watch how it keeps to the right and slows before a corner. Press `b` again to take over.

> **Try it yourself** Open jmux and type `name work`. Press Ctrl+T for a second workspace, type `sleep 5 done`, and press Ctrl+1 to go back. Five seconds later the second row turns orange.

> **Try it yourself** Open Hamurabi and rule your city for a few years. Then open `user/hamurabi.c`: the whole game, its window and its rules, in one file you can read in an evening.

Some apps here are copies of Joshua's other apps, and a copy goes stale while the real one moves on. `tools/apps-upstream.json` records which commit of the real app each copy caught up with, and `python3 tools/app-drift.py` counts the commits since, stalest first. In 16.3.0 Epiphany's Simulator tab became Autopilot. It shows the real Epiphany's one trading rule: hold SSO while the S&P 500 is above its average of the last 200 days, else BIL. In 16.4.0 Keyrate began scoring by the real app's own test cases, so a score means the same here as on the web, and 16.5.0 gave Toroid the real one's six named patterns. The list went stale too: by December it named three copies out of seventeen. Since 30.20.0 every program is either in it or marked as the system's own, and a check fails when one is in neither.

## One box for everything

Spotlight began as a way to open an app by its name. Version 30.9.0 made it the place to look for anything. Type "ferry" and the note whose first line says so is the top row; type "blue har" and the song is. Files, the people in your contacts and the apps share the same list, ranked by where the letters fall: at the start of a name first, then at the start of a word, then anywhere.

When the words are something the Pi can do, like "dark mode" or "remind me to call Ann", the first row offers to do it. The last row always hands the words to Samantha. The Pi's own files, its settings and what she remembers about you, are never offered. `tools/checks/arm64-search-check.py` types a fixed set of searches and checks what comes first.

## Summary

Apps are ordinary C programs that the kernel keeps at arm's length. Next, where they keep their files.

# 4. Apps

An app on Joshua Tree is a small program that runs in user mode, ring 3, with its own window. If it crashes, the kernel ends that app and the desktop keeps going.

## Where they live

Each app is one C file under `user/`: Notes, Calculator, Mines, Hamurabi and the rest. They link against `user/libjt`, a tiny library that draws, reads keys and talks to the kernel through system calls. There is no libc here either.

![Apps run in ring 3 and reach the hardware only through the kernel.](art/layers.svg)

## System calls

An app cannot touch the screen, the card or the network directly. It asks the kernel with a system call: draw this rectangle, read this file, what key was pressed. The kernel checks the request, does the work and hands back the answer. That boundary is why one app crashing never takes the others with it.

The smallest real app in the repository is `user/hello.c`. It exists to prove the system call interface, and it is worth reading whole. Here is its start:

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

There is no `main`. The kernel jumps to the load address itself, so `_start` must be the first thing in the binary, which is what the `section(".text.start")` attribute arranges. It can never `return`, because nothing called it; it ends with `jt_exit`. Every `jt_` function is one system call, one of eight numbers written down in `docs/ARCHITECTURE.md`. If any of those numbers changed, this program would break, and that is exactly what a major version is meant to protect you from.

## Building one

The Makefile compiles each app, compresses it and embeds it in the kernel, so a fresh card already has every app. Apps you add later come as signed bundles from the store.

## Signed apps

A store app comes with a signature, an ECDSA P-256 signature over the app's name and its bytes. `arch/arm64/appsig.c` checks it with BearSSL before a single byte is written to the card. An app signed as one name will not verify under another.

**Listing 4-2:** Checking an app's signature, from `arch/arm64/appsig.c`

```c
int appsig_ok(const char *name, unsigned n, const void *img, unsigned long len,
              const unsigned char *sig, unsigned siglen) {
    if (!n || n > 8 || siglen < APPSIG_MIN || siglen > APPSIG_MAX) return 0;
    br_sha256_context h;
    unsigned char d[32];
    br_sha256_init(&h);
    br_sha256_update(&h, "JTAPP1", 7);   /* the NUL too */
    br_sha256_update(&h, name, n);
    br_sha256_update(&h, "", 1);
    br_sha256_update(&h, img, len);
    br_sha256_out(&h, d);
    br_ec_public_key pk = { BR_EC_secp256r1,
                            (unsigned char *)app_key, sizeof app_key };
    return br_ecdsa_i31_vrfy_asn1(&br_ec_all_m31, d, sizeof d,
                                  &pk, sig, siglen) == 1;
}
```

The hash covers more than the app. It starts with `JTAPP1` and a zero byte, so the key's signatures mean something only to this check. Then comes the app's name, so a signed `SUN.APP` renamed to something else no longer verifies. Only then come the app's bytes. BearSSL does the elliptic-curve arithmetic; this function decides what is being signed.

> **Try it yourself** Open Hamurabi and rule your city for a few years. Then look at `user/hamurabi.c`: the whole game, its window and its rules, in one file you can read in an evening.

## Summary

Apps are ordinary C programs held at arm's length by the kernel. Next, where they keep their files.

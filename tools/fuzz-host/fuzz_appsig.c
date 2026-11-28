/* Fuzzes arch/arm64/appsig.c on the host under ASan and UBSan, with the vendored BearSSL, run by tools/checks/appsig-fuzz-check.sh.
   NAME.SIG is a file anyone can put on the card. The check script makes a throwaway key (built in as APP_KEY_H), an image and
   its signature by tools/signapp.sh; argv: the image, the signature, the name it was signed as. The good pair must pass. Every
   cut of the signature, fixed-seed mutations of it, lengths past APPSIG_MAX, one flipped image byte and another name must
   not. Seconds, no QEMU.
   13.27.6, `fuzz_appsig os IMAGE APP.SIG REL.SIG OTHER.SIG RELAPP.SIG`: the kernel image signed by the app key and by CI's
   release key (built in as RELEASE_KEY_H) both pass appsig_os_ok, the same cuts and mutations of the release one do not, nor
   a third key's; and the release key never passes appsig_ok, for the kernel's name or for an app (RELAPP.SIG signs the image
   as an app called "fuzz"). `fuzz_appsig nokey IMAGE REL.SIG`, built with an all-zero release key: nothing it signs passes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "appsig.h"

static long g_cases;
static unsigned char *slurp(const char *p, unsigned long *n) {
    FILE *f = fopen(p, "rb"); if (!f) { perror(p); exit(1); }
    fseek(f, 0, SEEK_END); *n = (unsigned long)ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *b = malloc(*n ? *n : 1); if (fread(b, 1, *n, f) != *n) exit(1); fclose(f);
    return b;
}
static int one(const char *name, const unsigned char *img, unsigned long len, const unsigned char *sig, unsigned sl) {
    g_cases++;
    unsigned char *s = malloc(sl ? sl : 1); memcpy(s, sig, sl);   /* exactly its size, so a read past it is an ASan error */
    int r = appsig_ok(name, (unsigned)strlen(name), img, len, s, sl);
    free(s);
    return r;
}
static int os_one(const unsigned char *img, unsigned long len, const unsigned char *sig, unsigned sl) {
    g_cases++;
    unsigned char *s = malloc(sl ? sl : 1); memcpy(s, sig, sl);
    int r = appsig_os_ok(img, len, s, sl);
    free(s);
    return r;
}
static unsigned rnd_state = 777;
static unsigned rnd(void) { rnd_state = rnd_state * 1103515245u + 12345u; return rnd_state >> 8; }
static int os_mode(int argc, char **argv) {
    unsigned long il, a, r, o, ra;
    if (!strcmp(argv[1], "nokey")) {
        if (argc != 4) return 1;
        unsigned char *img = slurp(argv[2], &il), *rel = slurp(argv[3], &r);
        int bad = os_one(img, il, rel, (unsigned)r);
        free(img); free(rel);
        if (bad) { puts("FAIL: with an all-zero release key, a release signature still passed"); return 1; }
        puts("APPSIG NOKEY: PASS"); return 0;
    }
    if (argc != 7) { puts("usage: fuzz_appsig os IMAGE APP.SIG REL.SIG OTHER.SIG RELAPP.SIG"); return 1; }
    unsigned char *img = slurp(argv[2], &il), *app = slurp(argv[3], &a), *rel = slurp(argv[4], &r), *oth = slurp(argv[5], &o), *relapp = slurp(argv[6], &ra);
    if (!os_one(img, il, app, (unsigned)a)) { puts("FAIL: the kernel signed by the app key did not pass appsig_os_ok"); return 1; }
    if (!os_one(img, il, rel, (unsigned)r)) { puts("FAIL: the kernel signed by CI's release key did not pass appsig_os_ok"); return 1; }
    if (os_one(img, il, oth, (unsigned)o)) { puts("FAIL: the kernel signed by a third key passed appsig_os_ok"); return 1; }
    if (one("os.image", img, il, rel, (unsigned)r)) { puts("FAIL: CI's release key passed appsig_ok, the app check"); return 1; }
    if (one("fuzz", img, il, relapp, (unsigned)ra)) { puts("FAIL: an app signed by CI's release key passed appsig_ok"); return 1; }
    if (os_one(img, il, relapp, (unsigned)ra)) { puts("FAIL: an app's signature passed as the kernel's"); return 1; }
    for (unsigned k = 0; k < r; k++) if (os_one(img, il, rel, k)) { printf("FAIL: the release signature cut to %u bytes passed\n", k); return 1; }
    unsigned char m[APPSIG_MAX + 16];
    for (int t = 0; t < 3000; t++) {
        unsigned len = (unsigned)r; memcpy(m, rel, r);
        unsigned p = rnd() % len; m[p] ^= (unsigned char)(1 + rnd() % 255);
        if (os_one(img, il, m, len)) { puts("FAIL: a changed release signature passed"); return 1; }
    }
    img[il / 3] ^= 0x40;
    if (os_one(img, il, rel, (unsigned)r)) { puts("FAIL: one flipped image byte still passed the release key"); return 1; }
    free(img); free(app); free(rel); free(oth); free(relapp);
    fprintf(stderr, "appsig-fuzz os: %ld cases\n", g_cases);
    puts("APPSIG OS: PASS");
    return 0;
}
int main(int argc, char **argv) {
    if (argc >= 2 && (!strcmp(argv[1], "os") || !strcmp(argv[1], "nokey"))) return os_mode(argc, argv);
    if (argc != 4) { puts("usage: fuzz_appsig IMAGE SIG NAME"); return 1; }
    unsigned long il, sl; unsigned char *img = slurp(argv[1], &il), *sig = slurp(argv[2], &sl);
    const char *name = argv[3];
    if (!one(name, img, il, sig, (unsigned)sl)) { puts("FAIL: the good signature did not verify"); return 1; }
    for (unsigned k = 0; k < sl; k++) if (one(name, img, il, sig, k)) { printf("FAIL: the signature cut to %u bytes verified\n", k); return 1; }
    unsigned char m[APPSIG_MAX + 16];
    for (int t = 0; t < 3000; t++) {
        unsigned len = (unsigned)sl; memcpy(m, sig, sl);
        int edits = 1 + (int)(rnd() % 3);
        for (int e = 0; e < edits; e++) {
            unsigned p = rnd() % len, op = rnd() % 4;
            if (op == 0) m[p] ^= (unsigned char)(1 + rnd() % 255);
            else if (op == 1) m[p] = (unsigned char)(rnd() % 2 ? 0x80 | (rnd() & 0x7f) : 0);
            else if (op == 2 && len + 1 < sizeof m) { memmove(m + p + 1, m + p, len - p); m[p] = (unsigned char)rnd(); len++; }
            else if (len > 2) { memmove(m + p, m + p + 1, len - p - 1); len--; }
        }
        if (len == sl && !memcmp(m, sig, sl)) continue;
        if (one(name, img, il, m, len)) { puts("FAIL: a changed signature verified"); return 1; }
    }
    unsigned char big[APPSIG_MAX + 9]; memset(big, 0x30, sizeof big); memcpy(big, sig, sl);
    if (one(name, img, il, big, sizeof big)) { puts("FAIL: a signature over APPSIG_MAX was taken"); return 1; }
    img[il / 2] ^= 1;
    if (one(name, img, il, sig, (unsigned)sl)) { puts("FAIL: one flipped image byte still verified"); return 1; }
    img[il / 2] ^= 1;
    if (one("other", img, il, sig, (unsigned)sl)) { puts("FAIL: the signature verified for another name"); return 1; }
    free(img); free(sig);   /* LeakSanitizer runs on Linux (CI), not on a Mac */
    fprintf(stderr, "appsig-fuzz: %ld cases\n", g_cases);
    puts("APPSIG FUZZ: PASS");
    return 0;
}

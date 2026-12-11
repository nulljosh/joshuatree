/* update.c (9.3.0): self-update with a fallback kernel.
   `update` asks UPDATE_BASE for version.txt (the release's version, then a line on what is new) and, when it names a newer
   version whose signature is already published, opens Software Update (desk.c's centred card). Update and Restart (or
   `update install`) fetches kernel8.img and kernel8.sig from that version's own release (UPDATE_DL<version>/, never
   latest/, so a release published in between cannot mix) and checks the signature with appsig.c, under the name "os.image"
   (a dot no app name can have, so no signed app is ever a signed kernel), before it writes a byte. tools/update-sign.sh
   signs the release's image on Joshua's Mac with the app key; since 13.27.6 release.yml also signs it with CI's own release key
   (release_key.h, trusted for the OS image only), so a release installs with no step on the Mac. Then:
   - KERNEL8.NEW and KERNEL8.SIG beside the running KERNEL8.IMG, TRYBOOT.TXT (config.txt plus kernel=kernel8.new), JT/UPDATE.VER;
   - a restart with the firmware's tryboot flag (mailbox tag 0x00038064), so that one boot reads TRYBOOT.TXT, and any boot
     after it reads config.txt again. A firmware that refuses the flag gets no restart: the staged files go.
   The new kernel, once it has run UPDATE_SETTLE seconds, reads KERNEL8.NEW back, checks it against KERNEL8.SIG again (a short
   or bad read never becomes the kernel), and only then makes it KERNEL8.IMG. If it never gets that far, the next power-on is
   the old kernel from config.txt: it finds UPDATE.VER naming another version, drops the staged files and says so on the menu
   bar. arm64-update-check.py proves the signature gates, the staging, the commit and the fallback on QEMU; the tryboot flag
   is the firmware's and needs the board. UPDATE_BASE= and UPDATE_DL= point it at a stub for that check only (FORCE rebuilds
   the object, as store.c's). */
#include "appsig.h"
int ask_keys_only_in_kernel(void);   /* ask.c, 13.19.0: 1 when a release image would lose a key the card has no copy of */
#ifndef UPDATE_BASE
#define UPDATE_BASE "https://github.com/nulljosh/joshuatree/releases/latest/download/"
#endif
#ifndef UPDATE_DL
#define UPDATE_DL "https://github.com/nulljosh/joshuatree/releases/download/"   /* then the tag, which is the version */
#endif
#define UPDATE_SETTLE 20   /* seconds the new kernel runs before it is kept */
#define SIG_MAX 1024
extern void (*cmd_out)(const char *s);   /* cmd.c */
void cmd_dec(unsigned v);
int browser_get(const char *url, char **body, unsigned *n);   /* browser.c */
unsigned long heap_mark(void); void heap_release(unsigned long m);
void *kmalloc(unsigned n);
int sd_ready(void); int sd_enter_jt(int make);
int fat_read_file(const char *name, void *buf, unsigned bufsize); int fat_replace_file(const char *name, const void *data, unsigned len);
int fat_delete(const char *name); void fat_cwd_set(unsigned cluster);
void uart_puts(const char *s); void menubar_notify(const char *message); unsigned ticks(void);
void update_dialog(const char *ver, const char *what);   /* desk.c: the Software Update card */
int power_restart_tryboot(void);                         /* power.h: 0 when the firmware refused the flag */
void power_restart(void);                                /* power.h: a plain restart (24.3.0, jtboot's staging) */
int fat_read_at(const char *name, unsigned off, void *buf, unsigned len); int fat_write_at(const char *name, unsigned off, const void *buf, unsigned len);
int fat_write_file(const char *name, const void *data, unsigned len); void fat_list(void (*cb)(const char *name, unsigned size, int is_dir));

static char latest[16], news[96];
static int settle = -1, tries;   /* settle 0 or more: this boot is the staged version, kept at that tick */

static int get(const char *base, const char *ver, const char *file, char **body, unsigned *n) {
    char url[192]; unsigned o = 0;
    for (const char *p = base; *p && o < 120; p++) url[o++] = *p;
    if (ver) { for (const char *p = ver; *p && o < 140; p++) url[o++] = *p; url[o++] = '/'; }
    for (const char *p = file; *p && o < 190; p++) url[o++] = *p;
    url[o] = 0;
    return browser_get(url, body, n);
}
static unsigned trimlen(const char *s, unsigned n) { while (n && (s[n - 1] == ' ' || s[n - 1] == '\n' || s[n - 1] == '\r')) n--; return n; }
static int same(const char *a, unsigned an, const char *b) { unsigned bn = 0; while (b[bn]) bn++; bn = trimlen(b, bn); an = trimlen(a, an); if (an != bn) return 0; for (unsigned i = 0; i < an; i++) if (a[i] != b[i]) return 0; return 1; }
static int newer(const char *a, const char *b) {   /* 10.0.0 audit: is version a after b? Numbers, dot by dot; an old release is never offered */
    for (;;) {
        unsigned x = 0, y = 0;
        while (*a >= '0' && *a <= '9') x = x * 10 + (unsigned)(*a++ - '0');
        while (*b >= '0' && *b <= '9') y = y * 10 + (unsigned)(*b++ - '0');
        if (x != y) return x > y;
        if (*a != '.' && *b != '.') return 0;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
}
static void drop_staged(void) {
    fat_cwd_set(0); fat_delete("KERNEL8.NEW"); fat_delete("KERNEL8.SIG"); fat_delete("TRYBOOT.TXT");
    if (sd_enter_jt(0)) fat_delete("UPDATE.VER");
    fat_cwd_set(0);
}
static void fail(const char *line, const char *notice) {   /* the Terminal's line, and the menu bar for the button, which has no Terminal */
    cmd_out(line); uart_puts(line); menubar_notify(notice);
}

void update_check(void) {   /* `update` */
    unsigned long mark = heap_mark();
    char *b; unsigned n;
    int st = get(UPDATE_BASE, 0, "version.txt", &b, &n);
    if (st != 200 || !b || !n) { cmd_out("update: the release could not be reached"); if (st > 0) { cmd_out(", it said "); cmd_dec((unsigned)st); } cmd_out("\n"); heap_release(mark); return; }
    unsigned i = 0, k = 0;
    while (i < n && b[i] != '\n' && k + 1 < sizeof latest) latest[k++] = b[i++];
    latest[k] = 0; k = trimlen(latest, k); latest[k] = 0;
    k = 0; if (i < n) i++;
    while (i < n && b[i] != '\n' && k + 1 < sizeof news) news[k++] = b[i++];
    news[k] = 0;
    heap_release(mark);
    if (same(JT_VERSION, sizeof JT_VERSION - 1, latest)) { cmd_out("update: "); cmd_out(latest); cmd_out(" is the newest; this is it\n"); latest[0] = 0; return; }
    if (!newer(latest, JT_VERSION)) { cmd_out("update: the release is "); cmd_out(latest); cmd_out(", older than this; nothing to do\n"); latest[0] = 0; return; }
    mark = heap_mark();   /* release.yml publishes version.txt before Joshua signs: no signature yet, nothing offered */
    st = get(UPDATE_DL, latest, "kernel8.sig", &b, &n);
    heap_release(mark);
    if (st != 200 || !n) { cmd_out("update: "); cmd_out(latest); cmd_out(" is not signed yet; try again later\n"); latest[0] = 0; return; }
    cmd_out("update: "); cmd_out(latest); cmd_out(" is out (this is " JT_VERSION "); update install gets it\n");
    update_dialog(latest, news);
}

/* 24.3.0: a card jtboot starts from (JT/OS.IMG and OS.SIG beside it) is updated the jtboot way. The running kernel's image and
   signature are copied to OS.OLD and OS.OSG first, in 64 KiB pieces (the heap has no room for two kernels), then the new
   image and signature become OS.IMG and OS.SIG and OS.NEW asks jtboot for one try; then a plain restart. Torn at any point,
   the next start is still safe: a half-written OS.IMG fails its signature and jtboot starts OS.OLD, and a new kernel that
   never clears OS.TRY is rolled back. */
static unsigned os_img_size; static int os_img_seen;
static int upper_eq(const char *a, const char *b) { for (; *a && *b; a++, b++) if ((*a >= 'a' && *a <= 'z' ? *a - 32 : *a) != *b) return 0; return *a == *b; }
static void os_img_cb(const char *name, unsigned size, int is_dir) { if (!is_dir && upper_eq(name, "OS.IMG")) { os_img_seen = 1; os_img_size = size; } }
static int under_jtboot(void) {   /* JT/OS.IMG and JT/OS.SIG are on the card; leaves the cursor in JT/ when they are */
    os_img_seen = 0;
    if (!sd_enter_jt(0)) { fat_cwd_set(0); return 0; }
    fat_list(os_img_cb);
    char s[8];
    if (os_img_seen && os_img_size && fat_read_at("OS.SIG", 0, s, 1) == 1) return 1;
    fat_cwd_set(0); return 0;
}
static int keep_old(void) {   /* JT/OS.IMG and OS.SIG to OS.OLD and OS.OSG, in JT/ */
    char *sig = kmalloc(SIG_MAX), *buf = kmalloc(65536);
    int sl = sig ? fat_read_file("OS.SIG", sig, SIG_MAX) : -1;
    if (!buf || sl <= 0 || sl >= SIG_MAX) return 0;
    fat_delete("OS.OLD");
    if (!fat_write_file("OS.OLD", 0, os_img_size)) return 0;
    for (unsigned off = 0; off < os_img_size; ) {
        unsigned want = os_img_size - off < 65536 ? os_img_size - off : 65536;
        if (fat_read_at("OS.IMG", off, buf, want) != (int)want || fat_write_at("OS.OLD", off, buf, want) != (int)want) return 0;
        off += want;
    }
    return fat_replace_file("OS.OSG", sig, (unsigned)sl);
}

void update_install(void) {   /* `update install`, or Update and Restart */
    if (!latest[0]) { fail("update: run update first, to see what is out\n", "Check for updates first"); return; }
    if (!sd_ready()) { fail("update: no card to put it on\n", "The update needs the card"); return; }
    if (ask_keys_only_in_kernel()) {   /* 13.19.0: a key only this kernel holds would be lost; once the card holds them all, it may update */
        fail("update: this kernel holds your Wi-Fi key and the card does not; flash it once more with tools/flash-pi.sh, which puts them on the card, and update works from then on\n", "Flash once more with flash-pi.sh");
        uart_puts("update: keys only in the kernel, not replaced\n"); return;
    }
    unsigned long mark = heap_mark();
    char *img, *sig; unsigned il, sl;
    int st = get(UPDATE_DL, latest, "kernel8.img", &img, &il);
    if (st != 200 || !img || il < 4096) { fail("update: the image could not be fetched; restart and try again\n", "The update could not be downloaded"); heap_release(mark); return; }
    st = get(UPDATE_DL, latest, "kernel8.sig", &sig, &sl);
    if (st != 200 || !sig || sl > SIG_MAX || !appsig_os_ok(img, il, (const unsigned char *)sig, sl)) {   /* nothing is written unless it is signed */
        fail(st == 200 ? "update: the image's signature does not match, so nothing was changed\n" : "update: the release has no signature, so nothing was changed\n", "The update was not signed; nothing changed");
        uart_puts("update: refused\n"); heap_release(mark); return;
    }
    if (under_jtboot()) {
        int ok = keep_old() && fat_replace_file("OS.IMG", img, il) && fat_replace_file("OS.SIG", sig, sl) && fat_replace_file("OS.NEW", "1", 1);
        fat_cwd_set(0);
        heap_release(mark);
        if (!ok) { fail("update: the card did not take it; restart and try again\n", "The card did not take the update"); return; }
        cmd_out("update: "); cmd_out(latest); cmd_out(", "); cmd_dec(il); cmd_out(" bytes, signed, is OS.IMG with the old kernel kept as OS.OLD; restarting into it\n");
        uart_puts("update: restarting into "); uart_puts(latest); uart_puts(" (jtboot)\n");
        power_restart();
        return;
    }
    char *cfg = kmalloc(8192 + 64); int cl = -1;
    fat_cwd_set(0);
    if (cfg) { cl = fat_read_file("CONFIG.TXT", cfg, 8193); if (cl < 0) cl = 0; }   /* no config.txt: the firmware's defaults, as before */
    if (!cfg || cl > 8192) {   /* 10.0.0 audit: a TRYBOOT.TXT from half a config.txt could boot without its overlays: stage nothing */
        fail("update: CONFIG.TXT could not be read whole; nothing changed\n", "The update could not read config.txt");
        heap_release(mark); return;
    }
    for (const char *p = "\n[all]\nkernel=kernel8.new\n"; *p; p++) cfg[cl++] = *p;
    int ok = fat_replace_file("KERNEL8.NEW", img, il) && fat_replace_file("KERNEL8.SIG", sig, sl) && fat_replace_file("TRYBOOT.TXT", cfg, (unsigned)cl);
    unsigned vl = 0; while (latest[vl]) vl++;
    if (ok) ok = sd_enter_jt(1) && fat_replace_file("UPDATE.VER", latest, vl);
    fat_cwd_set(0);
    heap_release(mark);
    if (!ok) { drop_staged(); fail("update: the card did not take it; nothing changed\n", "The card did not take the update"); return; }
    cmd_out("update: "); cmd_out(latest); cmd_out(", "); cmd_dec(il); cmd_out(" bytes, signed, is staged; restarting into it\n");
    uart_puts("update: restarting into "); uart_puts(latest); uart_puts(" (tryboot)\n");
    if (power_restart_tryboot()) return;
    drop_staged();   /* the firmware refused tryboot, and a plain restart would only drop it on the next boot */
    fail("update: the firmware did not take the tryboot flag; nothing changed\n", "The firmware refused the update restart");
}

/* 24.1.0: jtboot (boot0.c) gives a new JT/OS.IMG one try and leaves JT/OS.TRY on the card while it runs. This kernel
   clears it once it has run UPDATE_SETTLE seconds, the same bar a KERNEL8.NEW meets; a kernel that crashes or hangs
   before then leaves it, and jtboot rolls back to OS.OLD on the next start. */
static int jt_try = -1;
void update_boot(void) {   /* after sd_mount: is an update staged, and is this it? */
    char v[16];
    if (!sd_ready() || !sd_enter_jt(0)) return;
    if (fat_read_file("OS.TRY", v, sizeof v) >= 0) { jt_try = (int)ticks() + UPDATE_SETTLE * 100; uart_puts("jtboot: this kernel is on its one try; kept after it runs a while\n"); }
    int n = fat_read_file("UPDATE.VER", v, sizeof v - 1);
    fat_cwd_set(0);
    if (n <= 0) return;
    v[n] = 0;
    if (same(v, (unsigned)n, JT_VERSION)) { settle = (int)ticks() + UPDATE_SETTLE * 100; tries = 0; uart_puts("update: "); uart_puts(v); uart_puts(" started from KERNEL8.NEW; kept after it runs a while\n"); return; }
    drop_staged();
    uart_puts("update: "); uart_puts(v); uart_puts(" did not start; this is " JT_VERSION ", kept\n");
    menubar_notify("The update did not start; kept this version");
}

void update_tick(void) {   /* the poll loop: commit once the new kernel has run UPDATE_SETTLE seconds */
    if (jt_try >= 0 && (int)(ticks() - (unsigned)jt_try) >= 0) {
        jt_try = -1;
        fat_cwd_set(0);
        int gone = sd_enter_jt(0) && fat_delete("OS.TRY");
        fat_cwd_set(0);
        if (gone) uart_puts("jtboot: this kernel has run its settling time; kept, OS.TRY cleared\n");
        else uart_puts("jtboot: the card did not take OS.TRY away\n");
    }
    if (settle < 0 || (int)(ticks() - (unsigned)settle) < 0) return;
    settle = -1;
    unsigned long mark = heap_mark();
    unsigned cap = 6u << 20;   /* ponytail: one 6 MiB buffer, the kernel is 5.3 (20.0.1); since 20.0.2 the 32 MiB heap holds it on a 1080p Pi; a busy heap retries below, a streamed check if it ever must not */
    char *img = kmalloc(cap), *sig = kmalloc(SIG_MAX);
    fat_cwd_set(0);
    int n = img && sig ? fat_read_file("KERNEL8.NEW", img, cap) : -1;
    int sl = n > 0 ? fat_read_file("KERNEL8.SIG", sig, SIG_MAX) : -1;
    int good = n > 0 && sl > 0 && (unsigned)n < cap && appsig_os_ok(img, (unsigned)n, (const unsigned char *)sig, (unsigned)sl);   /* 10.0.0 audit: a short read never becomes the kernel */
    int ok = good && fat_replace_file("KERNEL8.IMG", img, (unsigned)n);
    heap_release(mark);
    if (!good && ++tries < 5) {   /* no memory now, or a flaky read: once a minute, five times */
        settle = (int)ticks() + 6000; uart_puts("update: KERNEL8.NEW did not read back whole; trying again in a minute\n"); return;
    }
    if (!good) {   /* five times: it is damaged on the card, and the old kernel takes back over */
        drop_staged();
        uart_puts("update: KERNEL8.NEW does not match its signature on the card; dropped, the next restart is the old version\n");
        menubar_notify("The update was damaged on the card; restart to go back");
        return;
    }
    if (!ok) { uart_puts("update: the card did not take KERNEL8.IMG\n"); menubar_notify("The card did not take the update"); return; }
    drop_staged();
    uart_puts("update: committed, KERNEL8.IMG is " JT_VERSION "\n");
    menubar_notify("Updated to " JT_VERSION);
}

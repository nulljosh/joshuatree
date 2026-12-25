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
#include "update.h"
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
int browser_get_from(const char *url, char *buf, unsigned cap, unsigned from, unsigned *have, unsigned *whole);
int wifi_rejoin(void);   /* wifi.c: 0 where there is no Wi-Fi chip */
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
/* 26.18.0: Settings' About page and the Software Update card ask here (update_ask), and the main loop runs it (update_tick):
   never from inside the input poll, whose own pass the wait below polls. While it waits on the network the arrow still
   moves and the page shows how much is in; it used to hold the whole screen still, which looked like a crash (Joshua, on
   the board, 2026-12-13). update_busy drops key presses and clicks meanwhile: a page opened then would take the one
   connection the download is on. */
int update_busy;
static int want, phase;
static char said[72];
static unsigned got_kb, all_kb, drawn_at, in_before;   /* in_before: bytes of the image already in when this try began */
extern void (*net_idle)(void); extern void (*net_progress)(const char *reply, unsigned have);   /* drivers/net.c */
void update_changed(void);   /* settings_ui.h: draws the page again when it shows */
int bt_link_live(void); void bt_drain(void);   /* bt.c */
void usb_poll(void); void virtio_input_poll(void); void pointer_flush(void); void audio_pump(void);
int sudo_may_write(void);   /* sudo.c */
int update_phase(void) { return phase; }
const char *update_said(void) { return said; }
const char *update_latest(void) { return latest; }
const char *update_news(void) { return news; }
unsigned update_kb(unsigned *all) { *all = all_kb; return got_kb; }
static void now_at(int p, const char *line) {
    unsigned i = 0; for (; line[i] && i < sizeof said - 1; i++) said[i] = line[i]; said[i] = 0;
    phase = p; update_changed();
}
static void idle(void) {   /* every pass of a network wait: a hundred times a second, the pointer and the sound */
    static unsigned last; unsigned t = ticks();
    if (t == last) return;
    last = t; usb_poll(); virtio_input_poll(); if (bt_link_live()) bt_drain();   /* 26.20.0: a Bluetooth mouse moves the arrow too; one that is gone is not dialled now, that would take Wi-Fi */
    pointer_flush(); audio_pump();
}
static void progress(const char *r, unsigned have) {   /* the kernel's reply so far: Content-Length once, then the bar five times a second */
    if (phase != UP_LOADING || have < 12 || r[9] != '2') return;   /* a redirect's reply is not the download */
    if (in_before + have < got_kb * 1024) return;   /* a file that began again, or the signature: the bar never goes back */
    if (said[0] == 'R') now_at(UP_LOADING, "Downloading");   /* it was Reconnecting */
    if (!all_kb)
        for (unsigned i = 0; i + 17 < have && i < 4096 && !(r[i] == '\n' && r[i + 1] == '\r'); i++) {
            const char *w = "\ncontent-length:"; unsigned j = 0;
            while (w[j] && (r[i + j] >= 'A' && r[i + j] <= 'Z' ? r[i + j] + 32 : r[i + j]) == w[j]) j++;
            if (w[j]) continue;
            unsigned v = 0; for (i += j; i < have && r[i] == ' '; i++) {}
            for (; i < have && r[i] >= '0' && r[i] <= '9' && v < 100000000; i++) v = v * 10 + (unsigned)(r[i] - '0');
            all_kb = (in_before + v) >> 10; break;
        }
    got_kb = (in_before + have) >> 10;
    if (ticks() - drawn_at >= 20) { drawn_at = ticks(); update_changed(); }
}
static void busy(int on) { update_busy = on; net_idle = on ? idle : 0; net_progress = on ? progress : 0; }
static int settle = -1, tries;   /* settle 0 or more: this boot is the staged version, kept at that tick */

static void address(char url[192], const char *base, const char *ver, const char *file) {
    unsigned o = 0;
    for (const char *p = base; *p && o < 120; p++) url[o++] = *p;
    if (ver) { for (const char *p = ver; *p && o < 140; p++) url[o++] = *p; url[o++] = '/'; }
    for (const char *p = file; *p && o < 190; p++) url[o++] = *p;
    url[o] = 0;
}
static int get(const char *base, const char *ver, const char *file, char **body, unsigned *n) {
    char url[192]; address(url, base, ver, file);
    return browser_get(url, body, n);
}
/* 26.20.0: the image, however often the connection breaks. One try that went quiet for 8 s used to throw away all that had
   come, and on the board (2026-12-13, Wi-Fi) 5 MB never made it in one. Each try now goes on from the last byte in hand;
   after two in a row that bring nothing the Wi-Fi is joined again, and after six it ends and says how far it got. The
   signature over the whole is checked after, as before, so a piece from anywhere else is refused. 1 with the image, or 0
   with the reason in why. */
#define IMG_CAP (12u << 20)   /* 30.19.2: 12 MiB, from 6, so later releases have room for more apps. release.yml refused over 5.9 MiB
                                 until Pis ran this (30.30.1: 7.9 MiB now, Joshua's Pi being past 30.19.2); the board's 48 MiB heap holds it, and a busy heap falls back below */
#define IMG_MIN (6u << 20)    /* the old cap: what every Pi in the field can already take */
#define STUCK_MAX 6
static void cat(char *d, unsigned cap, const char *s) { unsigned n = 0; while (d[n]) n++; while (*s && n + 1 < cap) d[n++] = *s++; d[n] = 0; }
static void cat_n(char *d, unsigned cap, unsigned v) { char t[12]; unsigned k = sizeof t; t[--k] = 0; do t[--k] = (char)('0' + v % 10); while (v /= 10); cat(d, cap, t + k); }
static void cat_mb(char *d, unsigned cap, unsigned kb) { cat_n(d, cap, kb >> 10); cat(d, cap, "."); cat_n(d, cap, (kb & 1023) * 10 >> 10); }
static int fetch_image(char **img, unsigned *il, char why[72]) {
    char url[192]; address(url, UPDATE_DL, latest, "kernel8.img");
    unsigned cap = IMG_CAP; char *b = 0; unsigned have = 0, whole = 0, stuck = 0;
    for (; cap >= IMG_MIN && !(b = kmalloc(cap)); cap -= 2u << 20) {}   /* as big as the heap allows, down to the old cap */
    why[0] = 0;
    if (!b) { cat(why, 72, "Not enough free memory. Restart, then try again"); return 0; }
    while (stuck < STUCK_MAX) {
        unsigned was = have; in_before = have;
        int st = browser_get_from(url, b, cap, have, &have, &whole);
        in_before = 0;
        if (st > 0 && st != 200 && st != 206) { cat(why, 72, "The release answered "); cat_n(why, 72, (unsigned)st); return 0; }
        if (st > 0 && have >= whole) { *img = b; *il = have; return 1; }
        stuck = have > was ? 0 : stuck + 1;
        uart_puts("update: the connection broke at "); { char t[16] = ""; cat_n(t, sizeof t, have); uart_puts(t); } uart_puts(" bytes, going on from there\n");
        now_at(UP_LOADING, "Reconnecting");
        if (stuck == 2 || stuck == 4) wifi_rejoin();   /* the menu bar can say connected when nothing gets through */
        else for (unsigned t = ticks(); ticks() - t < 100; ) idle();
    }
    cat(why, 72, "The download stopped");
    if (whole) { cat(why, 72, " at "); cat_mb(why, 72, have >> 10); cat(why, 72, " of "); cat_mb(why, 72, whole >> 10); cat(why, 72, " MB"); }
    cat(why, 72, ". Try again");
    return 0;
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
    cmd_out(line); uart_puts(line); menubar_notify(notice); now_at(UP_FAILED, notice);
}

static void check(void) {
    unsigned long mark = heap_mark();
    char *b; unsigned n;
    int st = get(UPDATE_BASE, 0, "version.txt", &b, &n);
    for (int t = 0; t < 2 && st == -1; t++) st = get(UPDATE_BASE, 0, "version.txt", &b, &n);   /* 30.7.1: the board's first check after a restart said "No answer" with Wi-Fi up; the signature's fetch already tries three times */
    if (st != 200 || !b || !n) { cmd_out("update: the release could not be reached"); if (st > 0) { cmd_out(", it said "); cmd_dec((unsigned)st); } cmd_out("\n"); heap_release(mark); now_at(UP_FAILED, st == -1 ? "No answer. Is Wi-Fi connected?" : "The release could not be reached"); return; }
    unsigned i = 0, k = 0;
    while (i < n && b[i] != '\n' && k + 1 < sizeof latest) latest[k++] = b[i++];
    latest[k] = 0; k = trimlen(latest, k); latest[k] = 0;
    k = 0; if (i < n) i++;
    while (i < n && b[i] != '\n' && k + 1 < sizeof news) news[k++] = b[i++];
    news[k] = 0;
    heap_release(mark);
    if (same(JT_VERSION, sizeof JT_VERSION - 1, latest)) { cmd_out("update: "); cmd_out(latest); cmd_out(" is the newest; this is it\n"); latest[0] = 0; now_at(UP_NEWEST, "Up to date"); return; }
    if (!newer(latest, JT_VERSION)) { cmd_out("update: the release is "); cmd_out(latest); cmd_out(", older than this; nothing to do\n"); latest[0] = 0; now_at(UP_NEWEST, "Up to date"); return; }
    mark = heap_mark();   /* release.yml publishes version.txt before Joshua signs: no signature yet, nothing offered */
    st = get(UPDATE_DL, latest, "kernel8.sig", &b, &n);
    heap_release(mark);
    if (st != 200 || !n) { cmd_out("update: "); cmd_out(latest); cmd_out(" is not signed yet; try again later\n"); latest[0] = 0; now_at(UP_NEWEST, "A new version is nearly ready. Try again soon"); return; }
    cmd_out("update: "); cmd_out(latest); cmd_out(" is out (this is " JT_VERSION "); update install gets it\n");
    now_at(UP_OUT, "");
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

static void install(void) {
    if (!latest[0]) { fail("update: run update first, to see what is out\n", "Check for updates first"); return; }
    if (!sd_ready()) { fail("update: no card to put it on\n", "The update needs the card"); return; }
    if (ask_keys_only_in_kernel()) {   /* 13.19.0: a key only this kernel holds would be lost; once the card holds them all, it may update */
        fail("update: this kernel holds your Wi-Fi key and the card does not; flash it once more with tools/flash-pi.sh, which puts them on the card, and update works from then on\n", "Flash once more with flash-pi.sh");
        uart_puts("update: keys only in the kernel, not replaced\n"); return;
    }
    got_kb = all_kb = 0; now_at(UP_LOADING, "Downloading");   /* drawn before the mark, so nothing the page keeps is rolled back */
    unsigned long mark = heap_mark();
    char *img, *sig, why[72]; unsigned il, sl;
    if (!fetch_image(&img, &il, why)) { cmd_out("update: "); cmd_out(why); uart_puts("update: "); uart_puts(why); fail("\n", why); heap_release(mark); return; }
    int st = -1;
    for (int tries = 0; tries < 3 && st < 0; tries++) st = get(UPDATE_DL, latest, "kernel8.sig", &sig, &sl);
    if (st < 0) { fail("update: the connection stopped before the signature came, so nothing was changed\n", "The download stopped. Try again"); heap_release(mark); return; }
    if (st != 200 || !sig || sl > SIG_MAX || !appsig_os_ok(img, il, (const unsigned char *)sig, sl)) {   /* nothing is written unless it is signed */
        fail(st == 200 ? "update: the image's signature does not match, so nothing was changed\n" : "update: the release has no signature, so nothing was changed\n", "The update was not signed; nothing changed");
        uart_puts("update: refused\n"); heap_release(mark); return;
    }
    now_at(UP_SAVING, "Putting it on the card, then restarting");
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

void update_check(void) {   /* `update`, or Check for Updates */
    if (update_busy || net_idle) { cmd_out("update: the network is busy, try again in a moment\n"); return; }
    got_kb = all_kb = 0; now_at(UP_CHECKING, "Checking");
    busy(1); check(); busy(0);
}
void update_install(void) {   /* `update install`, or Update and Restart */
    if (update_busy || net_idle) { cmd_out("update: the network is busy, try again in a moment\n"); return; }
    if (!latest[0]) {   /* 26.25.0: not checked since it started: look first, and go on only if there is something newer */
        got_kb = all_kb = 0; now_at(UP_CHECKING, "Checking");
        busy(1); check(); busy(0);
        if (phase != UP_OUT) return;   /* check() has said why */
    }
    if (latest[0]) { cmd_out("update: downloading "); cmd_out(latest); cmd_out(", then it restarts\n"); }
    busy(1); install(); busy(0);
}
void update_show(void) { if (phase == UP_OUT) update_dialog(latest, news); }   /* `update` in the Terminal: the card, as before */
void update_ask(int put_it_on) {   /* a button: the main loop's next pass does it */
    if (update_busy || want) return;
    if (put_it_on && !sudo_may_write()) { uart_puts("update: not an admin\n"); menubar_notify("Only an admin can update"); now_at(UP_OUT, "Only an admin can update"); return; }
    want = put_it_on ? 2 : 1;
}

/* 24.1.0: jtboot (boot0.c) gives a new JT/OS.IMG one try and leaves JT/OS.TRY on the card while it runs. This kernel
   clears it once it has run UPDATE_SETTLE seconds, the same bar a KERNEL8.NEW meets; a kernel that crashes or hangs
   before then leaves it, and jtboot rolls back to OS.OLD on the next start. */
static int jt_try = -1;
static const char *boot_notice;   /* 30.7.1: said once the desktop is up; said at boot, it ran out before anyone saw it (the board, 30.0.1) */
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
    boot_notice = "The update did not start; kept this version";
}

void update_tick(void) {   /* the poll loop: a button's check or install, then: commit once the new kernel has run UPDATE_SETTLE seconds */
    if (want) { int w = want; want = 0; if (w == 2) update_install(); else update_check(); }
    { extern int login_live; if (boot_notice && !login_live) { menubar_notify(boot_notice); boot_notice = 0; } }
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
    unsigned cap = IMG_CAP;   /* 30.19.2: as fetch_image's, then down to the old 6 MiB on a busy heap. ponytail: one buffer, the kernel is 5.3 (20.0.1); since 20.0.2 the 32 MiB heap holds it on a 1080p Pi; a busy heap retries below, a streamed check if it ever must not */
    char *img = 0, *sig = kmalloc(SIG_MAX);
    for (; cap >= IMG_MIN && !(img = kmalloc(cap)); cap -= 2u << 20) {}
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

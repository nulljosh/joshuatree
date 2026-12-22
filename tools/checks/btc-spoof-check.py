#!/usr/bin/env python3
"""Classic Bluetooth keyboard spoofing (arch/arm64/btc.c, 13.28's reconnect), on the host with clang.

btc.c is compiled for the Mac against stub radio, card and keyboard functions; its two timer reads (cntpct_el0, cntfrq_el0)
become a fake clock in milliseconds, nothing else is changed. A small C driver plays the radio: HCI events into btc_event,
ACL packets into btc_acl, every command btc_poll sends answered at once. The card holds a saved keyboard (JT/BTLINK.BIN).

  1. impostor (14.1.2): something wearing the saved keyboard's address calls, is accepted (it is the saved address), and
     before the saved key has been proven it asks for HID control and interrupt, sends its own Configuration Request and
     Response for both channels, then a boot report with H held on interrupt. Nothing may be typed and no SET_PROTOCOL may
     go out: before encryption a channel is only ever pending. Its Authentication Complete 0x05 (wrong key) hangs it up and
     the saved keyboard stays on the card. Before 14.1.2 this typed the H: btc_acl reads the link from Connection Complete
     on (13.28, so the keyboard's early request is heard), and on_sig configured a pending channel, so the impostor reached
     hs 3 and on_data handed its reports to hid_kbd with no key ever checked.
  2. keyboard: the real keyboard calls next, asks for control and interrupt before encryption (both pending), the saved key
     passes, encryption comes on, both are accepted and configured, SET_PROTOCOL goes out, and its H is typed.
  3. reconnect: it hangs up and calls again, opening control only at first. With control configured and interrupt not yet
     open nothing says ready and no SET_PROTOCOL goes out (the last link's channel state is not carried over); once it
     opens interrupt it is ready and types.
  4. two saved: headphones are paired next; the card holds both records, and the keyboard still calls in and types.
Discriminating: keep one record on the card and part 4 loses the keyboard; drop the before-encryption gate in on_sig and on_data and part 1 types the H; keep the last link's channel
state in link_fresh and part 3 is ready with only control open.
Skips (exit 0) when clang is missing.
Usage: tools/checks/btc-spoof-check.py   (from the repo root)
"""
import os, re, shutil, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir

root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
if not shutil.which("clang"):
    print("SKIP: clang not installed"); sys.exit(0)
tmp = scratch_dir("btc-spoof")

src = open(os.path.join(root, "arch/arm64/btc.c")).read()
NOW = re.compile(r'static unsigned long now\(void\) \{[^\n]*cntpct_el0[^\n]*\}')
MS = re.compile(r'static unsigned long ms\(unsigned n\) \{[^\n]*cntfrq_el0[^\n]*\}')
if not NOW.search(src) or not MS.search(src):
    print("FAIL: btc.c's now() or ms() is no longer the one-line timer read this check replaces"); sys.exit(1)
src = NOW.sub("static unsigned long now(void) { return host_clock; }", src)
src = MS.sub("static unsigned long ms(unsigned n) { return n; }", src)
src = "extern unsigned long host_clock;\n" + src
open(os.path.join(tmp, "btc_host.c"), "w").write(src)

DRIVER = r'''
#include <stdio.h>
#include <string.h>
#include "btc.h"
#include "sbc.h"
unsigned long host_clock = 1000;
static char out[16384]; static unsigned outn;
static void log_line(const char *s) { while (*s && outn < sizeof out - 1) out[outn++] = *s++; out[outn] = 0; }
void kputs(const char *s) { log_line(s); }
static void cmd_out_fn(const char *s) { log_line(s); }
void (*cmd_out)(const char *s) = cmd_out_fn;
void term_output(int on) { (void)on; }
void ask_redraw(void) {}
int bt_radio_ready(void) { return 1; }
/* the card: JT/BTLINK.BIN, up to four 62 byte records */
static unsigned char card[248]; static int card_has; static unsigned card_len = 62;
int sd_ready(void) { return 1; }
int sd_enter_jt(int make) { (void)make; return 1; }
int fat_chdir(const char *n) { (void)n; return 1; }
int fat_read_file(const char *name, void *buf, unsigned size) {
    if (strcmp(name, "BTLINK.BIN") || !card_has) return -1;
    unsigned n = size < card_len ? size : card_len; memcpy(buf, card, n); return (int)n;
}
int sd_write(const char *name, const void *d, unsigned n) { if (strcmp(name, "BTLINK.BIN") || !n || n % 62 || n > sizeof card) return 0; memcpy(card, d, n); card_len = n; card_has = 1; return 1; }
int sd_remove(const char *name) { if (!strcmp(name, "BTLINK.BIN")) card_has = 0; return 1; }
/* what btc.c sends: HCI commands and ACL packets */
static unsigned ops[256], nops;
void bt_hci_cmd(unsigned op, const unsigned char *p, unsigned n) { (void)p; (void)n; if (nops < 256) ops[nops++] = op; }
static unsigned setproto, conn_resp_ok, conn_resp_pend;
int bt_tx(const unsigned char *b, unsigned n) {
    if (n < 9 || b[0] != 2) return 1;
    unsigned cid = b[7] | b[8] << 8u; const unsigned char *p = b + 9; unsigned pl = n - 9;
    if (cid == 0x0070 && pl == 1 && p[0] == 0x70) setproto++;   /* SET_PROTOCOL boot on the keyboard's control CID */
    if (cid == 1 && pl >= 12 && p[0] == 0x03) { unsigned res = p[8] | p[9] << 8u; if (res == 0) conn_resp_ok++; else if (res == 1) conn_resp_pend++; }
    return 1;
}
/* the keyboard side of the kernel */
static unsigned typed;
void hid_kbd(const unsigned char *r, unsigned len, unsigned char *prev) {
    (void)prev; for (unsigned i = 2; i < len; i++) if (r[i]) typed++;
}
void kinput(unsigned type, unsigned code, int value) { (void)type; (void)code; (void)value; }
void sbc_init(struct sbc_enc *e, unsigned rate, unsigned bitpool) { (void)e; (void)rate; (void)bitpool; }
unsigned sbc_encode(struct sbc_enc *e, const short *pcm, unsigned char *o) { (void)e; (void)pcm; (void)o; return 0; }

static const unsigned char KEYB[6] = { 1, 2, 3, 4, 5, 6 }, KEY[16] = { 0xA5, 0x5A, 0xA5, 0x5A, 0xA5, 0x5A, 0xA5, 0x5A, 0xA5, 0x5A, 0xA5, 0x5A, 0xA5, 0x5A, 0xA5, 0x5A };
#define HANDLE 0x0B
static void pump(void) {   /* every queued command out, each answered at once (Read Buffer Size: 1021 bytes, 64 packets) */
    for (int i = 0; i < 64 && btc_poll(); i++) {
        unsigned op = ops[nops - 1];
        if (op == 0x1005) { unsigned char r[7] = { 0, 0xFD, 0x03, 64, 64, 0, 8 }; btc_done(op, r, 7); }
        else { unsigned char r[1] = { 0 }; btc_done(op, r, 1); }
    }
}
static int sent(unsigned op) { for (unsigned i = 0; i < nops; i++) if (ops[i] == op) return 1; return 0; }
static void ev(unsigned code, const unsigned char *p, unsigned n) { btc_event(code, p, n); pump(); }
static void acl(unsigned cid, const unsigned char *pl, unsigned n) {   /* one L2CAP frame from the device, a start packet */
    unsigned char b[64]; b[0] = HANDLE; b[1] = 0x20; b[2] = (unsigned char)(n + 4); b[3] = 0;
    b[4] = (unsigned char)n; b[5] = 0; b[6] = (unsigned char)cid; b[7] = (unsigned char)(cid >> 8);
    memcpy(b + 8, pl, n); btc_acl(b, n + 8); pump();
}
static void sig(unsigned code, unsigned id, const unsigned char *d, unsigned n) {
    unsigned char p[32] = { (unsigned char)code, (unsigned char)id, (unsigned char)n, 0 }; memcpy(p + 4, d, n); acl(1, p, n + 4);
}
static void conn_req(unsigned id, unsigned psm, unsigned scid) { unsigned char d[4] = { (unsigned char)psm, 0, (unsigned char)scid, (unsigned char)(scid >> 8) }; sig(0x02, id, d, 4); }
static void cfg_req(unsigned id, unsigned dcid) { unsigned char d[8] = { (unsigned char)dcid, (unsigned char)(dcid >> 8), 0, 0, 0x01, 0x02, 0xA0, 0x02 }; sig(0x04, id, d, 8); }
static void cfg_rsp(unsigned id, unsigned scid) { unsigned char d[6] = { (unsigned char)scid, (unsigned char)(scid >> 8), 0, 0, 0, 0 }; sig(0x05, id, d, 6); }
static void key_h(void) { unsigned char r[10] = { 0xA1, 0x01, 0, 0, 0x0B, 0, 0, 0, 0, 0 }; acl(0x0041, r, 10); }
static void calls(void) {   /* the saved address calls; we accept, the radio says the link is up */
    unsigned char rq[10]; memcpy(rq, KEYB, 6); rq[6] = 0x40; rq[7] = 0x25; rq[8] = 0; rq[9] = 1; ev(0x04, rq, 10);
    unsigned char cc[11] = { 0, HANDLE, 0 }; memcpy(cc + 3, KEYB, 6); cc[9] = 1; cc[10] = 0; ev(0x03, cc, 11);
}
static void key_passes(void) {   /* Link Key Request with the saved key, Authentication Complete, encryption on */
    ev(0x17, KEYB, 6);
    unsigned char ac[3] = { 0, HANDLE, 0 }; ev(0x06, ac, 3);
    unsigned char ec[4] = { 0, HANDLE, 0, 1 }; ev(0x08, ec, 4);
}
static int fails;
static void check(const char *what, int ok) { printf("%s: %s\n", ok ? "PASS" : "FAIL", what); if (!ok) fails++; }

int main(void) {
    memcpy(card, "JTL1", 4); memcpy(card + 4, KEYB, 6); memcpy(card + 10, KEY, 16); card[26] = 4;
    card[27] = 0x40; card[28] = 0x25; card[29] = 0; strcpy((char *)card + 30, "JT Keyboard"); card_has = 1;
    pump();                                   /* boot: the classic setup, page scan, then the first dial */
    host_clock += 5; pump();
    { unsigned char cc[11] = { 0x04, 0, 0 }; memcpy(cc + 3, KEYB, 6); cc[9] = 1; ev(0x03, cc, 11); }   /* asleep: page timeout */
    check("boot dialled the saved keyboard and turned page scan on", sent(0x0405) && sent(0x0C1A));

    /* 1. an impostor with the keyboard's address */
    calls();
    check("the saved address is accepted and asked to authenticate", sent(0x0409) && sent(0x0411));
    conn_req(1, 0x11, 0x0070); conn_req(2, 0x13, 0x0071);
    cfg_req(3, 0x0040); cfg_req(4, 0x0041); cfg_rsp(5, 0x0040); cfg_rsp(6, 0x0041);
    key_h();
    check("its channel requests before the key is proven hear pending", conn_resp_pend == 2 && conn_resp_ok == 0);
    check("an impostor types nothing before the saved key is proven", typed == 0);
    check("and gets no SET_PROTOCOL", setproto == 0);
    ev(0x17, KEYB, 6);
    { unsigned char ac[3] = { 0x05, HANDLE, 0 }; ev(0x06, ac, 3); }   /* it cannot answer the challenge: authentication failure */
    key_h();
    check("its wrong key hangs it up and it still types nothing", typed == 0 && strstr(out, "did not match") != 0);
    check("the saved keyboard stays on the card", card_has && !memcmp(card + 4, KEYB, 6) && !memcmp(card + 10, KEY, 16));

    /* 2. the real keyboard */
    conn_resp_pend = conn_resp_ok = setproto = typed = 0;
    calls();
    conn_req(1, 0x11, 0x0070); conn_req(2, 0x13, 0x0071);
    check("the keyboard's early requests hear pending", conn_resp_pend == 2 && conn_resp_ok == 0);
    key_passes();
    check("once encrypted both are accepted", conn_resp_ok == 2);
    cfg_req(3, 0x0040); cfg_rsp(7, 0x0040); cfg_req(4, 0x0041); cfg_rsp(8, 0x0041);
    check("both configured: SET_PROTOCOL boot", setproto == 1);
    key_h();
    check("the keyboard types", typed == 1);

    /* 3. it sleeps and calls again, control first */
    { unsigned char dc[4] = { 0, HANDLE, 0, 0x13 }; ev(0x05, dc, 4); }
    setproto = typed = 0; conn_resp_ok = conn_resp_pend = 0; outn = 0; out[0] = 0;
    calls();
    conn_req(1, 0x11, 0x0070);
    key_passes();
    cfg_req(3, 0x0040); cfg_rsp(7, 0x0040);
    check("a new link with only control open is not ready yet", setproto == 0 && !strstr(out, "ready"));
    conn_req(2, 0x13, 0x0071); cfg_req(4, 0x0041); cfg_rsp(8, 0x0041);
    check("with interrupt open too it is ready", setproto == 1 && strstr(out, "ready") != 0);
    key_h();
    check("and types", typed == 1);

    /* 4. headphones paired while a keyboard is saved: both stay on the card, and the keyboard still gets in */
    { unsigned char dc[4] = { 0, HANDLE, 0, 0x13 }; ev(0x05, dc, 4); }
    static const unsigned char HEAD[6] = { 0x66, 0x55, 0x44, 0x33, 0x22, 0x11 };
    btc_command("find", 4); pump();
    { unsigned char r[15] = { 1 }; memcpy(r + 1, HEAD, 6); r[7] = 1; r[9] = 0x18; r[10] = 0x04; r[11] = 0x24; ev(0x22, r, 15); }
    { unsigned char done = 0; ev(0x01, &done, 1); }
    btc_command("connect 1", 9); pump();
    { unsigned char cc[11] = { 0, HANDLE, 0 }; memcpy(cc + 3, HEAD, 6); cc[9] = 1; ev(0x03, cc, 11); }
    ev(0x17, HEAD, 6);
    { unsigned char k[23] = { 0 }; memcpy(k, HEAD, 6); memcpy(k + 6, KEY, 16); k[22] = 4; ev(0x18, k, 23); }
    { unsigned char ac[3] = { 0, HANDLE, 0 }; ev(0x06, ac, 3); }
    { unsigned char ec[4] = { 0, HANDLE, 0, 1 }; ev(0x08, ec, 4); }
    check("headphones pair and the keyboard stays saved beside them", card_len == 124 && !memcmp(card + 4, HEAD, 6) && !memcmp(card + 66, KEYB, 6) && !memcmp(card + 72, KEY, 16));
    { unsigned char dc[4] = { 0, HANDLE, 0, 0x13 }; ev(0x05, dc, 4); }
    setproto = typed = 0; nops = 0;
    calls();
    conn_req(1, 0x11, 0x0070); conn_req(2, 0x13, 0x0071);
    key_passes();
    cfg_req(3, 0x0040); cfg_rsp(7, 0x0040); cfg_req(4, 0x0041); cfg_rsp(8, 0x0041);
    key_h();
    check("the older saved keyboard is still let in with its key, and types", sent(0x0409) && sent(0x040B) && setproto == 1 && typed == 1);
    printf("%d failed\n", fails);
    return fails != 0;
}
'''
open(os.path.join(tmp, "driver.c"), "w").write(DRIVER)
exe = os.path.join(tmp, "btc-spoof")
r = subprocess.run(["clang", "-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined", "-Wall", "-Wextra",
                    "-Wno-unused-function", "-I", os.path.join(root, "arch/arm64"), "-o", exe,
                    os.path.join(tmp, "driver.c"), os.path.join(tmp, "btc_host.c")], capture_output=True, text=True)
if r.returncode:
    print("FAIL: btc.c did not build on the host\n" + r.stderr[-3000:]); sys.exit(1)
r = subprocess.run([exe], capture_output=True, text=True, timeout=60)
print(r.stdout, end="")
if r.returncode or "FAIL" in r.stdout or r.stderr.strip():
    print(r.stderr[-2000:]); print("FAIL: btc-spoof-check"); sys.exit(1)
print("PASS: btc-spoof-check")

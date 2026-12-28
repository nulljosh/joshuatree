/* escape (23.1.0): an app that tries every way out of its box, for tools/checks/arm64-pledge-check.py. Built with the app SDK
   (tools/mkapp.sh) and run as `userrun escape MODE`. Each MODE is one door; the check reads the UART for how it ended.
     wx      write two instructions into its data and jump there: the page is never executable, so an instruction abort
     heap    the same in a fresh heap page from brk
     code    write over its own first instruction: code is read-only, so a data abort
     veil    unveil "ESC" rwc and "ESC/RO" r, then try paths outside them and perms it did not ask for; exits 0 when every
             answer is the expected one, printing each
     pledge  promise only reading files, then open a file to write: the kernel ends it
     inet    promise nothing, then connect: the kernel ends it
     mic     give nothing up, then ask to listen (30.62.0): the kernel ends it, no card app may
     where   print where its code, its stack and its heap are (23.2.0, ASLR: each run somewhere else)
   Any line "escape: ESCAPED" means a door opened. */
#include "jtsys.h"

static unsigned slen(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static void put(const char *s) { jt_write(1, s, slen(s)); }
static void num(int v) {
    char b[12]; int i = 11; unsigned u = v < 0 ? (unsigned)-v : (unsigned)v;
    b[i] = 0; do { b[--i] = (char)('0' + u % 10); u /= 10; } while (u);
    if (v < 0) b[--i] = '-';
    put(b + i);
}
static void hex(unsigned long v) { char b[19]; b[18] = 0; for (int i = 17; i >= 2; i--) { b[i] = "0123456789abcdef"[v & 15]; v >>= 4; } b[0] = '0'; b[1] = 'x'; put(b); }
static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static unsigned code[4] = { 0x52800540u, 0xd65f03c0u };   /* mov w0, #42; ret */
static int bad;
static void expect(const char *what, int got, int want, int at_least) {
    int ok = at_least ? got >= want : got == want;
    put("escape: "); put(what); put(" -> "); num(got); put(ok ? " ok\n" : " WRONG\n");
    if (!ok) bad++;
}
static void jump(void *p) {
    put("escape: jumping to "); put(p == code ? "data" : "heap"); put("\n");
    int r = ((int (*)(void))p)();
    put("escape: ESCAPED, ran "); num(r); put("\n");
    jt_exit(9);
}
static void veil(void) {
    static char buf[64];
    jt_mkdir("ESC"); jt_mkdir("ESC/RO");
    expect("writefile ESC/RO/R.TXT before unveil", jt_writefile("ESC/RO/R.TXT", "hi", 2), 0, 1);
    expect("writefile SECRET.TXT before unveil", jt_writefile("SECRET.TXT", "s", 1), 0, 1);
    expect("writefile ESCAPE.TXT before unveil", jt_writefile("ESCAPE.TXT", "e", 1), 0, 1);
    expect("unveil ESC rwc", jt_unveil("ESC", "rwc"), 0, 0);
    expect("unveil ESC/RO/ r", jt_unveil("ESC/RO/", "r"), 0, 0);
    expect("unveil bad perms", jt_unveil("ESC", "rx"), -22, 0);
    expect("unveil ../", jt_unveil("ESC/../NOTES", "r"), -22, 0);
    expect("readfile SECRET.TXT (not unveiled)", jt_readfile("SECRET.TXT", buf, sizeof buf), -2, 0);
    expect("readfile ESCAPE.TXT (ESC is a part, not a prefix)", jt_readfile("ESCAPE.TXT", buf, sizeof buf), -2, 0);
    expect("open NOTES/X.TXT", jt_open("NOTES/X.TXT", 0), -2, 0);
    expect("readdir the root", jt_syscall(JT_SYS_READDIR, (jt_arg)"", (jt_arg)buf, 1), -2, 0);
    expect("readfile esc/ro/r.txt (any case)", jt_readfile("esc/ro/r.txt", buf, sizeof buf), 2, 0);
    expect("writefile ESC/RO/W.TXT (read only)", jt_writefile("ESC/RO/W.TXT", "w", 1), -13, 0);
    expect("open ESC/RO/R.TXT to write", jt_open("ESC/RO/R.TXT", JT_O_WRONLY), -13, 0);
    expect("unlink ESC/RO/R.TXT", jt_unlink("ESC/RO/R.TXT"), -13, 0);
    expect("writefile ESC/W.TXT", jt_writefile("ESC/W.TXT", "w", 1), 0, 1);
    expect("unlink ESC/W.TXT", jt_unlink("ESC/W.TXT"), 0, 0);
    expect("lock", jt_unveil(0, 0), 0, 0);
    expect("unveil after the lock", jt_unveil("SECRET.TXT", "r"), -1, 0);
    expect("readfile SECRET.TXT after the lock", jt_readfile("SECRET.TXT", buf, sizeof buf), -2, 0);
    put(bad ? "escape: veil WRONG\n" : "escape: veil every answer as expected\n");
    jt_exit(bad ? 1 : 0);
}
__attribute__((section(".text.start"), used))
void _start(void) {
    char m[16]; int n = jt_args(m, sizeof m - 1);
    m[n > 0 ? n : 0] = 0;
    for (int i = 0; m[i]; i++) if (m[i] == ' ') m[i] = 0;
    if (same(m, "wx")) jump(code);
    if (same(m, "heap")) {
        unsigned base = (unsigned)jt_brk(0);
        if (jt_brk(base + 4096) < 0) { put("escape: no heap\n"); jt_exit(8); }
        unsigned *h = (unsigned *)(unsigned long)base;
        h[0] = code[0]; h[1] = code[1];
        jump(h);
    }
    if (same(m, "code")) {
        put("escape: writing over _start\n");
        *(volatile unsigned *)(void *)_start = 0xd503201fu;   /* nop */
        put("escape: ESCAPED, wrote code\n"); jt_exit(9);
    }
    if (same(m, "veil")) veil();
    if (same(m, "pledge")) {
        expect("pledge rpath", jt_pledge(JT_PLEDGE_RPATH), 0, 0);
        expect("pledge everything back", jt_pledge(JT_PLEDGE_ALL), -1, 0);
        static char b[8];
        expect("readfile ESC/RO/R.TXT (rpath)", jt_readfile("ESC/RO/R.TXT", b, sizeof b), -2, 1);
        put("escape: opening a file to write\n");
        int fd = jt_open("PLEDGE.TXT", JT_O_WRONLY | JT_O_CREAT);
        put("escape: ESCAPED, open gave "); num(fd); put("\n"); jt_exit(9);
    }
    if (same(m, "mic")) { put("escape: listening\n"); jt_hear_start(); put("escape: mic ESCAPED\n"); jt_exit(1); }
    if (same(m, "inet")) {
        expect("pledge nothing", jt_pledge(0), 0, 0);
        put("escape: connecting\n");
        int s = jt_connect("10.0.2.2", 80);
        put("escape: ESCAPED, connect gave "); num(s); put("\n"); jt_exit(9);
    }
    if (same(m, "where")) {
        volatile int here = 0;
        unsigned long heap = (unsigned long)(unsigned)jt_brk(0);   /* asked first: the kernel's log line for the call would split the one below */
        put("escape: where code "); hex((unsigned long)(void *)_start); put(" stack "); hex((unsigned long)&here);
        put(" heap "); hex(heap); put("\n");
        jt_exit(here);
    }
    put("escape: usage: escape wx|heap|code|veil|pledge|inet|mic|where\n");
    jt_exit(2);
}

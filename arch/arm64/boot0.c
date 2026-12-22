/* jtboot (24.1.0, the first step toward 25's verified boot): a small first stage that runs before the kernel and trusts
   nothing on the card. It reads JT/OS.IMG and JT/OS.SIG, checks the signature with appsig.c's appsig_os_ok (the app key
   or CI's release key, the same check `update` makes before it writes a byte) and only then jumps into the image. A
   kernel that fails is never run:
     - OS.IMG with a flipped byte, a missing or wrong OS.SIG: refused, and the last good kernel, JT/OS.OLD with JT/OS.OSG,
       boots instead after the same check. Neither good: jtboot stops and says so.
     - A new kernel (JT/OS.NEW is there, as whoever put it there left it) gets one try: jtboot swaps the marker for JT/OS.TRY
       and starts it. A kernel that runs long enough clears OS.TRY itself (update.c update_tick). If jtboot finds OS.TRY
       on a later start, that kernel never got there: it crashed or hung. jtboot puts OS.OLD back as OS.IMG, clears the
       marker and boots the old one.
   It is built from the kernel's own pieces (virtio.c's block device, emmc.c's MBR and mount, drivers/fat.c, appsig.c and
   BearSSL), runs with the MMU off, and is linked high (boot0.ld) so the kernel it loads at KBASE never lands on it.
   24.2.0: the Pi build (pi-jtboot.elf, PI_BUILD) reads the card through emmc.c, prints on the mini UART, asks the
   firmware's mailbox for the card clock, and loads the Pi kernel at 0x80000, where the firmware would have; it is linked at
   0x1F000000 (config.txt's kernel_address for it) and keeps the other cores on the firmware's spin table (boot0.S).
   tools/checks/arm64-jtboot-check.py runs both, the Pi one on QEMU's raspi4b. */
#include "kmain.h"
#include "emmc.h"
#include "appsig.h"
#ifndef PI_BUILD
#include "virtio.h"
#endif
#include "../../drivers/fat.h"

#ifdef PI_BUILD
#define OS_LOAD 0x80000UL      /* 24.2.0: where the firmware would have put kernel8.img (KBASE of the Pi build) */
#else
#define OS_LOAD 0x40000000UL   /* KBASE of the virt kernel: its flat image runs where it is linked */
#endif
#define OS_MAX  (64UL << 20)   /* well below jtboot itself (0x4E000000 on virt, 0x1F000000 on the Pi) */
void boot0_jump(unsigned long entry, unsigned long x0);
extern char b0_heap[], b0_heap_end[];

/* What the borrowed pieces need: a console, a heap that never frees, cache upkeep (a no-op with the MMU off: every
   access goes to memory) and the few kernel names they call. */
#define R(a) (*(volatile unsigned *)(a))
#ifdef PI_BUILD
/* 24.2.0: the Pi's console is the mini UART, as main.c's with CONSOLE_MINI_UART: GPIO14 and 15 to ALT5, the firmware's
   divisor kept (270 for 115200 if it left none). Every wait is bounded. */
void uart_init(void) {
    R(AUX_ENABLES) |= 1; R(MU_IER) = 0; R(MU_LCR) = 3; R(MU_MCR) = 0;
    if (!R(MU_BAUD)) R(MU_BAUD) = 270;
    unsigned f = R(GPIO_BASE + 0x04); f &= ~((7u << 12) | (7u << 15)); f |= (2u << 12) | (2u << 15); R(GPIO_BASE + 0x04) = f;
    R(GPIO_BASE + 0xE4) &= ~((3u << 28) | (3u << 30));
    R(MU_CNTL) = 3;
}
void uart_putc(char c) {
    if (c == '\n') uart_putc('\r');
    for (unsigned n = 0; !(R(MU_LSR) & 0x20); n++) if (n > 2000000) return;
    R(MU_IO) = (unsigned)(unsigned char)c;
}
/* emmc.c asks the firmware for the card's base clock: main.c's mailbox call, the MMU off so no cache upkeep. */
volatile unsigned mbox[36] __attribute__((aligned(64)));
unsigned mbox_clock_rate(unsigned id) {
    unsigned m[] = { 8 * 4, 0, 0x30002, 8, 0, id, 0, 0 };
    for (unsigned i = 0; i < 8; i++) mbox[i] = m[i];
    unsigned a = (unsigned)(unsigned long)mbox | 8;
    for (unsigned n = 0; R(0xFE00B880UL + 0x18) & 0x80000000u; n++) if (n > 5000000) return 0;
    R(0xFE00B880UL + 0x20) = a;
    for (unsigned n = 0;; n++) {
        for (unsigned k = 0; R(0xFE00B880UL + 0x18) & 0x40000000u; k++) if (k > 5000000) return 0;
        if (R(0xFE00B880UL) == a) break;
        if (n > 1000) return 0;
    }
    return mbox[1] == 0x80000000u && mbox[5] == id ? mbox[6] : 0;
}
void kx(unsigned v) { int i = 28; while (i > 0 && !(v >> i)) i -= 4; for (; i >= 0; i -= 4) uart_putc("0123456789abcdef"[(v >> i) & 15]); }
#else
void uart_init(void) {}
void uart_putc(char c) {
    if (c == '\n') uart_putc('\r');
    while (R(UART_BASE + 0x18) & 0x20) ;
    R(UART_BASE) = (unsigned)(unsigned char)c;
}
#endif
void uart_puts(const char *s) { while (*s) uart_putc(*s++); }
void uart_dec(unsigned v) { char b[12]; int i = 11; b[i] = 0; do { b[--i] = (char)('0' + v % 10); v /= 10; } while (v); uart_puts(b + i); }
void uart_hex(unsigned long v) { uart_puts("0x"); for (int i = 60; i >= 0; i -= 4) uart_putc("0123456789abcdef"[(v >> i) & 15]); }
void kputs(const char *s) { uart_puts(s); }
void kdec(unsigned v) { uart_dec(v); }
unsigned long heap_next;
void *kmalloc(unsigned int n) {
    if (!heap_next) heap_next = (unsigned long)b0_heap;
    unsigned long p = (heap_next + 15) & ~15UL;
    if (p + n > (unsigned long)b0_heap_end) return 0;
    heap_next = p + n;
    for (unsigned long i = 0; i < n; i++) ((char *)p)[i] = 0;
    return (void *)p;
}
void dcache_clean(void *p, unsigned long n) { (void)p; (void)n; }
void dcache_inval(void *p, unsigned long n) { (void)p; (void)n; }
#ifndef PI_BUILD
void input_event(struct input_event e) { (void)e; }   /* virtio.c polls keyboards too; jtboot takes no keys */
#endif
unsigned long usb_disk_blocks(void) { return 0; }
int usb_disk_read(unsigned lba, unsigned count, void *buf) { (void)lba; (void)count; (void)buf; return 0; }
int usb_disk_write(unsigned lba, unsigned count, const void *buf) { (void)lba; (void)count; (void)buf; return 0; }

static unsigned char sig[APPSIG_MAX + 8];
static int jt_read(const char *name, void *buf, unsigned max) {   /* JT/NAME's length, -1 for none */
    fat_cwd_set(0);
    if (!sd_enter_jt(0)) return -1;
    int n = fat_read_file(name, buf, max);
    fat_cwd_set(0);
    return n;
}
static int jt_has(const char *name) { static char b[4]; return jt_read(name, b, sizeof b) >= 0; }
/* name's image into OS_LOAD, checked against its signature file: its length, -1 when it is not there, -2 when it fails */
static long load(const char *img, const char *sg) {
    int n = jt_read(img, (void *)OS_LOAD, (unsigned)OS_MAX);
    if (n <= 0 || (unsigned long)n >= OS_MAX) return -1;
    int s = jt_read(sg, sig, sizeof sig);
    if (s <= 0 || !appsig_os_ok((const void *)OS_LOAD, (unsigned long)n, sig, (unsigned)s)) return -2;
    return n;
}
static void stop(const char *why) {
    uart_puts("jtboot: "); uart_puts(why); uart_puts("; stopped, nothing was started\n");
    for (;;) __asm__ volatile ("wfe");
}
static void start(const char *name, long n, unsigned long x0) {
    uart_puts("jtboot: starting "); uart_puts(name); uart_puts(", "); uart_dec((unsigned)n); uart_puts(" bytes, signature good\n");
    __asm__ volatile ("ic iallu\n dsb sy\n isb" ::: "memory");
    boot0_jump(OS_LOAD, x0);
}
static void boot_old(const char *why, unsigned long x0) {
    uart_puts("jtboot: "); uart_puts(why); uart_puts("; trying the last good kernel, OS.OLD\n");
    long n = load("OS.OLD", "OS.OSG");
    if (n == -1) stop("there is no OS.OLD");
    if (n == -2) stop("OS.OLD does not match its signature either");
    start("OS.OLD", n, x0);
}
#ifdef PI_BUILD
/* 30.31.2: a new kernel over the serial cable, from tools/serial-load.py, with the card left alone. jtboot asks
   "jtboot: serial?" and gives the other end half a second to say JTSL; with no answer the card boots as before. Then come
   blocks: the bytes and their 32-bit sum, each answered K (kept) or R (send it again). The first holds the image's length and
   the signature's, at the console's speed; the rest are the image and then its signature, 4 KiB at a time, eight times
   faster. The kernel meets the same signature check as the card's, so the cable starts nothing the card could not. */
static unsigned long now(void) { unsigned long t; __asm__ volatile ("isb\n mrs %0, cntpct_el0" : "=r"(t)); return t; }
static unsigned long ms(unsigned n) { unsigned long f; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(f)); return (f ? f : 54000000) / 1000 * n; }
static unsigned le32(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }
static int ser_byte(unsigned long wait) {   /* the next byte, -1 when none came in time */
    if (R(MU_LSR) & 1) return (int)(R(MU_IO) & 255);
    unsigned long t = now();
    do if (R(MU_LSR) & 1) return (int)(R(MU_IO) & 255); while (now() - t < wait);
    return -1;
}
static void ser_speed(unsigned div) {   /* once the last byte has left */
    for (unsigned n = 0; !(R(MU_LSR) & 0x40) && n < 2000000; n++) ;
    R(MU_BAUD) = div;
}
static int ser_block(unsigned char *p, unsigned n) {   /* n bytes, at most 4096 so the sum cannot wrap; 0 when the line is lost */
    unsigned long start = ms(5000), gap = ms(500), quiet = ms(100);
    for (int tries = 0; tries < 10; tries++) {
        unsigned char s[4]; unsigned got = 0, a = 1, b = 1;
        int c = ser_byte(start);
        if (c < 0) return 0;
        while (c >= 0) {   /* nothing but storing here: the FIFO holds 8 bytes, and a byte is 11 us */
            if (got < n) p[got] = (unsigned char)c; else s[got - n] = (unsigned char)c;
            if (++got == n + 4) break;
            c = ser_byte(gap);
        }
        if (got == n + 4) {
            for (unsigned i = 0; i < n; i++) { a += p[i]; b += a; }
            if (b == le32(s)) { uart_putc('K'); return 1; }
        }
        for (unsigned k = 0; k < 100000 && ser_byte(quiet) >= 0; k++) ;   /* let the rest of a bad block go by */
        uart_putc('R');
    }
    return 0;
}
static void serial_load(unsigned long x0) {   /* returns when there is no kernel to start from the cable */
    static const char magic[] = "JTSL";
    unsigned char h[8], *img = (unsigned char *)OS_LOAD;
    uart_puts("jtboot: serial?\n");
    unsigned long t = now(), wait = ms(500), tick = ms(10);
    for (unsigned got = 0; got < 4; ) {
        if (now() - t >= wait) return;
        int c = ser_byte(tick);
        if (c >= 0) got = c == magic[got] ? got + 1 : c == magic[0];
    }
    if (!ser_block(h, sizeof h)) { uart_puts("jtboot: the serial cable went quiet; starting from the card\n"); return; }
    unsigned n = le32(h), sl = le32(h + 4);
    if (!n || n >= OS_MAX || !sl || sl > APPSIG_MAX) { uart_puts("jtboot: no kernel is that size; starting from the card\n"); return; }
    unsigned slow = R(MU_BAUD), all = n + sl;
    int ok = 1;
    ser_speed(slow >= 8 ? (slow + 5) / 8 - 1 : slow);   /* speed is clock / (8 * (div + 1)): 270 becomes 33, 919 kbaud */
    for (unsigned at = 0; ok && at < all; at += 4096) ok = ser_block(img + at, all - at < 4096 ? all - at : 4096);
    ser_speed(slow);
    if (!ok) { uart_puts("jtboot: the serial cable went quiet; starting from the card\n"); return; }
    if (!appsig_os_ok(img, n, img + n, sl)) { uart_puts("jtboot: the serial kernel refused, it does not match its signature; starting from the card\n"); return; }
    /* A kernel that runs a while clears OS.TRY. This one must not clear it for the card's, which may have hung: hand the
       card's its one try back, and the next start without the cable finds out. */
    if (sd_mount() && jt_has("OS.TRY") && (sd_write("OS.NEW", "1", 1) != 1 || sd_remove("OS.TRY") != 1)) stop("the card did not take OS.NEW");
    start("the serial kernel", n, x0);
}
#endif
void boot0_main(unsigned long x0) {
    uart_init();
    uart_puts("jtboot: " JT_VERSION ", checking the kernel before it runs\n");
#ifdef PI_BUILD
    serial_load(x0);
#else
    if (!virtio_blk_init()) stop("no card");
#endif
    if (!sd_mount()) stop("no card");
    if (jt_has("OS.TRY")) {   /* the new kernel's one try never cleared its marker: it crashed or hung */
        uart_puts("jtboot: the new OS.IMG never finished starting last time; rolling back to OS.OLD\n");
        long n = load("OS.OLD", "OS.OSG");
        if (n < 0) stop(n == -1 ? "there is no OS.OLD to roll back to" : "OS.OLD does not match its signature");
        int sl = jt_read("OS.OSG", sig, sizeof sig);   /* load left the image at OS_LOAD; its signature is read again */
        if (sd_write("OS.IMG", (const void *)OS_LOAD, (unsigned)n) != 1 || sl <= 0 || sd_write("OS.SIG", sig, (unsigned)sl) != 1) stop("the card did not take the old kernel back");
        sd_remove("OS.TRY");
        uart_puts("jtboot: OS.OLD is OS.IMG again\n");
        start("OS.IMG", n, x0);
    }
    long n = load("OS.IMG", "OS.SIG");
    if (n == -1) boot_old("there is no OS.IMG", x0);
    if (n == -2) boot_old("OS.IMG refused, it does not match its signature", x0);
    if (jt_has("OS.NEW")) {   /* a new kernel: one try, and it must clear OS.TRY itself */
        if (sd_write("OS.TRY", "1", 1) != 1) stop("the card did not take OS.TRY");
        sd_remove("OS.NEW");
        uart_puts("jtboot: OS.IMG is new; it gets one try\n");
    }
    start("OS.IMG", n, x0);
}

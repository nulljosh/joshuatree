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
   30.32.0: before it touches the card it listens on the serial line for a quarter second. tools/serial-load.py on a computer
   answers with a kernel and its signature, which starts from memory after the same check (serial_load below).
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
static int uart_rx(void) { return R(MU_LSR) & 1 ? (int)(R(MU_IO) & 0xFF) : -1; }
/* 30.32.0: eight times the console's 115200 for a kernel's bytes, from the divisor the firmware left, and back. */
static void uart_fast(int on) {
    static unsigned slow;
    for (unsigned n = 0; !(R(MU_LSR) & 0x40); n++) if (n > 2000000) break;   /* the last byte has left */
    if (on) { slow = R(MU_BAUD); if (!slow) slow = 270; R(MU_BAUD) = (slow + 5) / 8 - 1; }
    else R(MU_BAUD) = slow;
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
void uart_init(void) { R(UART_BASE + 0x2C) = 0x70; R(UART_BASE + 0x30) = 0x301; }   /* 8 bits with FIFOs; on, both ways */
void uart_putc(char c) {
    if (c == '\n') uart_putc('\r');
    while (R(UART_BASE + 0x18) & 0x20) ;
    R(UART_BASE) = (unsigned)(unsigned char)c;
}
static int uart_rx(void) { return R(UART_BASE + 0x18) & 0x10 ? -1 : (int)(R(UART_BASE) & 0xFF); }
static void uart_fast(int on) { (void)on; }   /* QEMU's line has no speed */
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
/* 30.32.0: a kernel over the serial line, from tools/serial-load.py. The computer repeats "JTLOAD1\n" until jtboot answers with
   a line, then both go to 921600 baud. "JTHEAD1\n" brings the image's length, the signature's and their CRC-32; then the
   image and the signature after it come in blocks: number, 4 KiB (the last one padded), CRC-32 of both. Each gets a K, or
   an R to have it again. Numbers are little endian. Nothing is written to the card, and a kernel whose signature fails
   never runs: the card's starts instead. */
#define BLOCK 4096u
static unsigned long now(void) { unsigned long v; __asm__ volatile ("isb\n mrs %0, cntpct_el0" : "=r"(v)); return v; }
static unsigned long in_ms(unsigned n) { unsigned long f; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(f)); return now() + f / 1000 * n; }
static int uart_getc(unsigned wait) {   /* a byte, -1 when none came in wait ms */
    unsigned long end = in_ms(wait);
    do { int c = uart_rx(); if (c >= 0) return c; } while (now() < end);
    return -1;
}
static int hear(const char *magic, unsigned wait) {   /* magic's 8 bytes, whatever came before them */
    unsigned long end = in_ms(wait);
    for (unsigned m = 0; now() < end; ) {
        int c = uart_getc(1);
        if (c < 0) continue;
        m = c == magic[m] ? m + 1 : c == magic[0] ? 1 : 0;
        if (m == 8) return 1;
    }
    return 0;
}
static int hear_bytes(unsigned char *p, unsigned n) {
    for (unsigned i = 0; i < n; i++) { int c = uart_getc(1000); if (c < 0) return 0; p[i] = (unsigned char)c; }
    return 1;
}
static unsigned le32(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24; }
static unsigned crc32(const unsigned char *p, unsigned n) {
    unsigned c = ~0u;
    for (unsigned i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); }
    return ~c;
}
static long serial_take(unsigned *siglen) {   /* the image into OS_LOAD and its signature into sig: its length, -1 when it did not all come */
    static unsigned char b[BLOCK + 8];
    for (unsigned bad = 0;; bad++) {
        if (bad == 10 || !hear("JTHEAD1\n", 5000)) return -1;
        if (hear_bytes(b, 12) && crc32(b, 8) == le32(b + 8)) break;
        uart_putc('R');
    }
    unsigned len = le32(b), sl = le32(b + 4);
    if (!len || len >= OS_MAX - 2 * BLOCK || sl < APPSIG_MIN || sl > APPSIG_MAX) return -1;
    uart_putc('K');
    unsigned char *to = (unsigned char *)OS_LOAD;
    for (unsigned i = 0, bad = 0, blocks = (len + sl + BLOCK - 1) / BLOCK; i < blocks; ) {
        if (hear_bytes(b, sizeof b) && crc32(b, BLOCK + 4) == le32(b + BLOCK + 4)) {
            unsigned at = le32(b);
            if (at == i) { for (unsigned k = 0; k < BLOCK; k++) to[i * BLOCK + k] = b[4 + k]; i++; bad = 0; }
            else if (at + 1 != i) return -1;   /* the block before again: its K was lost, so only say K */
            uart_putc('K');
        } else {
            if (++bad == 10) return -1;
            for (unsigned k = 0; k < 1u << 20 && uart_getc(50) >= 0; k++) ;   /* what is left of it */
            uart_putc('R');
        }
    }
    for (unsigned k = 0; k < sl; k++) sig[k] = to[len + k];
    *siglen = sl;
    return len;
}
static void serial_load(unsigned long x0) {   /* returns when there is nothing to start: the card's turn */
    if (!hear("JTLOAD1\n", 250)) return;
    uart_puts("jtboot: a kernel over serial, at 921600 baud\n");
    uart_fast(1);
    unsigned sl = 0;
    long n = serial_take(&sl);
    for (unsigned long end = in_ms(300); now() < end; ) ;   /* the computer goes back to 115200 too */
    uart_fast(0);
    if (n < 0) { uart_puts("jtboot: the serial kernel did not all arrive; starting from the card\n"); return; }
    if (!appsig_os_ok((const void *)OS_LOAD, (unsigned long)n, sig, sl)) {
        uart_puts("jtboot: the serial kernel refused, it does not match its signature; starting from the card\n");
        return;
    }
    /* OS.TRY is the card's own new kernel, and a kernel that runs clears it (update.c). This one must not vouch for that
       one, so the card's gets its one try again on the next start. */
    int card = 1;
#ifndef PI_BUILD
    card = virtio_blk_init();
#endif
    if (card && sd_mount() && jt_has("OS.TRY")) {
        if (sd_write("OS.NEW", "1", 1) != 1) stop("the card did not take OS.NEW");
        sd_remove("OS.TRY");
    }
    start("the serial kernel", n, x0);
}
void boot0_main(unsigned long x0) {
    uart_init();
    uart_puts("jtboot: " JT_VERSION ", checking the kernel before it runs\n");
    serial_load(x0);
#ifndef PI_BUILD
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

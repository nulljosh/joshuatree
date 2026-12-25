/* M0: serial hello. QEMU's virt machine has a PL011 UART at 0x09000000. A Raspberry Pi 4 has one at
   0xFE201000 (make PI=1 sets UART_BASE and PI_BUILD) and needs its two GPIO pins and its baud rate
   set first; QEMU's virt machine comes up ready. Since 2.51.0 the Pi image (CONSOLE_MINI_UART, set by the Makefile)
   prints on the mini UART instead, on the same header pins: the PL011 belongs to the Bluetooth radio (bt.c). */
#include "kmain.h"   /* the platform addresses, and what main.c shares with the parts cut out of it (boot.c, virtio.c): declared once, checked here */
#include "bt.h"
#include "appsig.h"   /* 6.54.0: NAME.SIG */
#include "uimg.h"   /* 6.51.0: the image check, shared with tools/fuzz-host/fuzz_uimg.c */
#define UART_DR   (UART_BASE + 0x00)
#define UART_FR   (UART_BASE + 0x18)
#define UART_IBRD (UART_BASE + 0x24)
#define UART_FBRD (UART_BASE + 0x28)
#define UART_LCRH (UART_BASE + 0x2C)
#define UART_CR   (UART_BASE + 0x30)
#define UART_IMSC (UART_BASE + 0x38)
#define UART_ICR  (UART_BASE + 0x44)
#define TXFF (1u << 5)
#define BUSY (1u << 3)

extern unsigned int boot_el;

/* The console only ever sends. Every wait for room is bounded: a UART that never drains is given up on for good, so a
   wedged one can never freeze the screen's console, which is the only channel on a Pi with no serial cable. */
#if defined(PI_BUILD) && defined(CONSOLE_MINI_UART)
#define CON_TX_FULL() (!(REG(MU_LSR) & 0x20))   /* LSR bit 5: the transmit FIFO can take a byte */
#define CON_TX(c) (REG(MU_IO) = (unsigned char)(c))
#else
#define CON_TX_FULL() (REG(UART_FR) & TXFF)
#define CON_TX(c) (REG(UART_DR) = (unsigned char)(c))
#endif
static int con_tx_dead;
void con_tx(char c) {
    if (con_tx_dead) return;
    for (unsigned n = 0; CON_TX_FULL(); n++) if (n > 2000000) { con_tx_dead = 1; return; }
    CON_TX(c);
}
void uart_init(void) {
#if defined(PI_BUILD) && defined(CONSOLE_MINI_UART)
    /* With Bluetooth on, the firmware's primary UART is the mini UART, and enable_uart=1 holds the core clock it counts
       from steady (250 MHz on a Pi 4: the Raspberry Pi UART documentation). The firmware has already printed its own
       lines through it at 115200, so its divisor is kept; 270 (250 MHz / (8 * 115200) - 1) only if it left none.
       GPIO14 (TX) and GPIO15 (RX) to ALT5, pulls off. Nothing here touches the PL011 or GPIO 30-33 (bt.c's). */
    REG(AUX_ENABLES) |= 1;
    REG(MU_IER) = 0;
    REG(MU_LCR) = 3;       /* 8 bits */
    REG(MU_MCR) = 0;
    if (!REG(MU_BAUD)) REG(MU_BAUD) = 270;
    unsigned int f = REG(GPIO_BASE + 0x04);
    f &= ~((7u << 12) | (7u << 15)); f |= (2u << 12) | (2u << 15);
    REG(GPIO_BASE + 0x04) = f;
    REG(GPIO_BASE + 0xE4) &= ~((3u << 28) | (3u << 30));
    REG(MU_CNTL) = 3;      /* transmitter and receiver on */
#elif defined(PI_BUILD)
    /* GPIO14 (TX) and GPIO15 (RX) to ALT0 (PL011), pulls off. BCM2711 registers: GPFSEL1 and GPIO_PUP_PDN_CNTRL_REG0. */
    unsigned int f = REG(GPIO_BASE + 0x04);
    f &= ~((7u << 12) | (7u << 15)); f |= (4u << 12) | (4u << 15);
    REG(GPIO_BASE + 0x04) = f;
    REG(GPIO_BASE + 0xE4) &= ~((3u << 28) | (3u << 30));
    while (REG(UART_FR) & BUSY) {}
    REG(UART_CR) = 0;
    REG(UART_ICR) = 0x7FF;
    REG(UART_IMSC) = 0;
    REG(UART_IBRD) = 26;   /* 115200 baud from the firmware's 48 MHz UART clock: 48e6 / (16 * 115200) = 26.04 */
    REG(UART_FBRD) = 3;
    REG(UART_LCRH) = 0x70; /* 8 bits, no parity, FIFOs on */
    REG(UART_CR) = 0x301;  /* UART, TX, RX on */
#endif
}
void console_putc(char c);   /* the same text, on the screen once there is one */
int con_quiet;   /* the rest of this line goes to the UART only: key echoes stay off the screen while the Terminal has the keys */
static int con_line_start = 1;   /* the next character begins a line */
int con_to_term;          /* a Terminal command is running: what it prints goes to the Terminal, not the Console */
void term_output(int on) { con_to_term = on; }   /* ask.c, around one command */
#ifdef QUIET_BOOT
int splash_on, splash_bad;   /* the boot splash is up; a FAIL or oom line is being printed under it */
void splash_abort(void);
#endif
void uart_putc(char c) {
    con_tx(c);
    if (!con_quiet) console_putc(c);
    if (c == '\n') con_quiet = 0;
    con_line_start = c == '\n';
#ifdef QUIET_BOOT
    if (c == '\n' && splash_bad) { splash_bad = 0; if (splash_on) splash_abort(); }   /* a failure ends the splash once its line is whole */
#endif
}
#include "con_noise.h"   /* con_noise: the line starts that go to the UART only */
void uart_puts(const char *s) {
    if (con_line_start && con_noise(s)) con_quiet = 1;
#ifdef QUIET_BOOT
    if (splash_on) {   /* the splash never hides a failure: any FAIL or oom line brings the desktop up */
        if (s[0] == 'o' && s[1] == 'o' && s[2] == 'm' && s[3] == ' ') splash_bad = 1;
        for (const char *p = s; *p; p++) if (p[0] == 'F' && p[1] == 'A' && p[2] == 'I' && p[3] == 'L') splash_bad = 1;
    }
#endif
    while (*s) uart_putc(*s++);
}
void uart_hex(unsigned long v) {
    uart_puts("0x");
    for (int i = 60; i >= 0; i -= 4) uart_putc("0123456789abcdef"[(v >> i) & 15]);
}
void uart_dec(unsigned v) {
    char b[12]; int n = 0;
    do { b[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) uart_putc(b[--n]);
}
/* M4: the same printing for the drivers in their own files (pci.c, xhci.c) */
int term_front(void);   /* the Terminal window is open: it has the keyboard */
void kputs(const char *s) {
    if (term_front() && s[0] == 'u' && s[1] == 's' && s[2] == 'b' && s[3] == ' ' && s[4] == 'k' && s[5] == 'e' && s[6] == 'y' && s[7] == ' ')
        con_quiet = 1;   /* xhci.c's "usb key 0x0d j" echo: the letter is on the Terminal's ask> row, the line stays on the UART */
    uart_puts(s);
}
void kdec(unsigned v) { uart_dec(v); }
void kx(unsigned v) {   /* short hex, no 0x and no leading zeros: status lines stay under 60 columns for the screen */
    int i = 28; while (i > 0 && !(v >> i)) i -= 4;
    for (; i >= 0; i -= 4) uart_putc("0123456789abcdef"[(v >> i) & 15]);
}

/* ---- M1: exceptions, the interrupt controller, the timer ---- */
extern char vectors[];
volatile unsigned irq_ticks;   /* the timer IRQ's count; it stops at 3 (never wait on it) */
unsigned long timer_step;
#define GICD(o) REG(GICD_BASE + (o))
#define GICC(o) REG(GICC_BASE + (o))
#define TIMER_INTID 30   /* the EL1 physical timer, a private interrupt on every GIC */
static unsigned core_id(void) { unsigned long m; __asm__ volatile ("mrs %0, mpidr_el1" : "=r"(m)); return (unsigned)(m & 3); }   /* 8.11.0 */
#if !defined(FP_NOSAVE) && !defined(SMP_APPS_OFF)
#define SMP_APPS 1   /* 8.11.0: app threads run on cores 1 to 3 too (core_pick); FP_NOSAVE's irq_entry keeps no FP block to park one with */
#endif
void core_trap(struct frame *f, const unsigned long *fp, int irq) __attribute__((noreturn));
static volatile int wd_live;           /* 4.5: an app is inside resume_user with the watchdog armed */
static void wd_kill(void) __attribute__((noreturn));

void crash(const struct frame *f);   /* the crash screen, further down: it needs the framebuffer code */
#ifdef FP_TEST
void fp_clobber(void);   /* fptest.c: stands in for a handler that uses floating point */
unsigned long fp_spin(volatile unsigned *t, unsigned want);
#endif
volatile int kprobe_armed, kprobe_faulted;   /* M4: a driver probing for hardware that may not be there (pci.c) */
void exc_sync(struct frame *f) {
    unsigned ec = (unsigned)(f->esr >> 26);
    if (ec == 0x15) { uart_puts("M1 svc ok\n"); return; }   /* a deliberate svc #0: elr is already the next instruction */
    if (ec == 0x25 && kprobe_armed) { kprobe_faulted = 1; kprobe_armed = 0; f->elr += 4; return; }   /* skip the access */
    crash(f);
}
int app_preempt(const struct frame *f, const unsigned long *fp, unsigned long spsr);   /* 8.1.0, below with the scheduler */
static long app_spawn(unsigned long name, unsigned long words); static long app_wait(const struct frame *f, const unsigned long *fp, unsigned long pid);   /* 8.4.0 */
static long procs_fill(unsigned long buf, unsigned long max); static long proc_end(unsigned pid);   /* 20.1.0: Activity */
static int dbg_slot; static unsigned dbg_left;   /* 7.2.0, set further down: a stepped app is never preempted */
void exc_irq(struct frame *f, const unsigned long *fp) {   /* the timer stops after three ticks, so a core asleep in wfi can only be woken by a device */
#ifdef SMP_APPS
    if (core_id()) core_trap(f, fp, 1);   /* 8.11.0: on cores 1 to 3 only an app thread's slice end or core 0's SGI */
#endif
#ifdef FP_TEST
    fp_clobber();
#endif
    unsigned iar = GICC(0x0C), id = iar & 0x3FF;
#ifndef PI_BUILD
    if (id >= 48 && id < 80) {   /* QEMU virt wires virtio-mmio slot n to INTID 48 + n */
        unsigned long b = 0x0A000000UL + 0x200UL * (id - 48);
        REG(b + 0x64) = REG(b + 0x60);   /* acknowledge what the device raised, or a level interrupt never drops */
    }
#endif
    if (id == TIMER_INTID && wd_live) {   /* 4.5: the watchdog, not the boot tick: the timer is the app's three-second budget */
        unsigned long spsr; __asm__ volatile ("mrs %0, spsr_el1" : "=r"(spsr));
        __asm__ volatile ("msr cntp_ctl_el0, %0" :: "r"(0UL));
        GICC(0x10) = iar;
        if ((spsr & 0xF) == 0 && !app_preempt(f, fp, spsr)) wd_kill();   /* it was in EL0: an app with threads gives the core to the next one (8.1.0), else its three seconds are up; neither returns, leave_user hands the core back to app_tick */
        return;
    }
    if (id == TIMER_INTID) {
        __asm__ volatile ("msr cntp_tval_el0, %0" :: "r"(timer_step));   /* next tick */
        irq_ticks++;
        uart_puts("tick "); uart_dec(irq_ticks); uart_puts("\n");
        if (irq_ticks >= 3) __asm__ volatile ("msr cntp_ctl_el0, %0" :: "r"(0UL));   /* enough, stop the timer */
    }
    GICC(0x10) = iar;   /* end of interrupt */
}
void exc_bad(struct frame *f) {
    crash(f);   /* an exception on a vector nothing handles: it never returns */
}
/* ---- M1b: the MMU, the caches, a heap ---- */
extern char _heap_start[];
static unsigned long l1[512] __attribute__((aligned(4096)));   /* one table of 1 GiB blocks, enough for a flat map */
static unsigned long l2[512] __attribute__((aligned(4096)));   /* M3a: the RAM GiB split into 2 MiB blocks... */
#define ARENA_BLOCKS 8    /* the EL0 arena is 16 MiB, eight of those blocks (32 MiB until 26.23.0, when the heap moved to its own addresses, HEAP_VA)... */
unsigned long l3[APP_SLOTS * ARENA_BLOCKS * 512] __attribute__((aligned(4096)));   /* ...each one a table of 4 KiB pages, back to back, so l3[page] works across all of them */
/* 26.23.0: each app's heap has 128 MiB of addresses of its own, HEAP_SPAN each, the last 512 MiB below 2 GiB: past any RAM the
   kernel uses on either machine, and below 2 GiB because jt_brk answers in an int. Only addresses: a page has memory once touched. */
#define HEAP_VA 0x60000000UL
#define HEAP_SPAN 0x8000000UL
_Static_assert(HEAP_VA + APP_SLOTS * HEAP_SPAN <= 0x80000000UL, "a heap address fits an int");
static unsigned long hl3[APP_SLOTS * (HEAP_SPAN >> 12)] __attribute__((aligned(4096)));   /* their 4 KiB pages, slot after slot */
static unsigned long *hl2;   /* the 2 MiB entries of the GiB they are in, from HEAP_VA on */
static unsigned long *heap_pte(unsigned slot, unsigned long pg) { return &hl3[slot * (HEAP_SPAN >> 12) + pg]; }
#ifdef PI_BUILD
#define RAM_GIB 0
#else
#define RAM_GIB 1
#endif
/* The arena: 16 MiB, clear of the kernel image and the heap. 64 MiB into RAM unless the heap reaches that far (an image with a
   language model baked in, llm_model.S), then the first 2 MiB boundary after the heap. It holds the M3a pages, the app's image,
   its stack and then the window buffer. After the four arenas comes the pool every heap page is taken from; both end inside the
   checks' 256 MiB QEMU and far inside a Pi's first GiB. */
#define ARENA_LOW (((unsigned long)RAM_GIB << 30) + (64UL << 20))
#define HEAP_END ((unsigned long)_heap_start + HEAP_SIZE)
/* 4.3.0: the screen's RAM back buffer (fb points at it; fb_flush copies to the real scanout) and a scratch screen of the same
   size where a moved window's damage is put together, FB_RAM_MAX each, in the 2 MiB blocks right after the heap. The arena
   moves up past them when they would reach it, as it does past a big heap. */
#define FB_RAM_MAX (16UL << 20)
#define FB_RAM_BASE ((HEAP_END + (2UL << 20) - 1) & ~((2UL << 20) - 1))
#define KERN_END (FB_RAM_BASE + 2 * FB_RAM_MAX)
#define USER_BASE (KERN_END <= ARENA_LOW ? ARENA_LOW : KERN_END)
#define UP_CODE  0x0000UL   /* EL0 code, read-only and executable */
#define UP_STACK 0x2000UL   /* EL0 stack, one page; sp starts at its top */
#define UP_KERN  0x4000UL   /* a page in the same arena that only EL1 may touch */
#define UP_ASTACK 0x200000UL /* 26.23.0: was 0x100000, moved up for a 1.9 MiB image. The app's stack: APP_STACK_PAGES pages (M3e: minimp3 keeps about 16 KB of scratch there), nothing mapped below them */
#define APP_STACK_PAGES 256 /* 22.2.0: 1 MiB, down from UP_ASTACK + 1 MiB (16 pages, 64 KB, before): Lua's tests recurse ~200 C calls deep */
#define APP_ZERO_PAGES  8   /* zeroed pages after the image (and the rest of its last page): the pool user/calendar.c keeps its events in, and user/notes.c its 28 KB arena (M3d) */
#define UAPP_MAX UIMG_MAX   /* the largest image user_load takes, and what user_c.ld asserts (uimg.h) */
_Static_assert(UP_APP_LO + UAPP_MAX + APP_ZERO_PAGES * 4096 <= UP_ASTACK, "the biggest image and its zeroed pages end below the app stack");
#define UP_WIN   0x300000UL /* M3c part 2: the app's window buffer, read-write and never executable, from the stack's end to the arena's: 13 MiB
                              (3 before 26.23.0), so a device-size buffer fits, and a whole 1080p canvas */
#define UWIN_MAX (0x1000000UL - UP_WIN)
#define UP_HEAP (ap->heap_slide)   /* 23.2.0: ASLR, see aslr_pick */
#define HB (HEAP_VA + ap->slot * HEAP_SPAN + UP_HEAP)   /* M3e: where the app's brk heap starts, EL0 read-write, never executable; it ends a page short of HEAP_SPAN */
#define HEAP_TOP (HEAP_VA + (ap->slot + 1) * HEAP_SPAN - 4096)
_Static_assert(UP_ASTACK + APP_STACK_PAGES * 4096UL <= UP_WIN, "the app stack ends below the window buffer");
#define ARENA_SIZE ((unsigned long)ARENA_BLOCKS << 21)
_Static_assert(UP_WIN + UWIN_MAX == ARENA_SIZE, "the window buffer ends where the arena does");
unsigned long heap_next;
static unsigned long heap_lim = HEAP_END;   /* 26.19.0: lower while a nettask has the top of the heap, and the task's own end during its turn */
unsigned long heap_limit(void) { return heap_lim; }
unsigned long heap_total(void) { return HEAP_SIZE; }   /* 30.7.3: web.c sizes its engine by this, never by what is free at one moment */
void heap_set_limit(unsigned long end) { heap_lim = end; }
unsigned heap_oom;   /* allocations refused so far: fb_init tells an out-of-memory font failure from a bad font */
void *kmalloc(unsigned int n) {   /* the name and shape drivers/ttf.c expects; 0 when the heap is full, and every caller checks */
    unsigned long p = (heap_next + 15) & ~15UL;
    if (p + n > heap_lim) { heap_oom++; return 0; }
    heap_next = p + n;
    return (void *)p;
}
/* Identity map the first 4 GiB in four 1 GiB blocks: RAM is normal write-back memory, the peripherals are device
   memory (strongly ordered, no caching, no unaligned access). QEMU's virt keeps its devices in the first GiB and RAM in
   the second; a Pi 4 has RAM from 0 and its peripherals in the last GiB. */
static void apps_init(void);
void mmu_on_core(void);
unsigned long cnt_now(void); unsigned long cnt_hz(void);
static void mmu_init(void) {
    const unsigned long NORMAL = 0x1UL | (1UL << 2) /* attr 1 */ | (3UL << 8) /* inner shareable */ | (1UL << 10) /* access flag */ | (1UL << 54) /* EL0 may not execute it: only the user code page can */;
    const unsigned long DEVICE = 0x1UL | (0UL << 2) /* attr 0 */ | (1UL << 10) | (1UL << 53) | (1UL << 54);   /* never executable */
    for (int i = 0; i < 512; i++) l1[i] = 0;
    for (int i = 0; i < 4; i++) {
        unsigned long base = (unsigned long)i << 30;
#ifdef PI_BUILD
        int dev = i == 3;
#else
        int dev = i == 0;
#endif
        l1[i] = base | (dev ? DEVICE : NORMAL);
    }
    /* M4: the GiB holding PCIe, as device memory. QEMU virt's ECAM config space sits at 0x40_1000_0000; a Pi 4's
       PCIe outbound window (the VL805 USB controller's registers) at 0x6_0000_0000. */
#ifdef PI_BUILD
    l1[0x600000000UL >> 30] = 0x600000000UL | DEVICE;
#else
    l1[0x4000000000UL >> 30] = 0x4000000000UL | DEVICE;
#endif
    /* M3a: the RAM GiB becomes a table of 2 MiB blocks (all kernel-only, as before), and the arena block a table of 4 KiB pages */
    for (int i = 0; i < 512; i++) l2[i] = (((unsigned long)RAM_GIB << 30) + ((unsigned long)i << 21)) | NORMAL;
    for (int i = 0; i < APP_SLOTS * ARENA_BLOCKS * 512; i++) l3[i] = 0;
    for (int k = 0; k < APP_SLOTS * ARENA_BLOCKS; k++) l2[((USER_BASE - ((unsigned long)RAM_GIB << 30)) >> 21) + k] = (unsigned long)(l3 + k * 512) | 3;
    l1[RAM_GIB] = (unsigned long)l2 | 3;
#if RAM_GIB == 1
    hl2 = l2 + ((HEAP_VA & 0x3FFFFFFFUL) >> 21);
#else
    static unsigned long l2h[512] __attribute__((aligned(4096)));   /* a Pi: the second GiB, still flat below HEAP_VA */
    for (int i = 0; i < 512; i++) l2h[i] = ((HEAP_VA >> 30) << 30) + ((unsigned long)i << 21) | NORMAL;
    l1[HEAP_VA >> 30] = (unsigned long)l2h | 3;
    hl2 = l2h + ((HEAP_VA & 0x3FFFFFFFUL) >> 21);
#endif
    for (unsigned i = 0; i < APP_SLOTS * (HEAP_SPAN >> 12); i++) hl3[i] = 0;
    for (unsigned k = 0; k < APP_SLOTS * (HEAP_SPAN >> 21); k++) hl2[k] = (unsigned long)(hl3 + k * 512) | 3;
    mmu_on_core();
}
void mmu_on_core(void) {   /* core 0 from mmu_init; since 8.2.0 cores 1 to 3 too, on the same tables */
    unsigned long mair = (0x44UL << 16) | (0xFFUL << 8) | 0x00UL;      /* attr 2 normal non-cacheable (fb_map_wc), attr 1 normal write-back, attr 0 device-nGnRnE */
    unsigned long tcr = 25UL | (1UL << 8) | (1UL << 10) | (3UL << 12) | (1UL << 23) | (2UL << 32);   /* 39-bit VA, 4 KiB pages, write-back, TTBR1 off, 40-bit PA */
    unsigned long sctlr;
    __asm__ volatile ("msr mair_el1, %0\n msr tcr_el1, %1\n msr ttbr0_el1, %2\n dsb sy\n isb\n tlbi vmalle1\n dsb sy\n isb" :: "r"(mair), "r"(tcr), "r"((unsigned long)l1) : "memory");
    __asm__ volatile ("mrs %0, sctlr_el1" : "=r"(sctlr));
    sctlr |= (1UL << 0) | (1UL << 2) | (1UL << 12);                   /* MMU, data cache, instruction cache */
    __asm__ volatile ("msr sctlr_el1, %0\n isb" :: "r"(sctlr) : "memory");
}
/* 8.2.0: all four cores. Core 0 runs the kernel as before; smp_start wakes cores 1 to 3 at start.S's secondary_entry, by
   PSCI CPU_ON on QEMU's virt machine (hvc, or smc when we were given EL2) and by the spin table on a Pi (the firmware's stub
   watches 0xd8 + 8 * core and jumps to whatever lands there). Each turns the MMU on with core 0's tables, says it is up, and
   then counts: one pass a wake-up, and core 0 sends one (sev) every desktop pass. They run nothing of the kernel's yet, so no
   locks were needed then; since 8.11.0 they run app threads (core_pick, below with the scheduler). `cores` in the Terminal
   shows them. */
volatile unsigned long core_runs[4 * 8] __attribute__((aligned(64)));   /* 8.9.0: core c's count at [c * 8], a cache line each: the three
   cores bumping one shared line slowed core 0's desktop (Joshua's drag lag on the board) */
volatile unsigned long core_mpidr[4];
volatile int core_up[4];
void core_loop(unsigned long c) __attribute__((noreturn));
void core_main(unsigned long core) {
    mmu_on_core();
    __asm__ volatile ("msr vbar_el1, %0\n isb" :: "r"(vectors));
    unsigned long m; __asm__ volatile ("mrs %0, mpidr_el1" : "=r"(m));
    core &= 3;
    core_mpidr[core] = m & 0xFFFFFF;
    __asm__ volatile ("dmb ish" ::: "memory");
    core_up[core] = 1;
    __asm__ volatile ("dsb ish\n sev" ::: "memory");
    /* 8.9.0: no timer event stream. The firmware can leave CNTKCTL_EL1's EVNTEN on, and then wfe returns about a million
       times a second (the board said 242 million wake-ups in minutes): a spinning core, not a sleeping one. Now only core
       0's sev, once a desktop pass, wakes it. */
    { unsigned long k; __asm__ volatile ("mrs %0, cntkctl_el1" : "=r"(k)); __asm__ volatile ("msr cntkctl_el1, %0\n isb" :: "r"((k & ~4UL) | 2UL)); }   /* 22.1.0: EL0 reads the counter (desk.c) */
#ifdef SMP_APPS
    *(volatile unsigned char *)(GICD_BASE + 0x400 + TIMER_INTID) = 0x80;   /* 8.11.0: this core's slice timer and SGI 0 (cores_stop), */
    *(volatile unsigned char *)(GICD_BASE + 0x400) = 0x80;                 /* banked per core in the distributor */
    GICD(0x100) = (1u << TIMER_INTID) | 1u;
    GICC(0x004) = 0xFF; GICC(0x000) = 1;
#endif
    core_loop(core);
}
extern char secondary_entry[];
static long psci_on(unsigned long mpidr, unsigned long entry) {
    register unsigned long x0 __asm__("x0") = 0xC4000003UL, x1 __asm__("x1") = mpidr, x2 __asm__("x2") = entry, x3 __asm__("x3") = 0;
    if (boot_el == 2) __asm__ volatile ("smc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3) : "memory");
    else __asm__ volatile ("hvc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3) : "memory");
    return (long)x0;
}
void smp_start(void) {
    core_up[0] = 1;
    { unsigned long m; __asm__ volatile ("mrs %0, mpidr_el1" : "=r"(m)); core_mpidr[0] = m & 0xFFFFFF; }
    for (unsigned c = 1; c < 4; c++) {
#ifdef PI_BUILD
        *(volatile unsigned long *)(0xd8UL + 8 * c) = (unsigned long)secondary_entry;
        __asm__ volatile ("dc civac, %0\n dsb sy\n sev" :: "r"(0xd8UL + 8 * c) : "memory");   /* the waiting core reads it with its caches off */
#else
        if (psci_on(c, (unsigned long)secondary_entry) != 0) { con_quiet = 1; uart_puts("core "); uart_dec(c); uart_puts(" not there\n"); continue; }
#endif
        unsigned long t0 = cnt_now(), lim = cnt_hz() / 5;
        while (!core_up[c] && cnt_now() - t0 < lim) { }
        con_quiet = 1;   /* the UART's line, kept off the boot console (and so out of a crash report's last lines) */
        uart_puts("core "); uart_dec(c);
        if (core_up[c]) { uart_puts(" up, mpidr "); uart_hex(core_mpidr[c]); uart_putc('\n'); }
        else uart_puts(" did not answer\n");
    }
}
unsigned cores_count(void) { unsigned n = 0; for (int c = 0; c < 4; c++) n += core_up[c] != 0; return n; }
void kfree(void *p) { (void)p; }   /* a bump heap never frees; text.c rolls the heap back instead (heap_mark, heap_release) */
unsigned long heap_mark(void) { return heap_next; }
void heap_release(unsigned long m) { heap_next = m; }
void m1b_selftest(void) {
    heap_next = (unsigned long)_heap_start;
    mmu_init();
    apps_init();
    uart_puts("M1b mmu on\n");
    unsigned long *a = kmalloc(4096), *b = kmalloc(100), *c = kmalloc(8);
    if (!a || !b || !c || (unsigned long)a % 16 || (unsigned long)b % 16 || b == a || c <= b) { uart_puts("M1b heap FAIL\n"); return; }
    for (int i = 0; i < 512; i++) a[i] = 0xA5A5A5A500000000UL | (unsigned long)i;
    for (int i = 0; i < 512; i++) if (a[i] != (0xA5A5A5A500000000UL | (unsigned long)i)) { uart_puts("M1b heap FAIL\n"); return; }
    uart_puts("M1b heap ok\n");
}

/* ---- M3a: the first EL0 program, a syscall layer, and a page EL0 may not touch ----
   The arena is mapped 4 KiB pages inside the identity map. M3a: the test program's code (EL0 read and execute, nobody
   writes), its stack (EL0 read and write, never executable) and a kernel-only page (AP=00: EL1 only) holding a secret. The
   program is user.S, copied in. Syscalls use svc #0 with the number in x8 (Linux's: write 64, exit 93, and since M3b the
   Joshua Tree numbers of user/jtsys.h), arguments in x0 to x2 and the result in x0. A write only reads user memory that
   really is the program's own; anything else gets -EFAULT. A fault in EL0 kills the program and the kernel carries on.
   M3c: the same arena also holds the app window (UP_APP) and an app stack (UP_ASTACK). user_load puts a program from the app
   table there: code pages read-only and executable, then data pages and a zeroed pool read-write and never executable. */
extern char _start[];
extern char user_start[], user_end[], user_entry_a[], user_entry_b[], user_entry_c[], user_entry_d[], user_entry_e[], user_entry_f[];
extern unsigned long enter_user(unsigned long entry, unsigned long sp, unsigned long arg, unsigned long arg2);
extern void leave_user(unsigned long status) __attribute__((noreturn));
extern unsigned long resume_user(const struct frame *f, unsigned long sp, const unsigned long *fp);   /* vectors.S: back into a parked app (its FP registers too), returns like enter_user */
#define SYS_WRITE 64   /* the Linux numbers the user.S self-test uses */
#define SYS_EXIT 93
#define JT_SYS_EXIT 1    /* Joshua Tree's own, the ones user/jtsys.h and docs/ARCHITECTURE.md give every program (M3b) */
#define JT_SYS_READ 3    /* M3d: the file calls, answered by ufile.c */
#define JT_SYS_WRITE 4
#define JT_SYS_TIME 13    /* M3c */
#define JT_SYS_GETPID 20
#define JT_SYS_SCHED_YIELD 158   /* M3c part 2 */
#define JT_SYS_PAGE 423   /* 26.23.0: user/jtsys.h */
void page_begin(unsigned slot); int page_live(void); void page_gone(unsigned slot); long app_page(unsigned long op, unsigned long a, unsigned long b);   /* appwin.c */
int userrun_wait(const char *name, unsigned n, const char *words, unsigned wn, unsigned secs, unsigned long *status);
#define JT_SYS_WINDOW_OPEN 384
#define JT_SYS_WINDOW_POLL 385
#define JT_SYS_AUDIO 393         /* M3e: play, status, stop (audio.c holds the queue) */
#define JT_SYS_TASKS 386         /* 3.19.0: uptime in 100 Hz ticks for hamurabi.c; 20.1.0: the heap's free and total KiB, the caller's slot and the live slots too, no kill */
#define JT_SYS_BRK 397           /* M3e: the heap top */
#define JT_SYS_THREAD_SPAWN 407  /* 8.1.0: threads, see th_spawn */
#define JT_SYS_THREAD_EXIT 408
#define JT_SYS_FUTEX 409
#define JT_SYS_SPAWN 410        /* 8.4.0: spawn and wait, see app_spawn */
#define JT_SYS_WAIT 411
#define JT_SYS_HELD 417         /* 15.12.0: boot.c's keys_held */
#define JT_SYS_THEME 418        /* 18.15.0: the theme showing (settings.c's ui_theme), 1 Dark, as the return value */
#define JT_SYS_PROCS 419        /* 20.1.0: Activity's list, a struct jt_proc per app (procs_fill) */
#define JT_SYS_PROC_END 420     /* 20.1.0: Activity's End button: (pid) ends that app before its next turn */
#define JT_SYS_PLEDGE 421       /* 23.1.0: (promises) see pledge_need */
#define JT_SYS_UNVEIL 422       /* 23.1.0: (path, perms) ufile.c's u_unveil */
#define JT_SYS_NOTIFY 413       /* 13.7.0: see ufile_notify */
#define JT_SYS_PRINT 414        /* 13.13.0: see ufile_print */
#define JT_SYS_ACCENT 415       /* 13.21.0: the accent colour Settings picked, as the return value */
#define JT_SYS_MAIL 416         /* 13.25.0: see mail_sheet_ask (mail_sheet.h) */
#define JT_SYS_CONNECT 412      /* 8.5.0: a TCP socket, see sock_connect */
#define JT_SYS_CLOSE 6
#define JT_SYS_TEXT2 402         /* 3.9.0: Tree Sans into a device-size window buffer (user/libjt/hires.h) */
#define JT_SYS_CLIPBOARD 399     /* 3.10.0: copy and paste, see clip_put below */
#define JT_CLIP_SET 1
#define JT_CLIP_GET 2
#define JT_CLIP_MAX 4096
extern const struct user_app user_apps[];
unsigned long user_status;
int user_faulted;    /* the last EL0 program ended on a fault, not an exit */
#ifdef HANG_TEST
static int hang_arm;       /* app_start sets it for slot 0, so the boot self-tests' own loads are left alone */
#endif
static int user_loud;       /* userrun: what the program writes reaches the screen too; the boot self-test keeps it on the UART */
static unsigned user_pid;   /* programs started so far, what JT_SYS_GETPID answers */
unsigned long cal_local(void);   /* cal_utc shifted to Vancouver wall time, what SYS_TIME returns (below) */
unsigned long cal_utc(void);   /* the clock the Calendar tile reads, further down: 0 until the network has told us the time */
/* M3c part 2, the scheduler's state: one app at a time, since the arena has one app window. app_cur is the app it holds,
   running or parked; app_frame and app_sp are where it parked (every register, its pc and its stack). Its window buffer is
   app_wbytes at UP_WIN, 0 with no window, and app_q is the ring of events the desktop queued for it. */
struct app apps[APP_SLOTS];
struct app *ap = &apps[0];         /* the app whose state the code below means: the one resume_user is in, else the one in front */
#define app_th (ap->th[ap->tcur])
#define app_frame (app_th.frame)
#define app_fp (app_th.fp)
#define app_sp (app_th.sp)
#define app_last (ap->last)
#define app_brk (ap->brk)
#define app_parked (ap->parked)
#define app_runs (ap->runs)
#define UB (ap->base)
unsigned long cnt_now(void) { unsigned long c; __asm__ volatile ("mrs %0, cntpct_el0" : "=r"(c)); return c; }
unsigned long cnt_hz(void) { unsigned long f; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(f)); return f ? f : 54000000; }
/* 4.5: the watchdog. An app that runs three seconds at EL0 without a syscall is stopped: the EL1 physical timer is its budget,
   re-armed on every return to EL0 from a syscall (wd_rearm, called from vectors.S) so time spent inside the kernel, a slow SD
   read or an HTTP wait, is never charged to it. IRQs are unmasked at EL0 only for apps (resume_user); the kernel itself still
   runs with them masked. Counts as a fault: app_tick ends the app and the desktop carries on.
   ponytail: one fixed budget, 3 s; per-app budgets if an app ever needs a long pure-compute stretch. */
static unsigned th_live(void);   /* 8.1.0: an app's threads that have not exited */
static void wd_arm(void) { unsigned long t = cnt_hz() / 100;   /* 8.6.0: every app runs in 10 ms slices (8.1.0: those with threads) */ __asm__ volatile ("msr cntp_tval_el0, %0\n msr cntp_ctl_el0, %1\n isb" :: "r"(t), "r"(1UL)); }
static void wd_off(void) { __asm__ volatile ("msr cntp_ctl_el0, %0\n isb" :: "r"(0UL)); }
static long wd_left;   /* 8.6.0: what was left of the slice when the app's call came in */
void wd_pause(void) { if (wd_live) { long t; __asm__ volatile ("mrs %0, cntp_tval_el0" : "=r"(t)); wd_left = (int)t; } }
void wd_rearm(void) {   /* after every call: the slice goes on from where the call found it, so time inside the kernel (a slow card
                           read) is never charged to the app, and a call never buys it a fresh slice either; the spin count clears */
    if (!wd_live) return;
    ap->spin = 0;
    unsigned long t = wd_left > 0 ? (unsigned long)wd_left : 1;
    __asm__ volatile ("msr cntp_tval_el0, %0\n isb" :: "r"(t));
}
static void apps_init(void) { for (unsigned i = 0; i < APP_SLOTS; i++) { apps[i].base = USER_BASE + i * ARENA_SIZE; apps[i].l3off = i * ARENA_BLOCKS * 512; apps[i].slot = i; } }
/* The app windows' stacking: app_z lists the slots that have a window, front first. app_top is the front one (-1 with none); outside
   app_tick, `ap` always points at it, so the desktop's clicks, keys and drags land on the window in front. */
int app_top = -1;
/* 4.4: an app reaches only its own arena. Every level-2 entry of the other slots carries APTable=01 (bit 61): EL0 may not
   touch anything under it, while EL1 (the compositor reading their window buffers, a syscall copying for them) still can.
   Set before each switch into EL0. -1 until the first switch: the boot self-tests run in slot 0 with nothing else loaded.
   ponytail: one tlbi vmalle1is per switch; ASIDs, one per slot, when four busy apps make that show up in a profile. */
static int el0_slot = -1;
/* 8.11.0: app threads on all four cores. Core 0 still owns the kernel; cores 1 to 3 run only app code at EL0. core_pick gives a
   core a ready thread of the app whose arena is open (el0_slot), never the one core 0 runs (tcur), for a 10 ms slice of the
   core's own timer. Whatever it traps on goes back to core 0: core_trap keeps its registers, rewinds a call to its svc so it
   asks again there, and marks it k0, a thread only core 0 takes. Two calls are answered on the spot, since a contended
   jt_mutex lives on them: JT_SYS_FUTEX (core_futex) and a yield. th_lk guards every thread's state, on every core. Before the
   open arena changes or an app ends, cores_stop takes the threads back (an SGI ends their slices at once) and cores_go lets the
   cores pick again. */
static volatile unsigned th_lk;
static void th_lock(void) { unsigned t; __asm__ volatile ("1: ldaxr %w0, [%1]\n cbnz %w0, 1b\n stxr %w0, %w2, [%1]\n cbnz %w0, 1b" : "=&r"(t) : "r"(&th_lk), "r"(1u) : "memory"); }
static void th_unlock(void) { __asm__ volatile ("stlr wzr, [%0]" :: "r"(&th_lk) : "memory"); }
extern char core_stacks[];   /* start.S: core c's 16 KiB stack ends c * 16 KiB in */
#define CORE_TOP(c) ((unsigned long)core_stacks + ((unsigned long)(c) << 14))
void core_run(unsigned long top, const struct frame *f, unsigned long sp, const unsigned long *fp) __attribute__((noreturn));   /* vectors.S */
void core_reenter(unsigned long sp, unsigned long core) __attribute__((noreturn));
static struct thread *volatile core_thr[4];   /* the thread core c runs, 0 while it waits */
static struct app *core_app[4];
static volatile int cores_hold;               /* core 0 is changing what the cores may run: they pick nothing */
volatile unsigned long core_jobs[4 * 8] __attribute__((aligned(64)));   /* slices core c ran, at [c * 8], for `cores` */
static int cores_busy(void) { return core_thr[1] || core_thr[2] || core_thr[3]; }
static void cores_stop(void) {   /* core 0: when this returns no thread runs on cores 1 to 3, and none starts until cores_go */
    th_lock(); cores_hold++; int busy = cores_busy(); th_unlock();
    if (!busy) return;
    GICD(0xF00) = 0xEu << 16;   /* SGI 0 to cores 1 to 3: their slices end now */
    do { th_lock(); busy = cores_busy(); th_unlock(); } while (busy);
}
static void cores_go(void) { th_lock(); cores_hold--; th_unlock(); __asm__ volatile ("sev"); }
static void core_pick(unsigned c) {
#ifdef SMP_APPS
    struct thread *t = 0;
    th_lock();
    if (!cores_hold && el0_slot >= 0) {
        struct app *a = &apps[el0_slot];
        if (a->cur && !((int)a->slot == dbg_slot && dbg_left))   /* a stepped app stays on core 0 */
            for (unsigned k = 0; k < APP_THREADS && !t; k++)
                if (k != a->tcur && a->th[k].state == TH_READY && !a->th[k].k0) t = &a->th[k];
        if (t) { t->state = TH_CORE; core_thr[c] = t; core_app[c] = a; a->on |= 1u << c; }
    }
    th_unlock();
    if (!t) return;
    core_jobs[c * 8]++;
    wd_arm();   /* this core's own timer: the slice */
    core_run(CORE_TOP(c), &t->frame, t->sp, t->fp);
#else
    (void)c;
#endif
}
/* 16.1.0: kernel work shared between the cores (kernel/smpwork.h): an idle core takes its items before an app's thread. A core
   in the middle of a slice joins when the slice ends; core 0 does the rest itself meanwhile. */
static int smp_count(void) { return (int)cores_count(); }
static void smp_wake(void) { __asm__ volatile ("dsb ish\n sev" ::: "memory"); }
#define SMP_PAUSE() __asm__ volatile ("yield")
#include "../../kernel/smpwork.h"
void core_loop(unsigned long c) { for (;;) { while (smp_work((int)c)) { } core_pick((unsigned)c); core_runs[c * 8]++; __asm__ volatile ("wfe"); } }
/* JT_SYS_FUTEX from thread t on core c, answered there: 1 with the answer in x0 (it runs on), 0 asleep (the core is free),
   -1 core 0's to answer (a word on a page not mapped yet, which only core 0 maps, or not the app's to write) */
static int core_futex(unsigned c, struct app *a, struct thread *t) {
    unsigned long op = t->frame.x[0], addr = t->frame.x[1], val = t->frame.x[2], off = addr - a->base, hoff = addr - (HEAP_VA + a->slot * HEAP_SPAN);
    if ((addr & 3) || (off >= ARENA_SIZE && hoff >= HEAP_SPAN)) { t->frame.x[0] = (unsigned long)-14; return 1; }
    unsigned long e = hoff < HEAP_SPAN ? *heap_pte(a->slot, hoff >> 12) : l3[a->l3off + (off >> 12)];
    if (!(e & 1) || (e & (3UL << 6)) != (1UL << 6)) return -1;
    if (op > 1) { t->frame.x[0] = (unsigned long)-22; return 1; }
    th_lock();
    if (op == 1) {
        unsigned long n = 0;
        for (unsigned i = 0; i < APP_THREADS && n < val; i++)
            if (a->th[i].state == TH_WAIT && a->th[i].wait == addr) { a->th[i].state = TH_READY; n++; }
        th_unlock();
        if (n) { a->kick = 1; __asm__ volatile ("sev"); }
        t->frame.x[0] = n;
        return 1;
    }
    if (*(volatile unsigned *)addr != (unsigned)val) { th_unlock(); t->frame.x[0] = (unsigned long)-11; return 1; }
    t->frame.x[0] = 0; t->state = TH_WAIT; t->wait = addr; core_thr[c] = 0;
    th_unlock();
    return 0;
}
void core_trap(struct frame *f, const unsigned long *fp, int irq) {   /* from exc_el0_sync and exc_irq on cores 1 to 3 */
    unsigned c = core_id();
    unsigned long top = CORE_TOP(c);
    if (irq) {   /* the slice's end or cores_stop's SGI: either way the thread goes back on the list */
        unsigned iar = GICC(0x0C);
        __asm__ volatile ("msr cntp_ctl_el0, %0" :: "r"(0UL));
        if ((iar & 0x3FF) < 1020) GICC(0x10) = iar;
    }
    struct thread *t = core_thr[c]; struct app *a = core_app[c];
    if (!t) core_reenter(top, c);
    unsigned long spsr; __asm__ volatile ("mrs %0, spsr_el1" : "=r"(spsr));
    for (int i = 0; i < 31; i++) t->frame.x[i] = f->x[i];
    t->frame.elr = f->elr; t->frame.esr = spsr;   /* esr keeps the NZCV flags, as th_save does */
    for (int i = 0; i < 66; i++) t->fp[i] = fp[i];
    __asm__ volatile ("mrs %0, sp_el0\n clrex" : "=r"(t->sp) :: "memory");
    int k0 = 0;
    if (!irq) {
        unsigned ec = (unsigned)(f->esr >> 26); unsigned long n = f->x[8];
        int r = ec == 0x15 && n == JT_SYS_FUTEX ? core_futex(c, a, t) : -1;
        if (r == 1) core_run(top, &t->frame, t->sp, t->fp);   /* answered: on with the rest of its slice */
        if (r == 0) core_reenter(top, c);                   /* asleep */
        if (ec == 0x15 && n == JT_SYS_SCHED_YIELD) t->frame.x[0] = 0;
        else { k0 = 1; if (ec == 0x15) t->frame.elr -= 4; }   /* any other call, or a fault: core 0's, the svc or the access runs again there */
    }
    th_lock(); t->k0 = k0; t->state = TH_READY; core_thr[c] = 0; th_unlock();
    if (k0) a->kick = 1;
    core_reenter(top, c);
}
void arena_only(int slot) {
    if (slot == el0_slot) return;
    cores_stop();   /* 8.11.0: no other core runs the old app's threads past here */
    unsigned long *e = &l2[(USER_BASE - ((unsigned long)RAM_GIB << 30)) >> 21];
    for (int k = 0; k < APP_SLOTS * ARENA_BLOCKS; k++) e[k] = k / ARENA_BLOCKS == slot ? e[k] & ~(1UL << 61) : e[k] | (1UL << 61);
    for (int k = 0; k < (int)(APP_SLOTS * (HEAP_SPAN >> 21)); k++) hl2[k] = k / (int)(HEAP_SPAN >> 21) == slot ? hl2[k] & ~(1UL << 61) : hl2[k] | (1UL << 61);
    __asm__ volatile ("dsb ishst\n tlbi vmalle1is\n dsb ish\n isb" ::: "memory");
    el0_slot = slot;
    cores_go();
}
unsigned char app_z[APP_SLOTS];
unsigned app_zn;
void app_z_drop(unsigned sl) {
    unsigned o = 0;
    for (unsigned i = 0; i < app_zn; i++) if (app_z[i] != sl) app_z[o++] = app_z[i];
    app_zn = o;
}
void app_z_front(unsigned sl) {
    app_z_drop(sl);
    for (unsigned i = app_zn; i > 0; i--) app_z[i] = app_z[i - 1];
    app_z[0] = (unsigned char)sl; app_zn++;
    app_top = (int)sl; ap = &apps[sl];
}
int apps_live(void) { for (unsigned i = 0; i < APP_SLOTS; i++) if (apps[i].cur) return 1; return 0; }
long app_window_open(unsigned long info, unsigned long flags);                    /* the window half, with the other windows further down */
long app_window_poll(unsigned long ev, unsigned long flags);
void app_window_close(void);
long app_text(unsigned long req);   /* 3.9.0: JT_SYS_TEXT2 */
static long app_audio(unsigned long op, unsigned long arg, unsigned long size);   /* M3e: JT_SYS_AUDIO, with the app loader's byte readers */
static int span(unsigned long a, unsigned long n, unsigned long base, unsigned long len) {   /* [a, a+n) inside [base, base+len), written so a + n can never wrap */
    return n <= len && a >= base && a - base <= len - n;
}
void plankc_runtime(int shared);        /* ufile.c */
void ufile_args_start(unsigned slot);   /* ufile.c, 6.69.0: the words after userrun NAME go to this slot's app */
void ufile_veil_reset(unsigned owner);   /* ufile.c, 23.1.0: forget what the last app in this slot unveiled */
long ufile_syscall(unsigned long n, unsigned long a0, unsigned long a1, unsigned long a2);   /* ufile.c, M3d: open, read, write (fd 3 and up), close, lseek, readdir, readfile, mkdir, unlink */
void ufile_release(void);                 /* ...every descriptor the app left open, closed and written back */
extern unsigned ufile_owner;              /* 4.0: whose descriptors the file calls mean: 0 the boot self-test, else app slot + 1 */
void ufile_mkdirs(const char *path);      /* ...folders inside JT/ an app expects */
static unsigned long heap_len(void) { return app_brk ? app_brk - (HB) : 0; }   /* M3e: the heap below its top */
/* 8.7.0: demand paging for the heap. JT_SYS_BRK only moves the top; a heap page is mapped (EL0 read-write, never executable)
   and zeroed the first time the app touches it, from the data abort (exc_el0_sync), or the first time the kernel is about to
   read or write it for the app (user_in_range and user_writable fault the span in first, since a kernel access to an
   unmapped page would be the kernel's own fault). An app that asks for 8 MiB and uses 12 KiB costs three pages.
   8.12.0: swap. A heap page no longer sits on its own address: it gets a frame from one pool every app shares (SWAP_POOL_PAGES,
   right after the four arenas). When the pool is full the page mapped longest ago goes to JT/SWAP.BIN on the card and its
   entry keeps the file slot (bit 1 set, bit 0 clear: not valid), so its next touch reads it back into a frame. The entry is
   cleared and the TLB flushed on every core before the frame is copied out, so a thread on core 1 to 3 faults and asks core 0
   rather than writing into a page on its way out. The pages a call is about to hand the kernel are pinned until the next call
   (heap_fault_span), so faulting in a buffer never pushes out the start of the same buffer. */
#ifndef SWAP_POOL_PAGES
#define SWAP_POOL_PAGES 22528u   /* 88 MiB (32 until 26.23.0, with bigger arenas); the swap check builds 64 */
#endif
#ifndef SWAP_FILE_PAGES
#define SWAP_FILE_PAGES 8192u   /* JT/SWAP.BIN: 32 MiB, made the first time a page goes out */
#endif
#define SWAP_BASE (USER_BASE + APP_SLOTS * ARENA_SIZE)
static struct { unsigned char slot1; unsigned pg; } frame_of[SWAP_POOL_PAGES];   /* who has frame f: app slot + 1 (0 free) and its arena page */
static unsigned pool_hand; unsigned pool_in;            /* the oldest frame to look at next; frames in use (`mem`) */
static unsigned char swap_used[SWAP_FILE_PAGES / 8];
static int swap_ready;                                   /* JT/SWAP.BIN is there: 1, could not be made: -1 */
static struct { unsigned slot; unsigned long lo, hi; } pin[4]; static unsigned pins;   /* this call's spans */
unsigned long swap_outs, swap_ins;                       /* `mem` in the Terminal */
unsigned swap_pool_pages(void) { return SWAP_POOL_PAGES; }
int sd_ready(void); int sd_enter_jt(int make); unsigned int fat_cwd_get(void); void fat_cwd_set(unsigned int cluster);
int fat_read_at(const char *name, unsigned int off, void *buf, unsigned int len); int fat_write_at(const char *name, unsigned int off, const void *buf, unsigned int len);
int fat_write_file(const char *name, const void *data, unsigned int len); int fat_delete(const char *name);
static int swap_io(unsigned slot, void *frame, int out) {   /* one page to or from the file; 1 when it moved */
    unsigned cwd = fat_cwd_get(); int ok = 0;
    if (sd_ready() && sd_enter_jt(1)) {
        if (!swap_ready) { fat_delete("SWAP.BIN"); swap_ready = fat_write_file("SWAP.BIN", 0, SWAP_FILE_PAGES * 4096u) ? 1 : -1; }   /* fresh each boot: last boot's pages are nobody's */
        if (swap_ready == 1) ok = (out ? fat_write_at("SWAP.BIN", slot * 4096u, frame, 4096) : fat_read_at("SWAP.BIN", slot * 4096u, frame, 4096)) == 4096;
    }
    fat_cwd_set(cwd);
    return ok;
}
static int pinned(unsigned slot1, unsigned pg) {
    unsigned long va = HEAP_VA + (slot1 - 1) * HEAP_SPAN + ((unsigned long)pg << 12);
    for (unsigned i = 0; i < pins; i++) if (pin[i].slot + 1 == slot1 && va + 4096 > pin[i].lo && va < pin[i].hi) return 1;
    return 0;
}
static long pool_take(void) {   /* a free frame, pushing the oldest unpinned page out to the card when there is none; -1 when it cannot */
    for (unsigned k = 0; k < SWAP_POOL_PAGES; k++) {
        unsigned f = pool_hand; pool_hand = (pool_hand + 1) % SWAP_POOL_PAGES;
        if (!frame_of[f].slot1) return f;
        if (pool_in < SWAP_POOL_PAGES || pinned(frame_of[f].slot1, frame_of[f].pg)) continue;
        unsigned slot = 0; while (slot < SWAP_FILE_PAGES && swap_used[slot / 8] & 1u << (slot % 8)) slot++;
        if (slot == SWAP_FILE_PAGES) return -1;   /* the swap file is full too: out of memory */
        unsigned long *e = heap_pte(frame_of[f].slot1 - 1u, frame_of[f].pg);
        unsigned long was = *e;
        *e = 0;
        __asm__ volatile ("dsb ishst\n tlbi vmalle1is\n dsb ish\n isb" ::: "memory");   /* no core writes it from here on */
        if (!swap_io(slot, (void *)(SWAP_BASE + (unsigned long)f * 4096), 1)) {   /* no card, or it would not take the page: it stays */
            *e = was; __asm__ volatile ("dsb ishst" ::: "memory"); return -1;
        }
        swap_used[slot / 8] |= (unsigned char)(1u << (slot % 8));
        *e = ((unsigned long)slot << 12) | 2;   /* out on the card, at this slot */
        __asm__ volatile ("dsb ishst" ::: "memory");
        frame_of[f].slot1 = 0; pool_in--; swap_outs++;
        return f;
    }
    return -1;
}
static void heap_drop(unsigned long *e) {   /* an entry going away (brk shrinks, the app ends): its frame or its slot is free again */
    if (*e & 1) { unsigned long f = ((*e & 0xFFFFFFFFF000UL) - SWAP_BASE) >> 12; if (f < SWAP_POOL_PAGES && frame_of[f].slot1) { frame_of[f].slot1 = 0; pool_in--; } }
    else if (*e & 2) { unsigned slot = (unsigned)(*e >> 12); if (slot < SWAP_FILE_PAGES) swap_used[slot / 8] &= (unsigned char)~(1u << (slot % 8)); }
    *e = 0;
}
static int heap_fault(unsigned long va) {   /* 1 when va is in the heap and its page is mapped now */
    if (va < HB || va >= (app_brk ? app_brk : HB)) return 0;
    unsigned long pg = va & ~4095UL, *e = heap_pte(ap->slot, (pg & (HEAP_SPAN - 1)) >> 12);
    if (*e & 1) return 1;
    long f = pool_take();
    if (f < 0) { uart_puts("M3c swap: out of memory\n"); return 0; }
    unsigned long frame = SWAP_BASE + (unsigned long)f * 4096;
    if (*e & 2) {   /* it was pushed out: read it back */
        unsigned slot = (unsigned)(*e >> 12);
        if (!swap_io(slot, (void *)frame, 0)) return 0;
        swap_used[slot / 8] &= (unsigned char)~(1u << (slot % 8)); swap_ins++;
    } else {
        for (unsigned long v = frame; v < frame + 4096; v += 8) *(unsigned long *)v = 0;   /* no earlier app's bytes */
        ap->heap_pages++;
    }
    frame_of[f].slot1 = (unsigned char)(ap->slot + 1); frame_of[f].pg = (unsigned)((pg & (HEAP_SPAN - 1)) >> 12); pool_in++;
    const unsigned long PAGE = 0x3UL | (1UL << 2) | (3UL << 8) | (1UL << 10), AP_EL0_RW = 1UL << 6, PXN = 1UL << 53, UXN = 1UL << 54;
    *e = frame | PAGE | AP_EL0_RW | PXN | UXN;
    __asm__ volatile ("dsb ishst\n isb" ::: "memory");   /* invalid to valid: nothing cached to flush */
    return 1;
}
static int heap_fault_span(unsigned long a, unsigned long n) {   /* 0 when a page could not come in (26.23.0): the memory and the swap file are full, and the kernel must not touch it */
    unsigned long lo = HB, hi = app_brk ? app_brk : lo;
    if (!n || a >= hi || a + n <= lo || a + n < a) return 1;
    if (a < lo) { n -= lo - a; a = lo; }
    if (a + n > hi) n = hi - a;
    if (pins < 4) { pin[pins].slot = ap->slot; pin[pins].lo = a; pin[pins].hi = a + n; pins++; }   /* 8.12.0: kept in until the next call */
    for (unsigned long v = a & ~4095UL; v < a + n; v += 4096) if (!heap_fault(v)) return 0;
    return 1;
}
int user_in_range(unsigned long a, unsigned long n) {
    if (!heap_fault_span(a, n)) return 0;   /* memory the program may have the kernel read: the M3a code and stack pages, and the loaded app's whole window, stack and heap */
    return span(a, n, UB + UP_CODE, 4096) || span(a, n, UB + UP_STACK, 4096)
        || span(a, n, UB + UP_APP, app_len) || span(a, n, UB + UP_ASTACK, app_len ? APP_STACK_PAGES * 4096UL : 0)
        || span(a, n, UB + UP_WIN, app_wbytes) || span(a, n, HB, heap_len());
}
int user_writable(unsigned long a, unsigned long n) {   /* memory the kernel may store into for the program: data, zeroed pool, stacks and heap, never code (read-only at EL1 too: a store there would be a kernel fault) */
    if (!heap_fault_span(a, n)) return 0;
    return span(a, n, UB + UP_STACK, 4096) || span(a, n, UB + UP_APP + app_code, app_len - app_code)
        || span(a, n, UB + UP_ASTACK, app_len ? APP_STACK_PAGES * 4096UL : 0) || span(a, n, UB + UP_WIN, app_wbytes)
        || span(a, n, HB, heap_len());
}
/* M3e: JT_SYS_BRK with i386's semantics (docs/ARCHITECTURE.md, kernel/brk.c): 0 reads the top, a fresh app's is the heap's
   base; any other value sets it, to the byte. Growing maps nothing (8.7.0): heap_fault maps and zeroes each page on its first
   touch, so no earlier app's bytes are ever seen; shrinking unmaps the pages past the new top. A top below
   the base or past HEAP_TOP is -EINVAL and nothing moves. app_unmap drops the whole heap when the app ends. */
static long app_brk_set(unsigned long want) {
    unsigned long base = HB, top = app_brk ? app_brk : base;
    if (!want) return (long)top;
    if (want < base || want > HEAP_TOP) return -22;
    unsigned long have = (top + 4095) & ~4095UL, need = (want + 4095) & ~4095UL;
    for (unsigned long v = need; v < have; v += 4096) heap_drop(heap_pte(ap->slot, (v & (HEAP_SPAN - 1)) >> 12));   /* 8.12.0: frames and swap slots back */
    __asm__ volatile ("dsb ishst\n tlbi vmalle1is\n dsb ish\n isb" ::: "memory");
    if (want > top && (top & 4095) && *heap_pte(ap->slot, (top & (HEAP_SPAN - 1)) >> 12))   /* the old top's own page is mapped: bytes past the old top read zero again */
        for (unsigned long v = top, end = want < have ? want : have; v < end; v++) *(unsigned char *)v = 0;
    app_brk = want;
    return (long)want;
}
/* JT_SYS_SCHED_YIELD from the scheduled app: keep every register and where it stood, with 0 as the call's answer, and go back
   to the desktop's loop. app_tick resumes it on a later pass, at the instruction after its svc. */
/* 8.1.0: threads. An app has up to APP_THREADS, each with its own registers, pc, stack and FP block (struct thread); app_frame,
   app_fp and app_sp mean the one being run, th[tcur]. One core, so they take turns: a thread runs until it yields, sleeps on a
   futex word, exits, or its 10 ms slice ends (the watchdog's timer, re-armed as a slice while an app has more than one thread:
   app_preempt). Each park keeps the NZCV flags (in frame.esr, which resume_user puts back), since a slice can end between a
   compare and its branch. Locks live in the app (user/libjt/thread.c, ldaxr and stlxr); the kernel only puts a thread to
   sleep and wakes it (JT_SYS_FUTEX). */
static unsigned th_live(void) { unsigned n = 0; for (unsigned i = 0; i < APP_THREADS; i++) n += ap->th[i].state != TH_FREE; return n; }
static void th_save(const struct frame *f, const unsigned long *fp, unsigned long spsr) {
    for (int i = 0; i < 31; i++) app_frame.x[i] = f->x[i];
    for (int i = 0; i < 66; i++) app_fp[i] = fp[i];   /* M3e: its floating point registers, the block el0_sync_entry saved */
    app_frame.elr = f->elr; app_frame.esr = spsr;
    __asm__ volatile ("mrs %0, sp_el0" : "=r"(app_sp));
}
static void th_next(void) {   /* the next ready thread after this one takes the core, run soon; with none other ready, tcur stays */
    th_lock();   /* 8.11.0: cores 1 to 3 pick from the same list */
    for (unsigned k = 1; k <= APP_THREADS; k++) {
        unsigned i = (ap->tcur + k) % APP_THREADS;
        if (ap->th[i].state == TH_READY) { if (i != ap->tcur) app_kick = 1; ap->tcur = i; break; }
    }
    th_unlock();
}
static unsigned long spsr_now(void) { unsigned long v; __asm__ volatile ("mrs %0, spsr_el1" : "=r"(v)); return v; }
static void app_park(const struct frame *f, const unsigned long *fp, long answer) {
    th_save(f, fp, spsr_now());
    app_frame.x[0] = (unsigned long)answer;
    th_next();
    app_parked = 1;
    leave_user(0);
}
extern unsigned ufile_shared;   /* ufile.c: the app whose root is JT/ */
static int wd_long(void) { return ap->term || ufile_shared == ap->slot + 1; }   /* 120 s (26.13.1; 30 s before), not 3: the Terminal's own programs, and (16.2.0) plankc on Samantha's app, which compiles for seconds without a call */
int app_preempt(const struct frame *f, const unsigned long *fp, unsigned long spsr) {   /* from exc_irq at a slice's end: 0 the watchdog's case, 1 run on */
    /* 3 s of slices with no call from any thread stops an app: it is frozen. A job started from the Terminal (`userrun`: plankc
       compiling) gets 120 s, since the slices keep the desktop going and a slow runner took plankc past 3 s, then (26.13.1, CI
       run 48917616245) its self-build's longest stretch without a call past 30 s. The Pi itself is several times faster. */
    if (!app_running || ++ap->spin >= (wd_long() ? 12000u : 300u)) return 0;
    if (!fp || ((int)ap->slot == dbg_slot && dbg_left)) { wd_arm(); return 1; }   /* the FP_NOSAVE control build, or being stepped: no switch, the next slice */
    ap->preempts++; ap->cut = 1;
    th_save(f, fp, spsr);
    __asm__ volatile ("clrex");        /* a load-exclusive cut off by the slice must not pair with the next thread's store */
    app_kick = 1;
    th_next();
    app_parked = 1;
    leave_user(0);
}
static long th_spawn(unsigned long entry, unsigned long sp, unsigned long arg) {   /* JT_SYS_THREAD_SPAWN: the new thread's number, or -errno */
    if (!app_running) return -38;
    if ((entry & 3) || !span(entry, 4, UB + UP_APP, app_code)) return -14;      /* it starts in the app's own code */
    if ((sp & 15) || sp < 16 || !user_writable(sp - 16, 16)) return -14;        /* on a stack of its own memory, 16-byte aligned */
    for (unsigned i = 0; i < APP_THREADS; i++) {
        struct thread *t = &ap->th[i];
        if (t->state != TH_FREE) continue;
        for (int k = 0; k < 31; k++) t->frame.x[k] = 0;
        for (int k = 0; k < 66; k++) t->fp[k] = 0;
        t->frame.x[0] = arg; t->frame.elr = entry; t->frame.esr = 0; t->sp = sp; t->wait = 0; t->k0 = 0;
        th_lock(); t->state = TH_READY; th_unlock(); __asm__ volatile ("sev");   /* 8.11.0: last, so a core that takes it finds it whole */
        wd_arm();   /* two threads now: the slice starts */
        return (long)i;
    }
    return -11;   /* -EAGAIN: every thread is taken */
}
static long th_futex(const struct frame *f, const unsigned long *fp) {   /* JT_SYS_FUTEX: op 0 sleeps while *addr == val, op 1 wakes up to val sleepers */
    unsigned long op = f->x[0], addr = f->x[1], val = f->x[2];
    if (!app_running) return -38;
    if ((addr & 3) || !user_writable(addr, 4)) return -14;
    if (op == 1) {
        long n = 0;
        th_lock();
        for (unsigned i = 0; i < APP_THREADS && (unsigned long)n < val; i++)
            if (ap->th[i].state == TH_WAIT && ap->th[i].wait == addr) { ap->th[i].state = TH_READY; n++; }
        th_unlock();
        if (n) __asm__ volatile ("sev");   /* 8.11.0: a core waiting in wfe may take it */
        return n;
    }
    if (op) return -22;
    /* 8.11.0: saved first, then the compare and the sleep are one step under th_lk, so a wake from another core is never lost
       and the thread it wakes never runs from a stale frame */
    th_save(f, fp, spsr_now());
    th_lock();
    if (*(volatile unsigned *)addr != (unsigned)val) { th_unlock(); return -11; }   /* it changed already: -EAGAIN, the caller looks again */
    app_frame.x[0] = 0;
    app_th.state = TH_WAIT; app_th.wait = addr;
    th_unlock();
    th_next();
    app_parked = 1;
    leave_user(0);
}
/* 8.3.0: a pipe, `userrun A | userrun B` in the Terminal: what A writes to fd 1 is what B reads from fd 0, through 4 KiB
   here. A write of up to 4 KiB goes in whole or not at all; a write into a pipe without room for it and a read from an empty one park the thread with its pc back on the svc, so it asks again
   when it next runs, and the other end kicks it when there is room or data. A read with the writer gone gets 0, the end;
   a write with the reader gone gets -EPIPE. One pipe at a time.
   ponytail: one pipe and a 4 KiB ring; a pipe per pair, and a bigger one, when a shell runs longer pipelines. */
static struct { unsigned char buf[4096]; unsigned h, t; int w, r; } pipe0;   /* h - t bytes waiting; w and r are slot + 1, 0 once that end closed */
static void park_retry(const struct frame *f, const unsigned long *fp) {
    th_save(f, fp, spsr_now());
    app_frame.elr -= 4;   /* back onto the svc */
    th_next();
    app_parked = 1;
    leave_user(0);
}
static long pipe_write(const struct frame *f, const unsigned long *fp, unsigned long p, unsigned long len) {
    if (!user_in_range(p, len)) return -14;
    if (!pipe0.r) return -32;   /* -EPIPE: nobody will read it */
    unsigned long n = 0, room = sizeof pipe0.buf - (pipe0.h - pipe0.t);
    if (len <= sizeof pipe0.buf && room < len) room = 0;   /* a write that fits the pipe goes in whole or waits, never half (POSIX's PIPE_BUF rule) */
    while (n < len && room) { room--; pipe0.buf[pipe0.h++ % sizeof pipe0.buf] = ((const unsigned char *)p)[n++]; }
    if (n) { apps[pipe0.r - 1].kick = 1; return (long)n; }
    if (!len) return 0;
    if (!app_running) return -11;
    park_retry(f, fp);
    return 0;
}
static long pipe_read(const struct frame *f, const unsigned long *fp, unsigned long p, unsigned long len) {
    if (!user_writable(p, len)) return -14;
    unsigned long n = 0;
    while (n < len && pipe0.h != pipe0.t) ((unsigned char *)p)[n++] = pipe0.buf[pipe0.t++ % sizeof pipe0.buf];
    if (n) { if (pipe0.w) apps[pipe0.w - 1].kick = 1; return (long)n; }
    if (!len || !pipe0.w) return 0;   /* the writer has ended and every byte is read: the end */
    if (!app_running) return -11;
    park_retry(f, fp);
    return 0;
}
static void pipe_close(void) {   /* from app_end: this app's end of the pipe goes, and the other end is woken to see it */
    if (ap->pout && pipe0.w == (int)ap->slot + 1) { pipe0.w = 0; if (pipe0.r) apps[pipe0.r - 1].kick = 1; }
    if (ap->pin && pipe0.r == (int)ap->slot + 1) { pipe0.r = 0; if (pipe0.w) apps[pipe0.w - 1].kick = 1; }
    ap->pin = ap->pout = 0;
}
/* 8.5.0: a socket for an app. JT_SYS_CONNECT (host, port) opens a TCP connection to a name or a dotted address and answers
   fd 100; JT_SYS_WRITE, JT_SYS_READ and JT_SYS_CLOSE on fd 100 are that connection. It is net.c's one TCP stream, the same
   one the Browser and TLS use, so it is one socket at a time for the whole box, and when the kernel takes the stream for a
   page the app's next call gets -ECONNRESET (its port is gone: tcp_stream_port). A read with nothing yet parks the thread
   (park_retry) so the desktop keeps going; 0 is the other end closing. -EBUSY with another app's socket open,
   -EHOSTUNREACH when the name does not resolve or the network is not up, -ECONNREFUSED when nobody answers on that port.
   ponytail: the one stream net.c has; a table of streams when two apps need the network at once. */
#define SOCK_FD 100
int http_resolve_host(const char *host, unsigned int *ip);
int tcp_open(unsigned int dest_ip, unsigned short dest_port); int tcp_write(const void *data, unsigned int len);
int tcp_read(void *buf, unsigned int max, unsigned int timeout_ticks); void tcp_close(void); unsigned tcp_stream_port(void);
static unsigned sock_slot, sock_port;   /* the owner's slot + 1 (0: no socket), and its stream's local port */
static int sock_mine(void) { return sock_slot == ap->slot + 1 && sock_port && tcp_stream_port() == sock_port; }
static long sock_connect(unsigned long host, unsigned long port) {
    char h[64]; unsigned n = 0;
    if (!app_running) return -38;
    for (; n < 63; n++) { if (!user_in_range(host + n, 1)) return -14; h[n] = ((const char *)host)[n]; if (!h[n]) break; }
    if (!n || n == 63 || !port || port > 65535) return -22;
    if (sock_slot && sock_slot != ap->slot + 1 && apps[sock_slot - 1].cur) return -16;   /* -EBUSY */
    if (sock_slot == ap->slot + 1 && sock_mine()) tcp_close();
    sock_slot = 0;
    unsigned ip;
    if (!http_resolve_host(h, &ip)) return -113;   /* -EHOSTUNREACH */
    if (!tcp_open(ip, (unsigned short)port)) return -111;   /* -ECONNREFUSED: a reset, or no answer */
    sock_slot = ap->slot + 1; sock_port = tcp_stream_port();
    return SOCK_FD;
}
static long sock_call(const struct frame *f, const unsigned long *fp, unsigned long n) {
    unsigned long p = f->x[1], len = f->x[2];
    if (n == JT_SYS_CLOSE) { if (sock_mine()) tcp_close(); if (sock_slot == ap->slot + 1) sock_slot = 0; return 0; }
    if (sock_slot != ap->slot + 1) return -9;   /* -EBADF: no socket of its own */
    if (!sock_mine()) return -104;              /* -ECONNRESET: the kernel took the stream */
    if (n == JT_SYS_READ) {
        if (!user_writable(p, len)) return -14;
        if (!len) return 0;
        int r = tcp_read((void *)p, len > 1460 ? 1460 : (unsigned)len, 1);
        if (r >= 0) return r;   /* bytes, or 0 when the other end closed */
        park_retry(f, fp);      /* nothing yet: ask again on a later pass */
    }
    if (!user_in_range(p, len)) return -14;
    return tcp_write((const void *)p, (unsigned)len) ? (long)len : -104;
}
static void sock_drop(void) { if (sock_slot == ap->slot + 1) { if (sock_mine()) tcp_close(); sock_slot = 0; } }   /* from app_end */
static void th_exit(unsigned long status) {   /* JT_SYS_THREAD_EXIT: this thread ends; the last one to end is the app's exit */
    app_th.state = TH_FREE;
    if (!th_live()) leave_user(status);
    th_next();
    app_parked = 1;
    leave_user(0);
}
/* 23.1.0: pledge, after OpenBSD's. An app's promises (ap->pledge, JT_PLEDGE_* in user/jtsys.h) are the classes of call
   it may still make; every app loads with all of them and JT_SYS_PLEDGE only takes some away. pledge_need says which
   class a call is in, 0 for the ones every program needs (write to 1 and 2, its own descriptors, exit, yield, time, brk,
   threads, futex, args, the theme). exc_el0_sync asks before it runs anything: a call outside the promises ends the
   app at once, a fault, as OpenBSD's abort does, so a hijacked app cannot carry on to try the next door. */
#define PL_RPATH 1u
#define PL_WPATH 2u
#define PL_CPATH 4u
#define PL_INET 8u
#define PL_PROC 16u
#define PL_UI 32u
#define PL_UNVEIL 64u
#define PL_ALL 127u
static unsigned pledge_need(unsigned long n, unsigned long a1) {
    switch (n) {
    case 5: {   /* open: by its flags */
        unsigned need = 0, acc = (unsigned)(a1 & 3);
        if (acc != 1) need |= PL_RPATH;
        if (acc || (a1 & 0x600)) need |= PL_WPATH;   /* write, O_TRUNC, O_APPEND */
        if (a1 & 0x040) need |= PL_CPATH;             /* O_CREAT */
        return need;
    }
    case 388: case 401: case 403: return PL_RPATH;            /* readdir, readfile, readat */
    case 405: return PL_WPATH | PL_CPATH;                     /* writefile makes or replaces */
    case 389: case 390: return PL_CPATH;                      /* mkdir, unlink */
    case JT_SYS_CONNECT: case 406: return PL_INET;            /* a socket; a feed fetches */
    case JT_SYS_SPAWN: case JT_SYS_WAIT: case 396: case JT_SYS_PROCS: case JT_SYS_PROC_END: return PL_PROC;
    case JT_SYS_WINDOW_OPEN: case JT_SYS_WINDOW_POLL: case JT_SYS_TEXT2: case JT_SYS_AUDIO: case JT_SYS_CLIPBOARD:
    case JT_SYS_NOTIFY: case JT_SYS_PRINT: case JT_SYS_MAIL: case JT_SYS_HELD: return PL_UI;
    case JT_SYS_UNVEIL: return PL_UNVEIL;
    }
    return 0;
}
/* 24.0.0: every built-in app runs under promises from the start, worked out from its own code as it loads. A call's
   number reaches x8 as a constant (jtsys.h's wrappers inline to `mov w8, #N; svc #0`), so every movz into w8 or x8 in
   its code pages names a call it may make; the classes of all of them are its promises. That over-counts (a 5 that was
   a loop bound grants the file classes) and never under-counts a call whose number is a constant, which is every call
   in a C app here: a hijacked game still cannot open a socket, start a program or write a file. open counts as all
   three file classes, since its flags are not known until it runs. Card apps (JT/APPS, the SDK) load with every promise
   and can give some up themselves, and so does plankc, the one built-in not written in C. */
static unsigned promises_of(const char *img, unsigned long code_end) {
    unsigned p = 0;
    for (unsigned long i = 0; i + 4 <= code_end; i += 4) {
        unsigned y = (unsigned)(unsigned char)img[i] | (unsigned)(unsigned char)img[i + 1] << 8 | (unsigned)(unsigned char)img[i + 2] << 16 | (unsigned)(unsigned char)img[i + 3] << 24;
        if ((y & 0xFFE0001Fu) == 0x52800008u || (y & 0xFFE0001Fu) == 0xD2800008u) p |= pledge_need((y >> 5) & 0xFFFF, 0x642);   /* open as O_RDWR|O_CREAT|O_TRUNC|O_APPEND */
    }
    return p;
}
static void promises_log(const char *name, unsigned p) {
    static const char *const cls[] = { "rpath", "wpath", "cpath", "inet", "proc", "ui", "unveil" };
    uart_puts("M24 promises "); uart_puts(name); uart_putc(':');
    if (p == PL_ALL) uart_puts(" all");
    else if (!p) uart_puts(" none");
    else for (unsigned i = 0; i < 7; i++) if (p & 1u << i) { uart_putc(' '); uart_puts(cls[i]); }
    uart_putc('\n');
}
static long pledge_set(unsigned long promises) {
    if (promises & ~(unsigned long)ap->pledge) return -1;   /* -EPERM: promises only shrink */
    ap->pledge = (unsigned)promises;
    return 0;
}
static void pledge_kill(unsigned long n) {
    uart_puts("M24 pledge: "); uart_puts(app_cur ? app_cur->name : "app"); uart_puts(" made call "); uart_dec((unsigned)n);
    uart_puts(", which it had given up, and was ended\n");
    user_faulted = 1;
    leave_user((unsigned long)-1);
}
static void wd_kill(void) {   /* 4.5: from exc_irq, the app has had its three seconds at EL0 without a syscall */
    wd_live = 0;
    uart_puts("M4 watchdog: "); uart_puts(app_cur ? app_cur->name : "app"); uart_puts(wd_long() ? " ran 120 s without a syscall, stopped\n" : " ran 3 s without a syscall, stopped\n");
    user_faulted = 1;
    leave_user((unsigned long)-1);
}
static void svc_log(unsigned long n, unsigned long a0, long r) {   /* the calls that are not write and exit, on the UART: how a program's progress shows with no debugger */
#ifdef PI_BUILD
    (void)n; (void)a0; (void)r; return;   /* 15.12.0: a line is 4 ms of waiting at 115200 baud, and a game makes several calls a frame: on the board this was most of the frame */
#endif
    static unsigned long last_n, last_a0; static long last_r = 1;   /* M3e: a call that repeats the last line exactly (Music asks the time on every pass) is not logged again */
    if (n == last_n && a0 == last_a0 && r == last_r) return;
    last_n = n; last_a0 = a0; last_r = r;
    uart_puts("M3c svc "); uart_dec((unsigned)n); uart_puts(" a0="); uart_hex(a0); uart_puts(" -> ");
    if (r < 0) { uart_putc('-'); r = -r; }
    uart_dec((unsigned)r); uart_putc('\n');
}
#ifdef MUSIC_TEST_UTC
void fp_clobber(void);   /* fptest.c, linked into the musictest build only: the kernel using the FPU inside an app's call and while it is parked */
#define APP_FP_CLOBBER() fp_clobber()
#else
#define APP_FP_CLOBBER() ((void)0)
#endif
/* 3.10.0: the system clipboard, one plain-text buffer of 4 KB (JT_CLIP_MAX) for the whole kernel: Notes reaches it through
   JT_SYS_CLIPBOARD (399, the i386 contract in user/jtsys.h), the Terminal's input line and the Browser's address bar call
   clip_put and clip_take directly. A copy over 4 KB is refused (-EINVAL, as on i386); a paste takes what fits the field and
   says so with CLIPTRUNC. The UART lines are the length only, never the text (CLIPCOPY:n, CLIPPASTE:n). */
static char clip_buf[JT_CLIP_MAX];
static unsigned clip_len;
static void clip_log(const char *tag, unsigned n) { con_quiet = 1; uart_puts(tag); uart_dec(n); uart_putc('\n'); }
void clip_put(const char *s, unsigned n) {
    if (n > JT_CLIP_MAX) n = JT_CLIP_MAX;
    for (unsigned i = 0; i < n; i++) clip_buf[i] = s[i];
    clip_len = n; clip_log("CLIPCOPY:", n);
}
unsigned clip_take(char *o, unsigned room) {   /* at most `room` bytes of the clipboard into o; 0 when it is empty */
    unsigned n = clip_len < room ? clip_len : room;
    for (unsigned i = 0; i < n; i++) o[i] = clip_buf[i];
    if (n) { clip_log("CLIPPASTE:", n); if (n < clip_len) { con_quiet = 1; uart_puts("CLIPTRUNC\n"); } }
    return n;
}
static long app_clip(unsigned long op, unsigned long buf, unsigned long len) {
    if (op == JT_CLIP_SET) {
        if (len > JT_CLIP_MAX) return -22;
        if (len && !user_in_range(buf, len)) return -14;
        clip_put((const char *)buf, (unsigned)len);
        return (long)len;
    }
    if (op == JT_CLIP_GET) {
        if (len && !user_writable(buf, len)) return -14;
        return (long)clip_take((char *)buf, (unsigned)len);
    }
    return -22;
}
#include "debug.h"   /* the single-step debugger */
void exc_el0_sync(struct frame *f, const unsigned long *fp) {   /* fp: the app's FP registers, saved below the frame by el0_sync_entry */
#ifdef SMP_APPS
    if (core_id()) core_trap(f, fp, 0);   /* 8.11.0: a thread on core 1 to 3, before anything here reads core 0's state */
#endif
    wd_pause();   /* 8.6.0: the slice stops while the kernel works for the app; wd_rearm (vectors.S, on the way out) restarts it */
    pins = 0;     /* 8.12.0: the last call's buffers may go out again */
    unsigned ec = (unsigned)(f->esr >> 26);
    if (ec == 0x32) { dbg_step(f); return; }   /* 7.2.0: a software step, the debugger's */
    APP_FP_CLOBBER();
    if (ec == 0x15) {   /* svc from EL0 */
        unsigned long n = f->x[8], a0 = f->x[0];
        if (pledge_need(n, f->x[1]) & ~ap->pledge) pledge_kill(n);   /* 23.1.0: before anything runs */
        if (a0 == 1 && ap->pout && (n == SYS_WRITE || n == JT_SYS_WRITE)) { f->x[0] = (unsigned long)pipe_write(f, fp, f->x[1], f->x[2]); return; }   /* 8.3.0 */
        if (a0 == SOCK_FD && (n == SYS_WRITE || n == JT_SYS_WRITE || n == JT_SYS_READ || n == JT_SYS_CLOSE)) { f->x[0] = (unsigned long)sock_call(f, fp, n == SYS_WRITE ? JT_SYS_WRITE : n); return; }   /* 8.5.0 */
        if (a0 == 0 && ap->pin && n == JT_SYS_READ) { f->x[0] = (unsigned long)pipe_read(f, fp, f->x[1], f->x[2]); return; }
        if (n == JT_SYS_WRITE && a0 != 1 && a0 != 2) f->x[0] = (unsigned long)ufile_syscall(n, a0, f->x[1], f->x[2]);   /* M3d: a file from open (fd 0 is -EBADF there) */
        else if (n == SYS_WRITE || n == JT_SYS_WRITE) {
            const char *p = (const char *)f->x[1]; unsigned long len = f->x[2];
            if (a0 != 1 && a0 != 2) { f->x[0] = (unsigned long)-9; return; }   /* -EBADF: the console is fd 1 and fd 2, nothing else yet */
            if (!user_in_range((unsigned long)p, len)) { f->x[0] = (unsigned long)-14; return; }   /* -EFAULT */
            int was = con_to_term; if (ap->term) term_output(1);   /* 7.5.4: an app the Terminal started still writes there after it yields */
            for (unsigned long i = 0; i < len; i++) { if (con_line_start && !user_loud && !ap->term) con_quiet = 1; uart_putc(p[i]); }   /* the boot self-test talks to the UART only */
            if (ap->term && !was) { term_output(0); ask_redraw(); }
            f->x[0] = len;
        } else if (n == SYS_EXIT || n == JT_SYS_EXIT) {
            uart_puts("M3 EL0 exit "); uart_dec((unsigned)f->x[0]); uart_putc('\n');
            leave_user(f->x[0]);
        } else if (n == JT_SYS_SCHED_YIELD) {   /* every turn of an app's loop, so never logged */
            if (app_running) app_park(f, fp, 0);
            f->x[0] = 0;                         /* outside the scheduler (the boot self-test) there is nothing to yield to */
        } else if (n == JT_SYS_FUTEX) {   /* 8.1.0: sleeps (never returns) or answers */
            f->x[0] = (unsigned long)th_futex(f, fp);
        } else if (n == JT_SYS_THREAD_EXIT && app_running) {
            th_exit(a0);
        } else if (n == JT_SYS_WINDOW_POLL) {   /* the same */
            long r = app_window_poll(a0, f->x[1]);
            /* 15.12.0: a slice counts the app's own time, not its calls, so a game whose frame took 10 ms to put on the screen never
               fell behind its clock enough to yield and the desktop read no keys. Nothing waiting and 10 ms gone: the desktop's turn. */
            if (r == -11 && app_running && cnt_now() - app_last >= cnt_hz() / 100 && !((int)ap->slot == dbg_slot && dbg_left)) app_park(f, fp, r);
            f->x[0] = (unsigned long)r;
        } else {
            long r;
            if (n == JT_SYS_TIME) {   /* seconds since the epoch, 0 until the clock is set; a non-null pointer is also stored through */
                unsigned long t = cal_local();   /* local, like the Clock: the Calendar app circles the day the Clock names, not the UTC one */
                r = (int)t;
                if (a0) {
                    if (!user_writable(a0, 4)) r = -14;   /* -EFAULT, like kernel/syscall.c's sys_time */
                    else for (int i = 0; i < 4; i++) ((unsigned char *)a0)[i] = (unsigned char)(t >> (8 * i));
                }
            } else if (n == JT_SYS_GETPID) r = user_pid ? user_pid : 1;
            else if (n == JT_SYS_WINDOW_OPEN) r = app_window_open(a0, f->x[1]);
            else if (n == JT_SYS_TEXT2) r = app_text(a0);
            else if (n == JT_SYS_AUDIO) r = app_audio(a0, f->x[1], f->x[2]);   /* M3e */
            else if (n == JT_SYS_BRK) r = app_brk_set(a0);
            else if (n == JT_SYS_THREAD_SPAWN) r = th_spawn(a0, f->x[1], f->x[2]);   /* 8.1.0 */
            else if (n == JT_SYS_SPAWN) r = app_spawn(a0, f->x[1]);   /* 8.4.0 */
            else if (n == JT_SYS_WAIT) r = app_wait(f, fp, a0);
            else if (n == JT_SYS_MAIL) { long mail_sheet_ask(unsigned long); r = mail_sheet_ask(a0); }   /* 13.25.0 */
            else if (n == JT_SYS_PRINT) { long ufile_print(unsigned long, unsigned long, unsigned long, const char *); extern char current_user[]; r = ufile_print(a0, f->x[1], f->x[2], current_user); }
            else if (n == JT_SYS_HELD) { long keys_held(void); r = app_front && (int)ap->slot == app_top ? keys_held() : 0; }
            else if (n == JT_SYS_NOTIFY) { long ufile_notify(unsigned long text, const char *app); r = ufile_notify(a0, app_cur ? app_cur->name : "App"); }
            else if (n == JT_SYS_CONNECT) r = sock_connect(a0, f->x[1]);   /* 8.5.0 */
            else if (n == JT_SYS_CLIPBOARD) r = app_clip(a0, f->x[1], f->x[2]);   /* 3.10.0 */
            else if (n == JT_SYS_ACCENT) r = (long)ui_accent;   /* 13.21.0 */
            else if (n == JT_SYS_THEME) { int settings_dark(void); r = settings_dark(); }   /* 18.15.0; 19.13.0: 1 for a dark theme (Dark, Midnight) */
            else if (n == JT_SYS_TASKS) {
                if (!a0 || !user_writable(a0, 20)) r = -14;
                else {   /* 20.1.0: struct jt_tasks whole: ticks, the kernel heap's free and total KiB, this app's slot, a bit per live slot */
                    unsigned v[5] = { (unsigned)(cnt_now() / (cnt_hz() / 100)), (unsigned)((heap_lim - heap_next) >> 10), (unsigned)(HEAP_SIZE >> 10), ap->slot, 0 };
                    for (unsigned i = 0; i < APP_SLOTS; i++) if (apps[i].cur) v[4] |= 1u << i;
                    for (int i = 0; i < 20; i++) ((unsigned char *)a0)[i] = (unsigned char)(v[i / 4] >> (8 * (i % 4)));
                    r = 0;
                }
            }
            else if (n == JT_SYS_PROCS) r = procs_fill(a0, f->x[1]);
            else if (n == JT_SYS_PROC_END) r = proc_end((unsigned)a0);
            else if (n == JT_SYS_PLEDGE) r = pledge_set(a0);
            else if (n == JT_SYS_PAGE) r = app_page(a0, f->x[1], f->x[2]);   /* 26.23.0 */
            else r = ufile_syscall(n, a0, f->x[1], f->x[2]);   /* M3d: the file calls; -ENOSYS (-38) for every number the ARM kernel does not answer yet, JT_SYS_AUDIO_RECORD (394) among them */
            if (n != JT_SYS_READ && n != JT_SYS_AUDIO && n != JT_SYS_TEXT2 && n != JT_SYS_HELD && n != JT_SYS_THEME && n != JT_SYS_PAGE) svc_log(n, a0, r);   /* a read is every few hundred bytes of a file, audio a hundred calls a second, the theme every idle pass: the UART would drown */
            f->x[0] = (unsigned long)r;
        }
        return;
    }
    unsigned long far; __asm__ volatile ("mrs %0, far_el1" : "=r"(far));
    if (ec == 0x24 && (f->esr & 0x3c) == 0x04 && heap_fault(far)) return;   /* 8.7.0: a heap page's first touch: mapped now, the access runs again */
    user_faulted = 1;
    if (ec == 0x24) {
        unsigned dfsc = (unsigned)(f->esr & 0x3f);
        uart_puts("M3 EL0 fault: data abort, ");
        uart_puts((dfsc & 0x3c) == 0x0c ? "permission fault level " : (dfsc & 0x3c) == 0x04 ? "translation fault level " : "fault code ");
        uart_dec((dfsc & 0x3c) == 0x0c || (dfsc & 0x3c) == 0x04 ? (dfsc & 3) : dfsc);
        uart_puts(", address "); uart_hex(far); uart_putc('\n');
    } else if (ec == 0x20) {
        unsigned ifsc = (unsigned)(f->esr & 0x3f);
        uart_puts("M3 EL0 fault: instruction abort, ");
        uart_puts((ifsc & 0x3c) == 0x0c ? "permission fault level " : (ifsc & 0x3c) == 0x04 ? "translation fault level " : "fault code ");
        uart_dec((ifsc & 0x3c) == 0x0c || (ifsc & 0x3c) == 0x04 ? (ifsc & 3) : ifsc);
        uart_puts(", address "); uart_hex(f->elr); uart_putc('\n');
    } else { uart_puts("M3 EL0 fault: exception class "); uart_hex(ec); uart_puts(", address "); uart_hex(far); uart_putc('\n'); }
    leave_user((unsigned long)-1);
}
/* Map the M3a arena and load the test program (user.S) into its code page. Done once; the C programs of M3b and M3c go
   through user_load into their own window and leave this page alone, so the test program is always there to probe them. */
void user_init(const char *img, unsigned long len) {
    const unsigned long PAGE = 0x3UL | (1UL << 2) | (3UL << 8) | (1UL << 10);   /* valid page, normal memory, inner shareable, access flag */
    const unsigned long AP_EL0_RW = 1UL << 6, AP_RO = 3UL << 6, PXN = 1UL << 53, UXN = 1UL << 54;
    l3[UP_CODE >> 12] = (UB + UP_CODE) | PAGE | AP_EL0_RW | PXN | UXN;   /* writable for now, so the kernel can copy the program in */
    l3[UP_STACK >> 12] = (UB + UP_STACK) | PAGE | AP_EL0_RW | PXN | UXN;
    l3[UP_KERN >> 12] = (UB + UP_KERN) | PAGE | PXN | UXN;               /* AP=00: EL1 only */
    __asm__ volatile ("dsb ishst\n tlbi vmalle1is\n dsb ish\n isb" ::: "memory");
    char *code = (char *)(UB + UP_CODE);
    for (unsigned long i = 0; i < len; i++) code[i] = img[i];
    const char *secret = "KERNEL-ONLY-SECRET";
    for (int i = 0; secret[i]; i++) ((char *)(UB + UP_KERN))[i] = secret[i];
    for (unsigned long a = (unsigned long)code & ~63UL; a < (unsigned long)code + len; a += 64)
        __asm__ volatile ("dc cvau, %0" :: "r"(a) : "memory");
    __asm__ volatile ("dsb ish\n ic iallu\n dsb ish\n isb" ::: "memory");
    l3[UP_CODE >> 12] = (UB + UP_CODE) | PAGE | AP_RO | PXN;             /* now read-only for everyone, executable by EL0 only */
    __asm__ volatile ("dsb ishst\n tlbi vmalle1is\n dsb ish\n isb" ::: "memory");
}

/* ---- M3c: the app loader ----
   The image table (userapps.S) holds each program as user_c.ld wrote it: a flat -pie image linked at 0, ending in a 16 byte
   trailer { "JTU1", bytes of code (a page multiple), .rela.dyn start, .rela.dyn end }. user_load copies one image to the app
   window and applies its R_AARCH64_RELATIVE entries (base + addend) to that copy only, never to the baked-in original, so a
   program can be loaded again. A relocation of any other kind, or one that lands outside the image, refuses the load. The
   code pages (everything before the trailer's code length) end up read-only and executable by EL0; the data pages after them,
   and APP_ZERO_PAGES more that are zeroed (with the rest of the last data page), read-write and never executable. The stack is
   APP_STACK_PAGES fresh zeroed pages; the pages around the window and the stack are unmapped, so running off either faults. */
static unsigned rd32(const char *p) { const unsigned char *u = (const unsigned char *)p; return u[0] | (unsigned)u[1] << 8 | (unsigned)u[2] << 16 | (unsigned)u[3] << 24; }
static unsigned long rd64(const char *p) { return rd32(p) | (unsigned long)rd32(p + 4) << 32; }
/* M3e: JT_SYS_AUDIO, i386's contract (docs/ARCHITECTURE.md): op 1 queues a struct jt_audio_play's PCM (at most 8192 bytes a
   call, END dropped from a call that is cut), op 2 fills a struct jt_audio_status, op 3 stops. Every pointer is checked here
   before audio.c sees a byte. The LP64 jt_audio_play is { pcm 8, len 4, rate 4, flags 4 } padded to 24 bytes. There is
   always a jack (QEMU virt plays into nothing at the same pace), so never -ENODEV. */
#include "audio.h"
static long app_audio(unsigned long op, unsigned long arg, unsigned long size) {
    int hers = audio_voice_turn();   /* 28.0.0: Samantha speaks between an app's pieces: to the app the ring is empty, then full, until she is done */
    if (op == 3) { if (hers != 2) audio_app_stop(); return 0; }
    if (op == 2) {
        unsigned st[7];   /* version, size, playing, queued, space, rate, played */
        if (size < 8) return -22;
        if (size > sizeof st) size = sizeof st;
        if (!user_writable(arg, size)) return -14;
        audio_app_status(st);
        if (hers == 2) st[2] = st[3] = st[4] = st[6] = 0;
        for (unsigned long i = 0; i < size; i++) ((unsigned char *)arg)[i] = ((const unsigned char *)st)[i];
        return (long)size;
    }
    if (op != 1 || size < 24) return -22;
    if (!user_in_range(arg, 20)) return -14;
    unsigned long pcm = rd64((const char *)arg);
    unsigned len = rd32((const char *)arg + 8), rate = rd32((const char *)arg + 12), flags = rd32((const char *)arg + 16);
    if (!len || (flags & AUDIO_STEREO && !(flags & AUDIO_S16))) return -22;   /* 28.0.0: stereo is 16-bit, as on i386 */
    if (len > 8192) { len = 8192; flags &= ~AUDIO_END; }
    if (!user_in_range(pcm, len)) return -14;
    return hers ? 0 : audio_app_queue((const unsigned char *)pcm, len, rate, flags & (AUDIO_END | AUDIO_S16 | AUDIO_STEREO));
}
const struct user_app *user_find(const char *name, unsigned n) {
    for (const struct user_app *a = user_apps; a->name; a++) {
        unsigned i = 0;
        while (i < n && a->name[i] == name[i]) i++;
        if (i == n && !a->name[n]) return a;
    }
    return 0;
}
static void app_unmap(void) {   /* its pages, its stack, its window buffer and (M3e) its heap */
    app_len = app_code = app_img = app_wbytes = app_brk = 0; app_hi = 0;
    for (unsigned long i = UP_APP_LO >> 12; i < ARENA_BLOCKS * 512; i++) {   /* 23.2.0: from the lowest place an image can start, whatever slide it had */
        l3[ap->l3off + i] = 0;
    }
    for (unsigned long i = 0; i < HEAP_SPAN >> 12; i++) { unsigned long *e = heap_pte(ap->slot, i); if (*e) heap_drop(e); }   /* 8.12.0: the heap's frames and swap slots back */
    __asm__ volatile ("dsb ishst\n tlbi vmalle1is\n dsb ish\n isb" ::: "memory");
}
/* 23.2.0: ASLR. An app the desktop starts (app_start sets aslr_arm) loads at a place picked fresh each time: its image
   anywhere in the app window it fits, page aligned (the window is just under 2 MiB, 960 KiB before 26.23.0, so a 16 KB app has about 480 places and the biggest
   image 9); its heap base up to 63 pages into its addresses; its first sp up to 64 KB below the stack's top, 16 byte aligned
   (4096 places). A few bits each, as 32-bit ASLR has: the arena is 16 MiB. An exploit that needs an address must first
   leak one. The boot self-test and `debug` load unmoved, so their addresses stay the ones their checks name, as a
   debugger turns ASLR off on other systems. The picks come from the 54 MHz counter at the moment of launch, which a
   person's timing scatters over millions of ticks, stirred into a running state (splitmix64) so two launches in one
   tick still differ. Not rng.c's RNG200: QEMU's raspi4b has none, and a read there is an external abort (the Notes
   check caught it as a kernel crash). */
static int aslr_arm;
static unsigned app_promises;   /* 24.0.0: what promises_of found in the image user_load just loaded */
static unsigned long aslr_state = 0x9E3779B97F4A7C15UL;
static unsigned long aslr_next(void) {
    unsigned long c; __asm__ volatile ("mrs %0, cntpct_el0" : "=r"(c));
    unsigned long z = (aslr_state += 0x9E3779B97F4A7C15UL ^ c);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9UL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBUL;
    return z ^ (z >> 31);
}
static void aslr_pick(unsigned long pages) {
    ap->app_slide = ap->heap_slide = ap->stack_slide = 0;
    if (!aslr_arm) return;
    unsigned long v = aslr_next();
    unsigned long room = (UP_ASTACK - UP_APP_LO) / 4096 - pages;   /* pages the image could move up and still end below the stack */
    ap->app_slide = (v % (room + 1)) * 4096;
    ap->heap_slide = ((v >> 20) & 63) * 4096;
    ap->stack_slide = ((v >> 32) & 4095) * 16;
}
int inflate_checked(const unsigned char *src, unsigned int src_len, unsigned char *dst, unsigned int dst_len, unsigned int sum);   /* drivers/inflate.c */
unsigned long user_load(const struct user_app *a) {
    const unsigned long PAGE = 0x3UL | (1UL << 2) | (3UL << 8) | (1UL << 10);
    const unsigned long AP_EL0_RW = 1UL << 6, AP_RO = 3UL << 6, PXN = 1UL << 53, UXN = 1UL << 54;
    unsigned long len = (unsigned long)(a->end - a->start);
    const char *img = a->start;
    int packed = uimg_packed(img, &len);   /* 26.3.0: a built-in is packed; inflated into its pages and checked there, below */
    unsigned code_end = 0, rela_s = 0, rela_e = 0;
    if (packed ? len > UAPP_MAX : !uimg_ok(img, len, UAPP_MAX, APP_ZERO_PAGES, &code_end, &rela_s, &rela_e)) {   /* the trailer and every relocation, before a page is touched */
        uart_puts("M3c load FAIL "); uart_puts(a->name); uart_puts(": not a user image\n"); return 0;
    }
    unsigned long pages = (len + 4095) / 4096 + APP_ZERO_PAGES;
    app_unmap();
    aslr_pick(pages);
    char *base = (char *)(UB + UP_APP);
    for (unsigned long i = 0; i < pages; i++) l3[ap->l3off + (UP_APP >> 12) + i] = (UB + UP_APP + i * 4096) | PAGE | AP_EL0_RW | PXN | UXN;   /* writable while the kernel fills it in */
    for (unsigned long i = 0; i < APP_STACK_PAGES; i++) l3[ap->l3off + (UP_ASTACK >> 12) + i] = (UB + UP_ASTACK + i * 4096) | PAGE | AP_EL0_RW | PXN | UXN;
    __asm__ volatile ("dsb ishst\n tlbi vmalle1is\n dsb ish\n isb" ::: "memory");
    for (unsigned long i = 0; i < pages * 512; i++) ((unsigned long *)base)[i] = 0;   /* a stale program's bytes never reach this one */
    for (unsigned long i = 0; i < APP_STACK_PAGES * 512; i++) ((unsigned long *)(UB + UP_ASTACK))[i] = 0;
    if (packed && (inflate_checked((const unsigned char *)img + 12, (unsigned)(a->end - a->start - 12), (unsigned char *)base, (unsigned)len, uimg_rd32(img + 8))
                   || !uimg_ok(base, len, UAPP_MAX, APP_ZERO_PAGES, &code_end, &rela_s, &rela_e))) { app_unmap(); uart_puts("M3c load FAIL "); uart_puts(a->name); uart_puts(": its packed image is damaged\n"); return 0; }
    if (packed) img = base; else for (unsigned long i = 0; i < len; i++) base[i] = img[i];
    for (unsigned long r = rela_s; r < rela_e; r += 24) *(unsigned long *)(base + rd64(base + r)) = (unsigned long)base + rd64(base + r + 16);   /* uimg_ok checked each one */
#ifdef HANG_TEST   /* arm64-watchdog-check.py's build: the app in slot 0 spins on its first instruction, `b .`, no syscall ever */
    if (hang_arm) *(unsigned *)base = 0x14000000;
#endif
    for (unsigned long p = (unsigned long)base & ~63UL; p < (unsigned long)base + code_end; p += 64) __asm__ volatile ("dc cvau, %0" :: "r"(p) : "memory");
    __asm__ volatile ("dsb ish\n ic iallu\n dsb ish\n isb" ::: "memory");
    for (unsigned long i = 0; i < code_end / 4096; i++) l3[ap->l3off + (UP_APP >> 12) + i] = (UB + UP_APP + i * 4096) | PAGE | AP_RO | PXN;   /* code: read-only, EL0 may execute */
    __asm__ volatile ("dsb ishst\n tlbi vmalle1is\n dsb ish\n isb" ::: "memory");
    app_len = pages * 4096; app_code = code_end; app_img = len;
    ap->pledge = PL_ALL;   /* 23.1.0: every app loads with all its promises; 24.0.0: app_start narrows a built-in's */
    app_promises = promises_of(img, code_end);   /* a packed one: its own pages, whose code relocations never touch */
    uart_puts("M3c load "); uart_puts(a->name); uart_puts(": "); uart_dec((unsigned)len); uart_puts(" bytes, ");
    uart_dec(code_end / 4096); uart_puts(" code pages, "); uart_dec((unsigned)((rela_e - rela_s) / 24)); uart_puts(" relocations, code ");
    uart_hex((unsigned long)base); uart_puts(" data "); uart_hex((unsigned long)base + code_end);
    uart_puts(" bss "); uart_hex((unsigned long)base + ((len + 15) & ~15UL)); uart_putc('\n');
    return (unsigned long)base;
}
#ifndef PI_BUILD
/* Load an app and run it at EL0 until it exits or faults, for the boot self-test (QEMU builds only). 0: it ran (user_status
   is its exit code, user_faulted says it was a fault, not an exit); -1: it did not load. */
int user_run(const struct user_app *a) {
    unsigned long entry = user_load(a);
    if (!entry) return -1;
    user_pid++; user_faulted = 0; ufile_owner = 0; ufile_veil_reset(0);
    arena_only((int)ap->slot);
    user_status = enter_user(entry, UB + UP_ASTACK + APP_STACK_PAGES * 4096UL, 0, 0);
    ufile_release();   /* M3d: what it left open is closed for it, however it ended */
    return 0;
}
#endif
/* ---- M3c part 2: a cooperative scheduler for one app ----
   user_run above is the boot self-test's way: enter_user, and the kernel waits for the exit. An app the desktop launches (the
   dock, Spotlight or `userrun`) goes through app_start instead and runs from the desktop's own loop. app_tick resumes it at
   the instruction after its last svc; it runs until it yields (JT_SYS_SCHED_YIELD parks it: app_park), exits or faults, and
   the loop carries on with the keys, the mouse and the clock. So an app that loops forever on poll and yield, as every app
   with a window does, leaves the desktop responsive; only an app run this way gets a window. A parked app runs again on the
   next pass that has an event for it, and every 10 ms (the generic counter, never `ticks`) in case it is animating. An app
   that loops without ever making a syscall still holds the core: preempting one needs IRQs unmasked at EL0, not done yet. */
/* 8.4.0: apps that start apps. JT_SYS_SPAWN (name, words, 0) loads NAME (built in, or a card app by the same rule as
   `userrun`) into a free slot with WORDS as its JT_SYS_ARGS, prints to the same place its parent does, and answers its
   process number. JT_SYS_WAIT (pid) gives back that child's exit status once it has ended (-1 for a fault or a kill),
   parking the caller until then (park_retry; the child's end kicks it). Each ended child is kept in `reaped` until its
   parent waits, or a newer one needs the room. -ENOENT for a name nothing answers to, -EAGAIN with every slot taken,
   -ECHILD for a pid that is not this app's child.
   ponytail: eight remembered exits, the oldest dropped; a per-parent list if an app ever spawns dozens. */
static struct { unsigned pid, parent; long status; } reaped[8];
static void reap_note(unsigned pid, unsigned parent, unsigned long status, int killed) {
    if (!parent) return;
    unsigned k = 0;
    for (unsigned i = 0; i < 8; i++) if (!reaped[i].pid) { k = i; goto put; }
    for (unsigned i = 1; i < 8; i++) if (reaped[i].pid < reaped[k].pid) k = i;
put:
    reaped[k].pid = pid; reaped[k].parent = parent; reaped[k].status = killed ? -1 : (long)(int)status;
    if (apps[parent - 1].cur) apps[parent - 1].kick = 1;
}
int app_start(const struct user_app *a);
const struct user_app *user_find(const char *name, unsigned n);
const struct user_app *card_find(const char *name, unsigned n, int allow_unsigned);
unsigned accounts_count(void);
void ufile_args_next(const char *s, unsigned n);
static long app_spawn(unsigned long name, unsigned long words) {
    char nm[16], w[65]; unsigned n = 0, wn = 0;
    if (!app_running) return -38;
    for (; n < 15; n++) { if (!user_in_range(name + n, 1)) return -14; nm[n] = ((const char *)name)[n]; if (!nm[n]) break; }
    if (!n || n == 15) return -22;
    if (words) for (; wn < 64; wn++) { if (!user_in_range(words + wn, 1)) return -14; w[wn] = ((const char *)words)[wn]; if (!w[wn]) break; }
    w[wn] = 0;
    struct app *me = ap;
    const struct user_app *a = user_find(nm, n);
    if (!a) a = card_find(nm, n, !accounts_count());   /* an unsigned card app only on a box with no accounts, as userrun without sudo */
    if (!a) return -2;
    ufile_args_next(w, wn);
    int r = app_start(a);
    ufile_args_next("", 0);
    struct app *kid = ap;
    ap = me;   /* app_start moved `ap` to the child's slot; the rest of this call is the parent's */
    arena_only((int)me->slot);   /* and the loader's page-table work must not have opened another arena to it */
    if (r == -3) return -11;
    if (r) return -8;   /* -ENOEXEC: it would not load */
    kid->term = me->term; kid->parent = me->slot + 1;
    return (long)kid->pid;
}
static long app_wait(const struct frame *f, const unsigned long *fp, unsigned long pid) {
    if (!app_running) return -38;
    for (unsigned i = 0; i < 8; i++)
        if (reaped[i].pid == pid && reaped[i].parent == ap->slot + 1) { long st = reaped[i].status; reaped[i].pid = 0; return st; }
    for (unsigned i = 0; i < APP_SLOTS; i++)
        if (apps[i].cur && apps[i].pid == pid && apps[i].parent == ap->slot + 1) { park_retry(f, fp); return 0; }
    return -10;   /* -ECHILD */
}
void app_kill_one(const char *how);
static void app_end(unsigned long status, const char *how) {   /* an exit, a fault or a kill: the window goes, then the pages */
    const struct user_app *a = app_cur;
    cores_stop();   /* 8.11.0: its threads on cores 1 to 3 come back first */
    app_cur = 0; app_parked = app_kick = 0; app_close_at = 0; user_status = status;
    ufile_owner = ap->slot + 1;
    ufile_release();   /* M3d: its open files are written back and closed, after an exit, a fault or its red dot alike */
    if (audio_voice_turn() != 2) audio_app_stop();  /* M3e: and its sound stops (what is already in the PWM ring plays out), but not her voice */
    pipe_close();      /* 8.3.0 */
    sock_drop();       /* 8.5.0 */
    reap_note(ap->pid, ap->parent, status, how != 0);   /* 8.4.0: kept for the app that spawned it to wait for */
    struct app *me = ap;
    app_window_close();   /* leaves `ap` on the window now in front... */
    ap = me;              /* ...so put it back: the pages unmapped and the line printed below are this app's, not the front one's */
    app_unmap();
    if (me->preempts) { uart_puts("M3c app "); uart_puts(a->name); uart_puts(" was cut off "); uart_dec(me->preempts); uart_puts(" times\n"); }   /* 8.1.0: arm64-threads-check.py reads it */
    if (me->on & ~1u) { uart_puts("M3c app "); uart_puts(a->name); uart_puts(" ran on cores"); for (unsigned c = 0; c < 4; c++) if (me->on & 1u << c) { uart_putc(' '); uart_dec(c); } uart_putc('\n'); }   /* 8.11.0: arm64-smp-threads-check.py reads it */
    if (me->heap_pages) { uart_puts("M3c app "); uart_puts(a->name); uart_puts(" touched "); uart_dec(me->heap_pages); uart_puts(" heap pages\n"); }   /* 8.7.0: arm64-heap-check.py reads it */
    if (me->presents) { uart_puts("M3c app "); uart_puts(a->name); uart_puts(" presented "); uart_dec(me->presents); uart_puts(" frames, "); uart_dec((unsigned)(me->flushed / me->presents)); uart_puts(" pixels each\n"); }   /* 13.9.3: arm64-present-check.py reads it */
    uart_puts("M3c app "); uart_puts(a->name);
    if (how) { uart_putc(' '); uart_puts(how); } else { uart_puts(" exit "); uart_dec((unsigned)status); }
    uart_puts(", ran "); uart_dec(app_runs); uart_puts(" times\n");
    page_gone(me->slot);   /* 26.23.0 */
    if (me->term && !user_loud) {   /* 7.5.4: it ended after it yielded, so cmd.c's own line is long gone: say it in the Terminal */
        int was = con_to_term; term_output(1);
        kputs("userrun "); kputs(a->name);
        if (how) { kputs(" "); kputs(how); } else { kputs(": exit "); kdec((unsigned)status); }
        kputs("\n");
        if (!was) { term_output(0); ask_redraw(); }
    }
    me->term = 0;
    cores_go();
}
void app_kill_one(const char *how) { if (app_cur && !app_running) app_end((unsigned long)-1, how); }
/* 20.1.0: Activity (user/activity_pi.c), the Pi's task manager. JT_SYS_PROCS fills up to max records of struct jt_proc
   (user/jtsys.h), one per running app in slot order, and answers how many: its name, process number, slot, where its window
   is (1 in front, 2 behind, 3 in the dock, 4 on another desktop, 5 none), threads, memory in KiB (its mapped arena, the heap
   pages it touched and its window buffer), the milliseconds its turns took on core 0, its turns and the cores it ran on.
   JT_SYS_PROC_END marks the app with that number to end before its next turn (app_tick), the way its red dot's timeout
   does; Activity cannot end itself that way (-EPERM: its own Esc does), and a number no app has is -ESRCH. */
struct jt_proc { char name[16]; unsigned pid, slot, state, threads, mem_kb, busy_ms, runs, cores; };
static long procs_fill(unsigned long buf, unsigned long max) {
    if (max > APP_SLOTS) max = APP_SLOTS;
    if (!buf || !max || !user_writable(buf, max * sizeof(struct jt_proc))) return -14;
    struct jt_proc *o = (struct jt_proc *)buf;
    unsigned long ms = cnt_hz() / 1000 ? cnt_hz() / 1000 : 1;
    long n = 0;
    for (unsigned i = 0; i < APP_SLOTS && (unsigned long)n < max; i++) {
        struct app *a = &apps[i];
        if (!a->cur) continue;
        struct jt_proc p;
        for (unsigned k = 0; k < sizeof p.name; k++) p.name[k] = 0;
        for (unsigned k = 0; k < sizeof p.name - 1 && a->cur->name[k]; k++) p.name[k] = a->cur->name[k];
        p.pid = a->pid; p.slot = i;
        p.state = a->min == 2 ? 4 : a->min ? 3 : !a->wbytes ? 5 : app_front && (int)i == app_top ? 1 : 2;
        p.threads = 0;
        for (unsigned t = 0; t < APP_THREADS; t++) p.threads += a->th[t].state != TH_FREE;
        p.mem_kb = (unsigned)((a->len + a->heap_pages * 4096UL + a->wbytes) >> 10);
        p.busy_ms = (unsigned)(a->busy / ms); p.runs = a->runs; p.cores = a->on | 1u;
        o[n++] = p;
    }
    return n;
}
static long proc_end(unsigned pid) {
    for (unsigned i = 0; i < APP_SLOTS; i++) {
        struct app *a = &apps[i];
        if (!a->cur || a->pid != pid) continue;
        if (a == ap) return -1;   /* -EPERM */
        a->ended = 1; a->kick = 1;
        con_quiet = 1; uart_puts("activity: end "); uart_puts(a->cur->name); uart_putc(' '); uart_dec(pid); uart_putc('\n');
        return 0;
    }
    return -3;   /* -ESRCH */
}
void app_kill(const char *how) {   /* every app ends: a kernel-drawn window is opening where the apps' windows were */
    for (unsigned i = 0; i < APP_SLOTS; i++) { ap = &apps[i]; if (app_cur && !app_running) app_end((unsigned long)-1, how); }
    ap = &apps[app_top >= 0 ? app_top : 0];
}
int ufile_launch_take(char *name, char *arg);   /* ufile.c */
int ufile_notify_take(char *out);   /* ufile.c */
void menubar_app_notice(const char *m);   /* desk.c */
void app_died_notice(const struct user_app *a);   /* appwin.c */
void ufile_args_next(const char *s, unsigned n);
int app_dock(const char *name); int app_tell(const char *name, const char *words, unsigned n);   /* appwin.c */
unsigned long sched_worst;   /* 8.6.0: `sched` in the Terminal reads it and starts again */
unsigned app_held;   /* 13.23.1: passes app_tick skipped for a held window (ptrburst's check reads it) */
void app_tick(void) {   /* every app with something to do gets its turn: it runs until it yields, exits or faults, and a fault ends that app alone */
    {   /* 8.2.0: a wake-up for cores 1 to 3 (core_main counts them). 8.9.0: at most every 10 ms, not every pass: on the board
           the desktop's loop spins, and a sev each pass woke them 59 million times in minutes. */
        static unsigned long last_sev;
        if (cnt_now() - last_sev >= cnt_hz() / 100) { last_sev = cnt_now(); __asm__ volatile ("sev"); }
    }
    {   static char nm[65], arg[65];   /* 7.7.0: an app asked for another (Files opens a song in Music): opened here, between turns */
        { void spoken_tick(void); spoken_tick(); }   /* settings_ui.h: the desktop in what she was just told */
        see_tick();            /* samsee.h: her ring goes after four seconds */
        { char note[64]; if (ufile_notify_take(note)) menubar_app_notice(note); }   /* 13.7.0: between app turns, as a launch is */
        if (ufile_launch_take(nm, arg)) {
            unsigned n = 0; while (arg[n]) n++;
            ufile_args_next(arg, n);
            con_quiet = 1; uart_puts("launch "); uart_puts(nm); uart_putc(' '); uart_puts(arg); uart_putc('\n');
            if (n) app_tell(nm, arg, n);   /* 30.14.0: open already: it gets the words too, not only the front */
            if (!app_dock(nm)) { con_quiet = 1; uart_puts("launch: no such app\n"); }
            ufile_args_next("", 0);
        }
    }
    if (win_dragging()) { app_held++; return; }   /* 13.23.1: a held window is the whole pass; every busy app's 10 ms slice made a drag trail the hand. They run again on release */
    /* 27.0.0: the app you are using goes first. The front window's app has the first turn of every pass. The apps behind it that
       used up their last turn (cut: they compute and never yield) share one turn a pass, in rotation, and one pass in three while
       the front one is as busy; an app that yields by itself costs nothing and still runs every pass. Nobody starves: bg_at moves
       on past whoever had the turn. Before, every busy app behind added its 10 ms to each pass the front one waited for. */
    static unsigned bg_at, fg_turns, bg_next;
    bg_at = bg_next;   /* fixed for the pass: the loop below counts from it */
    int top = app_front ? app_top : -1, bg_ran = 0;
    for (unsigned n = 0; n <= APP_SLOTS; n++) {
        unsigned i = n ? (bg_at + n - 1) % APP_SLOTS : (unsigned)top;
        if (n ? (int)i == top : top < 0) continue;
        ap = &apps[i];
        if (!app_cur || app_running) continue;
        if (ap->ended) { int left = ap->ended == 2; ap->ended = 0; app_kill_one(left ? "left its page" : "ended in Activity"); continue; }   /* 20.1.0: before its threads are looked at, so one asleep on a futex ends too */
        if (app_th.state != TH_READY) th_next();   /* 8.11.0: its thread sleeps or runs on another core: any other ready one */
        if (app_th.state != TH_READY) continue;   /* 8.1.0: every thread asleep on a futex: nothing to run */
        unsigned long now = cnt_now();
        if (app_close_at && now > app_close_at) { app_kill_one("closed by its red dot"); continue; }   /* it never read the close click */
        if (!app_kick && now - app_last < cnt_hz() / 100) continue;
        if (!n) fg_turns++;
        else if (ap->cut) {
            if (bg_ran || (top >= 0 && apps[top].cur && apps[top].cut && fg_turns < 3)) continue;
            bg_ran = 1; fg_turns = 0; bg_next = (i + 1) % APP_SLOTS;
        }
        app_kick = 0; app_last = now; app_runs++; app_th.k0 = 0; ap->on |= 1;
        app_parked = 0; user_faulted = 0; app_running = 1; ufile_owner = ap->slot + 1; ap->cut = 0;
        APP_FP_CLOBBER();
        arena_only((int)ap->slot);
        wd_live = 1; wd_arm();
        int dbg = (int)ap->slot == dbg_slot && dbg_left;   /* 7.2.0: this app is being stepped */
        if (dbg) { dbg_spsr = 1UL << 21; dbg_mdscr(1); }
        unsigned long t0 = cnt_now();
        unsigned long st = resume_user(&app_frame, app_sp, app_fp);
        if (cnt_now() - t0 > sched_worst) sched_worst = cnt_now() - t0;   /* 8.6.0: the longest an app held the core in one turn */
        ap->busy += cnt_now() - t0;   /* 20.1.0: Activity's CPU column */
        wd_live = 0; wd_off();
        if (dbg) dbg_end();
        app_running = 0;
        if (!app_parked) {
            const struct user_app *died = user_faulted && app_wbytes ? app_cur : 0;   /* 30.38.0: it had a window, which is about to vanish */
            app_end(st, user_faulted ? "stopped by a fault" : 0);
            if (died) app_died_notice(died);
        }
    }
    ap = &apps[app_top >= 0 ? app_top : 0];
}
int app_start(const struct user_app *a) {   /* 0 started (it runs on the next pass), -2 it would not load, -3 every slot is taken */
    unsigned sl = 0;
    while (sl < APP_SLOTS && apps[sl].cur) sl++;
    if (sl == APP_SLOTS) return -3;
    ap = &apps[sl];
    ufile_args_start(sl);   /* 6.69.0: userrun's words, or none */
    ufile_veil_reset(sl + 1);   /* 23.1.0: nothing unveiled yet: the whole root */
#ifdef HANG_TEST
    hang_arm = sl == 0;
#endif
    aslr_arm = !dbg_want;   /* 23.2.0: moved, unless `debug` asked for it */
    unsigned long entry = user_load(a);
    aslr_arm = 0;
#ifdef HANG_TEST
    hang_arm = 0;
#endif
    if (!entry) return -2;
    int builtin = 0;
    for (const struct user_app *t = user_apps; t->name; t++) if (t == a) builtin = 1;
    if (builtin && a->name[0] == 'p' && a->name[1] == 'l' && a->name[2] == 'a' && a->name[3] == 'n' && a->name[4] == 'k' && a->name[5] == 'c' && !a->name[6])
        builtin = 0;   /* plankc is Plank's own output, not C: its calls take their number from a register, so its code names none (CI caught it ended on readfile) */
    if (builtin) ap->pledge = app_promises;   /* 24.0.0: a built-in app runs under the promises its own code names */
    promises_log(a->name, ap->pledge);
    if (a->name[0] == 'n' && a->name[1] == 'o' && a->name[2] == 't' && a->name[3] == 'e' && a->name[4] == 's' && !a->name[5])
        ufile_mkdirs("NOTES/NOTES");   /* M3d: Notes' default folder in JT/, made before it looks, as i386's notes_check_support does */
    if (a->name[0] == 'm' && a->name[1] == 'u' && a->name[2] == 's' && a->name[3] == 'i' && a->name[4] == 'c' && !a->name[5])
        ufile_mkdirs("MUSIC");         /* M3e: Music's library, JT/MUSIC/, there for songs dropped onto the card from a Mac */
    if (a->name[0] == 'b' && a->name[1] == 'o' && a->name[2] == 'o' && a->name[3] == 'k' && a->name[4] == 's' && !a->name[5])
        ufile_mkdirs("BOOKS");         /* 2.66: Books' library, JT/BOOKS/, the books the card ships with and the ones dropped there */
    for (unsigned i = 0; i < APP_THREADS; i++) { ap->th[i].state = TH_FREE; ap->th[i].k0 = 0; }   /* 8.1.0: one thread to start with */
    ap->tcur = 0; ap->th[0].state = TH_READY; ap->preempts = ap->spin = 0; ap->heap_pages = 0; ap->on = 0; ap->presents = 0; ap->flushed = 0; ap->busy = 0; ap->echo_t0 = 0; ap->ended = 0;
    for (int i = 0; i < 31; i++) app_frame.x[i] = 0;   /* argc 0, argv 0, like user_run */
    app_frame.esr = 0;                                 /* no flags to put back */
    for (int i = 0; i < 66; i++) app_fp[i] = 0;        /* M3e: its FP registers start at 0, FPCR 0 */
    app_frame.elr = entry; app_sp = UB + UP_ASTACK + APP_STACK_PAGES * 4096UL - ap->stack_slide;
    app_cur = a; ap->min = 0; ap->term = 0; ap->pin = ap->pout = 0; ap->parent = 0; app_kick = 1; app_qh = app_qt = 0; app_runs = 0; app_close_at = 0; user_pid++;
    if (dbg_want) {   /* 7.2.0: `debug NAME`, stepped from its first instruction */
        dbg_slot = (int)sl; dbg_left = dbg_want; dbg_n = 0;
        for (int i = 0; i < 31; i++) dbg_prev[i] = 0;
        dbg_prev[31] = app_sp;
    }
    ap->pid = user_pid;
    uart_puts("M3c app "); uart_puts(a->name); uart_puts(" starts\n");
    return 0;
}
/* cmd.c's `userrun NAME`: start it and give it its first run here, so what it writes then lands in the Terminal. 0 it ended
   (*status, *faulted), 1 it is running (parked), 2 running in its window, -1 no such app, -2 it would not load, -3 busy. */
/* 6.51.0: an app from the card. With no built-in app of that name, userrun reads JT/APPS/NAME.APP, the same image a built-in
   one is (the Makefile's uapp_NAME.bin), and user_load checks it with uimg_ok as it checks every image. The file is read into one
   buffer (user_load copies it into the app's own pages). A row and its name live as long as an app runs on them, so there is one
   more row than slots (6.53.0: Spotlight's app_dock_card may load one while every slot is taken, then close the oldest for it).
   6.54.0: NAME.SIG beside it is checked here, on the very bytes user_load will copy (appsig.c). A signed app runs for anyone; an
   unsigned one only when the caller says an admin is behind it (no accounts, or sudo); a signature that does not match is
   refused always. card_err says which refusal it was: 1 not signed, 2 the signature does not match. */
int sd_ready(void); int sd_enter_jt(int make); void fat_list(void (*cb)(const char *name, unsigned size, int dir)); int fat_chdir(const char *name); int fat_read_file(const char *name, void *buf, unsigned bufsize); void fat_cwd_set(unsigned cluster);
static char card_img[UAPP_MAX + 16], card_name[APP_SLOTS + 1][9];
static struct user_app card_row[APP_SLOTS + 1];
static unsigned char card_sig[APPSIG_MAX + 1];
int card_err;
int card_from_stick;   /* 17.2.0: cmd.c's `stick run NAME`: NAME.APP and NAME.SIG from the USB stick's root, not JT/APPS */
int card_unsigned_ok(void) { return !accounts_count() || sudo_active(); }   /* Spotlight's admin test; the Terminal's is cmd.c's priv */
int card_name_taken(const char *low, unsigned n) {   /* 6.53.0 (6.55.0: store.c's install too): a built-in app's name, or any name Spotlight lists (Terminal, Settings): never a card app's */
    if (user_find(low, n)) return 1;
    for (int s = 1; s <= SPOT_LAST; s++) {
        const char *t = spot_name(s); unsigned i = 0;
        while (i < n && (t[i] | 32) == low[i]) i++;
        if (i == n && !t[n]) return 1;
    }
    return 0;
}
int card_row_is(const struct user_app *a) { return a >= card_row && a < card_row + APP_SLOTS + 1; }
const struct user_app *card_find(const char *name, unsigned n, int allow_unsigned) {
    char f[13]; unsigned sl = 0;
    card_err = 0;
    if (!n || n > 8) return 0;
    for (unsigned i = 0; i < n; i++) {
        char c = name[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return 0;
        f[i] = c;
    }
    f[n] = '.'; f[n + 1] = 'A'; f[n + 2] = 'P'; f[n + 3] = 'P'; f[n + 4] = 0;
    char low[9]; for (unsigned i = 0; i < n; i++) low[i] = (char)(f[i] | 32);
    if (card_name_taken(low, n)) return 0;   /* 6.53.0: a name means one app, and a card app never poses as the Terminal */
    for (;; sl++) { unsigned k = 0; while (k < APP_SLOTS && apps[k].cur != &card_row[sl]) k++; if (k == APP_SLOTS) break; }   /* a row no app runs on */
    int got = -1, sl_sig = -1;
    const char *where = card_from_stick ? "the stick's " : "JT/APPS/";
    if (card_from_stick) {   /* 17.2.0: the same image and signature rules, read from the stick; the card is the disk again after */
        int stick_begin(void); void stick_end(void);
        if (!stick_begin()) return 0;
        if ((got = fat_read_file(f, card_img, UAPP_MAX + 1)) > 0) {
            f[n + 1] = 'S'; f[n + 2] = 'I'; f[n + 3] = 'G';
            sl_sig = fat_read_file(f, card_sig, sizeof card_sig);
            f[n + 1] = 'A'; f[n + 2] = 'P'; f[n + 3] = 'P';
        }
        stick_end();
    } else {
        if (!sd_ready() || !sd_enter_jt(0)) return 0;
        if (fat_chdir("APPS") && (got = fat_read_file(f, card_img, UAPP_MAX + 1)) > 0) {
            f[n + 1] = 'S'; f[n + 2] = 'I'; f[n + 3] = 'G';
            sl_sig = fat_read_file(f, card_sig, sizeof card_sig);
            f[n + 1] = 'A'; f[n + 2] = 'P'; f[n + 3] = 'P';
        }
        fat_cwd_set(0);
    }
    if (got <= 0) return 0;
    if ((unsigned long)got > UAPP_MAX) { uart_puts("M3c load FAIL "); uart_puts(f); uart_puts(": too big\n"); got = 1; }   /* a byte, so uimg_ok refuses it and says so */
    int signed_ok = sl_sig > 0 && appsig_ok(low, n, card_img, (unsigned long)got, card_sig, (unsigned)sl_sig);
    if (sl_sig > 0 && !signed_ok) { card_err = 2; uart_puts("M3c card app "); uart_puts(where); uart_puts(f); uart_puts(": its signature does not match\n"); return 0; }
    if (!signed_ok && !allow_unsigned) { card_err = 1; uart_puts("M3c card app "); uart_puts(where); uart_puts(f); uart_puts(": not signed\n"); return 0; }
    for (unsigned i = 0; i < n; i++) card_name[sl][i] = (char)(f[i] | 32);
    card_name[sl][n] = 0;
    card_row[sl].name = card_name[sl]; card_row[sl].start = card_img; card_row[sl].end = card_img + got;
    uart_puts("M3c card app "); uart_puts(where); uart_puts(f); uart_puts(": "); uart_dec((unsigned)got); uart_puts(signed_ok ? " bytes, signed\n" : " bytes, not signed, an admin's\n");
    return &card_row[sl];
}
/* 6.53.0: the apps in JT/APPS, for Spotlight: each NAME.APP whose NAME card_find would take, lower case, at most max. 6.54.0:
   with allow_unsigned 0, only those with a NAME.SIG (card_find still checks it when one is opened). */
#define CL_SIGS 32
static char (*cl_out)[9], cl_sig[CL_SIGS][9]; static int cl_n, cl_max, cl_ns;
static void cl_one(const char *name, unsigned size, int dir) {
    unsigned k = 0;
    (void)size;
    if (dir) return;
    while (name[k] && name[k] != '.' && k < 9) k++;
    if (k && k <= 8 && name[k] == '.' && (name[k + 1] | 32) == 's' && (name[k + 2] | 32) == 'i' && (name[k + 3] | 32) == 'g' && !name[k + 4] && cl_ns < CL_SIGS) {
        for (unsigned i = 0; i < k; i++) cl_sig[cl_ns][i] = (char)(name[i] | 32);
        cl_sig[cl_ns++][k] = 0;
        return;
    }
    if (cl_n >= cl_max) return;
    if (!k || k > 8 || name[k] != '.' || (name[k + 1] | 32) != 'a' || (name[k + 2] | 32) != 'p' || (name[k + 3] | 32) != 'p' || name[k + 4]) return;
    for (unsigned i = 0; i < k; i++) {
        char c = (char)(name[i] | 32);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return;
        cl_out[cl_n][i] = c;
    }
    cl_out[cl_n][k] = 0;
    if (!card_name_taken(cl_out[cl_n], k)) cl_n++;   /* a name Spotlight already lists is that app's */
}
int card_list(char (*out)[9], int max, int allow_unsigned) {
    cl_out = out; cl_n = 0; cl_max = max; cl_ns = 0;
    if (!sd_ready() || !sd_enter_jt(0)) return 0;
    if (fat_chdir("APPS")) fat_list(cl_one);
    fat_cwd_set(0);
    int k = 0;
    for (int i = 0; i < cl_n; i++) {
        int has = allow_unsigned;
        for (int j = 0; j < cl_ns && !has; j++) { unsigned m = 0; while (out[i][m] && out[i][m] == cl_sig[j][m]) m++; has = !out[i][m] && !cl_sig[j][m]; }
        if (has) { if (k != i) for (unsigned m = 0; m < 9; m++) out[k][m] = out[i][m]; k++; }
    }
    return k;
}
int userrun(const char *name, unsigned n, int allow_unsigned, unsigned long *status, int *faulted) {   /* -4 not signed, -5 a signature that does not match (6.54.0) */
    const struct user_app *a = user_find(name, n);
    if (a && n == 6 && name[0] == 'p' && name[1] == 'l') plankc_runtime(0);   /* 16.2.0: the built-in plankc, its runtime beside the person's programs */
    if (!a) a = card_find(name, n, allow_unsigned);
    if (!a) return card_err ? -3 - card_err : -1;
    int r = app_start(a);
    if (r) return r;
    struct app *me = ap;
    me->term = 1;   /* 7.5.4: plankc's "wrote APPS/HI.APP", minutes later, reached only the UART on the board */
    user_loud = 1;
    app_tick();
    for (unsigned k = 0; k < 300 && me->cur == a && me->cut; k++) app_tick();   /* 8.6.0: a first turn a slice cut short is not its answer: more turns until it yields or ends (3 s at most), as one turn was before */
    user_loud = 0;
    if (me->cur == a) return me->wbytes ? 2 : 1;
    *status = user_status; *faulted = user_faulted;
    return 0;
}

/* 8.3.0: `userrun A | userrun B`. B, the reader, starts first, then A with its fd 1 into the pipe; both report to the
   Terminal when they end. 0 both running, else userrun's refusal for whichever would not start (A's as -10 + r). */
int userrun_pipe(const char *a, unsigned an, const char *aw, unsigned awn, const char *b, unsigned bn, const char *bw, unsigned bwn, int allow_unsigned) {
    if (pipe0.w || pipe0.r) return -3;   /* one pipe at a time */
    const struct user_app *rb = user_find(b, bn), *ra;   /* found and started one at a time: a card app is read into one shared buffer */
    if (!rb) rb = card_find(b, bn, allow_unsigned);
    if (!rb) return card_err ? -3 - card_err : -1;
    ufile_args_next(bw, bwn);
    int r = app_start(rb);
    if (r) return r;
    struct app *rd = ap; rd->term = 1; rd->pin = 1;
    ra = user_find(a, an);
    if (!ra) ra = card_find(a, an, allow_unsigned);
    if (!ra) { r = card_err ? -3 - card_err : -1; ap = rd; app_kill_one("its pipe's writer was not found"); return -10 + r; }
    ufile_args_next(aw, awn);
    r = app_start(ra);
    if (r) { ap = rd; app_kill_one("its pipe's writer would not start"); return -10 + r; }
    struct app *wr = ap; wr->term = 1; wr->pout = 1;
    pipe0.h = pipe0.t = 0; pipe0.r = (int)rd->slot + 1; pipe0.w = (int)wr->slot + 1;
    ufile_args_next("", 0);
    return 0;
}
/* 6.94.0, ask.c's [[app NAME]] on the box: a card app run with these words to its end, ticking it (and any other app)
   from here, for at most secs. 0 it ended (*status), -6 it ran too long and was stopped, else userrun's own refusal.
   ponytail: user_status is whichever app ended last; another app ending in the same pass could be read instead. */
void ufile_args_next(const char *s, unsigned n);   /* ufile.c */
void input_drain(void);                            /* boot.c */
unsigned page_asked(const char **url); void page_serve(void);   /* appwin.c and webjs.c, 26.25.0 */
static int run_page;   /* 26.23.0: the run is a page's, which may stay: then 1 comes back with it still running (appwin.c) */
int userrun_page(const char *name, unsigned n, const char *words, unsigned wn, unsigned secs, unsigned long *status) {
    run_page = 1; int r = userrun_wait(name, n, words, wn, secs, status); run_page = 0;
    return r;
}
int userrun_wait(const char *name, unsigned n, const char *words, unsigned wn, unsigned secs, unsigned long *status) {
    int page = run_page; run_page = 0;
    const struct user_app *a = user_find(name, n);
    if (!a) a = card_find(name, n, 1);
    if (!a) return card_err ? -3 - card_err : -1;
    ufile_args_next(words, wn);
    int r = app_start(a);
    if (r) return r;
    struct app *me = ap;
    if (page) page_begin(me->slot);
    ufile_shared = me->slot + 1;   /* 16.2.0: ask.c put her code in JT/, not in the signed-in person's folder, where plankc looked and found nothing */
    unsigned long end = cnt_now() + cnt_hz() * secs;
    while (me->cur == a) {
        if (cnt_now() > end) { struct app *was = ap; ap = me; app_kill_one("stopped, it ran too long"); ap = was; ufile_shared = 0; return -6; }
        app_tick();
        if (page && page_live()) { ufile_shared = 0; return 1; }
        if (page && page_asked(0)) { unsigned long t = cnt_now(); page_serve(); end += cnt_now() - t; }   /* 26.25.0: a module or a fetch(); the network's time is not the scripts' */
        input_drain();
    }
    ufile_shared = 0;
    *status = user_status;
    return 0;
}

/* ---- M1c: a framebuffer. QEMU's virt machine has no display unless one is asked for; ramfb is a plain RAM
   framebuffer the guest configures through fw_cfg (a DMA write of the "etc/ramfb" file). A Pi asks its GPU firmware
   for one through the mailbox, at the monitor's own size when the firmware knows it. Either way fb_setup hands back
   plain 32-bit pixels and the drawing is shared. Everything is laid out against an 800x600 design and scaled by
   height/600, so 800x600 (QEMU) draws exactly what it always did. ---- */
#ifdef FB_BOOT_W   /* the glitch test build: QEMU's ramfb at 1080p (window_scale 2), the size a Pi shows on a monitor, so the checks see the scale-2 layout with a USB mouse */
unsigned fb_w = FB_BOOT_W, fb_h = FB_BOOT_H;
#else
unsigned fb_w = 800, fb_h = 600;   /* the screen we really got */
#endif
unsigned disp_w, disp_h;           /* what the firmware said the monitor is, 0x0 when nobody asked */
unsigned int *fb;
unsigned fb_pitch;   /* in pixels */
int fb_swap;         /* red and blue the other way round in memory */
int sc(int v) { return v * (int)fb_h / 600; }   /* a length on the 800x600 design, at this screen's size */
int sg(int v) { return v * (int)fb_h / 540; }   /* a length on the real desktop's 960x540 grid (docs/ARCHITECTURE.md), at this screen's size */
void dcache_clean(void *p, unsigned long n) {   /* push lines out to RAM, where a GPU or DMA engine reads */
    for (unsigned long a = (unsigned long)p & ~63UL; a < (unsigned long)p + n; a += 64) __asm__ volatile ("dc civac, %0" :: "r"(a) : "memory");
    __asm__ volatile ("dsb sy" ::: "memory");
}
/* 4.3.0: a back buffer. fb is a RAM copy of the screen (FB_RAM_BASE, same size and pitch as the scanout) and every painter
   draws there; fb_scan is the real scanout, and fb_flush is the one place that writes it: it copies the rectangle over and
   cleans it out of the data cache (the GPU reads RAM, not the cache). Without the RAM (a screen bigger than FB_RAM_MAX)
   fb_scan stays 0, fb is the scanout and fb_flush only cleans, as before 4.3.0. Between fb_hold and fb_release the flushes
   only add to one dirty rectangle, copied once at the outermost release: a pointer report that moves a window and the arrow
   reaches the screen as one copy, never as the half-drawn steps. fb_mute drops flushes while win_set names the damage. */
unsigned *fb_scan;
int fb_defer, fb_mute, fb_tag, fd_x0, fd_y0, fd_x1, fd_y1;   /* fb_tag: the batch moved a window (FB_TRACE prints it) */
int off_on;   /* off_begin's buffer is the target: a flush waits for off_end, as fb points into that buffer */
int gpu_present(unsigned *scan, unsigned *back, unsigned pitch, int x, int y, int w, int h);   /* gpu.c, 13.29.0 */
extern unsigned *disp2_fb; void disp2_copy(const unsigned *src, unsigned pitch, int x, int y, int w, int h);   /* display2.c, 18.1.0 */
int fb_wc;   /* 30.31.1: the scanout is write-combining (normal non-cacheable): stores gather into bursts, and fb_copy_src has no cache lines to clean */
#ifdef PI_BUILD
void fb_map_wc(void) {   /* desk.c, once fb is the back buffer: the scanout's 2 MiB blocks, all GPU memory. In QEMU the scanout is in the heap and stays cached */
    const unsigned long BLK = 2UL << 20, NC = 0x1UL | (2UL << 2) /* attr 2 */ | (3UL << 8) | (1UL << 10) | (3UL << 53) /* never executable */;
    unsigned long lo = (unsigned long)fb_scan & ~(BLK - 1), hi = ((unsigned long)(fb_scan + (unsigned long)fb_pitch * fb_h) + BLK - 1) & ~(BLK - 1), par;
    if (lo < SWAP_BASE + SWAP_POOL_PAGES * 4096UL || hi > (1UL << 30)) return;   /* never a block the kernel or an app uses */
    dcache_clean((void *)lo, hi - lo);
    for (unsigned long b = lo; b < hi; b += BLK) l2[b >> 21] = 0;   /* a live block may not change its memory type: unmapped first */
    __asm__ volatile ("dsb ishst\n tlbi vmalle1is\n dsb ish\n isb" ::: "memory");
    for (unsigned long b = lo; b < hi; b += BLK) l2[b >> 21] = b | NC;
    __asm__ volatile ("dsb ishst\n isb" ::: "memory"); dcache_clean((void *)lo, hi - lo);   /* and any line fetched before the unmap */
    __asm__ volatile ("at s1e1r, %1\n isb\n mrs %0, par_el1" : "=r"(par) : "r"(fb_scan)); fb_wc = !(par & 1) && (par >> 56) == 0x44;   /* what the MMU says it is */
    con_quiet = 1; uart_puts(fb_wc ? "fb write-combining\n" : "fb still cached\n");
}
#endif
void fb_copy_src(unsigned *src, int x, int y, int w, int h) {   /* clipped already; src is fb, or (30.22.0) the strip with the dock on it */
    if (fb_scan && gpu_present(fb_scan, src, fb_pitch, x, y, w, h)) {   /* 13.29.0: `gpu present on`; 0 means the CPU copies, as before */
        if (disp2_fb) disp2_copy(src, fb_pitch, x, y, w, h);   /* 18.11.2: the V3D paints the first screen only; the CPU mirrors */
        return;
    }
    for (int j = y; j < y + h; j++) {
        unsigned o = (unsigned)j * fb_pitch + (unsigned)x;
        if (fb_scan) {
            unsigned long *d = (unsigned long *)(fb_scan + o); const unsigned long *s = (const unsigned long *)(src + o); int i = 0;
            if (!(o & 1)) for (; i + 2 <= w; i += 2) *d++ = *s++;
            for (; i < w; i++) fb_scan[o + (unsigned)i] = src[o + (unsigned)i];
        }
        unsigned long a = (unsigned long)((fb_scan ? fb_scan : src) + o), e = a + (unsigned long)w * 4;
        if (!fb_wc) for (a &= ~63UL; a < e; a += 64) __asm__ volatile ("dc civac, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile ("dsb sy" ::: "memory");
    if (disp2_fb) disp2_copy(src, fb_pitch, x, y, w, h);   /* 18.1.0: the second HDMI screen, a mirror (display2.c) */
}
static void fb_copy(int x, int y, int w, int h) {
    if (dock_under && y + h > dock_under_top) {   /* 30.22.0: the dock's strip goes to the screen by dock_band_show, with the dock over the windows */
        dock_band_touch();
        h = dock_under_top - y; if (h <= 0) return;
    }
    fb_copy_src(fb, x, y, w, h);
}
void fb_copy_now(int x, int y, int w, int h) { fb_copy(x, y, w, h); }   /* 13.28.0: gpu bench times the CPU's present */
int saver_hold;   /* 13.9.0: screen_idle.h's dim or saver owns the scanout; drawing goes on in fb and shows when it ends */
void fb_flush(int x, int y, int w, int h) {
    if (saver_hold) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)fb_w) w = (int)fb_w - x;
    if (y + h > (int)fb_h) h = (int)fb_h - y;
    if (w <= 0 || h <= 0 || fb_mute || off_on) return;
    if (!fb_defer) { fb_copy(x, y, w, h); return; }
    if (fd_x1 <= fd_x0) { fd_x0 = x; fd_y0 = y; fd_x1 = x + w; fd_y1 = y + h; return; }
    if (x < fd_x0) fd_x0 = x;
    if (y < fd_y0) fd_y0 = y;
    if (x + w > fd_x1) fd_x1 = x + w;
    if (y + h > fd_y1) fd_y1 = y + h;
}
void fb_hold(void) { fb_defer++; }
void fb_release(void) {
    if (!fb_defer || --fb_defer) return;
    if (fd_x1 > fd_x0 && !saver_hold) {   /* 13.10.0: a batch begun before the saver or the lock stays in fb; the wake's one flush shows it */
#ifdef FB_TRACE   /* the dirtyrect build (arm64-dirtyrect-check.py): one line per window move, the rectangle copied and how long the copy took */
        unsigned long t = cnt_now();
        fb_copy(fd_x0, fd_y0, fd_x1 - fd_x0, fd_y1 - fd_y0);
        if (fb_tag) {
            con_quiet = 1; uart_puts("fb: flush "); uart_dec((unsigned)fd_x0); uart_putc(','); uart_dec((unsigned)fd_y0); uart_putc(',');
            uart_dec((unsigned)(fd_x1 - fd_x0)); uart_putc(','); uart_dec((unsigned)(fd_y1 - fd_y0));
            uart_puts(" copy "); uart_dec((unsigned)((cnt_now() - t) * 1000000 / cnt_hz())); uart_puts(" us");
            extern unsigned long win_t0;   /* 21: the whole step, win_set's compose and this copy */
            if (win_t0) { uart_puts(" step "); uart_dec((unsigned)((cnt_now() - win_t0) * 1000000 / cnt_hz())); uart_puts(" us"); win_t0 = 0; }
            uart_putc('\n');
        }
#else
        fb_copy(fd_x0, fd_y0, fd_x1 - fd_x0, fd_y1 - fd_y0);
#endif
    }
    fd_x0 = fd_x1 = 0; fb_tag = 0;
    dock_band_tick();
}
#ifndef PI_BUILD
#define FW_CFG 0x09020000UL
static unsigned short fw_sel(unsigned short s) { *(volatile unsigned short *)(FW_CFG + 8) = __builtin_bswap16(s); return s; }
static unsigned char fw_byte(void) { return *(volatile unsigned char *)FW_CFG; }
static unsigned fw_be32(void) { unsigned v = 0; for (int i = 0; i < 4; i++) v = v << 8 | fw_byte(); return v; }
static int fw_find(const char *want) {   /* the file directory: count, then 64-byte entries (size, select, pad, name[56]) */
    fw_sel(0x19);
    unsigned n = fw_be32();
    for (unsigned i = 0; i < n; i++) {
        fw_be32();
        unsigned sel = fw_byte() << 8; sel |= fw_byte(); fw_byte(); fw_byte();
        char name[56]; for (int j = 0; j < 56; j++) name[j] = (char)fw_byte();
        int k = 0; while (want[k] && name[k] == want[k]) k++;
        if (!want[k] && !name[k]) return (int)sel;
    }
    return -1;
}
unsigned long virt_ram_end(void) {   /* 28.1.0: one past the last byte of memory, from QEMU's SMBIOS tables (type 19: first and last KB); 0 unknown */
    int sel = fw_find("etc/smbios/smbios-tables"); if (sel < 0) return 0;
    fw_sel((unsigned short)sel);
    for (int i = 0; i < 64; i++) {
        unsigned char s[256]; s[0] = fw_byte(); s[1] = fw_byte(); if (s[0] == 127 || s[1] < 4) break;
        for (int j = 2; j < s[1]; j++) s[j] = fw_byte();
        if (s[0] == 19 && s[1] >= 12) return ((unsigned long)(s[8] | s[9] << 8 | s[10] << 16 | (unsigned)s[11] << 24) + 1) << 10;
        for (int a = fw_byte(), b = fw_byte(); a | b; b = fw_byte()) a = b;   /* its strings, to the empty one */
    }
    return 0;
}
struct fw_dma { unsigned control, length; unsigned long address; } __attribute__((packed, aligned(16)));
struct ramfb_cfg { unsigned long addr; unsigned fourcc, flags, width, height, stride; } __attribute__((packed));
int fb_setup(void) {
    int sel = fw_find("etc/ramfb");
    if (sel < 0) { uart_puts("M1c no ramfb\n"); return 0; }
    fb = kmalloc(fb_w * fb_h * 4);
    if (!fb) { uart_puts("oom fb\n"); return 0; }   /* no screen, but the kernel carries on over the UART */
    fb_pitch = fb_w;
    static struct ramfb_cfg cfg __attribute__((aligned(16)));
    static struct fw_dma dma;
    cfg.addr = __builtin_bswap64((unsigned long)fb);
    cfg.fourcc = __builtin_bswap32(0x34325258);   /* 'XR24': 32-bit 0x00RRGGBB */
    cfg.flags = 0;
    cfg.width = __builtin_bswap32(fb_w); cfg.height = __builtin_bswap32(fb_h); cfg.stride = __builtin_bswap32(fb_w * 4);
    dma.control = __builtin_bswap32(((unsigned)sel << 16) | 8 | 16);   /* select, write */
    dma.length = __builtin_bswap32(sizeof cfg);
    dma.address = __builtin_bswap64((unsigned long)&cfg);
    dcache_clean(&cfg, sizeof cfg); dcache_clean(&dma, sizeof dma);   /* the DMA engine reads these straight from RAM */
    *(volatile unsigned long *)(FW_CFG + 16) = __builtin_bswap64((unsigned long)&dma);
    while (__builtin_bswap32(*(volatile unsigned *)&dma.control) & ~1u) {}
    if (__builtin_bswap32(*(volatile unsigned *)&dma.control) & 1) { uart_puts("M1c ramfb DMA error\n"); return 0; }
    return 1;
}
#else
/* The Pi 4's VideoCore mailbox, property channel 8. One message sets the size and depth and allocates the buffer;
   the GPU writes its answers into the same message. It lives in cacheable RAM, so it is cleaned out before the GPU
   reads it and invalidated before we read the answers. */
#define MBOX_BASE 0xFE00B880UL
#define MBOX_READ   REG(MBOX_BASE + 0x00)
#define MBOX_STATUS REG(MBOX_BASE + 0x18)
#define MBOX_WRITE  REG(MBOX_BASE + 0x20)
volatile unsigned mbox[36] __attribute__((aligned(64)));
int mbox_call(void) {
    unsigned long a = (unsigned long)mbox;
    dcache_clean((void *)mbox, sizeof mbox);
    /* every wait is bounded: a wrong guess about the real GPU should print an error, not hang a first boot in silence */
    for (unsigned n = 0; MBOX_STATUS & 0x80000000u; n++) if (n > 5000000) return 0;   /* full */
    MBOX_WRITE = (unsigned)(a & ~15UL) | 8;
    for (unsigned n = 0;; n++) {
        for (unsigned m = 0; MBOX_STATUS & 0x40000000u; m++) if (m > 5000000) return 0;   /* empty */
        unsigned r = MBOX_READ;
        if (r == ((unsigned)(a & ~15UL) | 8)) break;
        if (n > 1000) return 0;
    }
    dcache_clean((void *)mbox, sizeof mbox);         /* civac also invalidates: the next reads come from RAM */
    return mbox[1] == 0x80000000u;
}
/* First ask how big the monitor is, so the picture fills it at its own pixels instead of an 800x600 box the firmware
   blows up. Past 2560 wide (a 4K panel) take exactly half each way: a 2x scale stays crisp and the buffer stays small.
   8.13.0: the kit's small panels too, down to 720x480 (narrower and the dock no longer fits): the 7 inch DSI touch screen (800x480), the 8 inch HDMI ones
   (1024x600, 1280x800) and Touch Display 2 standing up (720x1280). Anything odd, or no answer, keeps 800x600. */
static void fb_pick_size(void) {
    unsigned q[] = { 8 * 4, 0, 0x40003, 8, 0, 0, 0, 0 };   /* get physical (display) width and height */
    for (unsigned i = 0; i < sizeof q / 4; i++) mbox[i] = q[i];
    if (!mbox_call()) return;
    disp_w = mbox[5]; disp_h = mbox[6];
    if (disp_w > 8192 || disp_h > 8192) return;
    unsigned w = disp_w, h = disp_h;
    if (w > 2560) { w /= 2; h /= 2; }
    if (w >= 720 && h >= 480 && (w != 800 || h != 600)) { fb_w = w; fb_h = h; }
}
int fb_setup(void) {
    fb_pick_size();
    unsigned m[] = { sizeof mbox, 0,
        0x48003, 8, 0, fb_w, fb_h,     /* physical size */
        0x48004, 8, 0, fb_w, fb_h,     /* virtual size */
        0x48005, 4, 0, 32,             /* depth */
        0x48006, 4, 0, 0,              /* pixel order BGR: blue in the low byte, so 0x00RRGGBB as a 32-bit word */
        0x40001, 8, 0, 4096, 0,        /* allocate, 4 KiB aligned: answers address and size */
        0x40008, 4, 0, 0,              /* pitch in bytes */
        0 };
    for (unsigned i = 0; i < sizeof m / 4; i++) mbox[i] = m[i];
    if ((!mbox_call() || !mbox[23]) && (fb_w != 800 || fb_h != 600)) {   /* the big size was refused: 800x600 worked before */
        fb_w = 800; fb_h = 600;
        m[5] = m[10] = 800; m[6] = m[11] = 600;
        for (unsigned i = 0; i < sizeof m / 4; i++) mbox[i] = m[i];
        mbox_call();
    }
    if (mbox[1] != 0x80000000u || !mbox[23]) { uart_puts("M1c mailbox framebuffer refused\n"); return 0; }
    fb = (unsigned int *)(unsigned long)(mbox[23] & 0x3FFFFFFF);   /* a VideoCore bus address: drop the alias bits */
    fb_pitch = mbox[28] / 4;
    fb_swap = mbox[19] == 1;   /* the firmware answers the order it really used; follow it if it overrode us */
    if (mbox[5] >= 720 && mbox[6] >= 480 && mbox[5] <= fb_pitch) { fb_w = mbox[5]; fb_h = mbox[6]; }   /* the size it really gave */
    return 1;
}
/* M4: tell the firmware the VL805 USB controller is out of PCIe reset, so it loads the VL805's firmware.
   Tag 0x00030058, the device as bus << 20 | slot << 15 | function << 12 (Linux reset-raspberrypi.c, Circle). */
/* The Pi 4's green activity light is GPIO 42 on the chip itself (bcm2711-rpi-4-b.dts: led-act, gpio 42, active high),
   not on the firmware expander the Pi 3 uses, so it is driven straight through the GPIO registers: function select 4
   (pins 40 to 49, three bits each, pin 42 is bits 6 to 8) set to output, then GPSET1 or GPCLR1 bit 10 (pin 42 minus 32). */
int led_set(unsigned state) {
    unsigned f = REG(GPIO_BASE + 0x10);
    REG(GPIO_BASE + 0x10) = (f & ~(7u << 6)) | (1u << 6);
    REG(GPIO_BASE + (state ? 0x20 : 0x2C)) = 1u << 10;
    return 1;
}
static void led_wait(void) {   /* 300 ms on the generic counter: `ticks` stops at 3, so waiting on it never ends */
    unsigned long f, c, end;
    __asm__ volatile ("mrs %0, cntfrq_el0\n mrs %1, cntpct_el0" : "=r"(f), "=r"(c));
    end = c + (f ? f : 54000000) / 100 * 30;
    do __asm__ volatile ("mrs %0, cntpct_el0" : "=r"(c)); while (c < end);
}
void led_blink(unsigned times) {   /* Samantha's [[led blink]] (ask.c). Never at boot: the boot call left the USB keyboard dead */
    for (unsigned i = 0; i < times; i++) { led_set(1); led_wait(); led_set(0); led_wait(); }
}
int mbox_notify_xhci_reset(unsigned dev_addr) {
    unsigned m[] = { 7 * 4, 0, 0x30058, 4, 0, dev_addr, 0 };
    for (unsigned i = 0; i < sizeof m / 4; i++) mbox[i] = m[i];
    return mbox_call();
}
int screen_blank(unsigned blank) {
    unsigned m[] = { 7 * 4, 0, 0x40002, 4, 0, blank, 0 };
    for (unsigned i = 0; i < sizeof m / 4; i++) mbox[i] = m[i];
    return mbox_call() && mbox[4] == 0x80000004u && (mbox[5] & 1u) == blank;
}
unsigned mbox_clock_rate(unsigned id) {   /* emmc.c: a firmware clock's rate in Hz (tag 0x00030002; EMMC2 is clock 12), 0 with no answer */
    unsigned m[] = { 8 * 4, 0, 0x30002, 8, 0, id, 0, 0 };
    for (unsigned i = 0; i < sizeof m / 4; i++) mbox[i] = m[i];
    return mbox_call() && mbox[5] == id ? mbox[6] : 0;
}
#endif
void fb_rect(int x, int y, int w, int h, unsigned c) {
    if (fb_swap) c = (c & 0xFF00FF00u) | (c >> 16 & 0xFF) | (c & 0xFF) << 16;
    int x1 = x + w, y1 = y + h;   /* 26.19.0: only what is on the screen: a row above it wrapped to 16 GB past fb, a kernel crash on the board */
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x1 > (int)fb_w) x1 = (int)fb_w;
    if (y1 > (int)fb_h) y1 = (int)fb_h;
    for (int j = y; j < y1; j++) for (int i = x; i < x1; i++) fb[(unsigned)j * fb_pitch + (unsigned)i] = c;
}

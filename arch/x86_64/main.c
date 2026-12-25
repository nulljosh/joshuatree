/* x86-64, slices 1 and 2: the 64-bit kernel boots and says so, then takes interrupts.

   Slice 1 (M0): boot.S has already put the CPU in long mode with the first 4 GiB identity mapped. kmain proves it from C:
   it reads back CR0, CR4 and EFER, does 64-bit arithmetic that a 32-bit build would get wrong, and writes above 2 GiB
   through the new page tables. Then the screen: the 8x16 font is copied out of VGA plane 2 where the BIOS left it, the
   Bochs display (QEMU's -vga std, PCI 1234:1111) is switched to 1024x768 at 32 bits, and the M0 lines are drawn there.

   Slice 2: a 64-bit IDT with 256 gates. Vectors 0 to 31 are the CPU exceptions: each prints its vector, error code and
   RIP on COM1 and halts. The legacy 8259 PIC moves to vectors 32 to 47, and only IRQ0 (the PIT, set to 100 Hz) and IRQ1
   (the PS/2 keyboard) are unmasked. IRQ1 prints each scancode read from port 0x60. The IRQ lines go to COM1 only, so the
   M0 screen stays as slice 1 drew it. tools/checks/x86_64-m0-check.py reads the M0 lines,
   tools/checks/x86_64-irq-check.py reads the rest.

   Slice 3: the multiboot memory map gives the usable RAM (printed in MB). A bitmap of 4 KiB frames covers the RAM above
   the image, and a small kmalloc and kfree sit on a 4 MiB arena of those frames; a self-test proves them. The PS/2 mouse
   on IRQ12 (through the 8042's aux port) moves a white square cursor on the framebuffer, clamped to the screen, and
   prints its position on COM1 at most every 10 ticks. tools/checks/x86_64-mem-check.py reads these lines.

   The desktop (14.2.0, desk.c): after the ring 3 programs the screen becomes the Pi's desktop, drawn by the Pi's own code
   built for x86-64. The mouse IRQ only records where the pointer went and the keyboard IRQ queues its scancodes; the loop
   at the end of kmain draws both, never an interrupt. `text` on the multiboot command line (QEMU's -append text) keeps
   the slice 1 to 3 screen instead: the M0 lines on flat blue and the white square cursor drawn from the IRQ, which
   x86_64-m0-check.py and x86_64-mem-check.py read. tools/checks/x86_64-desk-check.py reads the desktop.

   15.0.0, UEFI: efi.c, the BOOTX64.EFI that OVMF (or a PC's firmware) runs, carries this kernel and jumps into it through
   boot.S's start64_efi with EFI_MAGIC and an info block it fills itself in multiboot 1's layout: the memory map, made from
   the UEFI map after ExitBootServices, and the GOP framebuffer. Then kmain draws on GOP's framebuffer instead of
   programming the Bochs display, skips the VGA font (there is no VGA BIOS), and quiets the local APIC's timer and the
   IOAPIC the firmware may have left running, so the 8259 is the one interrupt source, as under multiboot.
   tools/checks/x86_64-uefi-check.py boots it under OVMF. */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64; typedef signed long long i64;
_Static_assert(sizeof(void *) == 8 && sizeof(long) == 8, "this is the 64-bit kernel");
#include "desk.h"
#include "handoff.h"
#include "kheap.h"   /* kernel/kheap.h: drivers/png.c and drivers/ttf.c call kmalloc and kfree through it, so the ones below must match */

static inline void outb(u16 p, u8 v) { __asm__ volatile ("outb %0,%1" :: "a"(v), "Nd"(p)); }
static inline void outw(u16 p, u16 v) { __asm__ volatile ("outw %0,%1" :: "a"(v), "Nd"(p)); }
static inline void outl(u16 p, u32 v) { __asm__ volatile ("outl %0,%1" :: "a"(v), "Nd"(p)); }
static inline u8 inb(u16 p) { u8 v; __asm__ volatile ("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline u32 inl(u16 p) { u32 v; __asm__ volatile ("inl %1,%0" : "=a"(v) : "Nd"(p)); return v; }

#define COM1 0x3F8
static void serial_init(void) {
    outb(COM1 + 1, 0); outb(COM1 + 3, 0x80); outb(COM1, 1); outb(COM1 + 1, 0);   /* 115200 baud */
    outb(COM1 + 3, 0x03); outb(COM1 + 2, 0xC7); outb(COM1 + 4, 0x03);            /* 8N1, FIFOs, DTR and RTS */
}
/* Every serial byte also goes into boot_log until it is full: the desktop's Console shows it. Interrupts are off around the
   append, so a line printed from an IRQ cannot interleave with the length kmain is bumping. */
char boot_log[BOOT_LOG_SIZE];
u32 boot_log_len;
static void log_putc(char c) {
    u64 f;
    __asm__ volatile ("pushfq\n popq %0\n cli" : "=r"(f) :: "memory");
    if (boot_log_len < sizeof boot_log) boot_log[boot_log_len++] = c;
    __asm__ volatile ("pushq %0\n popfq" :: "r"(f) : "memory", "cc");
}
static void serial_putc(char c) { for (int i = 0; i < 100000 && !(inb(COM1 + 5) & 0x20); i++) { } outb(COM1, (u8)c); log_putc(c); }

/* the screen: a text cursor over a 32-bit framebuffer, 8x16 cells drawn at twice their size */
static u8 glyphs[256 * 16];
volatile u32 *fb; u32 fb_w, fb_h, fb_pitch; static int cx, cy;   /* fb_pitch: pixels from one row to the next, fb_w or more */
int fb_swap;   /* desk.h's fb_rgb */
#define BLUE 0x003B6EA5u
#define INK  0x00FFFFFFu
static void fb_putc(char c) {
    if (!fb) return;
    if (c == '\n') { cx = 0; cy++; return; }
    const u8 *g = glyphs + (u8)c * 16;
    for (int r = 0; r < 16; r++) for (int b = 0; b < 8; b++) if (g[r] & (0x80 >> b))
        for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++)
            fb[(u32)(24 + cy * 34 + r * 2 + dy) * fb_pitch + (u32)(24 + cx * 16 + b * 2 + dx)] = INK;
    cx++;
}
static void kputc(char c) { serial_putc(c); fb_putc(c); }
static void kputs(const char *s) { while (*s) kputc(*s++); }
static void khex(u64 v) { kputs("0x"); for (int i = 60; i >= 0; i -= 4) { if (i && !(v >> i)) continue; kputc("0123456789abcdef"[(v >> i) & 15]); } }
static void kdec(u64 v) { char t[21]; int k = 0; do t[k++] = (char)('0' + v % 10); while (v /= 10); while (k) kputc(t[--k]); }

/* serial only: the interrupt lines, printed from the handlers too */
void ser_puts(const char *s) { while (*s) serial_putc(*s++); }
static void ser_hex(u64 v, int digits) { ser_puts("0x"); for (int i = (digits - 1) * 4; i >= 0; i -= 4) serial_putc("0123456789abcdef"[(v >> i) & 15]); }
void ser_dec(u64 v) { char t[21]; int k = 0; do t[k++] = (char)('0' + v % 10); while (v /= 10); while (k) serial_putc(t[--k]); }

static void font_dump(void) {   /* plane 2 of VGA memory holds the text-mode font: read it, then put the registers back */
    u8 s2, s4, g4, g5, g6;
    outb(0x3C4, 2); s2 = inb(0x3C5); outb(0x3C4, 4); s4 = inb(0x3C5);
    outb(0x3CE, 4); g4 = inb(0x3CF); outb(0x3CE, 5); g5 = inb(0x3CF); outb(0x3CE, 6); g6 = inb(0x3CF);
    outb(0x3C4, 2); outb(0x3C5, 4); outb(0x3C4, 4); outb(0x3C5, 7);
    outb(0x3CE, 4); outb(0x3CF, 2); outb(0x3CE, 5); outb(0x3CF, 0); outb(0x3CE, 6); outb(0x3CF, 0);
    const volatile u8 *m = (const volatile u8 *)0xA0000;
    for (int ch = 0; ch < 256; ch++) for (int r = 0; r < 16; r++) glyphs[ch * 16 + r] = m[ch * 32 + r];
    outb(0x3C4, 2); outb(0x3C5, s2); outb(0x3C4, 4); outb(0x3C5, s4);
    outb(0x3CE, 4); outb(0x3CF, g4); outb(0x3CE, 5); outb(0x3CF, g5); outb(0x3CE, 6); outb(0x3CF, g6);
}
static u32 pci_read(u32 bus, u32 dev, u32 fn, u32 off) { outl(0xCF8, 0x80000000u | bus << 16 | dev << 11 | fn << 8 | (off & 0xFC)); return inl(0xCFC); }
static void vbe(u16 i, u16 v) { outw(0x1CE, i); outw(0x1CF, v); }
static int screen_init(void) {   /* 1 with fb set, 0 when there is no Bochs display on bus 0 */
    for (u32 d = 0; d < 32; d++) {
        if (pci_read(0, d, 0, 0) != 0x11111234u) continue;
        u64 bar = pci_read(0, d, 0, 0x10) & ~0xFu;
        if (!bar) return 0;
        fb_w = fb_pitch = 1024; fb_h = 768;
        vbe(4, 0); vbe(1, (u16)fb_w); vbe(2, (u16)fb_h); vbe(3, 32); vbe(4, 0x41);   /* disable, size, depth, enable with the linear framebuffer */
        fb = (volatile u32 *)bar;
        for (u32 i = 0; i < fb_w * fb_h; i++) fb[i] = BLUE;
        return 1;
    }
    return 0;
}

static u64 rdcr0(void) { u64 v; __asm__ volatile ("mov %%cr0,%0" : "=r"(v)); return v; }
static u64 rdcr4(void) { u64 v; __asm__ volatile ("mov %%cr4,%0" : "=r"(v)); return v; }
static u64 rdefer(void) { u32 lo, hi; __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xC0000080u)); return (u64)hi << 32 | lo; }

/* ---- slice 3: memory ---- */

/* The multiboot info struct (flags at 0, mmap_length at 44, mmap_addr at 48). A map entry is a u32 size that does not count
   itself, a u64 base, a u64 length and a u32 type, where 1 is usable RAM. The bytes are read one at a time because the map
   need not be aligned. */
extern char _bss_end[];   /* end of the image (linker.ld): code, data, page tables, stack and the bitmap below it */
static u32 rd32(u64 a) { u32 v = 0; for (int i = 3; i >= 0; i--) v = v << 8 | *(const u8 *)(a + i); return v; }
static u64 rd64(u64 a) { return (u64)rd32(a + 4) << 32 | rd32(a); }

/* 30.35.0: many PCs put the screen's memory above 4 GiB, past boot.S's identity map. It gets a window of its own at 4 GiB,
   the first address that map leaves free: 2 MiB pages in one directory, so at most 1 GiB. PML4 slot 0 is shared, so every
   core and every program's address space has it too, supervisor only. The address to draw at, or 0 when it does not fit. */
extern u64 pml4[512];   /* boot.S: the kernel's PML4, slot 0 only, supervisor only */
#define BIG_PAGE 0x200000ull
static u64 fb_pd[512] __attribute__((aligned(4096)));
static u64 fb_window(u64 addr, u64 len) {
    u64 off = addr & (BIG_PAGE - 1);
    if (addr >> 52 || len > (1ull << 30) - off) return 0;
    for (u64 i = 0; i * BIG_PAGE < off + len; i++) fb_pd[i] = (addr - off + i * BIG_PAGE) | 0x83;   /* present, writable, large */
    ((u64 *)(pml4[0] & ~0xFFFull))[4] = (u64)fb_pd | 3;
    __asm__ volatile ("movq %0, %%cr3" :: "r"((u64)pml4) : "memory");
    return (1ull << 32) + off;
}

/* the GOP framebuffer efi.c handed over (multiboot 1's framebuffer fields, flags bit 12): 32-bit 0x00RRGGBB or 0x00BBGGRR, its rows
   padded or not, through fb_window when it is not all under 4 GiB; anything else is refused and there is no screen */
static int gop_screen(u32 info) {
    if (!(rd32(info + MBI_FLAGS) & (1u << 12))) return 0;
    u64 addr = rd64(info + MBI_FB_ADDR);
    u32 pitch = rd32(info + MBI_FB_PITCH), w = rd32(info + MBI_FB_WIDTH), h = rd32(info + MBI_FB_HEIGHT);
    const u8 *f = (const u8 *)(u64)info;
    u8 red = f[MBI_FB_RED], blue = f[MBI_FB_RED + 4];
    if (f[MBI_FB_BPP] != 32 || f[MBI_FB_TYPE] != 1 || f[MBI_FB_RED + 2] != 8 || !((red == 16 && blue == 0) || (red == 0 && blue == 16))) return 0;   /* bpp, RGB, green 8, red and blue at 16 and 0 either way round */
    if (!w || !h || pitch % 4 || pitch / 4 < w) return 0;
    if (addr + (u64)pitch * h > (1ull << 32) && !(addr = fb_window(addr, (u64)pitch * h))) return 0;
    fb = (volatile u32 *)addr; fb_w = w; fb_h = h; fb_pitch = pitch / 4; fb_swap = red == 0;
    for (u32 i = 0; i < fb_pitch * fb_h; i++) fb[i] = fb_rgb(BLUE);
    return 1;
}

#define FRAME 4096ull
#define FRAMES (1u << 20)                 /* 4 GiB of frames: the most the identity map reaches */
static u8 frame_free[FRAMES / 8];         /* one bit per frame, 1 = free; zero at boot, so every frame starts in use */
static u64 frame_base;                    /* physical address of frame 0: the first 4 KiB above the image */
static u32 frame_count;
static u64 usable_bytes;

static void frame_mark(u32 i, int free) {
    if (free) frame_free[i >> 3] |= (u8)(1u << (i & 7));
    else      frame_free[i >> 3] &= (u8)~(1u << (i & 7));
}
static int frame_is_free(u32 i) { return frame_free[i >> 3] >> (i & 7) & 1; }

static void mem_init(u32 info) {
    if (!(rd32(info) & (1u << 6))) return;   /* flags bit 6: the memory map is there */
    frame_base = ((u64)_bss_end + FRAME - 1) & ~(FRAME - 1);
    frame_count = (u32)(((1ull << 32) - frame_base) / FRAME);
    u64 p = rd32(info + 48), end = p + rd32(info + 44);
    for (u64 e = p; e < end; ) {
        u32 size = rd32(e);
        u64 base = rd64(e + 4), span = rd64(e + 12);
        if (rd32(e + 20) == 1) {
            usable_bytes += span;
            u64 lo = base < frame_base ? frame_base : base;
            u64 hi = base + span > (1ull << 32) ? (1ull << 32) : base + span;
            lo = (lo + FRAME - 1) & ~(FRAME - 1);
            hi &= ~(FRAME - 1);
            for (u64 a = lo; a < hi; a += FRAME) frame_mark((u32)((a - frame_base) / FRAME), 1);
        }
        e += size + 4;
    }
}

/* the first run of n free frames, marked in use; the physical address, or 0 when there is no such run */
static u64 frame_alloc(u32 n) {
    for (u32 i = 0; i + n <= frame_count; i++) {
        u32 k = 0;
        while (k < n && frame_is_free(i + k)) k++;
        if (k == n) { for (u32 j = 0; j < n; j++) frame_mark(i + j, 0); return frame_base + (u64)i * FRAME; }
        i += k;   /* frame i + k is in use, so the next try starts after it */
    }
    return 0;
}
static void frame_release(u64 addr) { frame_mark((u32)((addr - frame_base) / FRAME), 1); }

/* kmalloc and kfree: bumped out of a 4 MiB arena of frames. A freed block goes on a list and is reused for the first request
   that fits. No splitting or merging, so it stays small. Each block has a 16-byte header that holds its size.
   heap_mark and heap_release (14.2.0) are the Pi's bump-heap pair, which arch/arm64/text.c rolls back after every glyph:
   while a mark is out, kmalloc only bumps, so a release that rewinds to the mark gets back everything taken since, and
   the freed blocks above the mark leave the list with it. */
#define HEAP_FRAMES 1024
typedef struct blk { u64 size; struct blk *next; } blk;
static u8 *heap_next, *heap_end;
static blk *heap_free;
static int heap_marks;   /* marks not yet released */

static int heap_init(void) {
    u64 a = frame_alloc(HEAP_FRAMES);
    if (!a) return 0;
    heap_next = (u8 *)a;
    heap_end = heap_next + HEAP_FRAMES * FRAME;
    return 1;
}
void *kmalloc(u32 size) {
    u64 n = ((u64)size + 15) & ~15ull;
    if (!n) n = 16;
    if (!heap_marks) for (blk **pp = &heap_free; *pp; pp = &(*pp)->next)
        if ((*pp)->size >= n) { blk *b = *pp; *pp = b->next; return b + 1; }
    if ((u64)(heap_end - heap_next) < sizeof(blk) + n) return 0;
    blk *b = (blk *)heap_next;
    heap_next += sizeof(blk) + n;
    b->size = n;
    return b + 1;
}
void kfree(void *p) {
    if (!p) return;
    blk *b = (blk *)p - 1;
    b->next = heap_free;
    heap_free = b;
}
unsigned long heap_mark(void) { heap_marks++; return (unsigned long)heap_next; }
void heap_release(unsigned long mark) {
    for (blk **pp = &heap_free; *pp; )
        if ((u64)*pp >= mark) *pp = (*pp)->next; else pp = &(*pp)->next;
    heap_next = (u8 *)mark;
    if (heap_marks) heap_marks--;
}

/* the self-test: one frame comes back from the bitmap; a block is written, freed, and the same block comes back */
static int mem_selftest(void) {
    u64 f = frame_alloc(1);
    if (!f) return 0;
    int ok = f >= frame_base && !(f & (FRAME - 1));
    frame_release(f);
    ok &= frame_alloc(1) == f;
    frame_release(f);
    volatile u8 *a = kmalloc(100), *b, *c;
    if (!a) return 0;
    for (int i = 0; i < 100; i++) a[i] = (u8)(i * 3 + 1);
    for (int i = 0; i < 100; i++) ok &= a[i] == (u8)(i * 3 + 1);
    kfree((void *)a);
    b = kmalloc(100);
    if (!b) return 0;
    ok &= b == a;
    for (int i = 0; i < 100; i++) b[i] = 0xA5;
    for (int i = 0; i < 100; i++) ok &= b[i] == 0xA5;
    c = kmalloc(5000);
    if (!c) return 0;
    c[4999] = 0x7E;
    ok &= c[4999] == 0x7E;
    kfree((void *)b); kfree((void *)c);
    unsigned long m = heap_mark();   /* 14.2.0: under a mark kmalloc bumps past the free blocks, and the release takes it all back */
    u8 *d = kmalloc(6000), *e = kmalloc(16);
    ok &= d && e > d;
    kfree(e);
    heap_release(m);
    for (blk *f = heap_free; f; f = f->next) ok &= (unsigned long)f < m;
    ok &= kmalloc(6000) == d;
    kfree(d);
    return ok;
}

/* ---- slice 2: interrupts ---- */

/* The stubs. Exceptions: the CPU pushes an error code for 8, 10 to 14, 17, 21, 29 and 30; the stub pushes a 0 for the
   others, then the vector, so exc_common always finds vector, error and RIP at the same offsets. IRQ stubs save the
   caller-saved registers around the C dispatcher and return with iretq. */
__asm__(
".pushsection .text\n"
".macro EXC_NOERR n\n"
"exc_stub_\\n:\n"
"    pushq $0\n"
"    pushq $\\n\n"
"    jmp exc_common\n"
".pushsection .rodata\n"
"    .quad exc_stub_\\n\n"
".popsection\n"
".endm\n"
".macro EXC_ERR n\n"
"exc_stub_\\n:\n"
"    pushq $\\n\n"
"    jmp exc_common\n"
".pushsection .rodata\n"
"    .quad exc_stub_\\n\n"
".popsection\n"
".endm\n"
".macro IRQ_STUB n\n"
"irq_stub_\\n:\n"
"    pushq %rdi\n"
"    movl $(32 + \\n), %edi\n"
"    jmp irq_common\n"
".pushsection .rodata\n"
"    .quad irq_stub_\\n\n"
".popsection\n"
".endm\n"
".pushsection .rodata\n"
".globl exc_table\n"
"exc_table:\n"
".popsection\n"
"EXC_NOERR 0\nEXC_NOERR 1\nEXC_NOERR 2\nEXC_NOERR 3\nEXC_NOERR 4\nEXC_NOERR 5\nEXC_NOERR 6\nEXC_NOERR 7\n"
"EXC_ERR 8\nEXC_NOERR 9\nEXC_ERR 10\nEXC_ERR 11\nEXC_ERR 12\nEXC_ERR 13\nEXC_ERR 14\nEXC_NOERR 15\n"
"EXC_NOERR 16\nEXC_ERR 17\nEXC_NOERR 18\nEXC_NOERR 19\nEXC_NOERR 20\nEXC_ERR 21\nEXC_NOERR 22\nEXC_NOERR 23\n"
"EXC_NOERR 24\nEXC_NOERR 25\nEXC_NOERR 26\nEXC_NOERR 27\nEXC_NOERR 28\nEXC_ERR 29\nEXC_ERR 30\nEXC_NOERR 31\n"
".pushsection .rodata\n"
".globl irq_table\n"
"irq_table:\n"
".popsection\n"
"IRQ_STUB 0\nIRQ_STUB 1\nIRQ_STUB 2\nIRQ_STUB 3\nIRQ_STUB 4\nIRQ_STUB 5\nIRQ_STUB 6\nIRQ_STUB 7\n"
"IRQ_STUB 8\nIRQ_STUB 9\nIRQ_STUB 10\nIRQ_STUB 11\nIRQ_STUB 12\nIRQ_STUB 13\nIRQ_STUB 14\nIRQ_STUB 15\n"
"exc_common:\n"
"    movq 0(%rsp), %rdi            /* vector */\n"
"    movq 8(%rsp), %rsi            /* error code, or 0 */\n"
"    movq 16(%rsp), %rdx           /* RIP the CPU saved */\n"
"    movq 24(%rsp), %rcx           /* CS the CPU saved: its low bits are the ring the fault came from (14.1.0) */\n"
"    andq $-16, %rsp\n"
"    call exc_halt\n"
"1:  hlt\n"
"    jmp 1b\n"
"irq_common:\n"
"    pushq %rax\n    pushq %rcx\n    pushq %rdx\n    pushq %rsi\n"
"    pushq %r8\n    pushq %r9\n    pushq %r10\n    pushq %r11\n"
"    pushq %rbp\n"
"    movq %rsp, %rbp\n"
"    andq $-16, %rsp\n"
"    call irq_dispatch             /* vector in edi */\n"
"    movq %rbp, %rsp\n"
"    popq %rbp\n"
"    popq %r11\n    popq %r10\n    popq %r9\n    popq %r8\n"
"    popq %rsi\n    popq %rdx\n    popq %rcx\n    popq %rax\n"
"    popq %rdi\n"
"    iretq\n"
".popsection\n");

typedef struct { u16 off_lo, sel; u8 ist, type; u16 off_mid; u32 off_hi, zero; } gate;   /* a 16-byte 64-bit gate */
typedef struct __attribute__((packed)) { u16 limit; u64 base; } desc_ptr;
static gate idt[256];
extern const u64 exc_table[32], irq_table[16];
static volatile u64 ticks;
u64 jt_ticks(void) { return ticks; }   /* smp.c */

static void idt_set(u32 v, u64 handler) {
    idt[v].off_lo = (u16)handler; idt[v].sel = 0x08; idt[v].ist = 0; idt[v].type = 0x8E;   /* present, ring 0, interrupt gate */
    idt[v].off_mid = (u16)(handler >> 16); idt[v].off_hi = (u32)(handler >> 32); idt[v].zero = 0;
}

void user_return(i64 code);   /* slice 4, below: back to the kernel code that ran the user program */
/* called from exc_common: say which exception, where, and stop. 14.1.0: a fault from ring 3 kills only the user program. */
void exc_halt(u64 vec, u64 err, u64 rip, u64 cs) {
    if ((cs & 3) == 3) {
        ser_puts("JT64 user fault "); ser_hex(vec, 2); ser_puts(" at ring 3 (CS "); ser_hex(cs, 2); ser_puts(", RIP "); ser_hex(rip, 16);
        if (vec == 14) { u64 cr2; __asm__ volatile ("mov %%cr2,%0" : "=r"(cr2)); ser_puts(", CR2 "); ser_hex(cr2, 16); }   /* the address it touched */
        ser_puts("), killed\n");
        user_return(-(i64)vec);
    }
    __asm__ volatile ("cli");
    ser_puts("JT64 exception "); ser_hex(vec, 2); ser_puts(" at RIP "); ser_hex(rip, 16);
    ser_puts(", error "); ser_hex(err, 8); ser_puts(", halted\n");
    for (;;) __asm__ volatile ("hlt");
}

static u8 pic_isr(void) { outb(0x20, 0x0B); return inb(0x20); }   /* OCW3: read the in-service register */
static u8 pic_isr_slave(void) { outb(0xA0, 0x0B); return inb(0xA0); }

static void mouse_tick(void);   /* the mouse section, below */
static void mouse_byte(u8 b);
static int text_mode;             /* `text` on the command line: the slice 1 to 3 screen, no desktop */
static volatile u8 keyq[64];      /* scancodes for the desktop, from IRQ1; the loop at the end of kmain takes them */
static volatile u32 keyq_head, keyq_tail;

/* called from irq_common with the vector in edi */
void irq_dispatch(u32 vec) {
    if (vec == 39 && !(pic_isr() & 0x80)) return;   /* a spurious IRQ7 gets no EOI */
    if (vec == 47 && !(pic_isr_slave() & 0x80)) { outb(0x20, 0x20); return; }   /* spurious IRQ15: the master only */
    if (vec == 32) { ticks++; mouse_tick(); }
    else if (vec == 33) {
        u8 sc = inb(0x60);
        ser_puts("JT64 key "); ser_hex(sc, 2); ser_puts("\n");
        if (!text_mode && keyq_head - keyq_tail < sizeof keyq) keyq[keyq_head++ % sizeof keyq] = sc;   /* full: the key is dropped */
    }
    else if (vec == 44) mouse_byte(inb(0x60));
    if (vec >= 40) outb(0xA0, 0x20);   /* IRQ8 to 15 also need an end of interrupt on the slave */
    outb(0x20, 0x20);   /* end of interrupt to the master PIC */
}

static void io_wait(void) { outb(0x80, 0); }
static void pic_init(void) {
    outb(0x20, 0x11); io_wait(); outb(0xA0, 0x11); io_wait();   /* ICW1: start the init sequence, ICW4 follows */
    outb(0x21, 0x20); io_wait(); outb(0xA1, 0x28); io_wait();   /* ICW2: IRQ0 to 7 at vector 32, IRQ8 to 15 at 40 */
    outb(0x21, 0x04); io_wait(); outb(0xA1, 0x02); io_wait();   /* ICW3: the slave hangs off IRQ2 */
    outb(0x21, 0x01); io_wait(); outb(0xA1, 0x01); io_wait();   /* ICW4: 8086 mode */
    outb(0x21, 0xF8); outb(0xA1, 0xFF);                         /* masks: IRQ0, IRQ1 and the cascade IRQ2 open; the slave's IRQ12 opens later */
}
static void pit_100hz(void) {
    outb(0x43, 0x36);                                  /* channel 0, low byte then high byte, square wave */
    outb(0x40, 11931 & 0xFF); outb(0x40, 11931 >> 8);  /* 1193182 Hz / 11931, about 100.01 Hz */
}

/* ---- slice 3: the PS/2 mouse on IRQ12 ---- */

#define CURSOR 8
static int mouse_x, mouse_y, mouse_dirty, mouse_n, mouse_ok;
static volatile int ptr_moved;    /* the desktop: the arrow needs drawing at mouse_x, mouse_y */
static u64 mouse_last;            /* tick of the last "JT64 mouse" line; starts far back so the first move prints at once */
static u8 mouse_pkt[3];
static u32 under[CURSOR * CURSOR];   /* the pixels the cursor covers, put back when it moves */

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int i8042_wait_in(void) { for (int i = 0; i < 100000; i++) if (!(inb(0x64) & 0x02)) return 1; return 0; }
static int i8042_wait_out(void) { for (int i = 0; i < 100000; i++) if (inb(0x64) & 0x01) return 1; return 0; }

/* the next byte from the mouse port (0xFA is the ACK); keyboard bytes that arrive first are dropped (status bit 5 marks mouse data) */
static int aux_ack(void) {
    for (int i = 0; i < 100000; i++) {
        u8 st = inb(0x64);
        if ((st & 0x21) == 0x21) return inb(0x60);
        if (st & 0x01) inb(0x60);
    }
    return -1;
}
static int aux_send(u8 b) {   /* 0xD4 routes the next byte to the mouse */
    if (!i8042_wait_in()) return -1;
    outb(0x64, 0xD4);
    if (!i8042_wait_in()) return -1;
    outb(0x60, b);
    return aux_ack();
}
static int mouse_init(void) {
    if (!i8042_wait_in()) return 0;
    outb(0x64, 0xAE);                       /* enable the keyboard port (15.0.0: UEFI firmware may leave it off) */
    if (!i8042_wait_in()) return 0;
    outb(0x64, 0xA8);                       /* enable the aux port */
    if (!i8042_wait_in()) return 0;
    outb(0x64, 0x20);                       /* read the controller config byte */
    if (!i8042_wait_out()) return 0;
    u8 cfg = inb(0x60) | 0x43;              /* IRQ1, IRQ12 and set 1 translation on: a BIOS leaves them so, UEFI firmware may not */
    cfg &= (u8)~0x30;                       /* both clocks on */
    if (!i8042_wait_in()) return 0;
    outb(0x64, 0x60);                       /* write the config byte back */
    if (!i8042_wait_in()) return 0;
    outb(0x60, cfg);
    if (aux_send(0xF6) != 0xFA) return 0;   /* set defaults */
    if (aux_send(0xF4) != 0xFA) return 0;   /* enable streaming */
    return 1;
}

/* the cursor: draw saves the pixels under the square and paints it; not draw puts the saved pixels back */
static void cursor_put(int x, int y, int draw) {
    for (int r = 0; r < CURSOR; r++) for (int c = 0; c < CURSOR; c++) {
        int px = x + c, py = y + r;
        if (px < 0 || py < 0 || px >= (int)fb_w || py >= (int)fb_h) continue;
        volatile u32 *p = &fb[(u32)py * fb_pitch + (u32)px];
        u32 *u = &under[r * CURSOR + c];
        if (draw) { *u = *p; *p = INK; } else *p = *u;
    }
}

/* a packet is three bytes; the first has bit 3 set, so a byte without it at the start means we are out of step */
static void mouse_byte(u8 b) {
    if (mouse_n == 0 && !(b & 0x08)) return;
    mouse_pkt[mouse_n++] = b;
    if (mouse_n < 3) return;
    mouse_n = 0;
    int dx = mouse_pkt[1] - ((mouse_pkt[0] & 0x10) ? 256 : 0);   /* bits 4 and 5: the sign of x and y */
    int dy = mouse_pkt[2] - ((mouse_pkt[0] & 0x20) ? 256 : 0);
    int nx = clampi(mouse_x + dx, 0, (int)fb_w - 1);
    int ny = clampi(mouse_y - dy, 0, (int)fb_h - 1);   /* the packet's y grows upward, the screen's downward */
    if (nx == mouse_x && ny == mouse_y) return;
    if (text_mode) cursor_put(mouse_x, mouse_y, 0);
    mouse_x = nx; mouse_y = ny;
    if (text_mode) cursor_put(mouse_x, mouse_y, 1);
    else ptr_moved = 1;   /* the desktop's arrow is drawn by the loop in kmain, not here */
    mouse_dirty = 1;
}

/* from the timer: one line at most every 10 ticks, and only when the pointer moved */
static void mouse_tick(void) {
    if (!mouse_dirty || ticks - mouse_last < 10) return;
    mouse_dirty = 0;
    mouse_last = ticks;
    ser_puts("JT64 mouse "); ser_dec((u64)mouse_x); ser_puts(" "); ser_dec((u64)mouse_y); ser_puts("\n");
}

/* with interrupts still off: turn the mouse on, put the cursor in the middle, then open IRQ12 on the slave */
static void mouse_start(int screen) {
    int ok = screen && mouse_init();
    pic_init();   /* the handshake's ACK bytes latched IRQ1 and IRQ12 while interrupts were off; ICW1 clears the latches */
    if (!ok) { ser_puts("JT64 mouse none\n"); return; }
    mouse_x = (int)(fb_w / 2); mouse_y = (int)(fb_h / 2);
    mouse_last = (u64)-10;
    mouse_ok = 1;
    if (text_mode) cursor_put(mouse_x, mouse_y, 1);
    outb(0xA1, inb(0xA1) & ~0x10);   /* unmask IRQ12 (the cascade IRQ2 is open from pic_init) */
    ser_puts("JT64 mouse ready\n");
}
static void idt_load(void) {
    for (u32 v = 0; v < 32; v++) idt_set(v, exc_table[v]);
    for (u32 v = 0; v < 16; v++) idt_set(32 + v, irq_table[v]);
    desc_ptr idtr = { (u16)(sizeof(idt) - 1), (u64)idt };
    __asm__ volatile ("lidt %0" :: "m"(idtr));
}

/* ---- slice 4a (14.1.0): ring 3 and the syscall instruction; slice 4b: an address space per program ----

   A GDT built here with user segments and a TSS: 0x08 kernel code, 0x10 kernel data, 0x18 user data, 0x20 user code
   (both DPL 3, so a user selector is 0x1B and 0x23), 0x28 the 64-bit TSS (16 bytes). STAR holds 0x08 for SYSCALL and
   0x10 for SYSRET, which loads SS = 0x10 + 8 and CS = 0x10 + 16, both | 3. The TSS's rsp0 is the stack the CPU switches to
   when an interrupt or a fault arrives from ring 3. SYSCALL itself does not switch stacks: syscall_entry saves the user's
   rsp and takes its own. FMASK clears IF, DF and TF on entry.

   4b: every program gets its own PML4. Its slot 0 is a copy of the kernel's: the same PDPT (shared by reference), the
   4 GiB identity map in 2 MiB pages, with U clear, so ring 3 cannot touch the kernel; the CPU ANDs the U bits of all four
   levels. Slot 1 (USER_VA, 512 GiB) holds the program's own 4 KiB pages, the same addresses in every program: code at
   USER_VA, data at USER_DATA, a stack at USER_STACK, each a fresh zeroed frame, with tables made for it, U at every level.
   enter_user loads the program's PML4 into CR3 before the iretq; user_return loads the kernel's back before anything else.
   A CR3 write flushes the TLB (no global pages: CR4.PGE is off), so no stale user mapping outlives its address space, and
   only then are the program's tables and frames freed. The kernel half stays mapped in every address space, so the
   interrupt, fault and syscall paths run on the kernel's stacks under whichever CR3 is loaded.

   The call numbers are the ones user/jtsys.h uses (30.40.0): 1 exit, 4 write; 2, which it leaves free, is report.

   Five programs: A writes a line (syscall 4), puts a marker in its data page, reads it back and reports it (syscall 2),
   then exits 42 (syscall 1). B, made before A runs and so alive at the same time, reads the same address and reports
   zero: its own page. C runs `cli` (#GP from ring 3), D reads the kernel image at 1 MiB (#PF from ring 3: mapped, but
   supervisor only); exc_halt kills each, seeing CS & 3 == 3. E sits so its syscall ends at 0x800000000000, the first
   non-canonical address: SYSRET to it would #GP in ring 0 on the user's stack on Intel, so syscall_entry kills the
   program instead. A sixth, hello.c, is C built with libjt and runs last.
   ponytail: one program at a time, no scheduler; a new kernel PML4 slot would not reach live copies. */
typedef struct __attribute__((packed)) { u32 r0; u64 rsp0, rsp1, rsp2, r1, ist[7], r2; u16 r3, iomap; } tss64;
static tss64 tss;
static u64 gdt64[7] __attribute__((aligned(16)));
static u8 tss_stack[16384] __attribute__((aligned(16)));
u8 syscall_stack[16384] __attribute__((aligned(16)));
u64 user_rsp_save, user_ctx_rsp;
extern const u8 user_prog_a[], user_prog_a_end[], user_prog_b[], user_prog_b_end[], user_prog_c[], user_prog_c_end[];
extern const u8 user_prog_d[], user_prog_d_end[], user_prog_e[], user_prog_e_end[];
extern const u8 user_hello[], user_hello_end[];   /* hello.bin (hello.c and libjt) */
i64 enter_user(u64 entry, u64 stack, u64 cr3);
void syscall_entry(void);
static u64 cur_as;   /* the PML4 of the program in ring 3, or 0 */
static void wrmsr(u32 m, u64 v) { __asm__ volatile ("wrmsr" :: "c"(m), "a"((u32)v), "d"((u32)(v >> 32))); }
static u64 rdmsr(u32 m) { u32 lo, hi; __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(m)); return (u64)hi << 32 | lo; }

#define STR_(x) #x
#define STR(x) STR_(x)
#define USER_VA    0x8000000000      /* PML4 slot 1: the code page, at the same address in every program */
#define USER_DATA  0x8000001000      /* the data page */
#define USER_STACK 0x8000002000      /* the stack page; the stack starts near its top */
#define USER_TOP   0x800000000000    /* the end of the lower canonical half: every user address is under it */
#define MARKER     0x4A5436344A543634
#define PTE_ADDR   0x000FFFFFFFFFF000ull

__asm__(
".pushsection .text\n"
".globl enter_user\n"
"enter_user:                       /* rdi = entry, rsi = user stack, rdx = the program's PML4 */\n"
"    pushq %rbx\n    pushq %rbp\n    pushq %r12\n    pushq %r13\n    pushq %r14\n    pushq %r15\n"
"    movq %rsp, user_ctx_rsp(%rip)\n"
"    movq %rdx, %cr3               /* its address space: the kernel slot is in it, so this code and stack stay mapped */\n"
"    pushq $0x1B                   /* SS: user data */\n"
"    pushq %rsi                    /* RSP */\n"
"    pushq $0x202                  /* RFLAGS: IF on, IOPL 0 */\n"
"    pushq $0x23                   /* CS: user code */\n"
"    pushq %rdi                    /* RIP */\n"
"    iretq\n"
".globl user_return\n"
"user_return:                      /* rdi = the code enter_user returns */\n"
"    movq user_ctx_rsp(%rip), %rsp\n"
"    leaq pml4(%rip), %rax\n"
"    movq %rax, %cr3               /* the kernel's own tables, and a TLB flush, before the program's frames are freed */\n"
"    movq %rdi, %rax\n"
"    popq %r15\n    popq %r14\n    popq %r13\n    popq %r12\n    popq %rbp\n    popq %rbx\n"
"    ret\n"
".globl syscall_entry\n"
"syscall_entry:                    /* rax = number, rdi rsi rdx = arguments, rcx = user RIP, r11 = user RFLAGS */\n"
"    movq %rsp, user_rsp_save(%rip)\n"
"    leaq syscall_stack+16384(%rip), %rsp\n"
"    pushq %rcx\n"
"    pushq %r11\n"
"    movq %rdx, %rcx\n    movq %rsi, %rdx\n    movq %rdi, %rsi\n    movq %rax, %rdi\n"
"    call syscall_dispatch\n"
"    popq %r11\n"
"    popq %rcx\n"
"    movq %rcx, %rdx               /* rdx is clobbered anyway (caller-saved in the dispatcher) */\n"
"    shrq $47, %rdx\n"
"    jnz sysret_bad                /* RIP at or above 0x800000000000: SYSRET would #GP in ring 0 with the user's rsp */\n"
"    movq user_rsp_save(%rip), %rsp\n"
"    sysretq\n"
"sysret_bad:                       /* still on the syscall stack, 16-byte aligned */\n"
"    movq %rcx, %rdi\n"
"    call sysret_refused           /* never returns */\n"
".popsection\n"
".pushsection .rodata\n"
".globl user_prog_a, user_prog_a_end, user_prog_b, user_prog_b_end, user_prog_c, user_prog_c_end\n"
".globl user_prog_d, user_prog_d_end, user_prog_e, user_prog_e_end\n"
"user_prog_a:                      /* copied into a code page; rip-relative, so it runs wherever it lands */\n"
"    leaq 1f(%rip), %rsi\n"
"    movl $(2f - 1f), %edx\n"
"    movl $1, %edi\n"
"    movl $4, %eax                 /* write(1, msg, len) */\n"
"    syscall\n"
"    movabsq $" STR(MARKER) ", %rax\n"
"    movabsq $" STR(USER_DATA) ", %rbx\n"
"    movq %rax, (%rbx)             /* the marker, in A's data page */\n"
"    movq (%rbx), %rdi\n"
"    movl $2, %eax                 /* report(what it reads back) */\n"
"    syscall\n"
"    movl $42, %edi\n"
"    movl $1, %eax                 /* exit(42) */\n"
"    syscall\n"
"3:  jmp 3b\n"
"1:  .ascii \"hello from ring 3\\n\"\n"
"2:\n"
"user_prog_a_end:\n"
"user_prog_b:                      /* the same address in its own address space */\n"
"    movabsq $" STR(USER_DATA) ", %rbx\n"
"    movq (%rbx), %rdi\n"
"    movl $2, %eax                 /* report(what B sees there) */\n"
"    syscall\n"
"    movl $7, %edi\n"
"    movl $1, %eax                 /* exit(7) */\n"
"    syscall\n"
"5:  jmp 5b\n"
"user_prog_b_end:\n"
"user_prog_c:\n"
"    cli                           /* privileged: #GP from ring 3 */\n"
"4:  jmp 4b\n"
"user_prog_c_end:\n"
"user_prog_d:\n"
"    movl $0x100000, %ebx\n"
"    movq (%rbx), %rax             /* the kernel image: mapped, but not user, so #PF from ring 3 */\n"
"6:  jmp 6b\n"
"user_prog_d_end:\n"
"user_prog_e:                      /* loaded so the syscall's last byte is 0x7fffffffffff */\n"
"    xorl %eax, %eax\n"
"    syscall\n"
"user_prog_e_end:\n"
".globl user_hello, user_hello_end\n"
"user_hello:\n"
"    .incbin \"hello.bin\"\n"
"user_hello_end:\n"
".popsection\n");

/* one zeroed frame (through the identity map), or 0 */
static u64 zframe(void) {
    u64 f = frame_alloc(1);
    if (f) for (u64 i = 0; i < FRAME / 8; i++) ((volatile u64 *)f)[i] = 0;
    return f;
}
static u32 frames_free(void) { u32 n = 0; for (u32 i = 0; i < frame_count; i++) n += (u32)frame_is_free(i); return n; }

/* map one 4 KiB user page into the address space `top`. The PDPT, PD and PT under its slot are made on demand, each
   entry present, writable and user. A slot the kernel uses is refused, so no user entry lands in a shared table. */
static int map_page(u64 top, u64 va, u64 frame) {
    if (va >= USER_TOP || pml4[va >> 39 & 511]) return 0;
    u64 *t = (u64 *)top;
    for (int shift = 39; shift > 12; shift -= 9) {
        u64 *e = &t[va >> shift & 511];
        if (!(*e & 1)) { u64 n = zframe(); if (!n) return 0; *e = n | 7; }
        t = (u64 *)(*e & PTE_ADDR);
    }
    t[va >> 12 & 511] = frame | 7;   /* the leaf: present, writable, user */
    return 1;
}

/* a PDPT (level 3), PD (2) or PT (1) of a user slot: free what it maps, then the table */
static void free_table(u64 table, int level) {
    const u64 *t = (const u64 *)table;
    for (int i = 0; i < 512; i++) if (t[i] & 1) {
        if (level > 1) free_table(t[i] & PTE_ADDR, level - 1);
        else frame_release(t[i] & PTE_ADDR);
    }
    frame_release(table);
}
/* only with another PML4 in CR3: the user slots' tables and frames, then the PML4; the kernel's slots are not its own */
static void as_destroy(u64 top) {
    const u64 *t = (const u64 *)top;
    for (int k = 0; k < 512; k++) if ((t[k] & 1) && !pml4[k]) free_table(t[k] & PTE_ADDR, 3);
    frame_release(top);
}

/* a new address space: the kernel's PML4 slots copied (by reference), then three zeroed pages of its own, code at the
   page of `entry` (the program copied in at entry's offset), data at USER_DATA, stack at USER_STACK. Its PML4 (the CR3
   value), or 0 when frames run out. */
static u64 as_create(const u8 *prog, u64 len, u64 entry) {
    u64 top = zframe();
    if (!top) return 0;
    for (int k = 0; k < 512; k++) ((u64 *)top)[k] = pml4[k];
    u64 off = entry & (FRAME - 1), va[3] = { entry - off, USER_DATA, USER_STACK }, f[3];
    f[0] = zframe();
    f[1] = zframe();                   /* the data page: this program's alone */
    f[2] = zframe();
    int ok = len <= FRAME - off;
    for (int i = 0; i < 3; i++) {
        if (ok && f[i] && map_page(top, va[i], f[i])) continue;
        ok = 0;
        if (f[i]) frame_release(f[i]);
    }
    if (!ok) { as_destroy(top); return 0; }
    for (u64 i = 0; i < len; i++) ((volatile u8 *)f[0])[off + i] = prog[i];
    return top;
}

/* is [va, va + len) all user memory in the address space `top`? Every page walked: each level present and U. */
static int user_range_ok(u64 top, u64 va, u64 len) {
    if (!top || va + len < va || va + len > USER_TOP) return 0;
    for (u64 p = va & ~(FRAME - 1); p < va + len; p += FRAME) {
        const u64 *t = (const u64 *)top;
        for (int shift = 39; shift >= 12; shift -= 9) {
            u64 e = t[p >> shift & 511];
            if ((e & 5) != 5) return 0;
            t = (const u64 *)(e & PTE_ADDR);
        }
    }
    return 1;
}

/* rax, rdi, rsi, rdx from syscall_entry, under the program's CR3. 4 write: the bytes, if every page of them is the
   program's, go to the serial port. 2 report: print a value the program read. 1 exit: never returns to ring 3.
   Anything else: -38 (ENOSYS). */
i64 syscall_dispatch(u64 num, u64 a1, u64 a2, u64 a3) {
    if (num == 4) {
        if (a3 > 256 || !user_range_ok(cur_as, a2, a3)) return -14;   /* EFAULT: not the user's memory */
        ser_puts("JT64 user: ");
        for (u64 i = 0; i < a3; i++) serial_putc(((const char *)a2)[i]);
        (void)a1; return (i64)a3;
    }
    if (num == 2) { ser_puts("JT64 user reads "); ser_hex(a1, 16); ser_puts("\n"); return 0; }
    if (num == 1) { ser_puts("JT64 user exit "); ser_dec(a1); ser_puts("\n"); user_return((i64)a1); }
    return -38;
}
/* from syscall_entry when the saved RIP is not a canonical user address: the program dies instead of the kernel */
void sysret_refused(u64 rip) {
    ser_puts("JT64 sysret refused: user RIP "); ser_hex(rip, 16); ser_puts(" is not canonical, killed\n");
    user_return(-13);
}

static void ring3_init(void) {
    gdt64[0] = 0;
    gdt64[1] = 0x00AF9A000000FFFFull;   /* 0x08 kernel code, 64-bit */
    gdt64[2] = 0x00CF92000000FFFFull;   /* 0x10 kernel data */
    gdt64[3] = 0x00CFF2000000FFFFull;   /* 0x18 user data, DPL 3 */
    gdt64[4] = 0x00AFFA000000FFFFull;   /* 0x20 user code, 64-bit, DPL 3 */
    u64 b = (u64)&tss, l = sizeof(tss) - 1;
    tss.rsp0 = (u64)(tss_stack + sizeof(tss_stack)); tss.iomap = sizeof(tss);
    gdt64[5] = (l & 0xFFFF) | (b & 0xFFFFFF) << 16 | 0x89ull << 40 | (l >> 16 & 0xF) << 48 | (b >> 24 & 0xFF) << 56;   /* available 64-bit TSS */
    gdt64[6] = b >> 32;
    desc_ptr g = { (u16)(sizeof(gdt64) - 1), (u64)gdt64 };
    __asm__ volatile ("lgdt %0" :: "m"(g));   /* 0x08 and 0x10 are the same as boot.S's, so CS and the data registers stay valid */
    __asm__ volatile ("ltr %w0" :: "r"(0x28));
    wrmsr(0xC0000080u, rdmsr(0xC0000080u) | 1);              /* EFER.SCE */
    wrmsr(0xC0000081u, 0x10ull << 48 | 0x08ull << 32);       /* STAR */
    wrmsr(0xC0000082u, (u64)syscall_entry);                  /* LSTAR */
    wrmsr(0xC0000084u, 0x200 | 0x400 | 0x100);               /* FMASK: IF, DF, TF */
}

/* run one program in its address space, then free that space; enter_user returns its exit code, or minus the vector */
static i64 run(const char *name, u64 as, u64 entry) {
    if (!as) { ser_puts("JT64 address space FAIL: no frames\n"); for (;;) __asm__ volatile ("hlt"); }
    ser_puts("JT64 program "); ser_puts(name); ser_puts(" in address space "); ser_hex(as, 8); ser_puts("\n");
    cur_as = as;
    i64 r = enter_user(entry, USER_STACK + FRAME - 16, as);
    __asm__ volatile ("sti");
    cur_as = 0;
    as_destroy(as);
    if (r >= 0) { ser_puts("JT64 back in ring 0, exit "); ser_dec((u64)r); }
    else { ser_puts("JT64 back in ring 0 after the fault, code -"); ser_dec((u64)-r); }
    ser_puts("\n");
    return r;
}

/* is w a word of the multiboot command line? (flags bit 2: the line's address at offset 16; QEMU puts the kernel's own path
   first, then -append's words) */
static int cmdline_has(u32 info, const char *w) {
    if (!(rd32(info) & (1u << 2))) return 0;
    for (const char *s = (const char *)(u64)rd32(info + 16); *s; ) {
        while (*s == ' ') s++;
        const char *a = s, *b = w;
        while (*a && *a != ' ' && *a == *b) { a++; b++; }
        if (!*b && (!*a || *a == ' ')) return 1;
        while (*s && *s != ' ') s++;
    }
    return 0;
}

/* SSE for arch/arm64/text.c and drivers/ttf.c, the two files built with floating point (the Makefile's FPFLAGS): CR0.EM off
   and MP on, CR4.OSFXSR and OSXMMEXCPT on. Everything else is built integer only, so no interrupt handler touches an XMM
   register and none needs saving. */
static void sse_on(void) {
    u64 cr0 = rdcr0(), cr4 = rdcr4();
    cr0 = (cr0 & ~(1ull << 2)) | 1ull << 1;
    cr4 |= 1ull << 9 | 1ull << 10;
    __asm__ volatile ("mov %0,%%cr0\n mov %1,%%cr4" :: "r"(cr0), "r"(cr4));
}

/* The desktop: painted once, then the loop draws what the interrupts recorded, keys first. The check and the hlt run with
   interrupts off until sti, whose one-instruction shadow means no IRQ lands between them and sleeps through a key or a move. */
static void desk_loop(void) {
    sse_on();
    desk_paint(mouse_x, mouse_y, mouse_ok);
    for (;;) {
        __asm__ volatile ("cli" ::: "memory");
        if (keyq_head != keyq_tail) {
            u8 sc = keyq[keyq_tail++ % sizeof keyq];
            __asm__ volatile ("sti" ::: "memory");
            desk_scancode(sc);
            continue;
        }
        if (ptr_moved && mouse_ok) {
            int x = mouse_x, y = mouse_y;
            ptr_moved = 0;
            __asm__ volatile ("sti" ::: "memory");
            desk_pointer(x, y);
            continue;
        }
        __asm__ volatile ("sti\n hlt" ::: "memory");
    }
}

/* 15.0.0, the UEFI path: the firmware's local APIC timer and any IOAPIC pin it routed would arrive on vectors this IDT has no
   gate for. The timer and the error and counter lines are masked, LINT0 is the 8259's ExtINT line and LINT1 NMI (virtual
   wire, what a BIOS leaves), spurious interrupts land on vector 39, which takes them as a spurious IRQ7, and every IOAPIC
   pin is masked. */
static void apic_quiet(void) {
    u64 abase = rdmsr(0x1B), base = abase & 0xFFFFFF000ull;
    if (abase & (1u << 10)) {   /* x2APIC mode: the same registers as MSRs 0x800 + offset / 16 */
        wrmsr(0x832, 0x10000); wrmsr(0x838, 0); wrmsr(0x834, 0x10000); wrmsr(0x837, 0x10000);
        wrmsr(0x835, 0x700); wrmsr(0x836, 0x400); wrmsr(0x80F, 0x100 | 39);
    } else if (base && base < (1ull << 32)) {
        volatile u32 *l = (volatile u32 *)base;
        l[0x320 / 4] = 0x10000; l[0x380 / 4] = 0;            /* timer masked, its count stopped */
        l[0x340 / 4] = 0x10000; l[0x370 / 4] = 0x10000;      /* performance counter and error masked */
        l[0x350 / 4] = 0x700; l[0x360 / 4] = 0x400;          /* LINT0 ExtINT, LINT1 NMI */
        l[0xF0 / 4] = 0x100 | 39;                            /* enabled, spurious vector 39 */
    }
    volatile u32 *io = (volatile u32 *)0xFEC00000ull;        /* the PC's IOAPIC */
    io[0] = 1;
    u32 ver = io[4];
    if (ver == 0xFFFFFFFFu) return;
    for (u32 i = 0; i <= (ver >> 16 & 0xFF); i++) { io[0] = 0x10 + 2 * i; io[4] = io[4] | 0x10000; }
    ser_puts("JT64 apic quiet\n");
}

void kmain(u32 magic, u32 info) {
    serial_init();
    int efi = magic == EFI_MAGIC;
    if (efi) ser_puts("\n");   /* the firmware's console may have left a line open */
    text_mode = cmdline_has(info, "text");
    if (!efi) font_dump();      /* UEFI ran no VGA BIOS: no font in plane 2, so the M0 lines go to the serial port only */
    int screen = efi ? gop_screen(info) : screen_init();
    kputs("JT64 M0 Joshua Tree, x86-64\n");
    kputs(efi ? "JT64 uefi ok\n" : magic == 0x2BADB002u ? "JT64 multiboot ok\n" : "JT64 multiboot FAIL\n");
    u64 cr0 = rdcr0(), cr4 = rdcr4(), efer = rdefer();
    int lm = (cr0 >> 31 & 1) && (cr4 >> 5 & 1) && (efer >> 8 & 1) && (efer >> 10 & 1);   /* PG, PAE, LME and LMA: the CPU says it is in long mode */
    kputs(lm ? "JT64 long mode ok, EFER " : "JT64 long mode FAIL, EFER "); khex(efer); kputs("\n");
    volatile u64 a = 0x100000000ull, b = 3;   /* volatile: done at run time, in 64-bit registers */
    u64 prod = a * b + 7;
    kputs(prod == 0x300000007ull && sizeof(void *) == 8 ? "JT64 64-bit math ok " : "JT64 64-bit math FAIL "); khex(prod); kputs("\n");
    volatile u64 *hi = (volatile u64 *)0x80000000ull;   /* 2 GiB: mapped by the third page directory, RAM or not */
    /* 26.20.1: the first page above the image, where frame 0 will start. It was a fixed 4 MiB, which capped the image
       there; main ended 1,324 bytes short and a 1 KB change failed to link on CI's clang. */
    volatile u64 *lo = (volatile u64 *)(((u64)_bss_end + 4095) & ~4095ull);
    *lo = 0x4A5436344A543634ull;
    kputs(*lo == 0x4A5436344A543634ull ? "JT64 paging ok, 4 GiB mapped in " : "JT64 paging FAIL in "); kdec(2048); kputs(" pages of 2 MiB\n");
    (void)hi;
    if (screen) { kputs("JT64 screen ok "); kdec(fb_w); kputs("x"); kdec(fb_h); kputs(" at "); khex((u64)fb); kputs("\n"); }
    else kputs("JT64 screen none\n");
    kputs("JT64 M0 done\n");

    mem_init(info);
    ser_puts("JT64 memory "); ser_dec(usable_bytes >> 20); ser_puts(" MB\n");
    ser_puts(heap_init() && mem_selftest() ? "JT64 heap ok\n" : "JT64 heap FAIL\n");

    idt_load();
    ser_puts("JT64 idt ok\n");
    if (efi) apic_quiet();
    pic_init();
    pit_100hz();
    mouse_start(screen);
    __asm__ volatile ("sti");
    while (ticks < 20) __asm__ volatile ("hlt");
    u64 t = ticks;
    ser_puts("JT64 timer 100 Hz, "); ser_dec(t); ser_puts(" ticks\n");
    { void smp_start(int efi, u64 rsdp); smp_start(efi, efi ? rd64(info + MBI_RSDP) : 0); }   /* 15.9.1: the other cores up and parked (smp.c) */

    ring3_init();
    u32 free0 = frames_free();
    ser_puts("JT64 ring 3 ready, programs at "); ser_hex(USER_VA, 16); ser_puts(", "); ser_dec(free0); ser_puts(" frames free\n");
    u64 as_a = as_create(user_prog_a, (u64)(user_prog_a_end - user_prog_a), USER_VA);
    u64 as_b = as_create(user_prog_b, (u64)(user_prog_b_end - user_prog_b), USER_VA);   /* alive while A runs */
    run("A", as_a, USER_VA);
    run("B", as_b, USER_VA);
    run("C", as_create(user_prog_c, (u64)(user_prog_c_end - user_prog_c), USER_VA), USER_VA);
    run("D", as_create(user_prog_d, (u64)(user_prog_d_end - user_prog_d), USER_VA), USER_VA);
    u64 e_len = (u64)(user_prog_e_end - user_prog_e);
    run("E", as_create(user_prog_e, e_len, USER_TOP - e_len), USER_TOP - e_len);
    ser_puts("JT64 frames free "); ser_dec(frames_free()); ser_puts(" of "); ser_dec(free0); ser_puts(" after five address spaces\n");
    run("hello", as_create(user_hello, (u64)(user_hello_end - user_hello), USER_VA), USER_VA);
    u64 t2 = ticks;
    while (ticks < t2 + 5) __asm__ volatile ("hlt");
    ser_puts("JT64 timer still ticking\n");
    if (screen && !text_mode) desk_loop();
    for (;;) __asm__ volatile ("hlt");
}

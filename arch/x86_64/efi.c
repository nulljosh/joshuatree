/* arch/x86_64/efi.c: BOOTX64.EFI, the UEFI way into the 64-bit kernel (15.0.0).

   A PE32+ EFI application (clang -target x86_64-unknown-windows, lld-link /subsystem:efi_application) that carries
   kernel64.bin, the same flat image QEMU's -kernel loads by multiboot. The firmware (OVMF in QEMU, a PC's own later)
   finds it at \EFI\BOOT\BOOTX64.EFI and calls efi_main in long mode with its own page tables. Then, in order:
   1. the kernel's multiboot header says where the image goes (1 MiB) and where its bss ends; those pages are taken with
      AllocatePages at that address as loader code (OVMF makes loader data no-execute), the image is copied in and the
      bss zeroed;
   2. GOP: 1024x768 at 32 bits is picked when the firmware offers it (the desktop's own size), otherwise the current mode
      if it is 32-bit too; its rows may be padded, as many PCs' are (30.32.0); its framebuffer may sit above 4 GiB, where main.c's fb_window maps it (30.35.0);
      red and blue may be the other way round (30.38.0);
   3. the memory map is read and ExitBootServices called with its key (once more if the key went stale);
   4. the map becomes a multiboot 1 memory map in an info block under 4 GiB (handoff.h), with the framebuffer
      and the ACPI RSDP (15.12.1, so smp.c finds every core), and the loader jumps to the image's efi_entry with EFI_MAGIC. It never comes back.
   Every refusal says why on the firmware's console and returns to the firmware. The UEFI types below are the few fields
   this file touches, in the specification's order; everything is the Microsoft x64 calling convention, the target's own. */
#include "handoff.h"
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;
typedef u64 status;
#define EFI_SUCCESS 0
#define EFI_BUFFER_TOO_SMALL (0x8000000000000000ull | 5)

typedef struct { u32 a; u16 b, c; u8 d[8]; } guid;
typedef struct { u64 sig; u32 rev, size, crc, reserved; } table_header;
typedef struct text_out { void *reset; status (*output)(struct text_out *, u16 *); } text_out;
typedef struct {
    table_header hdr;
    void *raise_tpl, *restore_tpl;
    status (*allocate_pages)(u32 type, u32 memtype, u64 pages, u64 *addr);
    void *free_pages;
    status (*get_memory_map)(u64 *size, void *map, u64 *key, u64 *desc_size, u32 *desc_version);
    void *allocate_pool, *free_pool;
    void *create_event, *set_timer, *wait_for_event, *signal_event, *close_event, *check_event;
    void *install_protocol, *reinstall_protocol, *uninstall_protocol, *handle_protocol, *reserved, *register_notify;
    void *locate_handle, *locate_device_path, *install_config_table;
    void *load_image, *start_image, *exit, *unload_image;
    status (*exit_boot_services)(void *image, u64 key);
    void *next_count, *stall, *set_watchdog, *connect, *disconnect, *open_protocol, *close_protocol, *open_info;
    void *protocols_per_handle, *locate_handle_buffer;
    status (*locate_protocol)(guid *g, void *registration, void **iface);
} boot_services;
typedef struct {
    table_header hdr;
    u16 *vendor; u32 vendor_rev;
    void *con_in_handle, *con_in, *con_out_handle;
    text_out *con_out;
    void *err_handle, *err, *runtime;
    boot_services *boot;
    u64 tables;
    struct { guid id; u64 table; } *config;   /* ACPI's RSDP is one of these */
} system_table;
typedef struct { u32 version, width, height, format; u32 masks[4]; u32 pixels_per_line; } gop_info;   /* format 0: red in the low byte, 1: blue in it; 8 bits each */
typedef struct { u32 max_mode, mode; gop_info *info; u64 info_size; u64 fb_base, fb_size; } gop_mode;
typedef struct gop {
    status (*query_mode)(struct gop *, u32 mode, u64 *size, gop_info **info);
    status (*set_mode)(struct gop *, u32 mode);
    void *blt;
    gop_mode *mode;
} gop_proto;
typedef struct { u32 type, pad; u64 phys, virt, pages, attr; } mem_desc;   /* walked by desc_size, which may be larger */

/* kernel64.bin, built first by the Makefile, carried in this image's read-only data */
__asm__(".section .rdata,\"dr\"\n.balign 16\n.globl kernel_image\nkernel_image:\n.incbin \"kernel64.bin\"\n"
        ".globl kernel_image_end\nkernel_image_end:\n.text\n");
extern const u8 kernel_image[], kernel_image_end[];

/* the compiler may call these for a struct copy or a cleared array; -fno-builtin keeps the loops loops */
void *memset(void *d, int c, u64 n) { u8 *p = d; while (n--) *p++ = (u8)c; return d; }
void *memcpy(void *d, const void *s, u64 n) { u8 *p = d; const u8 *q = s; while (n--) *p++ = *q++; return d; }

/* One line at a time, built here, then written whole to the firmware's console (its screen, and on OVMF the serial port
   too) and straight to COM1, so the line reaches a serial log whether or not the firmware mirrors its console there. */
static text_out *con;
static char line[160];
static unsigned line_n;
static void put(const char *s) { while (*s && line_n + 1 < sizeof line) line[line_n++] = *s++; }
static void put_hex(u64 v) {
    char t[19] = "0x"; int k = 2;
    for (int i = 60; i >= 0; i -= 4) if (v >> i || i == 0 || k > 2) t[k++] = "0123456789abcdef"[v >> i & 15];
    t[k] = 0; put(t);
}
static void put_dec(u64 v) { char t[21]; int k = 20; t[k] = 0; do t[--k] = (char)('0' + v % 10); while (v /= 10); put(t + k); }
static void com1(u8 c) {
    for (int i = 0; i < 100000; i++) { u8 st; __asm__ volatile ("inb %1,%0" : "=a"(st) : "Nd"((u16)0x3FD)); if (st & 0x20) break; }
    __asm__ volatile ("outb %0,%1" :: "a"(c), "Nd"((u16)0x3F8));
}
static void say(void) {   /* the line, then CR LF */
    u16 b[sizeof line + 3];
    unsigned k = 0;
    for (unsigned i = 0; i < line_n; i++) { b[k++] = (u8)line[i]; com1((u8)line[i]); }
    b[k++] = '\r'; b[k++] = '\n'; b[k] = 0;
    com1('\r'); com1('\n');
    con->output(con, b);
    line_n = 0;
}
static status refuse(const char *why) { put("JT64 efi FAIL: "); put(why); say(); return 1; }

static u32 mb_type(u32 t) {   /* a UEFI memory type as the kernel's map sees it once boot services are gone */
    if (t == 3 || t == 4 || t == 7) return 1;   /* boot services code and data, conventional: free RAM */
    if (t == 9) return 3;                       /* ACPI reclaim */
    if (t == 10) return 4;                      /* ACPI NVS */
    return 2;                                   /* the rest, this loader's own pages (the kernel, the info block) among them */
}

static int same_guid(const guid *a, const guid *b) { const u8 *p = (const u8 *)a, *q = (const u8 *)b; for (unsigned i = 0; i < sizeof *a; i++) if (p[i] != q[i]) return 0; return 1; }
static u64 find_rsdp(const system_table *st) {   /* ACPI 2.0's entry, or 1.0's; under 4 GiB, where the kernel's map reaches */
    static const guid acpi[2] = { { 0x8868e871, 0xe4f1, 0x11d3, { 0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81 } },
                                  { 0xeb9d2d30, 0x2d88, 0x11d3, { 0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d } } };
    for (int v = 0; v < 2; v++) for (u64 i = 0; i < st->tables; i++)
        if (same_guid(&st->config[i].id, &acpi[v]) && st->config[i].table < 0xFFFFF000ull) return st->config[i].table;
    return 0;
}

status efi_main(void *image, system_table *st) {
    con = st->con_out;
    boot_services *bs = st->boot;
    put("JT64 efi: Joshua Tree's UEFI loader"); say();

    /* 1. the image: its multiboot header (boot.S) gives the load address, the end of the file's bytes and of the bss */
    const u32 *h = (const u32 *)kernel_image;
    u64 len = (u64)(kernel_image_end - kernel_image);
    if (len < 64 || h[0] != 0x1BADB002u || !(h[1] & (1u << 16)) || h[3] != h[4] || h[4] != 0x100000u) return refuse("kernel64.bin has no multiboot header at 1 MiB");
    u64 base = h[4], load_end = h[5], bss_end = h[6];
    if (load_end - base != len || bss_end < load_end) return refuse("the header's sizes do not match kernel64.bin");
    if (kernel_image[EFI_ENTRY_OFFSET] != 0xE9) return refuse("no efi_entry jump at offset 32");
    u64 at = base;
    if (bs->allocate_pages(2, 1, (bss_end - base + 4095) / 4096, &at) != EFI_SUCCESS || at != base) return refuse("the pages at 1 MiB are taken");   /* LoaderCode: the firmware may make data pages no-execute */
    u8 *dst = (u8 *)base;
    for (u64 i = 0; i < len; i++) dst[i] = kernel_image[i];
    for (u64 i = len; i < bss_end - base; i++) dst[i] = 0;

    /* 2. GOP */
    static guid gop_guid = { 0x9042a9de, 0x23dc, 0x4a38, { 0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a } };
    gop_proto *gop = 0;
    if (bs->locate_protocol(&gop_guid, 0, (void **)&gop) != EFI_SUCCESS || !gop) return refuse("no graphics output protocol");
    for (u32 m = 0; m < gop->mode->max_mode; m++) {
        gop_info *in = 0; u64 sz = 0;
        if (gop->query_mode(gop, m, &sz, &in) != EFI_SUCCESS || !in) continue;
        if (in->width == 1024 && in->height == 768 && in->format <= 1 && in->pixels_per_line >= 1024) {
            if (m != gop->mode->mode) gop->set_mode(gop, m);
            break;
        }
    }
    gop_info *gi = gop->mode->info;
    u64 fbase = gop->mode->fb_base;
    if (gi->format > 1 || gi->pixels_per_line < gi->width) return refuse("the screen is not 32-bit RGB or BGR");
    put("JT64 efi: GOP "); put_dec(gi->width); put("x"); put_dec(gi->height); put(" at "); put_hex(fbase); say();

    /* 3. the info block and room for the map, both taken before the map is read: nothing is allocated after it */
    u64 info = 0xFFFFFFFFull;
    if (bs->allocate_pages(1, 2, 8, &info) != EFI_SUCCESS) return refuse("no pages under 4 GiB for the info block");
    u8 *ib = (u8 *)info;
    for (u64 i = 0; i < 8 * 4096; i++) ib[i] = 0;
    u64 rsdp = find_rsdp(st), tramp = 0;
    u64 msize = 0, key = 0, dsize = 0; u32 dver = 0;
    bs->get_memory_map(&msize, 0, &key, &dsize, &dver);
    if (!dsize) return refuse("GetMemoryMap gave no descriptor size");
    u64 cap = msize + 16 * dsize, mbuf = 0;
    if (bs->allocate_pages(0, 2, (cap + 4095) / 4096, &mbuf) != EFI_SUCCESS) return refuse("no pages for the memory map");
    put("JT64 efi: kernel at "); put_hex(base); put(", jumping"); say();
    status r = 1;
    for (int tries = 0; tries < 2 && r != EFI_SUCCESS; tries++) {   /* a stale key: read the map again, nothing allocated between */
        msize = cap;
        if (bs->get_memory_map(&msize, (void *)mbuf, &key, &dsize, &dver) != EFI_SUCCESS) return refuse("GetMemoryMap failed");
        r = bs->exit_boot_services(image, key);
    }
    if (r != EFI_SUCCESS) return refuse("ExitBootServices refused the map twice");
    __asm__ volatile ("cli");

    /* 4. the map in multiboot 1's form after the 128-byte header: size 20, base, length, type; neighbours of one type merged */
    u8 *mm = ib + 128, *out = mm;
    u64 room = 8 * 4096 - 128;
    for (u64 o = 0; o + dsize <= msize; o += dsize) {
        const mem_desc *d = (const mem_desc *)(mbuf + o);
        u64 lo = d->phys, n = d->pages * 4096;
        u32 t = mb_type(d->type);
        if (t == 1 && lo <= SMP_TRAMP && lo + n >= SMP_TRAMP + 4096) tramp = 1;
        if (out > mm) {
            u8 *prev = out - 24;
            u64 pb = *(u64 *)(prev + 4), pl = *(u64 *)(prev + 12);
            if (*(u32 *)(prev + 20) == t && pb + pl == lo) { *(u64 *)(prev + 12) = pl + n; continue; }
        }
        if ((u64)(out - mm) + 24 > room) break;
        *(u32 *)out = 20; *(u64 *)(out + 4) = lo; *(u64 *)(out + 12) = n; *(u32 *)(out + 20) = t;
        out += 24;
    }
    *(u32 *)(ib + MBI_FLAGS) = 1u << 6 | 1u << 12;
    *(u32 *)(ib + MBI_MMAP_LENGTH) = (u32)(out - mm);
    *(u32 *)(ib + MBI_MMAP_ADDR) = (u32)(u64)mm;
    *(u64 *)(ib + MBI_RSDP) = tramp ? rsdp : 0;
    *(u64 *)(ib + MBI_FB_ADDR) = fbase;
    *(u32 *)(ib + MBI_FB_PITCH) = gi->pixels_per_line * 4;
    *(u32 *)(ib + MBI_FB_WIDTH) = gi->width;
    *(u32 *)(ib + MBI_FB_HEIGHT) = gi->height;
    ib[MBI_FB_BPP] = 32; ib[MBI_FB_TYPE] = 1;
    ib[MBI_FB_RED] = gi->format ? 16 : 0; ib[MBI_FB_RED + 1] = 8; ib[MBI_FB_RED + 2] = 8; ib[MBI_FB_RED + 3] = 8; ib[MBI_FB_RED + 4] = gi->format ? 0 : 16; ib[MBI_FB_RED + 5] = 8;

    /* into the kernel: the System V registers its entry reads, never to return */
    __asm__ volatile ("movq %0, %%rdi\n movq %1, %%rsi\n jmp *%2" :: "r"((u64)EFI_MAGIC), "r"(info), "r"(base + EFI_ENTRY_OFFSET) : "rdi", "rsi", "memory");
    __builtin_unreachable();
}

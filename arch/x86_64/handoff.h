/* arch/x86_64/handoff.h (15.0.0): what efi.c hands the kernel. efi.c and main.c both include it.

   efi.c jumps to the kernel image's EFI_ENTRY_OFFSET (boot.S's efi_entry, right after the 32-byte multiboot header) with
   EFI_MAGIC in edi and, in esi, an info block under 4 GiB in multiboot 1's layout, so kmain reads the memory map the
   same way on both paths. The offsets below are multiboot 1's, MBI_RSDP apart; efi.c fills only these. */
#ifndef X64_HANDOFF_H
#define X64_HANDOFF_H
#define EFI_MAGIC 0x4A544546u          /* "JTEF": kmain came from efi.c, not a multiboot loader */
#define EFI_ENTRY_OFFSET 32
#define SMP_TRAMP 0x8000u              /* the page smp.c copies smp_tramp.S to */
#define MBI_FLAGS 0                    /* bit 6: the memory map is there; bit 12: the framebuffer is */
#define MBI_MMAP_LENGTH 44
#define MBI_MMAP_ADDR 48
#define MBI_FB_ADDR 88                 /* u64 */
#define MBI_FB_PITCH 96                /* bytes per row */
#define MBI_FB_WIDTH 100
#define MBI_FB_HEIGHT 104
#define MBI_FB_BPP 108                 /* u8 */
#define MBI_FB_TYPE 109                /* u8, 1: direct RGB */
#define MBI_FB_RED 110                 /* u8 position, then u8 size; green at 112, blue at 114 */
#define MBI_RSDP 120                   /* u64, 15.12.1, ours: the ACPI RSDP, 0 when there is none or the page smp.c starts cores from is not free */
#define MBI_SIZE 128
#endif

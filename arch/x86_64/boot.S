/* x86-64, slice 1: from the boot loader's 32-bit protected mode into long mode.

   QEMU's -kernel and GRUB both load a multiboot1 image, and neither loads a 64-bit ELF that way. So this kernel is a flat
   binary whose multiboot header carries its own load addresses (flag bit 16, the "a.out kludge"): the loader copies the
   file to 1 MiB, zeroes the bss and jumps to start32 with paging off.

   start32 identity-maps the first 4 GiB with 2 MiB pages (one PML4 entry, one PDPT, four page directories), turns on
   PAE, sets EFER.LME, turns on paging, and far-jumps through a 64-bit code segment into start64, which loads the data
   segments, takes a stack and calls kmain (main.c) with the multiboot magic and info pointer. A CPU without long mode
   says so on the serial port and halts.

   15.0.0, UEFI: efi.c (BOOTX64.EFI) carries this same image, copies it to 1 MiB and jumps, in long mode on the firmware's
   page tables, to efi_entry at offset 32, right after the multiboot header. start64_efi builds the same 4 GiB identity map
   in 64-bit code, loads this GDT with a far return, and calls kmain with efi.c's magic and info block. */
#define MB_MAGIC 0x1BADB002
#define MB_FLAGS 0x00010003   /* page-align modules, memory info, and the address fields below */

.section .multiboot, "a"
.align 4
mb_header:
    .long MB_MAGIC
    .long MB_FLAGS
    .long -(MB_MAGIC + MB_FLAGS)
    .long mb_header          /* header_addr */
    .long _load_start        /* load_addr */
    .long _load_end          /* load_end_addr */
    .long _bss_end           /* bss_end_addr */
    .long start32            /* entry_addr */
.code64
efi_entry:                   /* offset 32: efi.c checks for this jmp before it jumps here */
    jmp start64_efi
.code32

.section .text
.code32
.globl start32
start32:
    cli
    movl $stack_top, %esp
    movl %eax, %edi               /* multiboot magic, kept for kmain (first argument) */
    movl %ebx, %esi               /* multiboot info (second argument) */

    movl $0x80000000, %eax        /* is there an extended CPUID leaf with long mode in it? */
    cpuid
    cmpl $0x80000001, %eax
    jb no_long_mode
    movl $0x80000001, %eax
    cpuid
    testl $(1 << 29), %edx
    jz no_long_mode

    /* PML4[0] -> PDPT; PDPT[0..3] -> PD0..PD3; each PD entry a 2 MiB page: present, writable, large */
    movl $pdpt + 3, pml4
    movl $pd + 3, pdpt
    movl $pd + 0x1000 + 3, pdpt + 8
    movl $pd + 0x2000 + 3, pdpt + 16
    movl $pd + 0x3000 + 3, pdpt + 24
    xorl %ecx, %ecx
1:  movl %ecx, %eax
    shll $21, %eax
    orl $0x83, %eax
    movl %eax, pd(, %ecx, 8)
    movl %ecx, %eax
    shrl $11, %eax                /* the high half: bits 32 and up of ecx << 21 */
    movl %eax, pd + 4(, %ecx, 8)
    incl %ecx
    cmpl $2048, %ecx
    jne 1b

    movl %cr4, %eax
    orl $(1 << 5), %eax           /* PAE */
    movl %eax, %cr4
    movl $pml4, %eax
    movl %eax, %cr3
    movl $0xC0000080, %ecx        /* EFER */
    rdmsr
    orl $(1 << 8), %eax           /* LME */
    wrmsr
    movl %cr0, %eax
    orl $0x80000001, %eax         /* PG, PE */
    movl %eax, %cr0
    lgdt gdt_ptr
    ljmp $0x08, $start64

.code64
start64_efi:                      /* from efi.c: long mode, interrupts off, rdi = magic, rsi = info (both under 4 GiB) */
    cli
    movl %edi, %r12d
    movl %esi, %r13d
    leaq stack_top(%rip), %rsp
    leaq pdpt + 3(%rip), %rax     /* the tables start32 builds, here in 64-bit code */
    movq %rax, pml4(%rip)
    leaq pd + 3(%rip), %rax
    leaq pdpt(%rip), %rdx
    movq %rax, (%rdx)
    addq $0x1000, %rax
    movq %rax, 8(%rdx)
    addq $0x1000, %rax
    movq %rax, 16(%rdx)
    addq $0x1000, %rax
    movq %rax, 24(%rdx)
    leaq pd(%rip), %rdx
    xorl %ecx, %ecx
5:  movq %rcx, %rax
    shlq $21, %rax
    orq $0x83, %rax
    movq %rax, (%rdx,%rcx,8)
    incl %ecx
    cmpl $2048, %ecx
    jne 5b
    leaq pml4(%rip), %rax
    movq %rax, %cr3               /* the firmware's map and this one agree on every address the code runs at */
    movq %cr4, %rax               /* off: PGE (the kernel counts on CR3 writes flushing everything; this flushes the */
    andq $~(1 << 7 | 1 << 17 | 1 << 20 | 1 << 21 | 1 << 22 | 1 << 23), %rax   /* firmware's global pages), PCIDE, SMEP, SMAP, PKE, CET */
    movq %rax, %cr4
    lgdt gdt_ptr64(%rip)
    pushq $0x08
    leaq 6f(%rip), %rax
    pushq %rax
    lretq                         /* CS = 0x08 */
6:  movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw %ax, %fs
    movw %ax, %gs
    movl %r12d, %edi
    movl %r13d, %esi
    xorl %ebp, %ebp
    call kmain
7:  hlt
    jmp 7b
.code32

no_long_mode:                     /* "JT64 no long mode" on COM1, then stop */
    movl $nolm, %esi
2:  lodsb
    testb %al, %al
    jz 3f
    movw $0x3F8, %dx
    outb %al, %dx
    jmp 2b
3:  hlt
    jmp 3b

.code64
start64:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw %ax, %fs
    movw %ax, %gs
    movq $stack_top, %rsp
    xorl %ebp, %ebp
    movl %edi, %edi               /* zero-extend the two arguments */
    movl %esi, %esi
    call kmain
4:  hlt
    jmp 4b

.section .rodata
nolm: .asciz "JT64 no long mode\n"
.align 16
gdt:
    .quad 0
    .quad 0x00AF9A000000FFFF      /* 0x08: 64-bit code, ring 0 */
    .quad 0x00CF92000000FFFF      /* 0x10: data, ring 0 */
gdt_ptr:
    .word . - gdt - 1
    .long gdt
gdt_ptr64:                        /* lgdt in long mode reads a 64-bit base */
    .word 3 * 8 - 1
    .quad gdt

.section .bss
.globl pml4   /* main.c: every user address space copies its slot 0 (supervisor only) and CR3 comes back to it */
.align 4096
pml4: .skip 4096
pdpt: .skip 4096
pd:   .skip 4096 * 4
stack: .skip 16384
stack_top:

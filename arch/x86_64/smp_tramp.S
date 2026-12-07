/* 15.9.1: where an x86-64 application processor starts. smp.c copies smp_tramp_start..smp_tramp_end to physical 0x8000
   (the SIPI's vector 8) and fills in the three words at the end. The AP wakes in 16-bit real mode, loads this GDT, turns on
   protection, then PAE, the kernel's PML4 (boot.S's, below 4 GiB), EFER.LME and paging, jumps to 64-bit code, takes its
   stack and calls smp.c's ap_main. Every address is 0x8000 plus an offset in this block. */
#define AT(x) (0x8000 + ((x) - smp_tramp_start))
.section .rodata
.globl smp_tramp_start, smp_tramp_end, smp_tramp_cr3, smp_tramp_stack, smp_tramp_entry
.code16
smp_tramp_start:
    cli
    xorw %ax, %ax
    movw %ax, %ds
    lgdtl AT(tramp_gdtr)
    movl %cr0, %eax
    orl $1, %eax
    movl %eax, %cr0
    ljmpl $0x08, $AT(tramp_pm)
.code32
tramp_pm:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movl %cr4, %eax
    orl $0x20, %eax               /* PAE */
    movl %eax, %cr4
    movl AT(smp_tramp_cr3), %eax
    movl %eax, %cr3
    movl $0xC0000080, %ecx        /* EFER.LME */
    rdmsr
    orl $0x100, %eax
    wrmsr
    movl %cr0, %eax
    orl $0x80000000, %eax
    movl %eax, %cr0
    ljmpl $0x18, $AT(tramp_lm)
.code64
tramp_lm:
    movq AT(smp_tramp_stack), %rsp
    movq AT(smp_tramp_entry), %rax
    callq *%rax
1:  hlt
    jmp 1b
.align 8
tramp_gdt:
    .quad 0
    .quad 0x00CF9A000000FFFF   /* 0x08: flat 32-bit code */
    .quad 0x00CF92000000FFFF   /* 0x10: flat data */
    .quad 0x00AF9A000000FFFF   /* 0x18: 64-bit code */
tramp_gdtr:
    .word tramp_gdtr - tramp_gdt - 1
    .long AT(tramp_gdt)
.align 8
smp_tramp_cr3:   .quad 0
smp_tramp_stack: .quad 0
smp_tramp_entry: .quad 0
smp_tramp_end:

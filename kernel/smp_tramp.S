/* 15.9.0: where an application processor starts. kernel/smp.c copies smp_tramp_start..smp_tramp_end to physical 0x8000
   (the SIPI's vector 8) and fills in the three words at the end; the AP wakes here in 16-bit real mode, loads this flat GDT,
   turns protection and then paging on with the kernel's own page directory (the low identity map keeps this code
   reachable), takes its stack and jumps to smp.c's ap_main. Every address is 0x8000 plus an offset in this block. */
#define AT(x) (0x8000 + ((x) - smp_tramp_start))
.section .rodata
.global smp_tramp_start, smp_tramp_end, smp_tramp_cr3, smp_tramp_stack, smp_tramp_entry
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
    movw %ax, %fs
    movw %ax, %gs
    movl AT(smp_tramp_cr3), %eax
    movl %eax, %cr3
    movl %cr0, %eax
    orl $0x80000000, %eax
    movl %eax, %cr0
    movl AT(smp_tramp_stack), %esp
    movl AT(smp_tramp_entry), %eax
    jmp *%eax
.align 8
tramp_gdt:
    .quad 0
    .quad 0x00CF9A000000FFFF   /* 0x08: flat ring-0 code */
    .quad 0x00CF92000000FFFF   /* 0x10: flat ring-0 data */
tramp_gdtr:
    .word tramp_gdtr - tramp_gdt - 1
    .long AT(tramp_gdt)
.align 4
smp_tramp_cr3:   .long 0
smp_tramp_stack: .long 0
smp_tramp_entry: .long 0
smp_tramp_end:

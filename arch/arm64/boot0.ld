/* jtboot (24.1.0): linked high, out of the way of the kernel it loads at KBASE: B0BASE is 0x4E000000 on QEMU virt (the
   kernel at 0x40000000) and 0x1F000000 on the Pi (24.2.0, the kernel at 0x80000). */
ENTRY(_start)
SECTIONS {
    . = B0BASE;
    .text : { *(.text.boot) *(.text*) }
    .rodata : ALIGN(8) { *(.rodata*) }
    .data : ALIGN(8) { *(.data*) }
    .bss : ALIGN(8) { _bss_start = .; *(.bss*) *(COMMON) . = ALIGN(8); _bss_end = .; }
    . = ALIGN(16);
    . += 0x10000;
    b0_stack_top = .;
    . = ALIGN(4096);
    b0_heap = .;
    b0_heap_end = . + 0x800000;   /* 8 MiB for fat.c's scan tables and virtio's rings */
}

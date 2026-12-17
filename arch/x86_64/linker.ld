/* x86-64 slice 1: a flat binary at 1 MiB, the multiboot header first so the loader finds it in the first 8 KiB. */
ENTRY(start32)
SECTIONS {
    . = 0x100000;
    _load_start = .;
    .multiboot : { KEEP(*(.multiboot)) }
    .text : { *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    _load_end = .;
    .bss : ALIGN(4096) { *(.bss*) *(COMMON) }
    _bss_end = .;
    /* No cap on the image: kmain's paging test writes at the first page above _bss_end (26.20.1), not at a fixed 4 MiB. */
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}

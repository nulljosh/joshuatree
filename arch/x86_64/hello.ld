/* hello.c as a flat binary at main.c's USER_VA, _start first: the kernel copies it into one code page and jumps to it. */
ENTRY(_start)
SECTIONS {
    . = 0x8000000000;
    .text : { *(.text.start) *(.text*) *(.rodata*) *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
ASSERT(SIZEOF(.text) <= 4096, "hello is larger than its one code page")
ASSERT(SIZEOF(.bss) == 0, "a flat user binary cannot have .bss")

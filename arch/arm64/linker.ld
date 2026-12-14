ENTRY(_start)
SECTIONS {
    . = KBASE;
    .text : { *(.text.boot) *(.text.vectors) *(.text*) }
    .rodata : ALIGN(8) { *(.rodata*) }
    .user : ALIGN(16) { *(.user) }
    .data : ALIGN(8) { *(.data*) }
    .bss : ALIGN(8) { _bss_start = .; *(.bss*) *(COMMON) . = ALIGN(8); _bss_end = .; }
    . = ALIGN(16);
    . += 0x80000;   /* 512 KiB (26.20.0, was 128): a page's boxes, 96 deep, are laid out by recursion (drivers/layout.c), and ran over .bss at about 35; a TLS handshake (tls.c) verifies RSA-4096 roots on the stack, under the browser's 1 KiB URLs */
    _stack_top = .;
    . = ALIGN(4096);
    _heap_start = .;
}

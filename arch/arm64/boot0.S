/* jtboot's first instruction (24.1.0, toward 25's verified boot). QEMU's virt loads jtboot.elf where it is linked (boot0.ld)
   and enters at EL1 with the MMU off; the Pi's firmware enters pi-jtboot at EL2, and jtboot stays there for the kernel. Keep x0 (what the firmware or QEMU handed over), set a stack in
   our own image, zero .bss, call boot0_main, which never returns: it jumps to a verified kernel or stops. */
.section .text.boot
.global _start
_start:
    mrs x1, mpidr_el1          /* 24.2.0: on the Pi every core may arrive; cores 1 to 3 wait on the firmware's spin table */
    and x1, x1, #3
    cbnz x1, spin
    mov x19, x0
    adrp x1, b0_stack_top
    add x1, x1, :lo12:b0_stack_top
    mov sp, x1
    adrp x1, _bss_start
    add x1, x1, :lo12:_bss_start
    adrp x2, _bss_end
    add x2, x2, :lo12:_bss_end
1:  cmp x1, x2
    b.hs 2f
    str xzr, [x1], #8
    b 1b
2:  mov x0, x19
    bl boot0_main
3:  wfe
    b 3b
/* Cores 1 to 3, as the firmware's armstub keeps them: wait for an address at 0xd8 + 8 * core, then go there. The kernel's
   SMP start (main.c) writes those words and sends an event, the same as without jtboot. */
spin:
    mov x2, #0xd8
    add x2, x2, x1, lsl #3
1:  wfe
    ldr x3, [x2]
    cbz x3, 1b
    br x3
/* boot0_jump(entry, x0): into the kernel as QEMU would have started it, the same EL, MMU off, x0 as we were given it. */
.global boot0_jump
boot0_jump:
    mov x2, x0
    mov x0, x1
    dsb sy
    isb
    br x2

# 2. From power to pixel

This chapter follows the kernel through its first second, from the firmware's jump to the first pixel on the screen.

## Two machines, one desktop

Joshua Tree runs on two kinds of computer. On a PC the firmware loads `kernel.elf` and jumps into it in 32-bit protected mode; the code under `kernel/` and `drivers/` takes it from there. On the Raspberry Pi 4 the GPU's firmware reads `kernel8.img` from the card's first partition and starts it on an ARM core; that build lives in `arch/arm64/`, beside its own `main.c`.

The two share a lot: the FAT driver, the PNG, JPEG and inflate decoders in `drivers/`, the fonts and the look. They do not share a boot.

![The PC and the Pi boot differently and meet at the same desktop.](art/boot.svg)

## The first instructions

On the PC, `boot/` holds the few lines of assembly the firmware jumps to. They set up a stack and call `kmain`, the kernel's C entry point. From there every subsystem starts in turn: memory, interrupts, the timer, the keyboard and mouse, the disk, then the screen.

On the Pi the firmware starts the kernel on core 0 and parks the other three. `arch/arm64/main.c` turns on the MMU and the caches, wakes the other cores, finds the framebuffer through the firmware's mailbox and starts drawing.

Here is how the PC's `kmain`, in `kernel/kmain.c`, begins. The first thing it does is make the serial port work, because serial is how every check in Chapter 9 watches a boot it cannot see:

**Listing 2-1:** The first lines of `kmain` (abridged)

```c
void kmain(unsigned int multiboot_info_addr){
    serial_init();
    serial_puts("=== kmain boot start === v" JT_VERSION_STR "\n");
    entropy_init();   /* seed the DRBG before anything asks for a salt */
    ...
    if (multiboot_info_addr && multiboot_info_addr < 0x400000
        && (*(unsigned int *)multiboot_info_addr & (1u << 12))) {
        const unsigned char *mb = (const unsigned char *)multiboot_info_addr;
        ...
```

The bootloader hands `kmain` one number, the address of a multiboot information block. Bit 12 of its flags says the bootloader also set up a framebuffer, and the bytes after it say where the framebuffer is and how wide. The check against `0x400000` matters: at this moment only the first few megabytes of memory are mapped, so the kernel reads the block only while it can still reach it.

## The splash

On the Pi the first thing you see is a grey screen with the tree drawn in one ink. `arch/arm64/crash.c` draws it, `splash_mark`, from a 400 pixel coverage map in `splash_mark.h`. The map ships deflated and is unpacked the first time it is needed, by the same `drivers/inflate.c` that reads PNG files.

> **Note** Why compress a picture inside a kernel? Because a Pi updates itself over the network into a buffer of about 4 MB, and every byte of the image counts. Chapter 7 tells that story.

## The wallpaper

`arch/arm64/wall.c` paints the desktop's background. The default on the Pi is a painting, Joshua Tree at dusk, kept as 960 by 540 pixels in 256 colours and scaled up to the screen. `wall_span` works out one row at a time with a fixed-point step, because dragging a window repaints wallpaper every frame and a division per pixel would show.

**Listing 2-2:** Drawing one row of the wallpaper, from `arch/arm64/wall.c`

```c
void wall_span(unsigned *dst, int x, int y, int n,
               int w, int h, int swap) {
    if (!(wall_rgb & WALL_PARK) || !park_ready()) {
        unsigned flat = (wall_rgb & WALL_PARK) ? 0x003B6EA5u : wall_rgb;
        unsigned c = swap ? rb_swap(flat) : flat;
        for (int i = 0; i < n; i++) dst[i] = c;
        return;
    }
    ...
    const unsigned char *row = park_px
                             + (unsigned)y * PARK_H / (unsigned)h * PARK_W;
    const unsigned *pal = lut[swap ? 1 : 0];
    unsigned step = (PARK_W << 16) / (unsigned)w, at = (unsigned)x * step;
    for (int i = 0; i < n; i++, at += step) dst[i] = pal[row[at >> 16]];
}
```

Read it from the bottom. `step` is how far to move through the picture for each screen pixel, in 16.16 fixed point: the top 16 bits are whole pixels, the bottom 16 are fractions. So the loop does one add and one shift per pixel, never a division. Each byte of the picture is a colour number, and `pal` turns it into the screen's colour, in whichever byte order the screen wants.

The first branch is the safety net. If you picked a flat colour, or the stored picture failed its checksum when `park_ready` unpacked it, the screen gets one colour instead of garbage.

> **Try it yourself** Open Settings and pick a flat colour for the wallpaper, then pick Park again. The flat colours cost almost nothing to draw; the painting costs one table lookup a pixel.

## Summary

The firmware hands over, the kernel draws a splash, then the wallpaper, then the desktop on top. The next chapter is that desktop.

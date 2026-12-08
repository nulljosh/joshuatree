# 2. From power to pixel

This chapter follows the kernel through its first second, from the moment the firmware lets go to the first dot of colour on the screen. Each of those dots is a **pixel**.

## Two machines, one desktop

This chapter follows two machines, the 32-bit PC and the Raspberry Pi 4, and each one starts in its own way. The 64-bit PC gets Chapter 10 to itself.

On a PC, the firmware loads `kernel.elf` into memory and jumps to it. By then the processor is in **32-bit protected mode**, the mode that lets it use lots of memory and keep programs from damaging each other. From there, the code in `kernel/` and `drivers/` takes over.

On a Raspberry Pi 4, something surprising happens first: the graphics chip, the **GPU**, wakes up before the main processor does. The GPU's firmware reads `kernel8.img` from the card and starts it on one of the ARM cores. That version of the kernel lives in `arch/arm64/`, with its own starting file, `main.c`.

The two versions share a lot: the FAT driver that reads files from the disk, the decoders in `drivers/` that open PNG and JPEG pictures and unpack squeezed data, the fonts and the look. They do not share the way they start.

![The PC and the Pi boot differently and meet at the same desktop.](art/boot.svg)

## The first instructions

On the PC, the `boot/` folder holds a few lines of **assembly**, the language closest to what the processor actually reads. Those lines set up a **stack**, the scratch pad the processor uses to remember where it is, and then call `kmain`, the kernel's first function written in C. From there, each part of the system starts in turn: memory, **interrupts** (signals hardware sends to say "something happened"), the timer, the keyboard and mouse, the disk, and last of all the screen.

On the Pi, the firmware starts the kernel on core 0 and keeps the other three cores waiting. `arch/arm64/main.c` turns on the **MMU**, the part of the chip that decides which memory each program may touch, and the **caches**, small fast memories that keep recently used data close by. It wakes the other cores. Then it asks the firmware, through a channel called the mailbox, where the **framebuffer** is: the block of memory that holds every pixel on the screen. Change those bytes and the picture changes. Then it starts drawing.

Here is how the PC's `kmain` begins, in `kernel/kmain.c`. The very first thing it does is get the **serial port** working. A serial port sends text out one letter at a time, and it is how every check in Chapter 9 watches a boot it can't see.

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

Line by line:

- `serial_init()` switches the serial port on, and `serial_puts` sends the first message, with the version number in it.
- `entropy_init()` starts collecting randomness. Later, the system needs numbers nobody can guess, for example to protect passwords, so it begins gathering them straight away. The comment's DRBG is the random number generator, and a salt is a random value mixed into each password.
- The long `if` reads a message from the **bootloader**, the small program that loaded the kernel.

The bootloader hands `kmain` exactly one number: the address in memory of an information block. Bit 12 of the block's first number is a yes-or-no flag that means "I also set up a screen for you." If it is on, the bytes after it say where the screen's memory is and how wide the screen is.

Why check that the address is below `0x400000`? That number is 4 MB, written in **hexadecimal**, counting in sixteens, which programmers use for memory addresses. At this moment only the first few megabytes of memory are set up for the kernel to use. So it reads the block only if the block is inside that area, where it can still reach it.

## The splash

On the Pi, the first thing you see is a grey screen with the tree drawn in one colour. This is the **splash screen**. The function `splash_mark` in `arch/arm64/crash.c` draws it from a small map in `splash_mark.h` that records how much of each pixel the tree covers. The map is stored squeezed, the way a zip file is, and unpacked the first time it is needed by `drivers/inflate.c`, the same code that opens PNG pictures.

> **Note** Why squeeze a picture inside a kernel? Because a Pi downloads its own updates into a space of 6 MB, so every byte counts. Chapter 7 tells that story.

## The wallpaper

`arch/arm64/wall.c` paints the desktop's background. On the Pi, the default is Dunes, a picture 1920 by 1080 pixels. At that size it would fill 8 MB, more than the whole system, so it is stored as a **JPEG**, the same kind of squeezed picture a camera makes, in just 126 KB. `drivers/jpeg.c` unpacks it once, the first time it is drawn.

The function `wall_span` paints one row at a time, and it has to be fast. When you drag a window, the wallpaper behind it is repainted every frame, many times a second.

**Listing 2-2:** Drawing one row of Dunes, from `arch/arm64/wall.c` (abridged)

```c
void wall_span(unsigned *dst, int x, int y, int n,
               int w, int h, int swap) {
    unsigned k = (wall_rgb & WALL_PIC) >> 24;
    const unsigned *hd = k == 3 ? dunes_ready() : 0;
    if (hd) {
        const unsigned *row = hd
                            + (unsigned)y * DUNES_H / (unsigned)h * DUNES_W;
        unsigned step = (DUNES_W << 16) / (unsigned)w;
        unsigned at = (unsigned)x * step;
        ...
        for (int i = 0; i < n; i++, at += step) dst[i] = row[at >> 16];
        return;
    }
    ...
```

Read it from the bottom up.

The clever part is `step`. The picture is 1920 pixels wide, but a screen might be 1280, so each screen pixel moves one and a half picture pixels along. Computers are slow at dividing and fast at adding, so `wall_span` does its divisions before the loop starts. It keeps the answer in **fixed point**: the top 16 bits hold whole pixels and the bottom 16 bits hold the fraction. Inside the loop, each pixel costs one add and one shift (`at >> 16`, which drops the fraction). Not a single division.

`k` says which wallpaper you picked, and 3 is Dunes. `dunes_ready` unpacks the picture the first time and checks it with a **checksum**, a quick test that stored data wasn't damaged. If the test fails it returns 0, the `if` is skipped, and the rest of the function paints a plain blue instead of garbage.

> **Try it yourself** Open Settings and pick a flat colour for the wallpaper, then pick Dunes again. A flat colour costs almost nothing to draw. The picture costs one trip to memory per pixel.

## Summary

The firmware lets go. The kernel draws a splash, then the wallpaper, then the desktop on top. The next chapter is that desktop.

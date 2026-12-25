# x86-64 port, slice 1. Separate from the i386 and ARM64 builds: nothing in those changes.
#   make -C arch/x86_64        kernel64.bin, a flat multiboot image for `qemu-system-x86_64 -kernel`
#   make -C arch/x86_64 run    boots it headless and prints the serial port
#   make -C arch/x86_64 efi    BOOTX64.EFI (15.0.0): the UEFI loader carrying kernel64.bin, for EFI/BOOT/ on a FAT ESP
# 14.2.0, the desktop (desk.c): the painters the i386 and Pi desktops share and the Pi's wallpaper and text engine, built
# again here from the same files under ROOT. A check that builds a copy of this folder elsewhere passes ROOT=<the repo>.
CC = clang
LD = ld.lld
ROOT ?= ../..
BASE = -target x86_64-unknown-none -ffreestanding -fno-stack-protector -fno-pic -mno-red-zone -mcmodel=small -O2 -Wall -Wextra -Werror
CFLAGS = $(BASE) -mgeneral-regs-only
# text.c and ttf.c rasterize Tree Sans in floating point, as on the Pi (its FPCC): SSE, which main.c turns on before the
# desktop. Everything else stays integer only, libc.c too (png.c and inflate.c call it), so no interrupt handler and no
# integer code ever touches an XMM register. -fno-builtin keeps libc.c's loops from becoming calls to themselves.
FPFLAGS = $(BASE) -fno-math-errno -fno-builtin -Wno-unused-parameter
SHARED = -I$(ROOT)/kernel -I$(ROOT)/drivers -I$(ROOT)/lib
OBJ = boot.o main.o smp.o smp_tramp.o desk.o gui_paint.o dock_geom.o png.o inflate.o wall.o text.o ttf.o libc.o
# efi.c is a PE32+ EFI application: COFF from the same clang, linked by lld-link (CI's lld package; locally any lld-link)
LLD_LINK ?= lld-link
EFIFLAGS = -target x86_64-unknown-windows -ffreestanding -fno-builtin -fno-strict-aliasing -fshort-wchar -mno-stack-arg-probe -fno-stack-protector -O2 -Wall -Wextra -Werror
all: kernel64.bin
boot.o: boot.S
	$(CC) -target x86_64-unknown-none -c $< -o $@
smp_tramp.o: smp_tramp.S
	$(CC) -target x86_64-unknown-none -c $< -o $@
smp.o: smp.c handoff.h $(ROOT)/kernel/smpwork.h
	$(CC) $(CFLAGS) $(SHARED) -c $< -o $@
main.o: main.c desk.h handoff.h $(ROOT)/kernel/kheap.h hello.bin
	$(CC) $(CFLAGS) $(SHARED) -c $< -o $@
# the ring 3 program built with libjt (30.38.1): position independent because it runs at 512 GiB, and main.o carries it
USERFLAGS = -target x86_64-unknown-none -ffreestanding -fno-builtin -fno-stack-protector -fpie -mno-red-zone -mgeneral-regs-only -O2 -Wall -Wextra -Werror -DJT_X86_64 -I$(ROOT)/user
hello.o: hello.c $(ROOT)/user/jtsys.h $(ROOT)/user/libjt/string.h
	$(CC) $(USERFLAGS) -c $< -o $@
jtstring.o: $(ROOT)/user/libjt/string.c $(ROOT)/user/libjt/string.h
	$(CC) $(USERFLAGS) -c $< -o $@
hello.bin: hello.o jtstring.o hello.ld
	$(LD) -m elf_x86_64 -T hello.ld --oformat binary -o $@ hello.o jtstring.o
desk.o: desk.c desk.h $(ROOT)/kernel/gui_paint.h $(ROOT)/kernel/dock_geom.h $(ROOT)/kernel/icon_art.h $(ROOT)/kernel/boot_mark.h
	$(CC) $(CFLAGS) $(SHARED) -c $< -o $@
gui_paint.o: $(ROOT)/kernel/gui_paint.c $(ROOT)/kernel/gui_paint.h $(ROOT)/kernel/dock_geom.h
	$(CC) $(CFLAGS) $(SHARED) -c $< -o $@
dock_geom.o: $(ROOT)/kernel/dock_geom.c $(ROOT)/kernel/dock_geom.h
	$(CC) $(CFLAGS) $(SHARED) -c $< -o $@
png.o: $(ROOT)/drivers/png.c $(ROOT)/drivers/png.h $(ROOT)/drivers/inflate.h
	$(CC) $(CFLAGS) $(SHARED) -c $< -o $@
inflate.o: $(ROOT)/drivers/inflate.c $(ROOT)/drivers/inflate.h
	$(CC) $(CFLAGS) $(SHARED) -c $< -o $@
wall.o: $(ROOT)/arch/arm64/wall.c $(ROOT)/arch/arm64/park_wall.h $(ROOT)/arch/arm64/dunes_wall.h $(ROOT)/arch/arm64/poster_wall.h
	$(CC) $(CFLAGS) $(SHARED) -c $< -o $@
text.o: $(ROOT)/arch/arm64/text.c $(ROOT)/drivers/ttf.h $(ROOT)/lib/text_ink.h
	$(CC) $(FPFLAGS) -c $< -o $@
ttf.o: $(ROOT)/drivers/ttf.c $(ROOT)/drivers/ttf.h
	$(CC) $(FPFLAGS) -c $< -o $@
libc.o: $(ROOT)/arch/arm64/libc.c
	$(CC) $(CFLAGS) -fno-builtin -c $< -o $@
kernel64.bin: $(OBJ) linker.ld
	$(LD) -m elf_x86_64 -T linker.ld --oformat binary -o $@ $(OBJ)
efi.obj: efi.c handoff.h kernel64.bin
	$(CC) $(EFIFLAGS) -c $< -o $@
BOOTX64.EFI: efi.obj
	$(LLD_LINK) /subsystem:efi_application /entry:efi_main /nodefaultlib /out:$@ efi.obj
efi: BOOTX64.EFI
run: kernel64.bin
	qemu-system-x86_64 -kernel kernel64.bin -vga std -display none -serial stdio -no-reboot
clean:
	rm -f *.o *.obj hello.bin kernel64.bin BOOTX64.EFI
.PHONY: all run clean efi

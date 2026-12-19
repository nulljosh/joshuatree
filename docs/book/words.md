# Words to know

Every word this book explains, and where to find it.

- **Activity**: The app that shows what is running, how much of the processor and memory each app uses, and ends one you pick.
- **action**: Something Samantha asks the Pi to do, such as open an app. The Pi only does the ones it knows.
- **app key**: The secret key that signs the apps in the store.
- **ASLR**: Putting a program's code, stack and heap at a new, random place each time it starts, so an attacker cannot guess where they are.
- **assembly**: The language closest to what a processor really reads, one small instruction at a time.
- **Auto**: The theme that is Light by day and Dark from 7 in the evening to 7 in the morning.
- **booting**: Starting a computer and its operating system.
- **bootloader**: A small program whose only job is to load the kernel and start it.
- **cache**: A small, very fast memory that keeps recently used data close to the processor.
- **CalDAV**: The rules calendars use to stay in step with each other over the internet.
- **C library**: The ready-made functions a C program expects to find, such as printing text, opening files and getting memory.
- **certificate**: A website's proof of who it is, with dates it is valid between.
- **check**: A small program that tests one thing, every time the project changes.
- **checksum**: A quick sum over some data that shows whether any of it was damaged.
- **cluster**: A fixed-size block of a card or disk. Files are stored in whole clusters.
- **compiler**: A program that turns code people write into instructions a processor can run.
- **core**: One of the parts of a processor that can each run a program at the same time.
- **CPU**: The main processor, the chip that runs the instructions.
- **Dark**: The theme with a near-black menu bar, windows and dock, and white text.
- **DHCP**: The rules a computer uses to ask a router for an address.
- **digital signature**: A number only the holder of a secret key can make, and anyone can check.
- **discriminating**: Said of a check that fails when the code is wrong, and not only passes when it is right.
- **driver**: Code that talks to one piece of hardware, such as the disk or the keyboard.
- **emulator**: A program that pretends to be a whole computer.
- **encryption**: Scrambling data so it can only be read with the right key.
- **FAT32**: A simple way of laying out files that almost every computer can read.
- **file system**: The rules that turn numbered blocks on a card into folders and files with names.
- **firmware**: The startup code built into a computer. It runs before anything else.
- **fixed point**: A way to keep fractions using whole numbers, which is fast.
- **frame**: One finished picture on the screen. A moving screen shows many each second.
- **framebuffer**: The block of memory that holds every pixel on the screen.
- **GPU**: The graphics chip. On the Pi, it also starts the computer.
- **hash**: A short fingerprint of some data. Change one byte and it changes completely.
- **header**: The short labels a web server sends before the page itself.
- **hexadecimal**: Counting in sixteens, used for memory addresses. It is often marked with 0x.
- **Intel HD Audio**: The sound hardware in most PCs since 2004: a small network of sockets and converters that the driver has to explore.
- **interrupt**: A signal hardware sends to say that something happened.
- **JPEG**: A picture stored squeezed, the way cameras do it.
- **kernel**: The heart of an operating system. It runs first and looks after everything else.
- **keychain**: One sealed file in your home folder, for secrets such as a mail sign-in. Only your login password opens it.
- **Launchpad**: The grid that shows every app you have.
- **library**: A shared set of ready-made functions that many programs use.
- **Light**: The theme the desktop starts with: white glass and near-black text.
- **lock**: A flag only one core can hold at a time, so two cores never change the same thing at once.
- **linker**: A program that joins compiled pieces into one file a computer can start.
- **long mode**: The 64-bit mode of a PC processor.
- **long name**: The full name of a file, such as coroutine.lua, kept beside a short one of at most eight letters and three more, so older systems can still read the card.
- **memory map**: A list of which parts of memory are free to use.
- **Mission Control**: The view that shows every open window at once.
- **MMU**: The part of the chip that decides which memory each program may touch.
- **operating system**: The program that starts first, draws the screen and runs all the others.
- **pixel**: One dot of colour on a screen.
- **pledge**: A promise an app makes to the kernel about which kinds of call it will still make. Breaking it ends the app.
- **protected mode**: The 32-bit mode of a PC processor, which keeps programs from damaging each other.
- **pull request**: A proposed change to a project, checked before it joins.
- **QMP**: The remote control for QEMU. Checks use it to press keys and look at the screen.
- **real mode**: The 16-bit mode every PC core still wakes up in.
- **release**: A numbered version that anyone can download.
- **release key**: The secret key that signs each new kernel, and nothing else.
- **ring 3**: The fenced-off area apps run in. Also called user mode.
- **serial port**: A simple connection that sends text one letter at a time.
- **service**: A program on another computer that answers over the internet.
- **shard**: One group of checks. The groups run side by side to save time.
- **Sound Blaster**: A sound card from the 1990s, which emulators still imitate.
- **Spaces**: More than one desktop to spread your windows over.
- **splash screen**: The picture you see while a computer starts.
- **Spotlight**: The search box. Press Cmd and Space.
- **stack**: The scratch pad a processor uses to remember where it is.
- **startup signal**: The message that wakes a sleeping PC core and tells it where to begin.
- **system call**: How an app asks the kernel to do something for it.
- **TCP**: The rules that turn separate packets into one reliable conversation, sending lost ones again.
- **TLS**: The lock behind the padlock in your browser.
- **trampoline**: A few instructions that bounce a waking core up from 16 bits to 64.
- **try-boot**: Starting a new kernel once, as a test, before keeping it.
- **UEFI**: The firmware in a modern PC.
- **unveil**: Naming the only folders an app may see. Everything else is hidden from it.
- **user mode**: The fenced-off area apps run in. Also called ring 3.
- **V3D**: The name of the Pi 4's graphics core.

## Pictures

Most pictures here are screenshots, taken by a script that runs the real system. Two began as photographs on Wikimedia Commons:

- Chapter 1: *Raspberry Pi 4 Model B - Side* by Laserlicht, CC BY-SA 4.0. The picture made from it has the same licence.
- Chapter 2: *Intel 80386 DX die* by Pauli Rautakorpi, CC BY 3.0.

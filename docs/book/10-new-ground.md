# 10. New ground

Two major versions came after this book's first edition. Joshua Tree 14 put the Pi's graphics chip to work. Joshua Tree 15 starts a third kind of machine, a modern 64-bit PC, the same way a real PC starts.

## The GPU draws the desktop

Until 14.0, the Pi's main processor, the **CPU**, drew every pixel itself. But the Pi 4 has a graphics core of its own, the **V3D**, and `arch/arm64/gpu.c` now drives it. It switches the chip on, fills rectangles, and copies each finished picture, or **frame**, to the screen.

You choose to turn it on. Type `gpu present on` in Terminal and the V3D shows each frame. If any step fails, the desktop hands the work back to the CPU and keeps drawing. A faulty GPU can slow the Pi down, but it can never leave you with a blank screen. `gpu test` runs every step on the Pi itself and tells you which one broke, and `gpu bench` times the work both ways.

> **Note** On a machine with no V3D, every `gpu` command answers "gpu: no V3D on this machine" and stops. The PC version and QEMU share the same desktop code, without a single special case for them.

## A 64-bit kernel

The PC in Chapter 2 runs in 32-bit protected mode. `arch/x86_64/` is the start of what comes next: a kernel that runs in **long mode**, where every memory address is 64 bits wide, so it can reach far more memory.

It was built in slices. First the machine itself: interrupts, the timer, memory, a keyboard and mouse. Then ring 3, with each program in its own separate memory. Then the desktop.

The desktop is not a copy. `arch/x86_64/desk.c` takes the Pi's own drawing, wallpaper and text code and builds it for the 64-bit PC, so the menu bar, the dock and the Console look the same on all three machines.

> **Try it yourself** Build the 64-bit kernel and boot it in QEMU:
>
> ```shell
> make -C arch/x86_64 run
> ```
>
> The serial log ends with `JT64 desk up`.

## Booting through UEFI

That `run` command cheats a little: QEMU loads the kernel itself. A real PC doesn't. Its firmware is **UEFI**, and UEFI will only start a program called `BOOTX64.EFI` from a FAT disk.

`arch/x86_64/efi.c` is that program. It carries the kernel inside it. When the firmware starts it, it does four things, in order:

1. It copies the kernel to the place in memory it was built for, the 1 MiB mark, and clears the memory the kernel will use.
2. It asks the firmware for a screen of 1024 by 768 pixels, the desktop's own size.
3. It reads the **memory map**, the firmware's list of which memory is free, and tells the firmware it is finished with it.
4. It writes the map and the screen's details into a small block the kernel already knows how to read (`handoff.h`), and jumps into the kernel. It never comes back.

![UEFI loads BOOTX64.EFI, which hands the kernel a screen and a memory map.](art/uefi.svg)

If any step fails, it prints the reason on the screen and stops. A PC that won't start tells you why.

> **Try it yourself** Build the loader:
>
> ```shell
> make -C arch/x86_64 efi
> ```

`tools/checks/x86_64-uefi-check.py` does the rest. It puts `BOOTX64.EFI` on a pretend FAT disk, starts OVMF, a free UEFI firmware, in `qemu-system-x86_64` with no shortcuts at all, and checks that the desktop appears. Like every check in Chapter 9, it is discriminating: a kernel that ignores the screen the loader handed it must fail.

## Waking every core

A modern processor is really several processors, its cores, on one chip. A PC starts only one of them. The others sleep until the first one wakes them, and it has to find them first. It reads a table the firmware leaves in memory that lists every core. Then it sends each one a **startup signal** with the address of a few instructions to run.

A sleeping PC core wakes up as if it were 1978: in **real mode**, the 16-bit mode of the first PC processors. So `arch/x86_64/smp_tramp.S`, a tiny piece of assembly called a **trampoline**, bounces it up from 16 bits to 32 to 64. Then the core reports in and waits.

Since 15.12 this works on all three machines, including a PC that starts through UEFI. On the Pi, the extra cores already run apps. Two cores changing the same thing at the same moment can wreck it, so in 16.1 the cores began sharing kernel work behind a **lock**: a flag only one core can hold at a time. `kernel/smpwork.h` cuts one job, like painting the wallpaper, into pieces, and every core takes pieces until none are left. That is Joshua Tree 17: every core, on every machine, has real work. Next, the PC's cores run apps too.

> **Try it yourself** On the Pi, type `cores` in Terminal. It shows which cores are up and how many slices of app work each one has run. Then type `board`: it checks every core, the heat and the graphics chip at once, and says how many passed.

## Other people's programs

Every app so far was written for Joshua Tree. Version 23 starts on programs written for other systems, and Lua comes first: a small language, about 30 C files, used inside games and editors everywhere. Its C code expects a **C library**: `printf`, `malloc`, files you open with `fopen`, and the maths of `sin` and `log`. Joshua Tree had none of those, so 22.1 adds one, `user/libc`, and builds Lua's own files against it without changing a line.

The hard part was the numbers. Lua prints `0.1` as `0.1` and reads it back as the same number, to the last bit, and its tests check that. A double like 0.1 is really 0.1000000000000000055511151231257827..., so printing it right means working out those digits exactly and rounding where the format cuts. `user/libc/fmt.c` does it with big integers, and reads text back the same way. `tools/checks/libc-float-host-check.py` runs 60,000 cases against the Mac's own C library and Python and finds no difference.

> **Try it yourself** In Terminal on the Pi, type:
>
> ```shell
> userrun lua -e "print(2^10, math.pi)"
> ```
>
> It prints `1024.0` and `3.1415926535898`.

Lua comes with its own test suite, 26 files that poke at every corner of the language, and Joshua Tree 23 is the version where all of it passes on the Pi. Getting there meant fixing the Pi's files more than Lua. The tests have long names like `coroutine.lua`, so the card driver learned to find a file by its **long name**, the full name a Mac or PC keeps beside the short one. Some tests are 40 KB, so a file you open can now be 64 KB. And one test writes to a file through one handle while it reads through another, so the two now see each other's writes, as they do on any other system.

## Keeping a program in its box

Running other people's programs raises a question: what if one has a bug that lets an attacker take it over? Version 24 is about making sure a taken-over app can do nothing it was not already allowed to. Two ideas come from OpenBSD. With **pledge** an app promises which kinds of call it will still make, say reading files and drawing its window, and the kernel ends it the moment it tries anything else. With **unveil** it names the only folders it may see, and every other path simply is not there for it. Version 23.1 adds both, and a test app called escape that tries every door: it writes code into its own data and jumps there, writes over its own code, reaches for files outside its folder, and makes a call it promised not to. Each attempt is stopped. Version 23.2 adds one more lock, **ASLR**: every time an app starts, the kernel puts its code, its stack and its heap somewhere slightly different, picked from the exact moment it was launched, timed to about a fiftieth of a microsecond. An attacker who wants to jump to a known spot in an app no longer knows where that spot is.

Joshua Tree 24 finishes the job. Every app that comes with the system now runs under promises from its very first instruction, and no app had to change for it. As an app loads, the kernel reads through its code for the numbers of the calls it makes and grants exactly those kinds. Mines gets the window and nothing else, so even a Mines taken over by an attacker cannot reach the network or a file.

## Sound, both ways

Sound is a long list of numbers. Each one says where the speaker's cone should be at one instant, and the card asks for thousands of them a second. Until Version 28, Joshua Tree sent one list of small numbers: 8 bits each, so 256 positions, the same for both ears. Version 28 sends two lists of 16-bit numbers, one for the left ear and one for the right, with 65,536 positions each. Quiet parts of a song lose their hiss, and a song recorded in stereo is played in stereo. In Paddle, the ball's click comes from the side the ball is on.

A PC needed a new driver for it. The **Sound Blaster** is a card from the 1990s that lives on mostly in emulators. Most PCs made since 2004 have **Intel HD Audio** instead. Its chip is a small network of parts: pins, which are the sockets, and converters, which turn numbers into voltage or back. The PC doesn't say how they are joined. `drivers/hda.c` asks each part what it is and what it is wired to, then follows the wires from a speaker pin back to a converter, and from the microphone the same way.

The card reads its numbers from memory by itself while the kernel does other work, so there are always two blocks: one playing, one being filled. Getting the length of a block wrong is easy to miss. With stereo, one emulator counted a block as twice as long as the other did and played every block twice, so a song took twice as long. The test that caught it plays 660 Hz on the left and 550 Hz on the right, and checks that each wave never skips or repeats for five seconds.

The other direction has the simplest test of all: play a note into the microphone and ask the computer which note it heard. `tools/checks/hda-check.py` does it at 1000 Hz and at 625 Hz, so no fixed answer can pass, and then with silence.

> **Try it yourself** With a USB microphone in the Pi, type `mic` in Terminal and whistle. It tells you the pitch in Hz and plays your whistle back. A is 440, or 880 one octave up, which is nearer to a whistle.

## Talking to it

Version 30 let Samantha hear you with no network. The rest of the computer still wanted hands. Version 40 can be driven by talking. Hold F5, say "open Notes" and let go. Then say "type buy milk", "press New Note", "scroll down", "go back" or "close this". The Pi does each of these itself and asks her nothing.

Two things made it work. The talk key had to work over any app, because the old one, Space, belongs to whatever is in front. And the names you press are read off the screen: as an app draws its words the kernel notes where each one went, so "press New Note" clicks in the middle of those letters, as a hand would. In Settings and Blackcomb it can only put a ring round the button.

The screen reader is the other half, for a person who cannot see. Cmd+F5 turns it on. It says each icon in the Dock as you reach it, and the name of whichever window comes to the front. It does not yet read a whole window out on its own; ask "what is on my screen" and you hear the first words of it.

The test that guards this opens every one of the 58 apps by voice and closes it again, and fails if one is left over. So far that has happened in an emulator, not on a real Pi.

## What's next

Version 16 cut the last cord. A few tools used to lean on a program running on a Mac. That program is gone, and nothing in Joshua Tree needs a second computer. Version 17 gave every core real work. Version 18 carried your files anywhere: a USB stick formatted on a Mac, and an app copied onto it that runs (Chapter 5). Version 19 is about screens: a second monitor shows the desktop too, Settings can switch it off, and every app is sharp on a big screen (Chapter 3). Version 20 is themes: six looks in Settings, Light, Dark, Auto, Midnight, Graphite and Contrast, across the whole desktop, with every app on the Pi following in light or dark (Chapter 3). Version 21 is a smooth desktop: a window you drag moves its own pixels instead of being painted again, and a key you type shows within one frame (Chapter 3). Version 22 is a network that loses nothing on a bad line (Chapter 6). Version 23 runs other people's programs, and 24 keeps them in their box. Version 25 is an update that can always be undone (Chapter 7), 26 is a web browser that lays a page out as Chrome does, and 27 is that browser working through real sites: following links, running their scripts and searching Wikipedia (Chapter 6). Version 28 is sound in stereo, and in as well as out. Version 29 is Samantha answering with no network, and 30 is the Pi turning your speech into words by itself (Chapter 8). Version 31 will be Samantha working every app for you.

The 64-bit PC still needs its own `user/libjt` before the apps can run on it. After that comes a real PC starting from a USB stick, and the proof will be a photograph of its screen. `docs/ROADMAP.md` keeps the order. When those land, this chapter grows with them.

# Joshua Tree roadmap

Where it is going, and what has shipped. Open work only. Finished work is in the Shipped list and the GitHub releases. The loop's state and restart prompt are in `docs/LOOP-HANDOFF.md`.

## Roadmap

A freestanding kernel for i386 and the Raspberry Pi 4, no libc.

**Latest**: 15.0: a 64-bit PC.

<!-- NOTE: The **Latest** field is public-facing copy synced to the landing page's h1/eyebrow. Must read as a feature announcement ("Introducing X."), never a changelog line. Update alongside version bumps. tools/gen/inject-landing-headline.sh reads this line automatically. -->

**Model tags**: `[Haiku]` mechanical, known-correct shape. `[Sonnet]` feature work with a clear pattern to follow. `[Opus]` anything where a subtly wrong answer still boots fine: privilege isolation, register and stack layouts, wire-protocol bytes, memory-model changes. `[Joshua]` a design or scope call, not code.

Rules:
- Generated files (VERSION, landing/*) take main's side in a merge, then get regenerated.
- No keys on the public card. Flash only the dev card, and only when Joshua says it is in.
- Every X.0.0 ships a refreshed logo and UI.
- No number in landing or ad copy without a source.

### Version plan

Where this goes, one major version at a time. 1 to 15 have shipped (see Shipped). 16 to 20 each have a gate: the proof that the major is done. Joshua confirms each number. Past 20 it is a direction, not a schedule (in the details below).

- **11 to 15, shipped.** 11 a laptop. 12 macOS 27 parity. 13 Bluetooth. 14 graphics: the Pi's V3D draws the desktop. 15 a 64-bit PC: the x86-64 desktop boots through UEFI firmware. Its 15.x steps are still open (see Now).
- **16 On its own.** Nothing needs the Mac. Samantha calls the model from the Pi over its own HTTPS, with the key on the card. Speech-to-text and Spotify move onto the Pi, and `tools/claude-relay/` is deleted (issues 1227, 1195). Gate: the suite has no relay process anywhere, and `sam` answers on the board with the Mac off.
- **17 Every core.** The kernel schedules on all four Pi cores and every PC core, with per-core run queues and spinlocks (issues 1206, 1229). Gate: `smp test` passes with `-smp 4` on all three ports, then on the board.
- **18 Your files anywhere.** USB mass storage, FAT32 read and write, and apps loaded from disk as ELF files at run time (issues 1207, 1209, 1210). Gate: a stick formatted on a Mac mounts, and an app copied onto it runs.
- **19 Any screen.** Both HDMI ports, external displays, and every app sharp at 2x. Gate: two monitors on the Pi (board).
- **20 Poster redesign and themes.** A flat mid-century concert poster look (`docs/brand/v20-reference.jpg`): cream paper, blocks of cobalt and black, a red sun, a yellow moon, dots for clouds and stars, green land, one big serif face. Flat shapes only, no gradients, shadows or glass. The desktop by day, a dark mode by night. Three to five whole-system themes in Settings, the poster one first. Gate: Joshua signs off on the desktop, the dock, one app and the login screen on the board.
- **Mobile companion** (Joshua, 2026-12-02: "an iOS counterpart"). Not the 2027 phone port. A SwiftUI iPhone app that talks to the machine over Bluetooth and the local network, never through a Mac. It sets up Wi-Fi on a fresh card, runs `update`, syncs Notes, Calendar and files, mirrors the screen, and talks to Samantha. Its steps are minors. It takes the next major when its gate passes. Gate: a fresh Pi set up and updated from the phone alone, with no keyboard plugged in.
- **Goals with no number yet.** Each takes the next major when its gate passes, in whatever order they finish. Printers and scanners (IPP and eSCL; gate: the Mac's stub printer in QEMU, then a real printer). Power management that beats the laptop's stock OS on battery (gate: timed on the board). Three shipping devices, the dev kit, a laptop and a desktop (gate: a stranger buys and boots each one). No phone before 2027 (Joshua, 2026-11-15: "it's a computer not a phone").

<details><summary>21 to 100, a direction, not a schedule</summary>

- **21 to 30: an ecosystem**
  - 21 An SDK anyone can build apps with
  - 22 A package manager and updates for every app
  - 23 An app store
  - 24 Accounts and more than one person per machine
  - 25 Backups and restore
  - 26 Sync between your Joshua Tree devices
  - 27 Plugins for the desktop and for Samantha
  - 28 The first hundred apps by other people
  - 29 Localization into the top 25 languages
  - 30 Accessibility complete: screen reader, voice control, high contrast
- **31 to 40: Samantha grows up**
  - 31 You speak, she hears. Voice in, not just voice out
  - 32 She sees the screen and understands it
  - 33 She runs every app for you, end to end
  - 34 She remembers you, on the device, private
  - 35 She plans multi-step tasks and checks her own work
  - 36 Her face is a real-time, fully lip-synced video, on the device
  - 37 Custom characters: pick her face and voice, or make your own
  - 38 She learns from your corrections without the cloud
  - 39 Samantha for developers: she writes and ships apps with you
  - 40 Most people use Joshua Tree by talking
- **41 to 50: trust**
  - 41 A security audit by outsiders
  - 42 The kernel core formally verified
  - 43 Every app sandboxed with explicit permissions
  - 44 Encrypted disk by default
  - 45 Reproducible builds: anyone can prove the image matches the source
  - 46 A bug bounty
  - 47 Messaging, end to end encrypted
  - 48 Federated services you can host yourself
  - 49 Ten years of updates promised per device
  - 50 Trusted enough for banks and hospitals
- **51 to 60: pro tools**
  - 51 The terminal trades, through real brokers
  - 52 Research: fundamentals, filings, screeners
  - 53 A photo editor
  - 54 A music studio
  - 55 A video editor
  - 56 A full IDE
  - 57 A spreadsheet that runs a business
  - 58 A word processor that runs a publisher
  - 59 Design and 3D tools
  - 60 Professionals switch for the tools, not the novelty
- **61 to 70: scale**
  - 61 10,000 devices shipped
  - 62 An education edition for schools
  - 63 Fleet management for companies
  - 64 100 languages
  - 65 100,000 devices
  - 66 Manufacturing partners build their own Joshua Tree machines
  - 67 Joshua Tree certified hardware program
  - 68 A foundation to steward the OS
  - 69 A million devices
  - 70 Profitable on hardware alone
- **71 to 80: new shapes**
  - 71 The kitchen display: Samantha on the counter
  - 72 The car
  - 73 The watch
  - 74 Glasses
  - 75 One OS across all your devices, handing tasks between them
  - 76 Tiny embedded Joshua Tree for appliances
  - 77 Joshua Tree in space (a satellite or a rover payload)
  - 78 A home server edition
  - 79 Accessibility devices built on it
  - 80 Ten form factors, one kernel
- **81 to 90: it improves itself**
  - 81 Samantha writes most new code, reviewed
  - 82 Updates proven safe before they ship
  - 83 The OS tunes itself to your hardware
  - 84 Drivers written by Samantha from a chip's datasheet
  - 85 Every bug report fixed by Samantha within a day
  - 86 A verified compiler
  - 87 New apps generated from a sentence
  - 88 The OS explains every decision it makes
  - 89 People customize the OS by asking
  - 90 It keeps getting better on its own
- **91 to 100: the computer after the phone**
  - 91 10 million devices
  - 92 Talking replaces tapping for most people who use it
  - 93 100 million people
  - 94 Joshua Tree in every classroom that wants it
  - 95 The default OS on a major hardware brand
  - 96 A billion people
  - 97 The trillion dollar plan in the Money section, reached
  - 98 Fully open, fully verified, fully yours
  - 99 The next person builds their own OS on it
  - 100 A computer you talk to, that anyone can trust, that anyone can read

</details>

### Open work, by version

#### Now: 15.x

- **15.1, a 64-bit libjt and the apps** [Opus]. `user/libjt` is 32-bit only, so every ring-3 app still needs a 64-bit build (slice 4b). Check: `x86_64-ring3-check.py` plus the apps.
- **15.2, a real PC from USB** [Opus]. UEFI boot from a USB stick, USB keyboard and mouse, a disk, and one photo of the desktop on real hardware [Joshua]. Today this is proven only in QEMU.
- **Signed releases** [Joshua, once on the Mac]. Run `tools/release-key.sh`, then `tools/update-sign.sh` for the first signed release, since Pis trust CI's key only after that. Until then a Pi can't run `update`.
- **The 15 film.** Branch `film-15`, built with `tools/film/bump.py --major 15`, shipped on its own.

#### 16 On its own

- **Delete the Mac relay**, one step at a time [Opus]. (1) `sam`: the Pi calls the model over its own HTTPS. (2) Speech-to-text runs from the Pi. (3) Spotify through the Web API from the Pi. (4) YouTube: the Pi decodes the video itself. The big one. (5) The bench remote gives way to `gpu test` and on-Pi board tests. Check: a boot check with no relay reachable where `sam`, Spotify and the board self-tests still answer.
- **Samantha on the device** [Opus]. The `llm` command and a Samantha fallback are in. Still open: int8 weights for a small chat model (Qwen 0.5B class, under 1 GB) read from the card, its tokenizer, and a KV cache that fits 4 GB. The relay stays the default when the Mac answers. Check: `tools/checks/arm64-llm-check.py` on the real tokenizer and a fixed prompt.
- **`sam` takes about a minute on the board** [Sonnet]. The relay answers in seconds, so the time is elsewhere. Suspects: a fresh TLS handshake per question with no session resume, a dead baked `CLAUDE_HOST` (3 s plus two 1.5 s probes), and several full POSTs per question. Time each step with `ticks()` stamps on the UART first. Check: a stub-relay check that fails when a question costs more than one handshake.
- **Pi security** [Opus]. Verify the HTTPS clock, then drop the build-time clock bootstrap.

#### 17 Every core

- **The kernel on more than core 0** [Opus]. Cores 1 to 3 run app threads since 8.11.0 (`cores` in the Terminal), but the kernel, the drivers and the desktop still stay on core 0. Next: the USB, Bluetooth and Wi-Fi polling on core 1, behind locks. Then i386 and x86-64. Check: a two-core boot check where a busy app does not slow a key's echo.

#### 18 Your files anywhere

- **USB storage** [Opus]. Mass storage over the xHCI driver we have, so an external SSD or a stick mounts. Likely the fastest route to "files survive a reboot" too.
- **MBR and FAT32 on the Pi** [Sonnet]. `drivers/fat.c` is FAT16 from sector 0. A Pi SD card is an MBR table with a FAT32 boot partition, so the SD driver needs this to read the card it boots from.
- **FAT32, read and write** [Opus]. So a normal stick from another computer opens. Today the disk format is Joshua Tree's own.
- **ELF loader** [Opus]. Load ELF programs from disk at run time, so apps built by normal toolchains run, and apps can ship outside the kernel. First step to installable apps. POSIX calls (open, read, write, fork, exec) come with it as ports need them.
- **ext4, read-only** [Opus]. So a Linux-formatted stick or card can be opened. FAT stays the default.
- **AHCI for real SATA disks** [Opus], on the e1000 work below.
- **Install to disk** [Opus] from the USB stick, after 15.2.
- **Drop files from the Mac over Wi-Fi** [Sonnet]. A tiny upload server (plain HTTP PUT), no card swap.

#### 19 Any screen

- **Both HDMI ports** [Opus]. A second framebuffer through the mailbox display id, the desktop spanning or mirroring. Plus a Screen settings page (resolution, scale, which HDMI) saved on the card [Sonnet].
- **External displays on the PC** [Opus]. A second framebuffer (QEMU `-device secondary-vga`), the desktop across both, windows dragged between them. Needs per-window backing stores.
- **Every app sharp at 2x** [Sonnet]. Audit icons and small type at retina scale, the same bar as the retina polish rule.
- Gate: two monitors on the Pi (board).

#### 20 Poster redesign and themes

- **Every icon painted.** The 13 dock icons are painted, the rest are still flat. Burrow needs a new picture [Sonnet]. Fleet icons keep their own tile colour and share the squircle, edge and margin (`iconinset-check.py` measures the margins) [Sonnet].
- **Window chrome.** A 1px ink border, a hatched title bar, no shadows. Title bar buttons get proper proportions, and dock icon padding gets even spacing [Sonnet].
- **Typeface.** Proportional fonts beyond DejaVu, loaded from disk and picked in Settings. Reference from Joshua: a tight grotesque sans for body and headlines, one display face for titles, hairline rules, flat colour blocks. Sans only in the UI chrome [Sonnet].
- **Type QA.** Spacing, baselines and weights across Notes, the document app and the Terminal, every printable character, long lines, selection [Opus].
- **Boot.** The splash shows the full-resolution painted tree mark, with the badge drawn scanline by scanline. Lazy-load the boot image so it never shows pixelated [Haiku].
- **Dock polish.** No white rim on icons, smooth tray and icon corners, a hover label with a backing, Trash visibly empty or full [Sonnet].
- **Landing mark.** `landing/icon.svg`, the root `icon.svg` and the app `.icns` redrawn as the simplified tree [Haiku].

#### Later

No version yet. Grouped by area, roughly in priority order.

**Browser.** After the text browser: images (JPEG next), CSS layout (block and inline flow, colours, fonts), forms and cookies, then a small JavaScript engine (QuickJS, ported freestanding) with a DOM just big enough for the pages Joshua reads [Opus]. Rendered browse for JS pages: headless Chromium on the Mac now, QuickJS on the Pi later [Opus]. Browser bookmarks and history search are already in.

**Samantha.** Tools for every app: open, read and write Notes, Files, Calendar, Reminders, Weather and Stocks, a few apps a night [Sonnet]. Memory across boots and a richer chat app [Sonnet]. Lip-synced face: one lip-sync render cut into a viseme library, graded A+ on the face benchmark (best so far 55/100) [Sonnet]. A spoken hello when "Tap to boot" lifts the landing poster [Sonnet]. Customization by talking, with settings saved on disk [Opus]. Choice of model provider [Sonnet]. Samantha fixes her own bugs: a failing check becomes a draft PR she opens, gated on `tools/ci-local.sh` [Opus]. Joshua items: a Google project for mail sign-in, then sign in with Google in Mail [Joshua]; a live face (Simli or HeyGen) [Joshua]; a Higgsfield clip only after an explicit yes with the cost shown first [Joshua].

**Web demo voice.** Stream every stage, barge-in, one shared voice module, a per-session cost cap, reconnect on a dropped socket, Claude as the fallback [Sonnet]. Samantha back in the web demo, opt-in with `?samantha` until she works reliably [Sonnet].

**Apps.** Voice Memos, Solitaire, movie trim, Preview, a step sequencer, Docs (Notes as a word processor, saved as plain Markdown), Sheets (formulas, saved as CSV), Slides (a Markdown file as full-screen slides), a Bible app, Music equalizer, a video editor, a Maps app, Photos on i386, Messages, FaceTime, App Store, Podcasts, a Time Machine window over the snapshots [Sonnet, Opus]. Native ports of the fleet apps (Brick, Hagaki, Nimble, Sidewise, Wordroot, Intake, Curvely, Numen, Inkpress, Homeward, HomeQi, Dream, Costanza, Cadence, Tripwire) [Sonnet]. Stereo and 16-bit audio [Opus]. Ring-3 `cat`, `grep` and `calc` on `user/libjt` [Sonnet]. Settings and System Settings as their own apps [Sonnet]. Languages: every string in one table, a language picker, Latin-1 accents drawn [Sonnet].

**Desktop.** Per-window backing stores and input routed by focus [Opus]. Every app moved from a blocking loop to open, draw and key handlers [Opus]. Right-click menus, Files view options, file associations, drag and drop between apps [Sonnet]. Moveable dock, menu bar customization, a network panel, quick settings [Sonnet]. Split screen and picture-in-picture, clipboard history and an emoji picker, screen recording, game mode [Sonnet]. Start-style launcher you can customise [Sonnet]. Dock to the default macOS set: Music, Books, Clock, Calculator and Browser [Sonnet]. Polish from the Snow Leopard pass: Dock Exposé, Stacks for Downloads and Documents, hover on window buttons, full-text history, the Launchpad fade, Cmd+M [Sonnet]. Keyboard: Z in the other editors, and F find [Sonnet]. Wallpaper formats (WebP, AVIF) and a slideshow [Sonnet]. Dock magnify on the i386 desktop, to match the Pi [Sonnet]. Search: one box across apps, files, contacts and actions, through Samantha [Opus]. ARM framebuffer write-combining, a board-only test [Opus].

**Hardware.** Pi camera (CSI, about $25) and camera controls [Opus, Sonnet]. Touchscreen (DSI or USB, about $60) [Opus]. Ethernet through the GENET MAC [Opus]. A serial loader for new kernels over the wire [Opus]. Pi 5 with RP1 over PCIe [Opus]. Several saved Bluetooth devices, two LE links [Opus]. USB audio in, and AC97 or Intel HD Audio for real PCs [Opus]. Intel e1000 for wired PCs [Opus]. USB audio, Ethernet, a serial adapter and a Bluetooth adapter as class drivers [Sonnet]. I2C and SPI for sensors and small screens [Sonnet]. Power management: suspend, CPU scaling, low-power states [Opus]. Laptop lid close [Sonnet]. A Joshua Tree board, a CM5 carrier designed in KiCad [Joshua]. Trademark search and registration before the first boxes ship [Joshua]. A Board 1 mockup to A+ [Joshua].

**Network and security.** TLS 1.3 (BearSSL stops at 1.2), keep-alive, and TCP that survives a lost segment [Opus]. Self-update with a fallback kernel: a fake release that boots once and falls back [Opus]. The self-update loop: ask Claude, a draft PR, CI, the Pi pulls the kernel over Wi-Fi [Opus]. An SSH server with its own crypto [Opus]. ICMP, and a packet capture and port-scan toolbox [Sonnet]. Wi-Fi monitor mode, only if the firmware allows it, owner's network only [Opus]. A sandbox for untrusted apps with no network [Sonnet]. No memory both writable and executable, ASLR, and per-app promises (pledge and unveil) [Opus]. Verified boot: refuse a tampered kernel [Opus]. Gemini, IMAP for Mail, a speed test and a signal bar [Sonnet].

**Kernel and tests.** Bad-argument tests for every system call (bad pointers, huge lengths, closed handles) [Opus]. The mouse as a ring-3 program that the kernel can restart [Opus]. Profile the lag (issue #14) and window open, which is about 640 ms [Opus]. A graphical debugger, a hex editor and a system profiler [Opus, Sonnet]. A crash reporter window [Sonnet]. File tags and live queries [Opus]. A ports folder for outside C programs, Lua first [Sonnet]. A `joshuatree.local` name over mDNS [Sonnet]. Error handling audit: bad input in every field, full disk, missing disk, no network, each with a check [Opus]. Fast boot as a number on the landing page [Sonnet]. Reset to factory, guest mode, and ask-first permissions [Sonnet]. Tests: the last few `tools/checks/tmp-paths-baseline.txt` fixed paths, and slow-runner flakes [Sonnet]. Reduce local CI time without more concurrency [Sonnet].

**Graphics and games.** GPU 3D on the V3D, with Samantha's face as the first use [Opus]. Doom as the benchmark: full speed with sound, keyboard first, then gamepad. Freedoom data loads from disk, and the GPL source stays apart from the Apache tree [Opus]. USB gamepad [Sonnet]. An Atari-style console, homebrew games only [Opus]. A voxel building game as a native app [Sonnet]. Console emulators, NES first [Sonnet]. The first seconds after the Pi desktop appears take no keys: read the `boottime` steps on the board, then fix the slow one [Sonnet]. RISC-V as a fourth port [Opus].

**Landing and Joshua's calls.** The tour is silent after the intro, so Samantha speaks each stop [Sonnet]. Judge the live landing against the Plank landing [Joshua]. Reorder the landing toward apple.com/macos, with a sideways strip on a phone [Sonnet]. Accessibility: text size and high contrast [Haiku]. Landing polish: slower tour, device-frame chrome [Joshua]. Repost to r/osdev once the account has 5 karma (the launch roadmap in the labs repo) [Joshua]. Public APIs, plugins (a design pass first), AI agent accounts (too undefined to scope), and a boot-to-disk install with install-speed numbers [Joshua]. Performance: 100+ fps in every app [Joshua]. Claude phase 2: tools on the OS itself, after real TLS [Opus].

**Known limits to recheck.** `SYS_READFILE` reads with interrupts off, so loading mid-song can glitch the audio. Music and Movies live only in the Apps folder. Silent movie clips play about twice too fast on this QEMU build.

### Pi follow-ups
- Rendered browse, as above under Browser.

## Vision

A computer you talk to, that anyone can trust, that anyone can read. The version plan above is how it gets there.

## Session task queue
Feeds the landing page's "Where it's going" card automatically via `tools/gen/landing-roadmap.py`. Keep titles short, bold, and current. Each item also needs a `(plain: ...)` phrase right after the title, a few plain words a 20-year-old visitor would understand with zero dev background, that phrase is what actually shows on the landing page, never the dev title. Internal refactor work that a visitor has no way to try (nothing to click, nothing that looks different) uses `(plain: skip)`, which the generator drops from the card entirely instead of translating it into vague visitor-facing words.
1. **x86-64 slice 4b: a 64-bit libjt and the apps** (plain: every app on a 64-bit PC) [Opus]: 15.0 boots the desktop; the ring-3 apps still need a 64-bit `user/libjt`.
2. **x86-64 slice 5: a real PC from USB** (plain: Joshua Tree on a real PC from a USB stick) [Opus]: boot BOOTX64.EFI on real UEFI hardware.
3. **Every icon painted** (plain: icons that match) [Sonnet]: the 13 dock icons are painted, the rest are still flat; Burrow needs a new picture.
4. **Samantha back in the web demo** (plain: Samantha back in the demo) [Sonnet]: she is opt-in (`?samantha`) until she works reliably.
5. **Split the biggest files** (plain: skip) [Sonnet]: `landing/v86/embed.js` first, then `user/samantha.c`, `arch/arm64/ask.c`.
6. **Per-check QMP ports** (plain: skip) [Haiku]: parallel test runs stop colliding on fixed ports.
7. **Solitaire and Voice Memos** (plain: a card game and voice notes) [Sonnet]: from the Apps list.

## Landing roadmap summary
`tools/gen/landing-roadmap.py` reads this file's Session task queue and takes up to three open, numbered, bold task titles for the landing page's "Where it's going" card, skipping completed entries and escaping for HTML. `tools/checks/landing-roadmap-check.py` and `tools/gen/landing-roadmap.py --check` are the regression checks. A roadmap change triggers the landing deploy workflow, which regenerates the card before upload.

## Shipped

One line per major version. Each point release is in the GitHub releases and `git log`. The long write-ups from before this trim are in git history (`git show 35aa01cb:docs/roadmap-done.md`).

- **1.x, the base (2026)**: the phone shape, Samantha on a phone, touch and an on-screen keyboard.
- **3.0, Hold it (2026-10-12)**: the desktop on a real Raspberry Pi 4, with apps in user mode.
- **4.0, Many windows (2026-10-18)**: up to four apps at once, each with its own window, a fault ends only its own app.
- **5.0, Talk to it (2026-10-26)**: hold Space and talk to Samantha; she answers out loud and opens apps.
- **6.0, Yours (2026-10-26)**: accounts and sudo, home folders, snapshots and backups.
- **7.0, Online (2026-10-29)**: Wi-Fi without a restart, Blackcomb with pictures, Mail, CalDAV and a Bluetooth keyboard.
- **8.0, Build things (2026-11-01)**: an SDK, apps built and run on the Pi, a gate passed by an app built by someone other than Joshua, Code, and the painted Joshua tree mark.
- **9.0, The kit (2026-11-02)**: USB touch panels, the step-by-step Nimbus guide, and the software half of the kit.
- **10.0, Daily driver (2026-11-02)**: a screen reader, twelve languages, signed Software Update, and a security audit.
- **11.0, A laptop (2026-11-02)**: USB precision touchpads, sleep, and battery readout.
- **12.0, macOS 27 parity (2026-11-02)**: Spaces, Mission Control, Shortcuts, tab groups, Photos edits and parental controls.
- **13.0, Bluetooth (2026-11-02)**: Bluetooth headphones and keyboards on the Pi's own radio.
- **14.0, Graphics (2026-11-30)**: the Pi's V3D GPU draws the screen with `gpu present on`, falling back to the CPU on any error; `gpu test` checks every step on the Pi itself.
- **15.0, A 64-bit PC (2026-12-02)**: the x86-64 kernel boots through UEFI firmware (OVMF) to the desktop in `qemu-system-x86_64`, on a GOP framebuffer; `x86_64-uefi-check.py` proves it.

<h1 align="center">Joshua Tree</h1>

<p align="center">An operating system written from the boot code up: its own kernel, desktop and 38 apps, with no libc.<br>It runs on a Raspberry Pi 4, a 64-bit PC or in your browser. Free and open source.</p>

<p align="center">
  <img src="docs/brand/readme-desktop.png" width="100%" alt="The Joshua Tree desktop on a Raspberry Pi, on its Dunes wallpaper">
</p>

<p align="center">
  <a href="https://github.com/nulljosh/joshuatree/releases"><img src="docs/brand/badge-version.svg" alt="version"></a>
  <a href="https://github.com/nulljosh/joshuatree/actions/workflows/check.yml"><img src="https://github.com/nulljosh/joshuatree/actions/workflows/check.yml/badge.svg" alt="checks"></a>
  <a href="LICENSE"><img src="docs/brand/badge-license.svg" alt="license"></a>
</p>

## Try it

- **In your browser:** [joshuatree.jaybulb.com/?demo](https://joshuatree.jaybulb.com/?demo)
- **On a Raspberry Pi 4:** `tools/flash-pi.sh` ([steps](docs/GUIDE.md#raspberry-pi))
- **On a 64-bit PC:** `make -C arch/x86_64 efi` builds `BOOTX64.EFI` for UEFI firmware (runs in an emulator today; a USB stick is next)
- **Build it:** `brew install lld qemu`, then `make run`

## What's in it

- **Three ports:** i386, ARM64 for the Pi 4, and x86-64 on UEFI.
- **A desktop:** windows, a dock, Spotlight, Mission Control and Launchpad, in its own typeface.
- **On the Pi:** the GPU draws the desktop and apps run on all four cores, with Wi-Fi, Bluetooth keyboards and headphones, USB sticks, a second monitor and updates over the air. No Mac needed.
- **Themes:** Light, Dark, Auto, Midnight, Graphite or Contrast across the whole desktop, and every Pi app follows in light or dark.
- **Checked:** every feature has a permanent test, and every merge runs the full suite.

## What's new since 10

- **11:** laptops, USB touchpads and Sleep; Spaces, Mission Control, Shortcuts, tab groups in Blackcomb and Photos on the Pi.
- **12:** parental controls, and YouTube plays whole songs.
- **13:** Bluetooth headphones and keyboards, the Pi's GPU brought up by hand, installs from the web, auto lock, file encryption and a new look.
- **14:** the GPU draws the desktop.
- **15:** the 64-bit PC port boots to the desktop through UEFI, with glass dock icons, new wallpapers and Samantha on the Pi.
- **16:** no Mac needed: Samantha, voice and Spotify run from the Pi alone, and our apps (Epiphany, Keyrate, Toroid) catch up with their real versions.
- **17:** every core runs apps, `board` checks the Pi in one word, and an app on a stick runs from it.
- **18:** your files anywhere, a second monitor, the Poster wallpaper, Keyrate's drill, lessons, lengths, punctuation and your own text, Epiphany's price alerts, and the first themes: a dark menu bar, windows and dock, then Stocks and Reminders.
- **19:** any screen: every Pi app sharp at 2x, a second screen you can turn off, and dark Mail, Notes, Calendar, Weather, Music, Books, Photos, Files, Coda, Movies, Keyrate, the games, Spotlight, the Launchpad, the Clock, Brick, the Calculator, Settings, the login screen and the Browser, plus Vancouver Vice on the Pi, and apps that stay open behind Settings.
- **26:** a real browser, part one: Blackcomb lays pages out and draws them the way Chrome does, from styles and tables to images and form controls, checked against Chrome's own screenshots of ten saved pages.
- **25:** verified boot: a small first stage checks the kernel's signature on every start, refuses a changed one, and puts the last good kernel back when a new one fails to start. Proved in QEMU; the board is next.
- **24:** locked memory: every Pi app runs under promises its own code names, can unveil only the folders it needs, loads at a random address, and never has a page both writable and executable.
- **23:** ports: a small C library and Lua 5.4.7, built unchanged, whose own test suite passes on the Pi.
- **22:** a network you can lean on: TCP that survives lost packets, TLS 1.3 with resumption, keep-alive, and Intel e1000 wired Ethernet on PCs; 100 MB through a link that drops one packet in twenty arrives with the right SHA-256.
- **21:** a smooth desktop: a window dragged over the others moves its own pixels and redraws only what it uncovers (a step is about 20 times faster), and a key shows in the app within one frame, through a glyph cache every app's text shares.
- **20:** themes: Light, Dark, Auto, Midnight, Graphite and Contrast across the desktop, the dock, the menu bar, windows and the login screen, picked in Settings. Every Pi app follows in light or dark, and open apps turn live behind it.

## Docs

<img src="docs/architecture.svg" width="560" alt="Joshua Tree at a glance: where it runs, the layers, and Samantha">

<img src="docs/timeline.svg" width="420" alt="Joshua Tree's major versions, from first boot on August 31 to 21 on December 10, then 22 and 23">

[Guide](docs/GUIDE.md) · [Architecture](docs/ARCHITECTURE.md) · [Roadmap](docs/ROADMAP.md) · [Testing](docs/TESTING.md) · [Money](docs/MONEY.md)

## License

[Apache 2.0](LICENSE)

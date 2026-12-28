<h1 align="center">Joshua Tree</h1>

<p align="center">An operating system written from the boot code up, with no Linux and no libc.<br>It runs on a Raspberry Pi 4, a 64-bit PC or in your browser. Free and open source.</p>

<p align="center">
  <img src="landing/hero/readme.gif" width="100%" alt="Joshua Tree in use: files, Vancouver Vice in 3D, a checklist in Notes, Weather, a new event in Calendar, then Depths, Stocks and Chess">
</p>

<p align="center">
  <a href="https://github.com/nulljosh/joshuatree/releases"><img src="docs/brand/badge-version.svg" alt="version"></a>
  <a href="https://github.com/nulljosh/joshuatree/actions/workflows/check.yml"><img src="https://github.com/nulljosh/joshuatree/actions/workflows/check.yml/badge.svg" alt="checks"></a>
  <a href="LICENSE"><img src="docs/brand/badge-license.svg" alt="license"></a>
</p>

## Try it

- **On a Raspberry Pi 4:** write a card with `tools/flash-pi.sh` ([steps](docs/GUIDE.md#raspberry-pi)). After that it updates from Settings.
- **On a 64-bit PC:** `make -C arch/x86_64 efi` (tested in an emulator so far)
- **From source:** `brew install lld qemu`, then `make run`

## What's in it

- **Samantha**, an assistant who can hear and answer with no internet, on a Pi with 4 GB. Hold F5 and tell her to open, press, type, scroll, go back or close, and she does it, in any app. Her offline side is tested in an emulator so far.
- **Blackcomb**, a web browser with its own engine.
- **A desktop** with windows, a dock, search, themes and 37 apps. Files opens any file, whatever its name.
- **Its own kernel**, network, sound and Bluetooth, with a test for every feature.
- **Nimbus**, a small computer you can print and build around a Pi. [The plans](docs/GUIDE.md#nimbus) are free.

## Docs

[Book](docs/book/00-preface.md) · [Guide](docs/GUIDE.md) · [Architecture](docs/ARCHITECTURE.md) · [Roadmap](docs/ROADMAP.md) · [Testing](docs/TESTING.md) · [Credits](docs/CREDITS.md)

## License

[Apache 2.0](LICENSE). The open source parts and models it uses are in [Credits](docs/CREDITS.md). Built with Llama.

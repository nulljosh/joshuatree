<h1 align="center">Joshua Tree</h1>

<p align="center">An operating system written from the boot code up, with no Linux and no libc.<br>It runs on a Raspberry Pi 4, a 64-bit PC or in your browser. Free and open source.</p>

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
- **On a Raspberry Pi 4:** `tools/flash-pi.sh` writes the card ([steps](docs/GUIDE.md#raspberry-pi)). Updates are in Settings, About.
- **On a 64-bit PC:** `make -C arch/x86_64 efi` (UEFI; tested in an emulator so far)
- **Build it:** `brew install lld qemu`, then `make run`

## What's in it

- **Its own kernel** for the Pi 4, 64-bit PCs and i386.
- **Samantha**, the assistant. New in 30: she hears you and answers on the Pi itself, with no internet. Her two models are one 580 MB download in Settings, for a Pi with 4 GB. Tested in an emulator so far.
- **Blackcomb**, a web browser with its own engine. It runs a page's scripts, and its layout is held to Chrome's on ten saved pages.
- **A desktop** with windows, a dock, Spotlight, themes and 37 apps: Mail, Calendar, Notes, Music, Depths and more.
- **Sound** in stereo, in and out, with Bluetooth headphones on the Pi.
- **Tests** for every feature. Every merge runs them all.

## Docs

<img src="docs/architecture.svg" width="560" alt="Joshua Tree at a glance: where it runs, the layers, and Samantha">

[Guide](docs/GUIDE.md) · [Architecture](docs/ARCHITECTURE.md) · [Roadmap](docs/ROADMAP.md) · [Testing](docs/TESTING.md)

## Credits

Joshua Tree includes these open source parts:

- [BearSSL](https://bearssl.org): secure connections and random numbers (MIT)
- [stb_truetype](https://github.com/nothings/stb): reads font files (public domain)
- [minimp3](https://github.com/lieff/minimp3): plays MP3 files (CC0)
- [Lua](https://www.lua.org) and [QuickJS](https://github.com/bellard/quickjs): the languages the Pi can run (MIT)
- [musl](https://musl.libc.org): its maths functions, for programs ported to the Pi (MIT)
- [Qwen2.5-0.5B-Instruct](https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct): the model Samantha answers with offline (Apache 2.0)
- [Moonshine](https://github.com/moonshine-ai/moonshine): the model she hears with (MIT)
- [MET Norway](https://www.met.no/en) and [Open-Meteo](https://open-meteo.com): the forecasts in Weather, through [Stormy](https://stormy.jaybulb.com) (CC BY 4.0)
- [v86](https://github.com/copy/v86): the PC emulator behind the browser demo (BSD)
- [three.js](https://threejs.org): 3D on the website (MIT)
- [Inter](https://rsms.me/inter/), which Tree Sans is built from, and [Noto Sans](https://fonts.google.com/noto) (SIL Open Font License)

## License

[Apache 2.0](LICENSE)

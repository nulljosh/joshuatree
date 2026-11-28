# 7. Updating itself

Every change merged to the repository becomes a release on GitHub, and a Pi can install it from Settings or the Terminal.

## What a release holds

The release job builds the Pi's `kernel8.img` and attaches it with `version.txt`, which names the version and one line about it. The Pi's `update` command reads that first and offers the release only when it is newer than what is running.

## Trust

The Pi never installs an image just because it downloaded one. `arch/arm64/update.c` fetches `kernel8.img` and `kernel8.sig` from that version's own release and checks the signature before it writes a byte. A wrong signature changes nothing.

## Trying it safely

A new kernel is staged beside the old one, and the Pi restarts into it once with the firmware's try-boot. Only when the new kernel comes up healthy does it become the default; otherwise the next restart is the old kernel again.

## When the image got too big

In 13.27 the new painted icons and wallpaper pushed `kernel8.img` past the 4 MB a Pi can fetch, and two releases went out with no Pi kernel at all. The fix stored the two biggest pictures deflated, and a check now builds the image on every pull request and fails if it grows past the limit again.

## Summary

Updates are fetched, verified, tried once and only then kept. Next, Samantha.

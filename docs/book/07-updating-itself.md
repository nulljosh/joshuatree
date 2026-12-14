# 7. Updating itself

Every change accepted into Joshua Tree becomes a **release** on GitHub, a numbered version anyone can download. A Pi can install it from Settings or from Terminal.

## What a release holds

The release job builds the Pi's `kernel8.img` and attaches it, along with `version.txt`, a tiny file holding the version number and one line about what changed. The Pi's `update` command reads that file first, and offers the release only if it is newer than what is running.

## Trust

The Pi never installs a kernel just because it downloaded one. `arch/arm64/update.c` fetches `kernel8.img` and its signature, `kernel8.sig`, from that version's own release, and checks the signature before it writes a single byte. If the signature is wrong, nothing changes.

![An update is read, fetched, verified and tried once before it is kept.](art/update.svg)

The signature is the same kind as an app's in Chapter 4, made over the kernel under the name `os.image`. App names can't contain a dot, so no signed app can ever pass itself off as a signed kernel.

Two keys may sign a kernel. The **app key** lives on Joshua's Mac and also signs the apps in the store. The **release key** is held as a secret by GitHub's release job, which signs each new `kernel8.img` the moment it is built, so an update needs no step on the Mac. The release key is trusted for the kernel only. `appsig_os_ok` accepts either key. `appsig_ok`, the check every app goes through, accepts the app key alone. So the release job can ship the system but never an app.

**Listing 7-1:** The gate in `arch/arm64/update.c` (abridged)

```c
if (!fetch_image(&img, &il, why)) { ... return; }
...
st = get(UPDATE_DL, latest, "kernel8.sig", &sig, &sl);
if (st != 200 || !sig || sl > SIG_MAX
    || !appsig_os_ok(img, il, (const unsigned char *)sig, sl)) {
    fail(...);   /* nothing is written unless it is signed */
    uart_puts("update: refused\n");
    heap_release(mark);
    return;
}
```

Everything before this point only reads. Everything after it writes to the card. That one `if` is the whole border. `st != 200` means the signature did not come (200 is the web's "OK"). A missing signature, one too big, or one that doesn't match: they all end the same way, with `update: refused` on the serial port and the card untouched.

`UPDATE_DL` and `latest` build a web address for that exact version's release, never for "whatever is newest right now". If a new release appeared halfway through the download, the Pi still can't end up with one version's kernel and another version's signature.

## Trying it safely

The new kernel is placed next to the old one, and the Pi restarts into it once, using the firmware's **try-boot**: a one-time test start. Only if the new kernel comes up healthy does it become the one the Pi always starts. If anything goes wrong, the next restart is the old kernel again. A bad update can't leave you with a dead computer.

Version 24.1 starts to move that safety net into Joshua Tree's own hands, with a small **bootloader** called jtboot that runs before the kernel. It checks the kernel's signature every time the computer starts, not only when an update arrives, so a kernel with even one byte changed on the card is never run. If the kernel fails the check, jtboot starts the last good one. A new kernel gets one try; if it never finishes starting, jtboot puts the old one back on the next start. Version 24.2 builds jtboot for the Pi too, and it starts the real Pi kernel in QEMU's model of the board. Version 25 finishes the job in QEMU: an update on a card that jtboot starts from keeps the running kernel as the fallback, writes the new one in its place, and lets jtboot give it its one try. Until it has been tried on a real card, the Pi still relies on the firmware's try-boot.

## When the image got too big

In version 13.27, new painted icons and a new wallpaper pushed `kernel8.img` past the 4 MB a Pi could then download in one go (`RAW_MAX` in Chapter 6 was 4, not 6). Two releases went out with no Pi kernel at all. The fix stored the two biggest pictures squeezed. Now a check builds the image for every proposed change and fails if it grows past the limit again. A mistake became a rule. Version 15.2.2 raised the limit to 6 MB, and the check moved with it.

Wi-Fi is not a cable, and a 5 MB download can break half way. Until version 26.20.0 the Pi threw away what it had and gave up. Now it keeps every byte that arrived and asks the server for the rest only, with a line that says where to start: `Range: bytes=3145728-`. The signature still has the last word. It covers the whole file, so a piece that went missing or came twice would be refused.

> **Try it yourself** Open Settings, About and press Check for Updates. It says whether a newer release is out, and Update and Restart puts it on, with a bar to show how far the download is.

## Summary

Updates are fetched, checked, tried once and only then kept. Next, Samantha.

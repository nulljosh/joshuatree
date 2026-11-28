# 7. Updating itself

Every change merged to the repository becomes a release on GitHub, and a Pi can install it from Settings or the Terminal.

## What a release holds

The release job builds the Pi's `kernel8.img` and attaches it with `version.txt`, which names the version and one line about it. The Pi's `update` command reads that first and offers the release only when it is newer than what is running.

## Trust

The Pi never installs an image just because it downloaded one. `arch/arm64/update.c` fetches `kernel8.img` and `kernel8.sig` from that version's own release and checks the signature before it writes a byte. A wrong signature changes nothing.

![An update is read, fetched, verified and tried once before it is kept.](art/update.svg)

The signature is ECDSA over the image, under the name `os.image`. No app name can contain a dot, so no signed app can ever pass as a signed kernel.

Two keys may sign a kernel. One is the app key, which lives on Joshua's Mac and also signs the apps in the store. The other is the release key: GitHub's release job holds it as a secret and signs each new `kernel8.img` the moment it is built, so an update needs no step on the Mac. The release key is trusted for the kernel only. `appsig_os_ok` takes either key; `appsig_ok`, the check every app goes through, takes the app key alone, so the release job can ship the system but never an app.

**Listing 7-1:** The gate in `arch/arm64/update.c` (abridged)

```c
int st = get(UPDATE_DL, latest, "kernel8.img", &img, &il);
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

Everything before this point only reads. Everything after it writes to the card. The `if` is the whole boundary: a missing signature, an oversized one or a wrong one all end the same way, with `update: refused` on the serial port and the card untouched. `UPDATE_DL` and `latest` build a URL to that exact version's release, never to "latest", so a release published halfway through cannot mix one version's image with another's signature.

## Trying it safely

A new kernel is staged beside the old one, and the Pi restarts into it once with the firmware's try-boot. Only when the new kernel comes up healthy does it become the default; otherwise the next restart is the old kernel again.

## When the image got too big

In 13.27 the new painted icons and wallpaper pushed `kernel8.img` past the 4 MB a Pi can fetch, and two releases went out with no Pi kernel at all. The fix stored the two biggest pictures deflated, and a check now builds the image on every pull request and fails if it grows past the limit again.

> **Try it yourself** Type `update` in the Terminal. It tells you whether a newer release is out and opens Software Update if there is one.

## Summary

Updates are fetched, verified, tried once and only then kept. Next, Samantha.

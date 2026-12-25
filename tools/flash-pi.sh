#!/bin/bash
# Puts Joshua Tree on a microSD card for a Raspberry Pi 4.
#
# No Raspberry Pi OS needed. The Pi's firmware boots any kernel8.img it
# finds on a FAT32 card next to its own five boot files, so this script
# builds ours, fetches those five from the official raspberrypi/firmware
# repo, copies tools/pi-config.txt over as config.txt, and copies the lot
# onto the card. First done by hand on 2026-10-06; this is that session
# as a script. tools/checks/flash-pi-check.sh covers it.
#
# Usage: tools/flash-pi.sh [/Volumes/CARD]
# With no argument it looks for exactly one mounted FAT volume on an
# external disk. It never formats anything: a fresh card is already
# FAT32, and for a used one `diskutil eraseDisk FAT32 PI MBRFormat diskN`
# first. An existing kernel8.img or config.txt on the card is kept as
# .bak before it is replaced.
#
# FLASH_PI_FW=dir uses firmware files already in dir (the check uses
# this, no network). FLASH_PI_KJV=file is the same for the Bible's text.
# FLASH_PI_NO_EJECT=1 leaves the card mounted.
set -euo pipefail
cd "$(dirname "$0")/.."

CARD="${1:-}"
if [ -z "$CARD" ]; then
    # ponytail: macOS only for auto-detect; Linux passes the mount point.
    found=()
    for v in /Volumes/*; do
        info=$(diskutil info "$v" 2>/dev/null) || continue
        echo "$info" | grep -q 'File System Personality: *.*FAT' || continue
        echo "$info" | grep -q 'Device Location: *External' || continue
        found+=("$v")
    done
    [ "${#found[@]}" = 1 ] || { echo "found ${#found[@]} external FAT volumes; pass the card's mount point, e.g. tools/flash-pi.sh \"/Volumes/NO NAME\"" >&2; exit 1; }
    CARD="${found[0]}"
fi
[ -d "$CARD" ] || { echo "$CARD is not mounted" >&2; exit 1; }
echo "flashing $CARD"

JT_WIFI_DEV=1 make -B -C arch/arm64 pi >/dev/null   # JT_WIFI_DEV: this card joins our network; release builds never carry it   # -B: the Makefile does not track headers

FW="${FLASH_PI_FW:-build/pifw}"
FILES="bootcode.bin start4.elf fixup4.dat bcm2711-rpi-4-b.dtb"   # no overlay: Bluetooth keeps the PL011 (arch/arm64/bt.c)
missing=0; for f in $FILES; do [ -s "$FW/$f" ] || missing=1; done
if [ "$missing" = 1 ]; then
    # All four from one fetch, into a temp dir, moved in only when every one
    # landed: a dropped download never leaves a half file in the cache, and
    # start4.elf and fixup4.dat always come from the same firmware release.
    B=https://github.com/raspberrypi/firmware/raw/stable/boot
    tmp=$(mktemp -d)
    for f in $FILES; do curl -sSfL --retry 5 --retry-all-errors -o "$tmp/$f" "$B/$f"; done
    rm -rf "$FW"; mkdir -p "$(dirname "$FW")"; mv "$tmp" "$FW"
fi

# 30.38.0: the King James Bible for Books, Project Gutenberg's plain text (eBook 10) with its licence inside, fetched once into
# build/ and never committed. No network, or a page that is not the book, and the card goes without: the flash carries on.
KJV="${FLASH_PI_KJV:-build/books/KJV.TXT}"
if [ ! -s "$KJV" ] && [ -z "${FLASH_PI_KJV:-}" ] && [ ! -e "$CARD/JT/BOOKS/KJV.TXT" ]; then
    tmp=$(mktemp)
    if curl -sSfL --retry 3 --max-time 180 -o "$tmp" https://www.gutenberg.org/cache/epub/10/pg10.txt \
        && [ "$(wc -c < "$tmp")" -gt 4000000 ] && [ "$(wc -c < "$tmp")" -le 6291456 ] && grep -q '^1:1 In the beginning' "$tmp"; then
        mkdir -p "$(dirname "$KJV")"; mv "$tmp" "$KJV"
    else
        rm -f "$tmp"
    fi
fi

tools/wifi-fw.sh   # CYW43455 firmware into build/wifi-fw/, baked into kernel8.img by the pi target
tools/bt-fw.sh     # its Bluetooth patch into build/bt-fw/, the same way
for f in kernel8.img config.txt; do [ -f "$CARD/$f" ] && cp "$CARD/$f" "$CARD/$f.bak"; done
cp -R "$FW"/. "$CARD"/
cp arch/arm64/kernel8.img "$CARD"/kernel8.img
cp tools/pi-config.txt "$CARD"/config.txt
# 13.19.0: the keys go on the card too (tools/gen/card-keys.py): Wi-Fi, Samantha's service and the Spotify login, so a
# signed release image, which carries none of them, keeps joining the network after `update install`.
mkdir -p "$CARD"/JT
python3 tools/gen/card-keys.py "$CARD"/JT
# 2.66: Books' library, JT/BOOKS/ on the card. One public domain sample, The Yellow Wallpaper, with its
# Project Gutenberg licence inside the file. Make Something Wonderful is not bundled (not public domain):
# drop your own copy on the card as JT/BOOKS/JOBS.TXT (docs/GUIDE.md).
mkdir -p "$CARD"/JT/BOOKS
cp tools/books/YELLOW.TXT "$CARD"/JT/BOOKS/YELLOW.TXT
if [ -e "$CARD"/JT/BOOKS/KJV.TXT ]; then :   # a copy already there is never touched
elif [ -s "$KJV" ]; then cp "$KJV" "$CARD"/JT/BOOKS/KJV.TXT
else echo "the Bible is not on the card (it could not be downloaded): flash again with a network, or copy one to JT/BOOKS/KJV.TXT"; fi

# 3.7.7: Music's library, JT/MUSIC/. Music on a fresh card showed nothing, so when the folder holds no .WAV or .MP3 it gets the
# self-made sample HELLO.WAV (tools/gen/sample-song.py, 16 s, three voices). A card with songs is never touched.
mkdir -p "$CARD"/JT/MUSIC
if ! ls "$CARD"/JT/MUSIC 2>/dev/null | grep -qi '\.\(wav\|mp3\)$'; then
    python3 tools/gen/sample-song.py "$CARD"/JT/MUSIC/HELLO.WAV
fi

# 6.94.0: plankc on the card, so Samantha's apps ([[app NAME]]) are built on the Pi with no Mac: JT/APPS/PLANKC.APP, signed
# here with Joshua's key, and its runtime as JT/PLANKC/RT.PK. Without Plank the card goes without, and she
# says she cannot build apps. 7.1.0: without the key (anyone's card but Joshua's, landing/sdk.html) plankc goes on unsigned, so an admin
# runs it, or anyone on a Pi with no accounts. JT_APP_KEY names another key file (tools/checks/flash-pi-check.sh).
pc_tmp=$(mktemp -d)
if tools/plankapp.sh --plankc user/plankc/plankc.pk "$pc_tmp/PLANKC.APP" >/dev/null 2>&1; then
    mkdir -p "$CARD"/JT/APPS "$CARD"/JT/PLANKC
    rm -f "$CARD"/JT/APPS/PLANKC.SIG   # an old signature beside a new image would be refused every time
    cp "$pc_tmp/PLANKC.APP" "$CARD"/JT/APPS/
    cp user/plankc/rt.pk "$CARD"/JT/PLANKC/RT.PK
    cp store/code.pk "$CARD"/JT/CODE.PK   # 6.98.1: Code's own source, so the board builds its editor itself (docs/TESTING.md, step 8)
    if tools/signapp.sh "$pc_tmp/PLANKC.APP" "${JT_APP_KEY:-}" >/dev/null 2>&1; then
        cp "$pc_tmp/PLANKC.SIG" "$CARD"/JT/APPS/
        echo "plankc on the card, signed: Samantha's apps build on the Pi"
    else
        echo "plankc on the card, unsigned (no signing key): an admin runs it"
    fi
else
    echo "plankc not on the card (no Plank): Samantha's apps build on the Mac"
fi
rm -rf "$pc_tmp"

command -v dot_clean >/dev/null && dot_clean -m "$CARD"
if [ "${FLASH_PI_NO_EJECT:-}" = 1 ]; then :
elif [ "$(uname -s)" = "Darwin" ]; then diskutil eject "$CARD"; else /bin/sync; fi
echo "flashed $(wc -c < arch/arm64/kernel8.img | tr -d ' ') byte kernel8.img"

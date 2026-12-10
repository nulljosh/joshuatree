#!/bin/bash
# 20.0.3: QEMU, ld.lld and mtools on a Mac with no Homebrew and no admin password (the shared iMac: macOS 13, Intel), so
# `make -C arch/arm64 run-desktop` and the checks run here. Homebrew no longer ships Intel Mac builds of QEMU or lld, so:
# conda-forge's glib, pixman, slirp, dtc, ninja, pkg-config, ld.lld and Pillow go in ~/.local/jt-env (micromamba, one
# file), and QEMU 10.2 (11 wants a newer macOS) is built from qemu.org's source into ~/.local/qemu, about 30 minutes on 3
# cores. Everything lands in ~/.local; ~/.local/bin gets the links. Run it again to finish an interrupted build.
# Usage: tools/mac-qemu.sh   then put ~/.local/bin first on PATH. docs/GUIDE.md, "The desktop on a Mac".
set -euo pipefail
L=$HOME/.local E=$HOME/.local/jt-env Q=10.2.4 M=4.0.50
mkdir -p "$L/bin" "$L/src"
cd "$L/src"
case "$(uname -m)" in x86_64) MM=osx-64 ;; arm64) MM=osx-arm64 ;; *) echo "mac-qemu: a Mac only" >&2; exit 1 ;; esac
if [ ! -x "$L/bin/micromamba" ]; then
  curl -fsSL "https://micro.mamba.pm/api/micromamba/$MM/latest" -o mm.tar.bz2
  tar -xjf mm.tar.bz2 bin/micromamba && mv bin/micromamba "$L/bin/" && rmdir bin && rm mm.tar.bz2
fi
[ -d "$E" ] || MAMBA_ROOT_PREFIX=$L/micromamba "$L/bin/micromamba" create -y -q -p "$E" -c conda-forge \
  glib pixman libslirp dtc ninja pkg-config lld pillow python=3.12 zlib
export PATH=$E/bin:$PATH PKG_CONFIG_PATH=$E/lib/pkgconfig
if [ ! -x "$L/qemu/bin/qemu-system-aarch64" ]; then
  [ -f qemu-$Q.tar.xz ] || curl -fsSLO https://download.qemu.org/qemu-$Q.tar.xz
  [ -d qemu-$Q ] || tar -xJf qemu-$Q.tar.xz
  mkdir -p qemu-$Q/build && cd qemu-$Q/build
  [ -f build.ninja ] || ../configure --prefix="$L/qemu" --python="$E/bin/python3.12" \
    --target-list=aarch64-softmmu,i386-softmmu,x86_64-softmmu --enable-cocoa --enable-slirp --enable-fdt=system \
    --disable-docs --disable-werror --disable-gtk --disable-sdl --disable-tools --disable-capstone \
    --extra-cflags="-I$E/include" --extra-ldflags="-L$E/lib -Wl,-rpath,$E/lib"
  nice -n 10 make -j3 && make install
  cd "$L/src"
fi
for b in qemu-system-aarch64 qemu-system-i386 qemu-system-x86_64; do ln -sf "$L/qemu/bin/$b" "$L/bin/$b"; done
ln -sf "$E/bin/ld.lld" "$L/bin/ld.lld"
if [ ! -x "$L/bin/mcopy" ]; then   # mtools: the FAT card images the checks write
  [ -f mtools-$M.tar.gz ] || curl -fsSLO https://ftp.gnu.org/gnu/mtools/mtools-$M.tar.gz
  [ -d mtools-$M ] || tar -xzf mtools-$M.tar.gz
  (cd mtools-$M && ./configure --prefix="$L" --disable-floppyd >/dev/null && nice -n 10 make -j3 >/dev/null && make install >/dev/null)
fi
"$L/bin/qemu-system-aarch64" --version | head -1
"$L/bin/ld.lld" --version
"$L/bin/mcopy" --version | head -1
echo "mac-qemu: done. Put ~/.local/bin first on PATH, then: make -C arch/arm64 run-desktop"

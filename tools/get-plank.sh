#!/bin/sh
# Plank at the commit Joshua Tree builds with, cloned into DIR: tools/get-plank.sh DIR (then PLANK=DIR/plank.py, and uv on the path).
# check.yml's checks and release.yml's plankc use the same one.
set -e
[ -n "$1" ] || { echo "usage: tools/get-plank.sh DIR"; exit 1; }
for try in 1 2 3; do git clone -q https://github.com/nulljosh/plank "$1" && break; rm -rf "$1"; [ $try = 3 ] && exit 1; sleep 5; done
git -C "$1" checkout -q c3679ca8989ada3483429e25a62e0da2c92c622e

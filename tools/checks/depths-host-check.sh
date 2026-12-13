#!/bin/bash
# Depths on the host (26.16.0): tools/fuzz-host/depths_host.c builds user/depths.c whole under ASan and UBSan, holds its
# rules to cases (textures, lit floors, keys and locked doors, two levels, pickups, three kinds of creature, bolts, the
# death screen, the minimap), then plays 60000 random steps at two window sizes.
# Discriminating: a door that opens without the key, flat walls, a brute down in one shot or a bolt through a wall each
# fail a named case.
set -e
cd "$(dirname "$0")/../.."
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
clang -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -w -Iuser -o "$dir/depths-host" tools/fuzz-host/depths_host.c
ASAN_OPTIONS=detect_leaks=0 "$dir/depths-host"

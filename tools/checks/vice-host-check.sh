#!/bin/bash
# Vancouver Vice's money and shops on the host (26.10.0): tools/fuzz-host/vice_host.c builds user/vice.c whole under
# ASan and UBSan, holds cash drops, the gun store and the respray to their rules, then plays 60000 random ticks.
# Discriminating: a respray that ignores a watching cruiser, a counter open off its ring, or a shot walker paying at
# once each fail a named case.
set -e
cd "$(dirname "$0")/../.."
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
clang -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -w -Iuser -o "$dir/vice-host" tools/fuzz-host/vice_host.c
ASAN_OPTIONS=detect_leaks=0 "$dir/vice-host"
# 26.13.0: a second random play from another seed (VICE_SEED); seeds 1 to 20 passed when it was added.
VICE_SEED=7 ASAN_OPTIONS=detect_leaks=0 "$dir/vice-host"

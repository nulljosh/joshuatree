#!/bin/bash
# Samantha's lips, jaw and lids on the host (30.18.0): tools/fuzz-host/face_host.c moves her real portrait with
# arch/arm64/face_warp.h under ASan and UBSan. Discriminating: until 30.18.0 an open mouth was faded in over the closed one;
# do that again and "the same lip" fails; a mover that touches more than console.c repaints fails "nothing outside".
set -e
cd "$(dirname "$0")/../.."
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
S="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined"
clang $S -w -Itools/jpeg-host -Idrivers -c -o "$dir/jpeg.o" drivers/jpeg.c & jpeg=$!
clang $S -Wall -Wextra -c -o "$dir/face.o" tools/fuzz-host/face_host.c
wait $jpeg
clang $S -o "$dir/face-host" "$dir/face.o" "$dir/jpeg.o"
ASAN_OPTIONS=detect_leaks=0 "$dir/face-host"

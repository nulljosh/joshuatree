#!/bin/bash
# 26.17.2: which Pi console lines stay off the screen (arch/arm64/con_noise.h), on the host.
set -e
cd "$(dirname "$0")/../.."
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
cc -std=c11 -Wall -Wextra -Werror -o "$dir/con-noise" tools/fuzz-host/con_noise_host.c
"$dir/con-noise"

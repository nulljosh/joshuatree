#!/bin/sh
# 26.9.0: fuzzes arch/arm64/web.c, the drawn page's state (clicks, toggles, typed text), on the host under ASan and UBSan
# (tools/fuzz-host/fuzz_web.c) over the real engine: generated pages of forms and mutated tools/web/pages, each clicked,
# toggled and typed into hundreds of times. Holds it to what a person sees: the clicked radio is the one drawn in its
# group, a box clicked twice is as it was, a select clicked once per option is back where it began, typed text is drawn.
# Found 26.8.0 dropping radios once 32 had been recorded and a field stuck after 2 KiB of retyping. Seconds, no QEMU.
set -e
cd "$(dirname "$0")/../.."
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
clang -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -w -DTTF_HOST_BUILD -Itools/ttf-host -Idrivers \
    -Iarch/arm64 -o "$dir/web-fuzz" tools/fuzz-host/fuzz_web.c drivers/dom.c drivers/css.c drivers/layout.c drivers/paint.c \
    drivers/webtext.c drivers/ttf.c -lm
export ASAN_OPTIONS=detect_leaks=0
"$dir/web-fuzz" tools/web/pages/*/index.html
# 26.9.1: a second fixed seed (JT_SEED) reaches a select whose first option has no text, which layout.c drew as the
# next option's text while web.c's clicks counted from the empty one; the default seed never picks it.
JT_SEED=9 "$dir/web-fuzz" tools/web/pages/*/index.html

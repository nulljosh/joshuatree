#!/bin/bash
# i386 app stack frames (26.16.2). On the PC build a ring-3 app gets one 4 KB stack page, the page right after its
# 128 KB image window (kernel/exec.h, JT_USER_STACK_TOP), and nothing faults when it runs off the bottom: the
# overflow lands in the unused tail of the image window and corrupts nothing visible until the binary grows into it.
# Depths 26.16.0 did exactly that, a 4548-byte frame in load() from light_up()'s scratch arrays. This builds every
# i386 app the Makefile links with its real flags plus -fstack-usage and fails on any one function frame over 3 KB,
# which leaves at least 1 KB for the callers and system call frames above it.
# Discriminating: put light_up()'s arrays back on the stack and Depths' load() fails at 4548 bytes.
set -e
cd "$(dirname "$0")/../.."
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
LIMIT=3072
apps=$(grep -oE '^user/[a-z0-9_]+\.bin:' Makefile | sed 's#^user/##; s#\.bin:$##' | sort -u)
n=0; bad=0; worst=0; worstf=""
for a in $apps; do
    [ -f "user/$a.c" ] || continue
    clang -target i386-unknown-none -ffreestanding -fno-stack-protector -fno-pic -mno-sse -mno-mmx -Os \
        -Ithird_party/minimp3 -Iuser -w -fstack-usage -c "user/$a.c" -o "$dir/$a.o"
    n=$((n + 1))
    while IFS=$'\t' read -r fn size kind; do
        if [ "$size" -gt "$worst" ]; then worst=$size; worstf=$fn; fi
        if [ "$size" -gt "$LIMIT" ]; then echo "FAIL: $fn uses $size bytes of stack in one frame, over $LIMIT; the i386 user stack is one 4 KB page"; bad=1; fi
    done < "$dir/$a.su"
done
[ "$n" -ge 30 ] || { echo "FAIL: only $n i386 apps found in the Makefile"; exit 1; }
[ "$bad" = 0 ] || exit 1
echo "PASS: $n i386 apps, every stack frame at most $LIMIT bytes (largest $worst, $worstf)"

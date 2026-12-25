#!/bin/bash
# Vancouver Vice's money and shops on the host (26.10.0): tools/fuzz-host/vice_host.c builds user/vice.c whole under
# ASan and UBSan, holds cash drops, the gun store and the respray to their rules, then plays 60000 random ticks.
# Discriminating: a respray that ignores a watching cruiser, a counter open off its ring, or a shot walker paying at
# once each fail a named case.
set -e
cd "$(dirname "$0")/../.."
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
# 30.17.0: the people and cars are JPEGs, opened by the real drivers/jpeg.c (built with tools/jpeg-host's stand-in heap).
S="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -w"
clang $S -Itools/jpeg-host -Idrivers -c -o "$dir/jpeg.o" drivers/jpeg.c
clang $S -Iuser -o "$dir/vice-host" tools/fuzz-host/vice_host.c "$dir/jpeg.o"
# 30.22.1: its window says the game's whole name: appwin.c's app_title, cut out and run.
{ echo '#include <string.h>
struct user_app { const char *name; };'; sed -n '/^static void app_title(/,/^}/p' arch/arm64/appwin.c
echo 'static int is(const char *n, const char *w) { struct user_app a = {n}; char t[16]; app_title(&a, t); return !strcmp(t, w); }
int main(void) { return !(is("vice", "Vancouver Vice") && is("hohohorde", "Ho Ho Horde") && is("finder", "Files") && is("hamurabi", "Hamurapi") && is("calendar", "Calendar")); }'; } > "$dir/title.c"
clang $S -o "$dir/title" "$dir/title.c" && "$dir/title" || { echo "FAIL: app_title: a window has the wrong name"; exit 1; }
# 26.13.0: a second random play from another seed (VICE_SEED), beside the first since 30.17.0; seeds 1 to 20 passed when it was added.
export ASAN_OPTIONS=detect_leaks=0
VICE_SEED=7 "$dir/vice-host" > "$dir/7.log" 2>&1 & second=$!
"$dir/vice-host"
wait $second || { cat "$dir/7.log"; exit 1; }
cat "$dir/7.log"

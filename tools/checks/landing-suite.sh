#!/usr/bin/env bash
# The landing's checks, four at a time. One after another they took 7 and a half minutes, most of it three checks waiting for the
# demo to boot, so a line of CSS took ten minutes to merge (30.13.0). Each serves the page on a port of its own, so they do not
# meet. One that fails is run once more alone at the end: the ones that boot the demo are timed, and a busy runner is slow.
# Usage: tools/checks/landing-suite.sh [all]   (from anywhere; without `all`, only what a kernel change needs)
cd "$(dirname "$0")/../.." || exit 1
list="node tools/checks/landing-specs-footer-check.mjs
node tools/checks/demochat-check.mjs
node tools/checks/facespeak-demo-check.mjs
node tools/checks/cursorglide-check.mjs
timeout 120s node tools/checks/mobile-audio-check.mjs"
[ "$1" = all ] && list="node tools/checks/landing-demo-ui-check.mjs
node tools/checks/headline-sync-check.mjs
node tools/checks/hero-poster-check.mjs
$list
node tools/checks/hero-contrast-check.mjs
node tools/checks/democrisp-check.mjs
node tools/checks/landing-layout-check.mjs
node tools/checks/landing-build-film-check.mjs
node tools/checks/landing-shots-hero-check.mjs
node tools/checks/mobile-overflow-check.mjs
node tools/checks/mobile-type-check.mjs
node tools/checks/stocks-live-check.mjs
node tools/checks/rtc-timezone-check.mjs
node tools/checks/tourappcount-check.mjs
node tools/checks/idletour-arm-reset-check.mjs
node tools/checks/worker-proxy-check.mjs
node tools/checks/worker-weather-check.mjs
node tools/checks/worker-trend-check.mjs
node tools/checks/worker-quakes-check.mjs
node tools/checks/worker-wxalerts-check.mjs
node tools/checks/worker-range-check.mjs
node tools/checks/waitlist-check.mjs
node tools/checks/weatherproxy-hang-check.mjs
node tools/checks/listen-worker-check.mjs
python3 tools/checks/mailsend-check.py
./tools/checks/landing-headline-check.sh
python3 tools/checks/landing-facts-check.py
python3 tools/checks/landing-roadmap-check.py
python3 tools/checks/type-grid-check.py
python3 tools/checks/landing-hero-film-check.py
python3 tools/checks/film-major-check.py
python3 tools/checks/doc-coverage-check.py
python3 tools/checks/brand-tokens-check.py
./tools/checks/versionsync-check.sh
bash tools/checks/testing-doc-check.sh
python3 tools/gen/gen-book.py --check"
out=$(mktemp -d); export out
one() {   # one line of the list: its output in one piece, and its name in $out/bad if it fails
  t=$(date +%s); log=$(mktemp "$out/log.XXXXXX")
  if bash -c "$1" > "$log" 2>&1; then r=ok; else r=FAILED; echo "$1" >> "$out/bad"; fi
  echo "$1" >> "$out/done"
  printf '\n== %s: %s, %ss\n%s\n' "$1" "$r" "$(($(date +%s) - t))" "$(cat "$log")"
}
export -f one
echo "$list" | tr '\n' '\0' | xargs -0 -n 1 -P "${LANDING_JOBS:-4}" bash -c 'one "$1"' _
touch "$out/done"; [ "$(wc -l < "$out/done")" -eq "$(echo "$list" | wc -l)" ] || { echo "FAIL: only $(wc -l < "$out/done") of $(echo "$list" | wc -l) checks finished"; exit 1; }
[ -s "$out/bad" ] || { printf '\nPASS: every landing check\n'; exit 0; }
fail=0
while read -r c; do
  printf '\n== again, alone: %s\n' "$c"
  bash -c "$c" < /dev/null || { echo "FAIL: $c"; fail=1; }
done < "$out/bad"
exit $fail

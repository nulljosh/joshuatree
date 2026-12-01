#!/usr/bin/env bash
# 1.5.10: runs the same thing .github/workflows/check.yml runs, locally,
# before a draft PR goes ready. Direct request from Joshua, furious about
# a CI failure email landing on every single push while a PR is still
# being iterated on -- check.yml now skips every job on a draft PR (see
# its own comment), so this script is the replacement feedback loop: run
# it yourself, and only flip the PR ready once it's green.
#
# What it runs, matching check.yml job for job:
#   - `changes`/`suite` job: build kernel.elf, then all 4 shards of
#     tools/checks/ci-suite.sh, each in its own QEMU (-display none,
#     already how ci-suite.sh's own checks invoke QEMU), run in PARALLEL
#     rather than CI's 4 separate runners.
#   - `check-refs` job's three scripts: check-refs.sh, versionsync-check.sh,
#     version-bump-check.sh.
#   - `demo` job: demochat-check.mjs, cursorglide-check.mjs,
#     facespeak-demo-check.mjs (Samantha's Chat face + speak audio), and
#     mobile-audio-check.mjs (phone audio unlocks on a real tap).
#
# Deliberately NOT run: the `network` job (continue-on-error in CI, talks
# to real internet hosts, never gates a merge -- see check.yml's own
# comment on it) and landing-roadmap-check.py (a pure-Python unittest
# already covered by ci-suite.sh's own checks reading the same generator).
#
# Needed tools (all available via Homebrew on macOS):
#   brew install qemu llvm lld node python3
#   python3 -m pip install pillow
# clang/lld: Apple's stock Xcode clang works too (this repo's own Makefile
# targets `-target i386-unknown-none`, no cross-toolchain needed -- see
# CLAUDE.md). qemu: `qemu-system-i386` on PATH. node: for the two
# Playwright checks (`npm install` pulls Playwright itself; Chromium comes
# down the first time `npx playwright install chromium` runs, this script
# does that once and reuses it). python3 + Pillow: several checks decode
# PNG/JPEG framebuffer dumps and diff them pixel-for-pixel.
#
# What this does NOT catch: CI runs on Linux (ubuntu-24.04), this runs on
# macOS. A Linux-only build difference -- the classic example here is a
# libm symbol (`-lm`) that Apple's linker resolves implicitly and lld on
# Linux does not -- will build clean locally and still fail in CI. This
# script is a fast, high-confidence local gate, not a full substitute for
# the real CI run; a genuinely Linux-specific regression is still CI's job
# to catch, and always will be until this repo runs Linux natively too.
set -uo pipefail
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
START=$(date +%s)

# One suite at a time on this Mac (see tools/ci-lock.sh).
. "$ROOT/tools/ci-lock.sh"
ci_lock_acquire || exit 1

PASS=0
FAIL=0
FAILED_NAMES=()

run_named() {
  local name="$1"; shift
  local start=$(date +%s)
  if "$@" > "/tmp/jt-ci-local-$$-$(echo "$name" | tr -c 'a-zA-Z0-9' '_').log" 2>&1; then
    local dur=$(( $(date +%s) - start ))
    echo "PASS ($dur s): $name"
    PASS=$((PASS + 1))
  else
    local dur=$(( $(date +%s) - start ))
    echo "FAIL ($dur s): $name"
    FAIL=$((FAIL + 1))
    FAILED_NAMES+=("$name")
  fi
}

echo "== tools/ci-local.sh: mirroring .github/workflows/check.yml locally =="
echo

echo "-- static preflight --"
python3 ./tools/checks/tmp-paths-check.py || exit 1
echo

echo "-- build --"
run_named "make kernel.elf" make kernel.elf
echo

echo "-- check-refs job --"
run_named "check-refs.sh" ./tools/checks/check-refs.sh
run_named "versionsync-check.sh" ./tools/checks/versionsync-check.sh
run_named "version-bump-check.sh (vs origin/main)" ./tools/checks/version-bump-check.sh origin/main
echo

echo "-- demo deps (installed up front: ci-suite.sh's own shards run Playwright checks like democrisp-check.mjs, so node_modules must exist before the suite job starts, not after) --"
if [ ! -d node_modules ]; then
  run_named "npm install" npm install --no-audit --no-fund
fi
run_named "npx playwright install chromium" npx playwright install chromium
run_named "npx playwright install webkit" npx playwright install webkit
echo

# 2.0.0: shards run at most CI_LOCAL_JOBS at a time (default 2). Eight QEMUs
# plus their Playwright Chromes at once ran the Mac out of memory and
# rebooted it twice on 2026-10-02.
CI_LOCAL_JOBS=${CI_LOCAL_JOBS:-2}
echo "-- suite job: 16 shards, $CI_LOCAL_JOBS jobs at a time, each its own QEMU (-display none); the ARM shards 6 7 8 9 10 11 12 13 14 15 run in turn in one job --"
SUITE_LOGS=()
suite_start=$(date +%s)
for group in "6 7 8 9 10 11 12 13 14 15" 0 1 2 3 4 5; do   # the ARM shards share arch/arm64 (each check cleans it), so never two at once; every
  # check that builds arch/arm64 is on one of them (ci-balance.py). Longest job first, so it overlaps the host shards.
  log="/tmp/jt-ci-local-$$-shard${group// /-}.log"
  SUITE_LOGS+=("$log")
  while [ "$(jobs -rp | wc -l)" -ge "$CI_LOCAL_JOBS" ]; do sleep 2; done
  ( rc=0; for shard in $group; do SHARD=$shard SHARDS=16 ./tools/checks/ci-suite.sh >> "$log" 2>&1 || rc=1; done; echo $rc > "$log.rc" ) &
done
wait
suite_ok=1
for log in "${SUITE_LOGS[@]}"; do
  [ "$(cat "$log.rc" 2>/dev/null)" = 0 ] || suite_ok=0
done
suite_dur=$(( $(date +%s) - suite_start ))
for log in "${SUITE_LOGS[@]}"; do
  echo "  log: $log"
  tail -n 3 "$log" | sed 's/^/    /'
done
if [ "$suite_ok" = 1 ]; then
  echo "PASS ($suite_dur s): all 16 suite shards"
  PASS=$((PASS + 1))
else
  echo "FAIL ($suite_dur s): one or more suite shards"
  FAIL=$((FAIL + 1))
  FAILED_NAMES+=("suite shards (see logs above)")
fi
echo

echo "-- demo job --"
run_named "demochat-check.mjs" node tools/checks/demochat-check.mjs
run_named "cursorglide-check.mjs" node tools/checks/cursorglide-check.mjs
run_named "facespeak-demo-check.mjs" node tools/checks/facespeak-demo-check.mjs
run_named "mobile-audio-check.mjs" node tools/checks/mobile-audio-check.mjs
echo

TOTAL=$(( $(date +%s) - START ))
echo "== summary: $PASS passed, $FAIL failed, ${TOTAL}s wall time =="
if [ "$FAIL" -gt 0 ]; then
  echo "Failed:"
  for n in "${FAILED_NAMES[@]}"; do echo "  - $n"; done
  echo
  echo "Reminder: this ran on macOS. A Linux-only difference (e.g. a"
  echo "missing -lm that Apple's linker resolves implicitly) will still"
  echo "only show up in the real CI run."
  exit 1
fi
echo "All local checks passed. Real CI still runs on ready_for_review; this"
echo "is a fast, high-confidence local gate, not a substitute for it."
exit 0

#!/bin/bash
# v77 (0.67.1): headless check for the "Cl oudy" menu-bar spacing bug.
# Boots kernel.elf under `-display none`, drops out of the GUI with esc,
# types `texttest` through the monitor's sendkey path (the same one
# tools/checks/png-check.sh uses), and reads the verdict off the serial port.
# The kernel renders "Cloudy" through the real font_draw_string +
# gui_aa_char path at scale 2, measures the actual ink columns per glyph
# via window_get_pixel_phys, and prints the inter-letter gap spread and
# the lone-'W' ink width. Both lines must say ok. Discriminating: with the
# fixed-16px-cell renderer this fails with spread 8 (C-l gap 1, l-o gap 9)
# and W clipped to 16; see ROADMAP.md's v77 entry for the reverted run.
#
# v78 (0.67.2): also runs `wraptest`, the same shape for the sibling bug
# v77 missed: render_wrapped_text (every HTML app view, every Chat answer)
# drew each glyph through font_draw_char at a hardcoded 8px advance
# instead of going through font_draw_string's real pen, so a real word
# like "Curbfind" rendered as "Curbf ind" on a real framebuffer dump. Same
# ink-run measurement, this time through render_wrapped_text itself. See
# ROADMAP.md's v78 entry for the reverted run (spread 11 vs 3, FAILED).
set -e
cd "$(dirname "$0")/../.."
make -s kernel.elf

WORKDIR=$(mktemp -d /tmp/jt-text-XXXX)
trap 'rm -rf "$WORKDIR"' EXIT
LOG="$WORKDIR/serial"

send() {
    local s="$1" i c
    for (( i=0; i<${#s}; i++ )); do
        c="${s:$i:1}"
        case "$c" in
            " ") echo "sendkey spc" ;;
            *)   echo "sendkey $c" ;;
        esac
    done
    echo "sendkey ret"
}

(
    i=0; while [ $i -lt 60 ] && ! grep -qa 'guidesktop' "$LOG" 2>/dev/null; do sleep 1; i=$((i + 1)); done   # 19.9.0: the desktop, not a fixed sleep (see jpeg-check.sh)
    sleep 1
    echo 'sendkey ctrl-alt-backspace'; sleep 1    # leave the GUI for the text shell (plain esc on a bare desktop is now a no-op, kernel.c gui_run)
    send "texttest"
    i=0; while [ $i -lt 60 ] && ! grep -qaE 'texttest .W. (not clipped|clipped)' "$LOG" 2>/dev/null; do sleep 1; i=$((i + 1)); done
    send "wraptest"
    i=0; while [ $i -lt 60 ] && ! grep -qaE 'wraptest .Curbfind. spacing' "$LOG" 2>/dev/null; do sleep 1; i=$((i + 1)); done
    echo quit
) | qemu-system-i386 -nic none -kernel kernel.elf -display none -monitor stdio -serial "file:$LOG" >/dev/null 2>&1

grep -a "texttest" "$LOG" || { echo "FAIL: no texttest output on serial"; exit 1; }
grep -a "wraptest" "$LOG" || { echo "FAIL: no wraptest output on serial"; exit 1; }
if grep -aq "FAILED" "$LOG"; then echo "FAIL: texttest/wraptest reported a failure"; exit 1; fi
grep -aq "spacing uniform: ok" "$LOG" && grep -aq "'W' not clipped: ok" "$LOG" \
  && grep -aq "wraptest 'Curbfind' spacing uniform: ok" "$LOG" \
  && echo "PASS: proportional AA text spacing uniform (font_draw_string and render_wrapped_text both), wide glyphs unclipped" \
  || { echo "FAIL: expected all three ok lines"; exit 1; }

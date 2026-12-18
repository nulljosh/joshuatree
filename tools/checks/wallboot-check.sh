#!/bin/sh
# MANUAL: never ran on the GitHub runner before 2026-09-23; promote to ci-suite.sh one at a time after three green runs on main.
# Real regression guard for the "tree shows for a second on startup" class
# of bug (first fixed v0.76.51, see the comment at wall_apply()'s call site
# in gui_run()). Boots the real kernel headlessly with REAL networking
# (-net nic,model=rtl8139 -net user, the same shape wallpaper-check.py
# already uses) and reads the kernel's own serial log for the first
# `wallsrc=` marker wall_apply() logs every time wall_src actually changes
# buffer (added alongside this check; the same "log the one real choke
# point" pattern wall_switch_theme's own `walltheme=` line already uses).
#
# 26.21.0: the PC starts on Dunes (WALL_PHOTO, the Pi's own picture), so the
# FIRST `wallsrc=` line on serial must read `wallsrc=photo`: no flash of a
# plain wall or the satellite before it. From 4.11.4 to 26.19 it was `solid`.
#
# Discriminating: set wall_theme back to WALL_GREY in kernel/kernel.c, or drop
# the wall_apply() call before gui_run()'s first gui_draw_desktop(), and the
# first line is not `wallsrc=photo`.
set -e
cd "$(dirname "$0")/../.."
make -s kernel.elf

WORKDIR=$(mktemp -d /tmp/jt-wallboot-XXXX)
trap 'rm -rf "$WORKDIR"' EXIT
LOG="$WORKDIR/serial.log"

qemu-system-i386 -nic none -name jt-wallboot-check -kernel kernel.elf -display none -vga std \
    -rtc base=localtime -net nic,model=rtl8139 -net user \
    -serial file:"$LOG" -monitor none &
QPID=$!

# Give the boot splash (~1s) plus the first desktop paint time to land,
# well before the ten-minute weather/map fetch cycle could ever produce a
# second wallsrc= line that might mask a broken first one.
i=0
FIRST=""
while [ $i -lt 15 ]; do
    sleep 1
    if [ -f "$LOG" ]; then
        # QEMU's chardev file backend writes the serial port's real \r\n
        # line endings verbatim; strip the \r; a bare == compare against
        # "wallsrc=photo" below would otherwise silently always fail.
        FIRST=$(grep -m1 '^wallsrc=' "$LOG" 2>/dev/null | tr -d '\r' || true)
        [ -n "$FIRST" ] && break
    fi
    i=$((i + 1))
done

kill "$QPID" 2>/dev/null || true
wait "$QPID" 2>/dev/null || true

if [ -z "$FIRST" ]; then
    echo "FAIL: no wallsrc= line ever appeared on serial (boot stalled, or the marker/build is missing)"
    cat "$LOG" 2>/dev/null || true
    exit 1
fi

if [ "$FIRST" = "wallsrc=photo" ]; then
    echo "PASS: first desktop paint was Dunes ($FIRST), with no other wall before it"
    exit 0
else
    echo "FAIL: first desktop paint was $FIRST, expected wallsrc=photo (26.21.0: Dunes) -- another wall flashed on boot"
    cat "$LOG"
    exit 1
fi

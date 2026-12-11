#!/bin/bash
# 15.10.0: cat and grep as ring-3 programs (user/cat.c, user/grep.c), installed as CAT.BIN and GREP.BIN at boot next
# to WC.BIN. Boots the i386 kernel disk-less (ramfs, README.TXT seeded), types commands into the text shell and reads
# what the programs wrote off the serial port (sys_write mirrors every ring-3 write there) and the exit codes off VGA.
#   exec cat README.TXT   every line of the file comes back, the first and the last
#   grep live README.TXT  only the matching line comes back (the others do not), exit code 0
#   grep zzzz README.TXT  nothing comes back, exit code 1
#   grep live NOSUCH.TXT  says it cannot open the file, exit code 2
# Discriminating: a grep that prints every line fails the "only the match" line; one that always exits 0 fails the
# exit code 1 line; a cat that stops after one read fails the last-line check. Skips (exit 0) without qemu-system-i386.
set -e
export LC_ALL=C   # so [A-Z] below means capitals only
cd "$(dirname "$0")/../.."
command -v qemu-system-i386 >/dev/null || { echo "SKIP: qemu-system-i386 not installed"; exit 0; }
make -s kernel.elf >/dev/null 2>&1
WORKDIR=$(mktemp -d "${TMPDIR:-/tmp}/catgrep.XXXXXX")
trap 'rm -rf "$WORKDIR"' EXIT
SERIAL="$WORKDIR/serial"; LOG="$WORKDIR/log"

send() {
    local s="$1" i c
    for (( i=0; i<${#s}; i++ )); do
        c="${s:$i:1}"
        case "$c" in
            " ") echo "sendkey spc" ;;
            ".") echo "sendkey dot" ;;
            [A-Z]) echo "sendkey shift-$(echo "$c" | tr A-Z a-z)" ;;
            *)   echo "sendkey $c" ;;
        esac
    done
    echo "sendkey ret"
}
(
    sleep 3
    echo 'sendkey ctrl-alt-backspace'; sleep 1
    send "exec cat README.TXT"; sleep 3
    send "clear"; sleep 1
    send "grep live README.TXT"; sleep 3
    echo 'xp /4000xb 0x000b8000'; sleep 1
    send "clear"; sleep 1
    send "grep zzzz README.TXT"; sleep 3
    echo 'xp /4000xb 0x000b8000'; sleep 1
    send "clear"; sleep 1
    send "grep live NOSUCH.TXT"; sleep 3
    echo 'xp /4000xb 0x000b8000'; sleep 1
    echo quit
) | qemu-system-i386 -nic none -kernel kernel.elf -display none -name jt-catgrep-check \
      -serial "file:$SERIAL" -monitor stdio > "$LOG" 2>&1

cat > "$WORKDIR/vga.py" <<'PYEOF'
import re, sys
bytes_ = []
for l in open(sys.argv[1]).readlines():
    m = re.match(r'^[0-9a-f]+:\s+(.*)', l.strip())
    if m: bytes_.extend(int(x, 16) for x in m.group(1).split())
chars = bytes_[0::2]
text = ''.join(chr(c) if 32 <= c < 127 else '.' for c in chars)
for i in range(0, len(text), 80):
    row = text[i:i+80].rstrip('. ')
    if row: print(row)
PYEOF
serial=$(cat "$SERIAL" 2>/dev/null || true)
screens=$(python3 -I "$WORKDIR/vga.py" "$LOG")
fail() { echo "FAIL: $1"; echo "--- serial ---"; echo "$serial"; echo "--- screens ---"; echo "$screens"; exit 1; }
have() { echo "$serial" | grep -q "$1"; }

have "This is a live demo."          || fail "exec cat did not print the first line of README.TXT"
have "this tab. Try the Terminal app" || fail "exec cat stopped before the last line of README.TXT"
# The grep run printed the matching line a second time (cat printed it once), and nothing else new.
[ "$(echo "$serial" | grep -c "This is a live demo.")" = 2 ] || fail "grep live did not print exactly the one matching line"
[ "$(echo "$serial" | grep -c "mount the native")" = 1 ]     || fail "grep printed a line without the text in it"
have "grep: cannot open NOSUCH.TXT"   || fail "grep did not say it cannot open a missing file"
echo "$screens" | grep -q "exit code 0"                      || fail "grep live did not exit 0"
echo "$screens" | grep -q "exit code 1"                      || fail "grep with no match did not exit 1"
echo "$screens" | grep -q "exit code 2"                      || fail "grep on a missing file did not exit 2"
echo "PASS: ring-3 cat copies a whole file, grep prints only matching lines and exits 0, 1 or 2"

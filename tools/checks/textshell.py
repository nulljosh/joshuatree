"""Out of the i386 desktop and into its text shell, for the checks that type commands there (30.0.1).

A fixed "3 s, ctrl-alt-backspace, 1 s, type" lost the first letters on a slow runner, in a different check each time. The kernel now
says "guidesktop" when the desktop is up and "textshell" at the shell's first prompt (kernel/kmain.c): this waits for both, and
presses the keys again if they were lost.
A Python check: to_shell(write, log), write taking a line for QEMU's monitor. A shell check, inside what it pipes to QEMU:
  python3 tools/checks/textshell.py "$SERIAL"
"""
import sys, time


def to_shell(write, log, secs=90):
    def said(word):
        try: return word in open(log, errors="replace").read()
        except OSError: return False
    end = time.time() + secs
    while not said("guidesktop") and time.time() < end: time.sleep(0.1)
    while time.time() < end:
        write("sendkey ctrl-alt-backspace\n")
        again = time.time() + 5
        while time.time() < again:
            if said("textshell"): time.sleep(0.3); return True
            time.sleep(0.1)
    print("textshell: no shell after %d s" % secs, file=sys.stderr); return False


if __name__ == "__main__":
    def out(line): sys.stdout.write(line); sys.stdout.flush()
    sys.exit(0 if to_shell(out, sys.argv[1]) else 1)

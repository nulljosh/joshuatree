#!/usr/bin/env python3
"""Sends a new kernel to a Pi over the serial cable, so trying one needs no card swap (30.34.2).

  python3 tools/serial-load.py DEVICE kernel8.img kernel8.sig [--slow]

The card must start through jtboot (docs/TESTING.md step 101), which listens for one second at each start. Run this, then
turn the Pi on or restart it. jtboot checks the signature before it runs the kernel, as it does for one on the card. The
kernel runs from memory: the card's own kernel is back at the next start. After that this shows the Pi's console; Ctrl-C
ends it. The kernel goes at 921600 baud; --slow keeps 115200, for a cable that cannot. DEVICE is /dev/cu.usbserial-* on a
Mac, /dev/ttyUSB0 on Linux, or QEMU's serial socket (tools/checks/arm64-jtboot-check.py).
"""
import fcntl, os, socket, stat, struct, sys, termios, time, tty

READY, GO = b"jtboot: ready for a kernel over serial", b"jtboot: send it"
IOSSIOSPEED = 0x80045402   # macOS: any speed, since its termios has no B921600


def say(s):
    print(s, file=sys.stderr, flush=True)


def set_speed(fd, baud):
    if not os.isatty(fd):
        return
    const = getattr(termios, "B%d" % baud, None)
    if const is None:
        fcntl.ioctl(fd, IOSSIOSPEED, struct.pack("i", baud))
        return
    a = termios.tcgetattr(fd)
    a[4] = a[5] = const
    termios.tcsetattr(fd, termios.TCSADRAIN, a)


def open_port(path):
    if stat.S_ISSOCK(os.stat(path).st_mode):
        s = socket.socket(socket.AF_UNIX)
        s.connect(path)
        return s.detach()
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
    tty.setraw(fd)
    a = termios.tcgetattr(fd)
    a[2] = (a[2] | termios.CLOCAL | termios.CREAD) & ~(termios.CSTOPB | termios.CRTSCTS)
    termios.tcsetattr(fd, termios.TCSANOW, a)
    set_speed(fd, 115200)
    return fd


def show(fd):
    """The next bytes from the Pi, shown as they come."""
    b = os.read(fd, 4096)
    if not b:
        sys.exit("serial-load: the port closed")
    sys.stdout.buffer.write(b)
    sys.stdout.buffer.flush()
    return b


def send(fd, data):
    at = 0
    while at < len(data):
        at += os.write(fd, data[at:at + 4096])
        if len(data) > 4096:
            print("\rserial-load: %d of %d KB" % (at // 1024, len(data) // 1024), end="", file=sys.stderr, flush=True)
    if len(data) > 4096:
        say("")


def main():
    args = [a for a in sys.argv[1:] if a != "--slow"]
    fast = "--slow" not in sys.argv
    if len(args) != 3:
        sys.exit("usage: python3 tools/serial-load.py DEVICE IMAGE SIGNATURE [--slow]")
    with open(args[1], "rb") as f:
        img = f.read()
    with open(args[2], "rb") as f:
        sig = f.read()
    fd = open_port(args[0])
    say("serial-load: turn the Pi on, or restart it")
    seen = b""
    while GO not in seen:
        seen += show(fd)
        if READY in seen:
            seen = seen.split(READY, 1)[1]
            send(fd, b"JTSERIAL" + struct.pack("<III", len(img), len(sig), int(fast)))
        seen = seen[-4096:]
    time.sleep(0.1)   # the end of jtboot's line, and its own change of speed
    if fast:
        set_speed(fd, 921600)
    send(fd, b"JTKERNEL" + img + sig)
    if os.isatty(fd):
        termios.tcdrain(fd)
    time.sleep(0.1)
    if fast:
        set_speed(fd, 115200)
    while True:
        show(fd)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass

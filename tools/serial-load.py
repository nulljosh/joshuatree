#!/usr/bin/env python3
"""Start a new Pi kernel over the serial cable, with the card left as it is (30.31.2). The Pi's card must start jtboot
(arch/arm64/boot0.c, TESTING step 101): it asks "jtboot: serial?" at every start, and this answers with the kernel and its
signature, made here with the app key, since jtboot starts nothing unsigned. Then it shows the console until Ctrl-C.
  python3 tools/serial-load.py /dev/cu.usbserial-0001 [arch/arm64/kernel8.img] [--key KEY.pem]
Start it first, then turn the Pi on. The key is ~/.config/joshuatree/app-signing.pem unless --key names another. The device
may also be a QEMU serial socket; tools/checks/arm64-jtboot-check.py loads a kernel through one."""
import argparse, itertools, os, select, socket, stat, struct, subprocess, sys, termios, time
from fcntl import ioctl

SLOW, FAST, BLOCK = 115200, 921600, 4096
ASK = b"jtboot: serial?\r\n"
IOSSIOSPEED = 0x80085402   # macOS: a speed termios has no name for


class Line:
    def __init__(self, path):
        self.kept, self.tty = b"", not stat.S_ISSOCK(os.stat(path).st_mode)
        if self.tty:
            self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
            self.speed(SLOW)
        else:
            self.sock = socket.socket(socket.AF_UNIX)
            self.sock.connect(path)
            self.fd = self.sock.fileno()

    def speed(self, baud):
        if not self.tty: return
        a = termios.tcgetattr(self.fd)
        a[0] = a[1] = a[3] = 0
        a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
        a[4] = a[5] = getattr(termios, "B%d" % baud, termios.B115200)
        a[6][termios.VMIN], a[6][termios.VTIME] = 1, 0
        termios.tcsetattr(self.fd, termios.TCSADRAIN, a)
        if not hasattr(termios, "B%d" % baud): ioctl(self.fd, IOSSIOSPEED, struct.pack("Q", baud))

    def read(self, secs):   # what came, b"" when nothing did
        if self.kept:
            d, self.kept = self.kept, b""
            return d
        if not select.select([self.fd], [], [], secs)[0]: return b""
        d = os.read(self.fd, 4096)
        if not d: raise SystemExit("serial-load: the serial line closed")
        return d

    def answer(self, secs):   # one byte; the rest is kept for the console
        d = self.read(secs)
        self.kept = d[1:]
        return d[:1]

    def write(self, data):
        while data:
            select.select([], [self.fd], [])
            data = data[os.write(self.fd, data):]


def sign(img, key):   # as tools/update-sign.sh signs a release
    return subprocess.run(["openssl", "dgst", "-sha256", "-sign", key], input=b"JTAPP1\0os.image\0" + img, stdout=subprocess.PIPE, check=True).stdout


def wait_for_pi(line, show):
    seen = b""
    while ASK not in seen:
        d = line.read(1)
        show(d)
        seen = (seen + d)[-4200:]


def block(line, data):   # the bytes, then the sum boot0.c's ser_block adds up
    for _ in range(10):
        line.write(data + struct.pack("<I", sum(itertools.accumulate(data, initial=1))))
        a = line.answer(10)
        if a == b"K": return
        if a != b"R": break
    raise SystemExit("serial-load: the Pi stopped taking the kernel; restart it and try again")


def send(line, img, sig):   # right after wait_for_pi: jtboot listens for half a second
    line.write(b"JTSL")
    block(line, struct.pack("<II", len(img), len(sig)))
    line.speed(FAST)
    time.sleep(0.05)
    data = img + sig
    for at in range(0, len(data), BLOCK):
        block(line, data[at:at + BLOCK])
        print("\rserial-load: %d of %d KB" % (min(at + BLOCK, len(data)) // 1024, len(data) // 1024), end="", file=sys.stderr, flush=True)
    print(file=sys.stderr)
    line.speed(SLOW)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    p = argparse.ArgumentParser(description="Start a new Pi kernel over the serial cable (the card must start jtboot).")
    p.add_argument("device")
    p.add_argument("image", nargs="?", default=os.path.join(root, "arch/arm64/kernel8.img"))
    p.add_argument("--key", default=os.path.expanduser("~/.config/joshuatree/app-signing.pem"))
    o = p.parse_args()
    for f in (o.image, o.key):
        if not os.path.isfile(f): raise SystemExit("serial-load: there is no " + f)
    with open(o.image, "rb") as f: img = f.read()
    sig = sign(img, o.key)
    line = Line(o.device)
    def show(d):
        sys.stdout.buffer.write(d)
        sys.stdout.buffer.flush()
    print("serial-load: turn the Pi on, or restart it", file=sys.stderr)
    wait_for_pi(line, show)
    send(line, img, sig)
    while True: show(line.read(1))


if __name__ == "__main__":
    try: main()
    except KeyboardInterrupt: print(file=sys.stderr)

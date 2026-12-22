#!/usr/bin/env python3
"""Starts a new kernel on the Pi over the serial cable, with no card to write (30.32.0).

The card must start from jtboot (docs/TESTING.md, step 101): jtboot listens on the serial line for a quarter second before it
reads the card, and arch/arm64/boot0.c's serial_load takes the kernel from here. It runs from memory, after the same
signature check as the card's, and the card's kernel is back on the next start.

  python3 tools/serial-load.py /dev/cu.usbserial-0001 [IMAGE] [--key KEY.pem | --sig FILE.sig]

IMAGE defaults to arch/arm64/kernel8.img, signed here with KEY (~/.config/joshuatree/app-signing.pem). --sig sends a signature
made before. Close `screen` first, run this, then switch the Pi on. It goes on printing the Pi's console until Ctrl-C.
PORT may also be a Unix socket, QEMU's serial line (tools/checks/arm64-jtboot-check.py)."""
import argparse, array, fcntl, os, select, socket, stat, struct, subprocess, sys, termios, time, tty, zlib

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
BLOCK, SLOW, FAST = 4096, 115200, 921600
HELLO = b"jtboot: a kernel over serial"


def say(s):
    print("serial-load: " + s, file=sys.stderr, flush=True)


class Port:
    def __init__(self, path):
        self.sock = None
        if stat.S_ISSOCK(os.stat(path).st_mode):
            self.sock = socket.socket(socket.AF_UNIX)
            self.sock.connect(path)
            self.fd = self.sock.fileno()
            os.set_blocking(self.fd, False)
            return
        self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        tty.setraw(self.fd)
        self.speed(SLOW)

    def speed(self, baud):
        if self.sock: return
        a = termios.tcgetattr(self.fd)
        a[2] = (a[2] | termios.CLOCAL | termios.CREAD) & ~getattr(termios, "CRTSCTS", 0)
        known = getattr(termios, "B%d" % baud, None)
        a[4] = a[5] = known if known is not None else termios.B115200
        termios.tcsetattr(self.fd, termios.TCSADRAIN, a)
        if known is None:   # macOS has no B921600: IOSSIOSPEED sets any speed
            fcntl.ioctl(self.fd, 0x80045402, array.array("i", [baud]), True)

    def write(self, data):
        while data:
            select.select([], [self.fd], [])
            try: data = data[os.write(self.fd, data):]
            except BlockingIOError: pass

    def read(self, wait):   # what is there within wait seconds, b"" for nothing
        if not select.select([self.fd], [], [], wait)[0]: return b""
        try: d = os.read(self.fd, 4096)
        except BlockingIOError: return b""
        if not d: sys.exit("serial-load: the port closed")
        return d


def console(data):
    sys.stdout.buffer.write(data)
    sys.stdout.buffer.flush()


def ask(port, packet):
    """Send packet until jtboot says K. Returns how many times it had to go again."""
    for again in range(10):
        while port.read(0): pass
        port.write(packet)
        end = time.time() + 3
        while time.time() < end:
            answer = next((c for c in port.read(0.1) if c in b"KR"), None)
            if answer == ord("K"): return again
            if answer: break
    sys.exit("serial-load: jtboot stopped answering; restart the Pi and try again")


def main():
    p = argparse.ArgumentParser(description="Start a signed kernel on the Pi over the serial cable.")
    p.add_argument("port")
    p.add_argument("image", nargs="?", default=os.path.join(ROOT, "arch/arm64/kernel8.img"))
    p.add_argument("--key", default=os.path.expanduser("~/.config/joshuatree/app-signing.pem"))
    p.add_argument("--sig")
    a = p.parse_args()
    with open(a.image, "rb") as f: image = f.read()
    if a.sig:
        with open(a.sig, "rb") as f: sig = f.read()
    else:   # as tools/update-sign.sh signs a release
        if not os.path.isfile(a.key): sys.exit("serial-load: no key at " + a.key)
        sig = subprocess.run(["openssl", "dgst", "-sha256", "-sign", a.key], input=b"JTAPP1\0os.image\0" + image, stdout=subprocess.PIPE, check=True).stdout

    port = Port(a.port)
    say("waiting for jtboot; switch the Pi on now")
    seen = b""
    while HELLO not in seen or b"\n" not in seen[seen.index(HELLO):]:
        port.write(b"JTLOAD1\n")
        got = port.read(0.05)
        console(got)
        seen = (seen + got)[-4096:]
    port.speed(FAST)
    time.sleep(0.3)
    lengths = struct.pack("<II", len(image), len(sig))
    ask(port, b"JTHEAD1\n" + lengths + struct.pack("<I", zlib.crc32(lengths)))
    data, again, t0 = image + sig, 0, time.time()
    blocks = (len(data) + BLOCK - 1) // BLOCK
    for i in range(blocks):
        b = struct.pack("<I", i) + data[i * BLOCK:(i + 1) * BLOCK].ljust(BLOCK, b"\0")
        again += ask(port, b + struct.pack("<I", zlib.crc32(b)))
        if i % 128 == 127: say("%d%%" % (100 * (i + 1) // blocks))
    port.speed(SLOW)
    say("%d bytes in %d s, %d blocks sent again" % (len(image), time.time() - t0, again))
    while True: console(port.read(1))


if __name__ == "__main__":
    try: main()
    except KeyboardInterrupt: pass

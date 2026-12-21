"""A TCP port for a QEMU this check starts later, which nothing else can take in between.

30.15.0: it used to ask the system for any free port and close it again. On a busy runner another check's connection, or another
check's free_port(), could be given the same number before QEMU bound it: QEMU left at once and the check said "QMP socket never
came up" (auth-flow-check.py on #1426). So a port now comes from below the range systems hand out by themselves (Linux from 32768,
macOS from 49152), and a lock on jt-port-N in the temp folder, held until this process ends, stops two checks from having the same one.
"""
import fcntl, os, random, socket, tempfile

_held = []


def free_port():
    ports = list(range(20000, 32000)); random.SystemRandom().shuffle(ports)
    for port in ports:
        try: lock = open(os.path.join(tempfile.gettempdir(), "jt-port-%d" % port), "w")
        except OSError: continue                               # another user's
        try: fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError: lock.close(); continue
        with socket.socket() as s:
            try: s.bind(("127.0.0.1", port))
            except OSError: lock.close(); continue
        _held.append(lock)
        return port
    raise RuntimeError("no free port between 20000 and 32000")

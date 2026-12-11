#!/usr/bin/env python3
"""ARM64 TCP over a lossy link (21.1.0, the first half of 22's gate): a download arrives whole while 5% of the segments
between the Pi and the host are dropped.

QEMU's virtio-net card is cabled to a Python relay instead of straight to the user network: the card's netdev is a
`dgram` socket, the relay forwards its frames to a second `dgram` netdev on a hub with QEMU's user network (slirp,
whose TCP talks to the host), and drops LOSSY_DROP (5%) of the IPv4 TCP frames each way, at random with a fixed
seed (ARP and DHCP pass). The kernel is built with FETCHPORT (arch/arm64/ip.c fetch_demo): at boot it GETs /blob from
a Python HTTP server on the host through net_fetch_sha (arch/arm64/tls.c) and prints
`fetch 200 N bytes sha256 HEX in T ms`. Checks:
  - the relay really dropped frames both ways (the loss is not decoration);
  - the status is 200, N is the blob's size and HEX its SHA-256.
LOSSY_TLS=1 serves it over HTTPS (a throwaway CA built in as a trust anchor) and prints the TLS version the server saw.
LOSSY_MB sets the blob (default 1, about 25 s in QEMU, whose user network resends a lost segment only after a second; 22's gate is LOSSY_MB=100 with LOSSY_TLS=1); LOSSY_DROP the share dropped.
Skips (exit 0) when clang's aarch64 target, ld.lld or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-lossy-check.py   (from the repo root)
"""
import hashlib, http.server, os, random, select, shutil, socket, subprocess, sys, threading, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64")):
    print("SKIP: clang, ld.lld or qemu-system-aarch64 not installed"); sys.exit(0)

MB = float(os.environ.get("LOSSY_MB", "1"))
DROP = float(os.environ.get("LOSSY_DROP", "0.05"))
SIZE = int(MB * 1024 * 1024)
rng = random.Random(21)
BLOB = rng.randbytes(SIZE)
WANT = hashlib.sha256(BLOB).hexdigest()

class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    def do_GET(self):
        self.send_response(200)
        self.send_header("Content-Length", str(len(BLOB)))
        self.send_header("Connection", "close")
        self.end_headers()
        for i in range(0, len(BLOB), 65536):
            self.wfile.write(BLOB[i:i + 65536])
    def log_message(self, *a): pass
TLS = os.environ.get("LOSSY_TLS") == "1"
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
ca = ""
if TLS:   # a throwaway CA and a leaf for 10.0.2.2, the CA built in as a trust anchor (the way arm64-tls-check.py does it)
    import ssl, tempfile
    if not shutil.which("openssl"): print("SKIP: LOSSY_TLS needs openssl"); sys.exit(0)
    ct = tempfile.mkdtemp()
    ca, cakey, cert, key, csr, ext = (ct + "/" + n for n in ("ca.pem", "ca.key", "cert.pem", "key.pem", "leaf.csr", "leaf.ext"))
    def openssl(*a): subprocess.run(["openssl", *a], check=True, capture_output=True)
    openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "4", "-subj", "/CN=JT lossy CA",
            "-addext", "basicConstraints=critical,CA:TRUE", "-keyout", cakey, "-out", ca)
    openssl("req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=10.0.2.2", "-keyout", key, "-out", csr)
    open(ext, "w").write("basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\n"
                         "extendedKeyUsage=serverAuth\nsubjectAltName=DNS:10.0.2.2\n")
    openssl("x509", "-req", "-in", csr, "-CA", ca, "-CAkey", cakey, "-CAcreateserial", "-days", "2", "-sha256", "-extfile", ext, "-out", cert)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(cert, key)
    srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
    seen_versions = []
    class TLSHandler(Handler):
        def setup(self):
            super().setup(); seen_versions.append(self.connection.version())
    srv.RequestHandlerClass = TLSHandler
port = srv.server_address[1]
threading.Thread(target=srv.serve_forever, daemon=True).start()

def free_udp():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(("127.0.0.1", 0)); p = s.getsockname()[1]; s.close(); return p
pa, pb = free_udp(), free_udp()   # QEMU's two dgram ends: a is the card's, b the hub's
d1 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); d1.bind(("127.0.0.1", 0))   # the relay, facing the card
d2 = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); d2.bind(("127.0.0.1", 0))   # facing the user network
stats = {"up": 0, "down": 0, "up_drop": 0, "down_drop": 0}
drop_rng = random.Random(5)
stop = [False]
def is_tcp(f): return len(f) > 23 and f[12:14] == b"\x08\x00" and f[23] == 6
def relay():
    while not stop[0]:
        r, _, _ = select.select([d1, d2], [], [], 0.2)
        for s in r:
            f, _ = s.recvfrom(65536)
            up = s is d1
            if is_tcp(f):
                stats["up" if up else "down"] += 1
                if drop_rng.random() < DROP: stats["up_drop" if up else "down_drop"] += 1; continue
            (d2 if up else d1).sendto(f, ("127.0.0.1", pb if up else pa))
threading.Thread(target=relay, daemon=True).start()

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else "  " + str(detail)[-600:]))
    if not ok: fails.append(name)

tmp = scratch_dir("arm64-lossy")
log = tmp + "/uart"
subprocess.run(["make", "-C", arch, "clean"], capture_output=True, timeout=120)   # FETCHPORT is baked in
r = subprocess.run(["make", "-C", arch, "kernel8.elf", "FETCHPORT=%d" % port] + (["FETCHTLS=1", "TLS_TA=" + ca] if TLS else []),
                   capture_output=True, text=True, timeout=900)
if r.returncode:
    print("FAIL: arch/arm64 does not build with FETCHPORT\n" + r.stderr[-1500:]); sys.exit(1)
dg = "dgram,id=%s,local.type=inet,local.host=127.0.0.1,local.port=%d,remote.type=inet,remote.host=127.0.0.1,remote.port=%d"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-display", "none", "-global", "virtio-mmio.force-legacy=false",
                      "-netdev", dg % ("a", pa, d1.getsockname()[1]), "-device", "virtio-net-device,netdev=a",
                      "-netdev", dg % ("b", pb, d2.getsockname()[1]), "-netdev", "hubport,id=hb,hubid=1,netdev=b",
                      "-netdev", "user,id=u", "-netdev", "hubport,id=hu,hubid=1,netdev=u",
                      "-serial", "file:" + log, "-kernel", os.path.join(arch, "kernel8.elf")],
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
def uart(): return open(log, errors="replace").read() if os.path.exists(log) else ""
limit = 120 + MB * 60   # generous: about 30 s a megabyte under 5% loss, TLS, on the iMac (slirp resends a drop after 1 s)
t0 = time.time(); line = ""
try:
    while time.time() - t0 < limit:
        for l in uart().splitlines():
            if l.startswith("fetch "): line = l
        if line: break
        time.sleep(0.5)
finally:
    q.kill(); q.wait(); stop[0] = True; srv.shutdown()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True, timeout=120)
print("  measured: %s (relay: %d frames up, %d dropped; %d down, %d dropped)" % (line or "no fetch line", stats["up"], stats["up_drop"], stats["down"], stats["down_drop"]))
check("the relay dropped TCP frames both ways", stats["up_drop"] > 0 and stats["down_drop"] > 0, stats)
parts = line.split()
check("the download finished: status 200, %d bytes, the right SHA-256" % SIZE,
      len(parts) >= 6 and parts[1] == "200" and parts[2] == str(SIZE) and parts[5] == WANT, line or uart()[-1200:])
if TLS: print("  measured: the server's TLS version %s" % (seen_versions,))
for m in fails: print("FAIL: " + m)
if fails: sys.exit(1)
print("PASS: %g MB%s over a link dropping %g%% of TCP segments arrives whole, its SHA-256 right" % (MB, " over TLS" if TLS else "", DROP * 100))

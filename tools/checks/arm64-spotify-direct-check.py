#!/usr/bin/env python3
"""15.7.0, v16 step 4 (arch/arm64/hear.h spotify_direct): Spotify in Blackcomb goes through the service `sam` asks
(Turing's /api/spotify/page, 10.5.0) over the Pi's own HTTPS, with the card's JT/SPOTIFY.TXT, not the Mac's spotify.py.

QEMU virt with a card holding JT/SPOTIFY.TXT (client_id=, refresh=R1), the kernel built naming a TLS stand-in for Turing
(SAM_HOSTED_HOST=10.0.2.2, a throwaway CA as TLS_TA) and no relay token. Blackcomb opens `spotify:`:
  1. One POST /api/spotify/page with {"cmd":"now", the card's client id, refresh_token R1}; the page (title Spotify) shows.
  2. The stand-in rotates the token (X-Spotify-Refresh: R2): "spotify: saved the new login", and the Prev link's command
     carries R2, so the card's file really changed. The old spotify_page (relay only) asks nobody and fails 1.
  3. Neither token ever reaches the UART.
Skips (exit 0) when clang, ld.lld, openssl, mtools or qemu-system-aarch64 is missing.
Usage: tools/checks/arm64-spotify-direct-check.py   (from the repo root)
"""
import http.server, json, os, shutil, socket, ssl, subprocess, sys, tempfile, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch/arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "openssl", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, openssl, mtools or qemu-system-aarch64 not installed"); sys.exit(0)
from sdcard import PART, build_card
fails = []
def check(what, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + what + ("" if ok or not detail else " :: " + str(detail)[-400:]), flush=True)
    if not ok: fails.append(what)

tmp = tempfile.mkdtemp(prefix="jt-spotify-direct-")
def sh(*a): subprocess.run(a, cwd=tmp, check=True, capture_output=True)
sh("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "365", "-subj", "/CN=spotify check CA",
   "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign,cRLSign", "-keyout", "ca.key", "-out", "ca.pem")
open(tmp + "/server.ext", "w").write("basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\n"
                                     "extendedKeyUsage=serverAuth\nsubjectAltName=DNS:10.0.2.2,IP:10.0.2.2\n")
sh("openssl", "req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=10.0.2.2", "-keyout", "s.key", "-out", "s.csr")
sh("openssl", "x509", "-req", "-in", "s.csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial", "-days", "30",
   "-sha256", "-extfile", "server.ext", "-out", "s.pem")

CID, R1, R2 = "0123456789abcdef0123456789abcdef", "refresh-one-AQDx7f3k9", "refresh-two-BQEy8g4m0"
seen = []
class Service(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers.get("Content-Length", "0"))))
        seen.append((self.path, body))
        out = ('<html><head><title>Spotify</title></head><body><h1>With or Without You</h1><p>Playing</p>'
               '<p><a href="spotify:prev">Prev</a> | <a href="spotify:pause">Pause</a></p></body></html>').encode()
        self.send_response(200); self.send_header("Content-Type", "text/html; charset=utf-8"); self.send_header("Content-Length", str(len(out)))
        if len(seen) == 1: self.send_header("X-Spotify-Refresh", R2)
        self.end_headers(); self.wfile.write(out)
    def log_message(self, *a): pass
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Service)
ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(tmp + "/s.pem", tmp + "/s.key")
srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
threading.Thread(target=srv.serve_forever, daemon=True).start()

card = tmp + "/card.img"; build_card(card, False)
open(tmp + "/SPOTIFY.TXT", "w").write("client_id=%s\nrefresh=%s\n" % (CID, R1))
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
for a in (["mmd", "::JT"], ["mcopy", tmp + "/SPOTIFY.TXT", "::JT/SPOTIFY.TXT"]):
    subprocess.run([a[0], "-i", "%s@@%d" % (card, PART * 512), *a[1:]], capture_output=True, env=MT, check=True)

subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # make does not see the flags change
env = dict({k: v for k, v in os.environ.items() if not k.startswith(("CLAUDE_RELAY", "SAM_HOSTED", "JT_WIFI"))},
           SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(srv.server_address[1]), CLAUDE_RELAY_TOKEN_FILE=tmp + "/no-such-token")
r = subprocess.run(["make", "-C", arch, "kernel8.elf", "TLS_TA=" + tmp + "/ca.pem"], env=env, capture_output=True, text=True, timeout=600)
if r.returncode: print("FAIL: arch/arm64 does not build:\n" + r.stdout[-1500:] + r.stderr[-1500:]); sys.exit(1)
log, sock = tmp + "/uart", tmp + "/qmp"
q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                      "-device", "ramfb", "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n", "-device", "virtio-keyboard-device",
                      "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                      "-display", "none", "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock,
                      "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
uart = lambda: open(log, errors="replace").read() if os.path.exists(log) else ""
def wait_for(text, secs, after=0):
    end = time.time() + secs
    while time.time() < end:
        if text in uart()[after:]: return True
        time.sleep(0.1)
    return False
try:
    if not wait_for("M2 input ready", 60): print("FAIL: did not boot: %r" % uart()[-600:]); sys.exit(1)
    for _ in range(100):
        if os.path.exists(sock): break
        time.sleep(0.1)
    s_ = socket.socket(socket.AF_UNIX); s_.settimeout(30); s_.connect(sock); f = s_.makefile("rw"); f.readline()
    def cmd(c, **a):
        f.write(json.dumps({"execute": c, **({"arguments": a} if a else {})}) + "\n"); f.flush()
        while True:
            rep = json.loads(f.readline())
            if "return" in rep or "error" in rep: return rep
    cmd("qmp_capabilities")
    def key(*k): cmd("send-key", keys=[{"type": "qcode", "data": x} for x in k], **{"hold-time": 50}); time.sleep(0.15)
    wait_for("net dhcp", 30)
    n = len(uart()); key("f1"); wait_for("spotlight open", 10, n)
    for ch in "blackcomb": key(ch)
    key("ret"); wait_for("browser open", 10, n)
    n = len(uart())
    for ch in "spotify": key(ch)
    key("shift", "semicolon"); key("ret")
    wait_for("browser: page ", 60, n); time.sleep(0.5); out = uart()[n:]
    check("spotify: goes to the service's /api/spotify/page with the card's login",
          "spotify: asking 10.0.2.2" in out and seen and seen[0] == ("/api/spotify/page", {"cmd": "now", "client_id": CID, "refresh_token": R1}),
          (seen, out[-400:]))
    check("the remote shows as a page", "browser: Spotify" in out, out[-400:])
    check("a rotated token is saved to the card", "spotify: saved the new login" in out, out[-400:])
    n = len(uart()); key("tab"); wait_for("browser: selected link 1", 10, n); key("ret")
    wait_for("browser: page ", 60, n); time.sleep(0.5)
    check("the next command carries the saved token", len(seen) >= 2 and seen[1][1].get("cmd") == "prev" and seen[1][1].get("refresh_token") == R2, seen)
    check("neither token reaches the UART", R1 not in uart() and R2 not in uart())
finally:
    q.kill(); q.wait(); srv.shutdown()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)   # no hosted-service objects left for the next build
if fails: print("FAIL: " + ", ".join(fails)); sys.exit(1)
print("PASS: Spotify in Blackcomb goes through the service with the card's login, saves a rotated token and uses it next, and never prints either")

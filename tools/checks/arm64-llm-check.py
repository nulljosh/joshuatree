#!/usr/bin/env python3
"""Samantha on the Pi itself (29): the chat model in arch/arm64/llm.c, read off the card as JT/SAMANTHA.LLM, in headless QEMU.

The model is tiny and random (tools/llm/tiny.py), so what it says is nonsense on purpose. What is proved is that the kernel
runs the real thing's every step exactly: tiny.py holds a second implementation, in plain Python and float64, and the
kernel's words and count must be the same. The seed is one where every token wins clearly, so rounding cannot change one.
The real model answers real questions in .github/workflows/model.yml, where there is room for it.

  1. With a network and nobody at the service: `sam QUESTION` says so, then answers with the model; `llm QUESTION` asks it
     straight away, and a question it was asked before gets the same answer from what it kept of the last one.
  2. No network card: `sam QUESTION` says "no network" and answers. The file lies on the card in pieces.
     In the chat view the answer stands alone: no service, token and timing lines stay in the log (30.0.1).
  3. A byte changed, a file cut short, no file, and a machine with too little memory each get their own plain line, no answer.
  4. `llm get` with no model on the card: the file comes from a server that sends slowly, is interrupted by a question to
     Samantha (who is answered first), goes on from the byte it had, loses the connection, and goes on again. The card then
     holds the file byte for byte, and the next boot, with no network, answers from it. A file with one wrong byte is
     thrown away and nothing is written.
  5. With her hearing missing too (28.1.0), one `llm get` brings both: HEARING.STT first, then the model.
  6. A save that did not finish (a whole file with no header) is no model, so the button to get one is still there. With no room on
     the card the download is kept: `llm get` after some room is made saves it without fetching a byte.
  7. A sign-out, with nothing in flight, leaves neither the question nor the answer in memory.
  8. The LLM_BREAK build (no rotary positions) must NOT match: the check can tell.
Skips (exit 0) when clang's aarch64 target, ld.lld, qemu-system-aarch64 or mtools is missing.
--real MODEL.LLM is 29's gate instead: the real model on the card, no network card, and plain questions with known answers
(.github/workflows/model.yml; half a gigabyte, so never on the family iMac). Needs mkfs.fat.
Usage: tools/checks/arm64-llm-check.py [--real MODEL.LLM]   (from anywhere)
"""
import hashlib, http.server, json, os, re, shutil, socket, struct, subprocess, sys, tempfile, threading, time
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.abspath(os.path.join(here, "..", "..")); arch = os.path.join(root, "arch/arm64")
sys.path[:0] = [here, os.path.join(root, "tools/llm")]
from freeport import free_port
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
import tiny, tiny_stt
from sdcard import PART, build_card

SYSTEM = re.search(r'SYSTEM\[\] = "(.*)";', open(os.path.join(arch, "llm_card.c")).read()).group(1)
FIRST, SECOND = "hello there", "once upon a time in 1999"
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  (%s)" % (detail,)), flush=True)
    if not ok: fails.append(name)
tmp = tempfile.mkdtemp(prefix="jt-arm-llm-"); model = os.path.join(tmp, "SAMANTHA.LLM")

REAL = sys.argv[2] if sys.argv[1:2] == ["--real"] else ""
seed = 1
while not REAL:
    t = tiny.Tiny(seed); ref = tiny.Ref(t); want = {q: ref.chat(SYSTEM, q) for q in (FIRST, SECOND)}
    if ref.margin > 0.003 and all(n > 8 and len(set(s)) > 6 for s, n in want.values()): break
    seed += 1
if not REAL: size = t.write(model); print("arm64 llm: a tiny random model (seed %d, %d bytes); to %r it must say %r..." % (seed, size, FIRST, want[FIRST][0][:40]), flush=True)

port = free_port()   # nobody listens here
def build(extra="", *more):
    r = subprocess.run(["make", "-C", arch, "kernel8.elf", "LLM_CFLAGS=" + extra, *more], env=dict(os.environ, SAM_HOSTED_HOST="10.0.2.2", SAM_HOSTED_PORT=str(port)), capture_output=True, text=True)
    if r.returncode: print("FAIL: arch/arm64 does not build:\n" + r.stdout[-2000:] + r.stderr[-2000:]); sys.exit(1)

def card(name, blob, pieces=False, full=0, users=False):   # full: all but that many bytes of it taken
    path = os.path.join(tmp, name + ".img"); build_card(path, False); env = dict(os.environ, MTOOLS_SKIP_CHECK="1")
    def mt(*a): assert subprocess.run([a[0], "-i", "%s@@%d" % (path, PART * 512), *a[1:]], capture_output=True, env=env).returncode == 0, a
    mt("mmd", "::JT")
    if users:
        salt = b"ann" * 5 + b"a"; open(os.path.join(tmp, "users"), "w").write("ann:p2:1000:%s:%s\n" % (salt.hex(), hashlib.pbkdf2_hmac("sha256", b"hunter22", salt, 1000, 32).hex()))
        mt("mcopy", os.path.join(tmp, "users"), "::JT/USERS.TXT")
    if full:
        left = int(re.search(r"([\d ]+) bytes free", subprocess.run(["mdir", "-i", "%s@@%d" % (path, PART * 512), "::"], capture_output=True, env=env, text=True).stdout).group(1).replace(" ", ""))
        with open(os.path.join(tmp, "fill"), "wb") as f: f.truncate(left - full)
        mt("mcopy", os.path.join(tmp, "fill"), "::JT/FILL")
    if blob is None: return path
    f = os.path.join(tmp, "blob"); open(f, "wb").write(blob)
    if pieces:   # every other cluster taken first, then let go: the file has to fill the holes
        bit = os.path.join(tmp, "bit"); open(bit, "wb").write(b"x" * 300)
        for i in range(48): mt("mcopy", bit, "::JT/F%d" % i)
        for i in range(0, 48, 2): mt("mdel", "::JT/F%d" % i)
    mt("mcopy", f, "::JT/SAMANTHA.LLM")
    return path

def real_card(path, blob):   # a FAT32 partition big enough for it, as tools/flash-pi.sh leaves a card
    part, n = 2048, (os.path.getsize(blob) >> 9) + (64 << 11); mbr = bytearray(512)
    struct.pack_into("<B3sB3sII", mbr, 446, 0, b"\xfe\xff\xff", 0x0C, b"\xfe\xff\xff", part, n); mbr[510:] = b"\x55\xaa"
    with open(path, "wb") as f: f.write(mbr); f.truncate((part + n) * 512)
    note = os.path.join(tmp, "note"); open(note, "w").write("skip the first-boot account setup\n"); at = ["-i", "%s@@%d" % (path, part * 512)]
    for c in (["mkfs.fat", "-F", "32", "-s", "64", "--offset", str(part), path, str(n // 2)], ["mmd", *at, "::JT"], ["mcopy", *at, note, "::NOSETUP.TXT"], ["mcopy", *at, blob, "::JT/SAMANTHA.LLM"]):
        subprocess.run(c, check=True, stdout=subprocess.DEVNULL, env=dict(os.environ, MTOOLS_SKIP_CHECK="1"))
    return path

def symbols(path):   # name to address, from the kernel's own table
    e = open(path, "rb").read(); at, = struct.unpack_from("<Q", e, 40); size, count = struct.unpack_from("<HH", e, 58)
    heads = [struct.unpack_from("<IIQQQQIIQQ", e, at + i * size) for i in range(count)]; tab = next(h for h in heads if h[1] == 2); names = heads[tab[6]][4]
    out = {}
    for o in range(tab[4], tab[4] + tab[5], 24):
        n, _, _, _, value, _ = struct.unpack_from("<IBBHQQ", e, o); out[e[names + n:e.index(b"\0", names + n)].decode()] = value
    return out

class Boot:
    def __init__(self, name, disk, net=False, mem=1280, secs=240, who=()):
        self.log, sock = os.path.join(tmp, name + ".uart"), os.path.join(tmp, name + ".qmp")
        nic = ["-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n"] if net else ["-nic", "none"]
        self.q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-smp", "4", "-m", str(mem), "-global", "virtio-mmio.force-legacy=false", *nic,
                                   "-device", "ramfb", "-device", "virtio-keyboard-device", "-drive", "if=none,id=card,file=%s,format=raw" % disk, "-device", "virtio-blk-device,drive=card",
                                   "-display", "none", "-serial", "file:" + self.log, "-qmp", "unix:%s,server,nowait" % sock, "-kernel", os.path.join(arch, "kernel8.elf")],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.dog = threading.Timer(secs, self.q.kill); self.dog.daemon = True; self.dog.start()
        if not self.wait("M2 input ready", 40): raise SystemExit("FAIL: %s did not boot: %r" % (name, self.uart()[-600:]))
        if net: self.wait("net dhcp", 15)
        time.sleep(.5)
        self.s = socket.socket(socket.AF_UNIX); self.s.settimeout(20); self.s.connect(sock); self.f = self.s.makefile("rw")
        self.f.readline(); self.cmd("qmp_capabilities")
        for word in who: self.ask(word, "login: ", 20)
        if who and not self.wait("login: desktop up", 60): raise SystemExit("FAIL: %s did not sign in: %r" % (who[0], self.uart()[-400:]))
        self.key("f2")
        if not self.wait("terminal open", 10): raise SystemExit("FAIL: F2 did not open the Terminal: %r" % self.uart()[-300:])
    def __enter__(self): return self
    def __exit__(self, *a): self.dog.cancel(); self.q.kill(); self.q.wait()
    def uart(self): return open(self.log, errors="replace").read() if os.path.exists(self.log) else ""
    def wait(self, pattern, secs, after=0):
        end = time.time() + secs
        while time.time() < end:
            if re.search(pattern, self.uart()[after:]): return True
            time.sleep(.1)
        return False
    def cmd(self, c, **a):
        self.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r: return r
    def key(self, k): self.cmd("send-key", keys=[{"type": "qcode", "data": k}])
    def ask(self, text, until=r"llm: \d+ tokens, \d+\.\d a second", secs=60):   # what came out from Enter to that line
        for ch in text: self.key({" ": "spc", ".": "dot"}.get(ch, ch)); time.sleep(.1)
        at = len(self.uart()); self.key("ret"); self.wait(until, secs, at); time.sleep(.2)
        return self.uart()[at:]

class Server(http.server.BaseHTTPRequestHandler):   # GitHub's part: ranges, and what goes wrong on the way
    ears, ears_asked, junk = b"", 0, False
    blob, asked, plan = b"", [], []                 # plan: for each request, (bytes to send before hanging up, seconds between pieces)
    def do_GET(self):
        m = re.match(r"bytes=(\d+)-", self.headers.get("Range", "")); at = int(m.group(1)) if m else 0; Server.asked.append(at)
        if self.path.startswith("/HEARING"): Server.asked.pop(); Server.ears_asked += 1; self.send_response(200); self.send_header("Content-Length", str(len(Server.ears))); self.end_headers(); self.wfile.write(Server.ears); return
        left, gap = Server.plan.pop(0) if Server.plan else (1 << 30, 0); part = Server.blob[at:]
        self.send_response(206 if m else 200)
        if m: self.send_header("Content-Range", "bytes %d-%d/%d" % (at, len(Server.blob) - 1, len(Server.blob)))
        self.send_header("Content-Length", str(len(part))); self.end_headers(); part = part[:left]
        try:
            for i in range(0, len(part), 2000): self.wfile.write(part[i:i + 2000]); self.wfile.flush(); time.sleep(gap)
            if Server.junk and left < len(Server.blob) - at: os.write(self.connection.fileno(), b"\x17\x03\x03\x00\x40" + bytes(range(64)))   # a record that does not check
        except OSError: pass
    def log_message(self, *a): pass

squash = lambda s: re.sub(r"\s", "", s)
def said(out):   # (her words with the Terminal's line breaks gone, how many tokens)
    m = re.search(r"sam: ((?:(?!sam: ).)*?)\r?\nllm: (\d+) tokens", out, re.S)
    return (squash(m.group(1)), int(m.group(2))) if m else ("", -1)
def right(out, q): return said(out) == (squash(want[q][0]), want[q][1])
def detail(out, q): return "%r, not %r" % (said(out), want[q])

if REAL:
    build()
    with Boot("real", real_card(os.path.join(tmp, "real.img"), REAL), mem=2048, secs=2400) as b:
        for q, need in (("what is the capital of france", r"\bParis\b"), ("how many legs does a spider have", r"\b(8|eight)\b"), ("who wrote romeo and juliet", r"Shakespeare")):
            t0 = time.time(); out = b.ask("sam " + q, secs=1200); m = re.search(r"sam: ((?:(?!sam: ).)*?)\r?\nllm: (\d+ tokens, [\d.]+ a second)", out, re.S)
            print("  %s?\n    %s   (%s, %.0f s with the typing)" % (q, " ".join(m.group(1).split()) if m else repr(out[-300:]), m.group(2) if m else "", time.time() - t0), flush=True)
            check("no network, and the right answer to: " + q, "no network" in out and m and re.search(need, " ".join(m.group(1).split()), re.I), out[-300:])
        print("  " + (re.findall(r"nettask: done.*", b.uart()) or ["?"])[-1])
    shutil.rmtree(tmp, ignore_errors=True)
    if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
    print("PASS: 29's gate: with no network at all, `sam` answers a fixed prompt, from a real chat model on the card"); sys.exit(0)
try:
    build()
    whole = open(model, "rb").read()
    with Boot("net", card("whole", whole), net=True) as b:
        out = b.ask("sam " + FIRST)
        check("nobody at the service: she says so, and that she is waking the model", "did not answer" in out and "waking the model" in out, out[-400:])
        check("then the model on the card answers, token for token", right(out, FIRST), detail(out, FIRST))
        out = b.ask("llm " + SECOND); check("`llm QUESTION` asks it at once", right(out, SECOND) and "answer" not in out.split("sam:")[0], detail(out, SECOND))
        out = b.ask("llm " + FIRST); check("the first question again has the first answer", right(out, FIRST), detail(out, FIRST))
        check("it ran beside the desktop", "nettask: done" in b.uart(), b.uart()[-300:])
    with Boot("nonet", card("pieces", whole, pieces=True)) as b:
        out = b.ask("sam " + SECOND)
        check("no network: she says so and answers, from a file in pieces on the card", "no network" in out and right(out, SECOND), detail(out, SECOND))
        b.ask("sam", r"tui\| input", 10); out = b.ask(FIRST); b.wait(r"tui\| view", 5); lines = re.findall(r"tui\| line (.*)", out)
        check("the chat view has your line and her answer, and none of how she got there", any(l.startswith("sam: ") for l in lines) and "you: " + FIRST in lines and not [l for l in lines if re.match("samantha: |llm: ", l)], lines)
        b.ask("again", r"tui\| head", 30); check("its header says where the answer came from", re.search(r"tui\| head Samantha +on this computer", b.uart()), re.findall(r"tui\| head.*", b.uart()))
    broken = bytearray(whole); broken[size // 2] ^= 1
    for name, blob, mem, line in (("a changed byte", bytes(broken), 1280, "damaged or unfinished"), ("a file cut short", whole[:size - 5000], 1280, "damaged or unfinished"),
                                  ("no file", None, 1280, "no model on the card"), ("a save that did not finish", bytes(size), 1280, "no model on the card"), ("too little memory", whole, 512, "needs a Pi with 4 GB")):
        with Boot(name.replace(" ", ""), card("bad", blob), mem=mem) as b:
            out = b.ask("llm " + FIRST, line); check("%s: \"%s\"" % (name, line), line in out and "tokens" not in out, out[-300:])
    srv = http.server.ThreadingHTTPServer(("0.0.0.0", 0), Server); threading.Thread(target=srv.serve_forever, daemon=True).start()
    build("", "LLM_URL=http://10.0.2.2:%d/SAMANTHA.LLM" % srv.server_port, "LLM_SHA=" + hashlib.sha256(whole).hexdigest())
    disk = card("get", None); done = "Samantha can answer without the internet now"
    Server.blob, Server.plan = whole, [(1 << 30, .3), (30000, 0)]   # 15 s if nobody interrupts; then 30,000 bytes and a hang-up
    with Boot("get", disk, net=True) as b:
        b.ask("llm get", "downloading the model"); time.sleep(6); out = b.ask("sam " + FIRST, "did not answer")   # it starts after 3 s with no key
        check("a question during the download is asked at once", "did not answer" in out and len(Server.asked) < 3 and done not in out, (Server.asked, out[-200:]))
        check("the download goes on and ends", b.wait(done, 60), b.uart()[-400:])
        check("each time from the byte it had", len(Server.asked) == 3 and 0 == Server.asked[0] < Server.asked[1] < Server.asked[2] == Server.asked[1] + 30000, Server.asked)
        out = b.ask("llm " + FIRST); check("the model answers as soon as it is here", right(out, FIRST), detail(out, FIRST))
    got = subprocess.run(["mtype", "-i", "%s@@%d" % (disk, PART * 512), "::JT/SAMANTHA.LLM"], capture_output=True, env=dict(os.environ, MTOOLS_SKIP_CHECK="1")).stdout
    check("the card holds it byte for byte", got == whole, "%d bytes, not %d" % (len(got), size))
    with Boot("after", disk) as b:
        out = b.ask("sam " + SECOND); check("the next boot answers from the card, with no network", "no network" in out and right(out, SECOND), detail(out, SECOND))
    # 30.19.2: a hand on the keys or the mouse stops the piece that is coming, not only the next one, and it goes on after
    Server.asked[:], Server.plan = [], [(1 << 30, .3)]
    with Boot("hands", card("hands", None), net=True) as b:
        b.ask("llm get", "downloading the model"); time.sleep(6); at, ran = len(b.uart()), len(Server.asked)
        for _ in range(6): b.key("a"); time.sleep(1)
        check("a key ends the piece under way, and none starts while keys come", ran == 1 and "nettask: done" in b.uart()[at:] and len(Server.asked) == 1, (ran, Server.asked, b.uart()[at:][-300:]))
        check("... and after 3 quiet seconds it goes on from there", b.wait(done, 60) and len(Server.asked) == 2 and Server.asked[1] > 0, Server.asked)
    # 2026-12-19: it comes by itself on the Pi; Stop is kept over a restart, and asking for it again forgets that
    urls = ("LLM_URL=http://10.0.2.2:%d/SAMANTHA.LLM" % srv.server_port, "LLM_SHA=" + hashlib.sha256(whole).hexdigest())
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True); build("", *urls, "MAINFLAGS=-DLLM_AUTO=1500")
    Server.asked[:], Server.plan, auto = [], [(1 << 30, 1.5)] * 9, card("auto", None); note = "Downloading Samantha for offline use"
    with Boot("auto", auto, net=True) as b:
        check("the model comes by itself, and the menu bar says so", b.wait("notice: " + note, 40) or b.wait(note, 1), b.uart()[-300:])
        out = b.ask("llm", "llm: .*MB|llm: downloading", 20); check("`llm` alone says how far it is", "MB of the model is here" in out and "not found" not in out, out[-300:])
        out = b.ask("llm stop", "llm: stopped", 20); check("llm stop stops it", "llm: stopped" in out, out[-300:])
    Server.asked[:] = []
    with Boot("auto2", auto, net=True) as b:
        time.sleep(22); check("stopped once, it stays stopped after a restart", not Server.asked and "no model on the card" in b.ask("llm", "llm: |model", 10), Server.asked)
        Server.plan = []; b.ask("llm get", "downloading the model"); check("asked for, it comes", b.wait(done, 60), b.uart()[-300:])
    r = subprocess.run(["mdir", "-b", "-i", "%s@@%d" % (auto, PART * 512), "::JT"], capture_output=True, text=True, env=dict(os.environ, MTOOLS_SKIP_CHECK="1")).stdout
    check("and the stop is forgotten", "NOMODEL" not in r, r)
    # 30.3.0: a card with the untaught model of 28.1.0 gets hers, and keeps the old file until hers is whole; a model of one's own stays
    def called(name): b = bytearray(whole); b[128:192] = name.encode().ljust(64, b"\0"); return bytes(b)
    Server.asked[:], Server.plan = [], []; old, own = card("old", called("Qwen2.5-0.5B-Instruct")), card("own", called("Qwen2.5-0.5B-Instruct-mine"))
    with Boot("old", old, net=True) as b:
        check("the untaught model is replaced with nobody asking", b.wait(note, 40) and b.wait(done, 60), b.uart()[-300:])
        out = b.ask("llm " + FIRST); check("... and hers answers", right(out, FIRST), detail(out, FIRST))
    got = subprocess.run(["mtype", "-i", "%s@@%d" % (old, PART * 512), "::JT/SAMANTHA.LLM"], capture_output=True, env=dict(os.environ, MTOOLS_SKIP_CHECK="1")).stdout
    check("the card holds hers, byte for byte", got == whole, "%d bytes, not %d" % (len(got), size)); Server.asked[:] = []
    with Boot("own", own, net=True) as b:
        time.sleep(22); out = b.ask("llm " + FIRST); check("a model somebody put there is left alone", not Server.asked and right(out, FIRST), (Server.asked, detail(out, FIRST)))
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
    # 2026-12-19: a restart in the middle does not cost what has come
    build("", *urls, "LLM_KEEP=20000"); disk = card("half", None); Server.asked[:], Server.plan = [], [(1 << 30, .3)] * 3
    with Boot("half", disk, net=True) as b:
        b.ask("llm get", "downloading the model"); check("what has come goes to the card on the way", b.wait(r"on the card so far, \d+ bytes[\s\S]*on the card so far, \d+ bytes", 60), b.uart()[-300:])
        n = int(re.findall(r"on the card so far, (\d+)", b.uart())[-1])
    with Boot("half2", disk, net=True) as b:
        out = b.ask("llm " + FIRST, "no model on the card|tokens"); check("half a model is no model", "no model on the card" in out, out[-200:])
        Server.asked[:], Server.plan = [], []
        b.ask("llm get", "downloading the model"); check("after a restart it ends", b.wait(done, 60), b.uart()[-300:])
        check("from what the card had, not from 0", Server.asked and Server.asked[0] >= n > 0, (n, Server.asked))
        out = b.ask("llm " + FIRST); check("... and answers", right(out, FIRST), detail(out, FIRST))
    got = subprocess.run(["mtype", "-i", "%s@@%d" % (disk, PART * 512), "::JT/SAMANTHA.LLM"], capture_output=True, env=dict(os.environ, MTOOLS_SKIP_CHECK="1")).stdout
    check("byte for byte", got == whole, "%d bytes, not %d" % (len(got), size)); Server.plan = []
    # 2026-12-19: over https, a connection that ends in an error keeps what came before it (the board fell back to 1 MB each time)
    import ssl
    ca, cakey, cert, key, csr, ext = (os.path.join(tmp, n) for n in ("ca.pem", "ca.key", "cert.pem", "key.pem", "leaf.csr", "leaf.ext"))
    def openssl(*a): subprocess.run(["openssl", *a], check=True, capture_output=True)
    openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "4", "-subj", "/CN=JT model CA", "-addext", "basicConstraints=critical,CA:TRUE", "-keyout", cakey, "-out", ca)
    openssl("req", "-new", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=10.0.2.2", "-keyout", key, "-out", csr)
    open(ext, "w").write("basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:10.0.2.2\n")
    openssl("x509", "-req", "-in", csr, "-CA", ca, "-CAkey", cakey, "-CAcreateserial", "-days", "2", "-sha256", "-extfile", ext, "-out", cert)
    tsrv = http.server.ThreadingHTTPServer(("0.0.0.0", 0), Server); ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); ctx.load_cert_chain(cert, key)
    tsrv.socket = ctx.wrap_socket(tsrv.socket, server_side=True); threading.Thread(target=tsrv.serve_forever, daemon=True).start()
    subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
    build("", "LLM_URL=https://10.0.2.2:%d/SAMANTHA.LLM" % tsrv.server_port, urls[1], "TLS_TA=" + ca)
    Server.asked[:], Server.plan, Server.junk = [], [(30000, 0), (30000, 0)], True
    with Boot("junk", card("junk", None), net=True) as b:
        b.ask("llm get", "downloading the model"); check("https, broken twice by a bad record: it ends", b.wait(done, 90), b.uart()[-400:])
        check("... each time from what it had", len(Server.asked) == 3 and 0 == Server.asked[0] < Server.asked[1] < Server.asked[2], Server.asked)
    Server.junk = False; subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
    f = os.path.join(tmp, "ears"); tiny_stt.Tiny(1).write(f); Server.ears = open(f, "rb").read(); Server.blob, Server.asked[:], disk = whole, [], card("both", None)
    build("", "LLM_URL=http://10.0.2.2:%d/SAMANTHA.LLM" % srv.server_port, "LLM_SHA=" + hashlib.sha256(whole).hexdigest(), "STT_URL=http://10.0.2.2:%d/HEARING.STT" % srv.server_port, "STT_SHA=" + hashlib.sha256(Server.ears).hexdigest())
    with Boot("both", disk, net=True, mem=2048) as b:
        out = b.ask("llm get", "downloading"); check("her hearing is missing too: that comes first", "downloading her hearing" in out, out[-300:])
        check("then the model, with nobody asking again", b.wait(done, 60) and b.uart().find("Samantha can hear without the internet now") in range(1, b.uart().find(done)) and (Server.ears_asked, len(Server.asked)) == (1, 1), (Server.ears_asked, Server.asked, b.uart()[-400:]))
    got = [subprocess.run(["mtype", "-i", "%s@@%d" % (disk, PART * 512), "::JT/" + n], capture_output=True, env=dict(os.environ, MTOOLS_SKIP_CHECK="1")).stdout for n in ("HEARING.STT", "SAMANTHA.LLM")]
    check("the card holds both, byte for byte", got == [Server.ears, whole], [len(g) for g in got])
    build("", "LLM_URL=http://10.0.2.2:%d/SAMANTHA.LLM" % srv.server_port, "LLM_SHA=" + hashlib.sha256(whole).hexdigest())
    Server.blob, Server.asked[:], disk = whole, [], card("full", None, full=size // 2)
    with Boot("full", disk, net=True) as b:
        b.ask("llm get", "downloading the model"); check("no room on the card: she says so", b.wait("The card has no room for the model", 60), b.uart()[-300:])
        b.ask("rm fill", r"rm: |removed|@tree", 30); time.sleep(3)
        out = b.ask("llm get", "llm: "); check("with room made, what was downloaded is saved, not fetched again", "here already" in out and b.wait(done, 60) and len(Server.asked) == 1, (Server.asked, b.uart()[-500:]))
        out = b.ask("llm " + FIRST); check("... and answers", right(out, FIRST), detail(out, FIRST))
    with Boot("out", card("out", whole, users=True), who=("ann", "hunter22")) as b:
        out = b.ask("llm " + FIRST); check("ann is answered", right(out, FIRST), detail(out, FIRST))
        names = symbols(os.path.join(arch, "kernel8.elf"))
        def held(name, n):
            f = os.path.join(tmp, "mem"); b.cmd("pmemsave", val=names[name], size=n, filename=f); return open(f, "rb").read()
        check("(her question and the answer are in memory)", FIRST.encode() in held("sam_q", 64) and any(held("turn_reply", 64)), held("sam_q", 64))
        b.ask("logout", "login: screen up", 15); time.sleep(1)
        check("signed out: neither is there any more", not any(held("sam_q", 64)) and not any(held("turn_reply", 2048)) and not any(held("npast", 4)), (held("sam_q", 64), held("npast", 4)))
    Server.blob, disk = bytes(broken), card("wrong", None)
    with Boot("wrong", disk, net=True) as b:
        b.ask("llm get", "downloading the model"); check("a wrong byte on the way: thrown away", b.wait("isn't the right file", 40) and done not in b.uart(), b.uart()[-300:])
    r = subprocess.run(["mdir", "-b", "-i", "%s@@%d" % (disk, PART * 512), "::JT"], capture_output=True, text=True, env=dict(os.environ, MTOOLS_SKIP_CHECK="1")).stdout
    check("and nothing is written", "SAMANTHA" not in r, r)
    build("-DLLM_BREAK")
    with Boot("broken", card("whole", whole)) as b:
        out = b.ask("llm " + FIRST); check("the build with no rotary positions does not match: the check can tell", said(out)[1] > 0 and not right(out, FIRST), detail(out, FIRST))
finally:
    for f in ("llm.o", "stt.o", "llm_get.o", "llm.cfg", "kernel8.elf"):   # the next build must not be handed the broken one
        if os.path.exists(os.path.join(arch, f)): os.remove(os.path.join(arch, f))
    shutil.rmtree(tmp, ignore_errors=True)
if fails: print("FAIL: " + "; ".join(fails)); sys.exit(1)
print("PASS: with no network the Pi answers by itself: the model on the card runs exactly, and a bad card or a small machine gets a plain line")

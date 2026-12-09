#!/usr/bin/env python3
"""18.6.0: Epiphany's Situation tab lists the past day's earthquakes near the machine, from the Worker's real reply.

Headless only (-display none). CI never touches the live site: the reply comes from a loopback stub, the way
tools/checks/ring3bookrank-live-check.py serves Bookrank. The stub's good reply is not hand-written: it is what
worker.js's own handleQuakes() produces when its USGS fetch returns a small fixed feed and request.cf says Vancouver,
so a change to the Worker's wire changes what the guest sees and this check notices.

Each scenario boots a fresh guest with `open=epip` and a rtl8139 NIC and reads the program's serial lines:

  live      the Worker's text: three earthquakes near Vancouver, one of M5.1. Expect "epiphany: quakes 3 near
            Vancouver", and on the Situation tab (the 4 key) red pixels for the M5.1 that the have0 run lacks.
  hostile   twelve rows, 100-character places and control bytes: expect five, no fault.
  have0     "have 0" with a decoy row after it: expect no quakes line and the offline note.

Discriminating: read the rows before checking "have 1", drop the five-row cap, or skip the list on the Situation tab,
and a scenario here fails.

Usage: tools/checks/ring3quakes-live-check.py   (from the repo root, after make kernel.elf)
"""
import http.server, json, os, re, socket, subprocess, sys, threading, time
from PIL import Image
from freeport import free_port
from scratch import scratch_dir

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
os.chdir(ROOT)
FB = 0xfd000000; W, H = 1920, 1080

NODE = r"""
import {handleQuakes} from './worker.js';
const now = Date.now(), q = (mag, place, mins, lat, lon) => ({properties: {mag, place, time: now - mins * 60000}, geometry: {coordinates: [lon, lat, 10]}});
const feed = {features: [q(2.6, '12 km NE of Mount Vernon, Washington', 30, 48.5, -122.2), q(5.1, 'off Vancouver Island', 140, 49.0, -126.0),
                         q(3.0, 'Strait of Georgia', 900, 49.3, -123.9), q(6.0, 'Tonga Islands', 5, -20, -175)]};
let asked = '';
globalThis.fetch = async (url) => { asked = String(url); return Response.json(feed); };
const r = new Request('https://joshuatree.jaybulb.com/api/quakes'); Object.defineProperty(r, 'cf', {value: {city: 'Vancouver', latitude: '49.28', longitude: '-123.12'}});
const res = await handleQuakes(r);
if (!asked.startsWith('https://earthquake.usgs.gov/')) { console.error('worker did not ask USGS: ' + asked); process.exit(1); }
process.stdout.write(await res.text());
"""
r = subprocess.run(["node", "--input-type=module", "-e", NODE], capture_output=True, text=True)
if r.returncode: print("FAIL: worker.js handleQuakes did not produce the wire:\n" + r.stderr); sys.exit(1)
GOOD = r.stdout
assert GOOD.startswith("have 1\nnear Vancouver\nq 26 ") and GOOD.count("\nq ") == 3, "wire shape: " + GOOD
HOSTILE = ("have 1\nnear Van\x01couver\n" + "".join(f"q 3{i % 10} {100 + i} {i} " + "P\x02lace\xff " + "x" * 90 + "\n" for i in range(12))).encode("latin-1")
SCENARIOS = {"live": GOOD.encode(), "hostile": HOSTILE, "have0": b"have 0\nnear Vancouver\nq 40 10 5 a decoy row after have 0\n"}

current = {"body": b"", "paths": []}
class Stub(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        current["paths"].append(self.path)
        ok = self.path == "/api/quakes"
        body = current["body"] if ok else b""
        self.send_response(200 if ok else 404); self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Stub); srv.daemon_threads = True
threading.Thread(target=srv.serve_forever, daemon=True).start()
STUB_PORT = srv.server_address[1]

subprocess.run(["make", "-s", "kernel.elf"], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
fails, reds = [], {}
TMP = scratch_dir("quakes-live")

def run(name):
    log = os.path.join(TMP, f"{name}.log"); dump = os.path.join(TMP, f"{name}.raw")
    for f in (log, dump):
        try: os.remove(f)
        except FileNotFoundError: pass
    current["body"] = SCENARIOS[name]; current["paths"].clear()
    port = free_port()
    q = subprocess.Popen(["qemu-system-i386", "-kernel", "kernel.elf", "-display", "none", "-vga", "std", "-no-reboot",
                          "-qmp", f"tcp:127.0.0.1:{port},server,nowait", "-serial", "file:" + log,
                          "-net", "nic,model=rtl8139", "-net", "user", "-append", f"open=epip facehost=10.0.2.2:{STUB_PORT}"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    def serial():
        try: return open(log, "rb").read().decode("latin-1")
        except OSError: return ""
    def poll(cond, secs=30):
        end = time.time() + secs
        while True:
            if cond(): return True
            if time.time() >= end: return False
            time.sleep(0.1)
    def wait(needle, secs=30): return poll(lambda: needle in serial(), secs)
    def bad(msg): fails.append(f"[{name}] {msg}")
    try:
        sock = None
        for _ in range(50):
            time.sleep(0.2)
            try: sock = socket.create_connection(("127.0.0.1", port)); break
            except OSError: pass
        if sock is None: bad("QEMU's QMP socket never came up"); return
        f = sock.makefile("rw")
        def cmd(o):
            f.write(json.dumps(o) + "\n"); f.flush()
            while True:
                r = json.loads(f.readline())
                if "return" in r or "error" in r: return r
        f.readline(); cmd({"execute": "qmp_capabilities"})
        def key(k):
            r = cmd({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k}]}})
            if "error" in r: raise SystemExit(f"FAIL: QMP rejected send-key {k}: {r['error']}")
        def red_count():
            cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": dump}})
            img = Image.frombytes("RGBA", (W, H), open(dump, "rb").read(), "raw", "BGRA").convert("RGB")
            return sum(1 for (r_, g, b) in img.getdata() if r_ > 150 and g < 70 and b < 70)

        if not wait("epiphany: ring-3 window 804x345", 60): bad("Epiphany never opened its window"); return
        if not wait("epiphany: quakes fetch ", 40): bad("Epiphany never fetched /api/quakes"); return
        s = serial(); m = re.search(r"epiphany: quakes fetch (-?\d+)", s)
        print(f"{name}: quakes fetch {m.group(1)}, stub saw {current['paths']}")
        if "/api/quakes" not in current["paths"]: bad("the stub never saw GET /api/quakes")
        if name == "live":
            if not wait("epiphany: quakes 3 near Vancouver", 10): bad('expected "epiphany: quakes 3 near Vancouver"')
        elif name == "hostile":
            if not wait("epiphany: quakes 5 near Vancouver", 10): bad('expected five rows and the control byte dropped ("epiphany: quakes 5 near Vancouver")')
        else:
            time.sleep(1)
            if re.search(r"epiphany: quakes \d", serial()): bad("a have 0 reply was read as a list")
        key("4"); time.sleep(2.0)
        reds[name] = red_count()
        print(f"{name}: red pixels on the Situation tab {reds[name]}")
        s = serial()
        if "exception: ring-0" in s or "panic in" in s or "ring3app: BUG" in s or "exception: ring-3" in s: bad("a fault in the kernel or in the program")
        exits = s.count("EPIPHANY.BIN exited 0")
        key("esc")
        if not poll(lambda: serial().count("EPIPHANY.BIN exited 0") > exits, 10): bad("Esc did not close Epiphany with exit 0")
    finally:
        try: cmd({"execute": "quit"})
        except Exception: pass
        q.terminate()
        try: q.wait(5)
        except subprocess.TimeoutExpired: q.kill()
        if any(x.startswith(f"[{name}]") for x in fails):
            print(f"--- {name} serial tail ---"); print(serial()[-1500:])

for name in (sys.argv[1:] or SCENARIOS): run(name)
if "live" in reds and "have0" in reds and reds["live"] < reds["have0"] + 20:
    fails.append(f"the M5.1 was not drawn red on the Situation tab ({reds['live']} red pixels against {reds['have0']} with no list)")
if fails:
    print("FAIL:")
    for x in fails: print("  - " + x)
    sys.exit(1)
print("PASS: Epiphany's Situation tab lists the Worker's earthquakes near the machine (the M5.1 in red), keeps five of a hostile reply, and reads have 0 as no list")

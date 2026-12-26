#!/usr/bin/env python3
"""18.6.0: Epiphany's Situation tab lists the past day's earthquakes near the machine, from the Worker's real reply.
18.7.0: and the weather warnings in effect there, from the Worker's /api/wxalerts.
18.11.1: and a price alert that fires shows in red in Epiphany's own command bar (the i386 kernel has no menu bar notices).

Headless only (-display none). CI never touches the live site: the reply comes from a loopback stub, the way
tools/checks/ring3bookrank-live-check.py serves Kernel. The stub's good reply is not hand-written: it is what
worker.js's own handleQuakes() produces when its USGS fetch returns a small fixed feed and request.cf says Vancouver,
and handleWxAlerts() the same with a fixed Environment Canada feed, so a change to the Worker's wire changes what the
guest sees and this check notices.

Each scenario boots a fresh guest with `open=epip` and a rtl8139 NIC and reads the program's serial lines:

  live      the Worker's text: three earthquakes near Vancouver, one of M5.1. Expect "epiphany: quakes 3 near
            Vancouver", and on the Situation tab (the 4 key) red pixels for the M5.1 that the have0 run lacks. Two
            warnings, one orange: expect "epiphany: warnings 2 near Vancouver" and orange the have0 run lacks.
  hostile   twelve rows, 100-character places and control bytes: expect five, no fault. Eight warning rows, two
            with a rank out of range: expect three.
  have0     "have 0" with a decoy row after it, for both: expect no quakes or warnings line and the offline notes.
  alert     live quotes, AAPL at $262.30: "/" "aapl above 250" Enter fires at once. Expect "epiphany: alert AAPL: above
            $250.00, now $262.30" and red in the command bar that was not there before.

Discriminating: read the rows before checking "have 1", drop the five-row or three-warning cap, keep a rank out of
range, or skip either list on the Situation tab, and a scenario here fails.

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
WX_NODE = r"""
import {handleWxAlerts} from './worker.js';
const a = (name, colour, area) => ({properties: {alert_name_en: name, risk_colour_en: colour, feature_name_en: area, status_en: 'issued',
                                                 event_end_datetime: new Date(Date.now() + 86400000).toISOString()}});
const feed = {features: [a('rainfall warning', 'yellow', 'Metro Vancouver'), a('wind warning', 'orange', 'Howe Sound')]};
let asked = '';
globalThis.fetch = async (url) => { asked = String(url); return Response.json(feed); };
const r = new Request('https://joshuatree.jaybulb.com/api/wxalerts');
Object.defineProperty(r, 'cf', {value: {city: 'Vancouver', country: 'CA', latitude: '49.28', longitude: '-123.12'}});
const res = await handleWxAlerts(r);
if (!asked.startsWith('https://api.weather.gc.ca/')) { console.error('worker did not ask Environment Canada: ' + asked); process.exit(1); }
process.stdout.write(await res.text());
"""
r = subprocess.run(["node", "--input-type=module", "-e", NODE], capture_output=True, text=True)
if r.returncode: print("FAIL: worker.js handleQuakes did not produce the wire:\n" + r.stderr); sys.exit(1)
GOOD = r.stdout
assert GOOD.startswith("have 1\nnear Vancouver\nq 26 ") and GOOD.count("\nq ") == 3, "wire shape: " + GOOD
r = subprocess.run(["node", "--input-type=module", "-e", WX_NODE], capture_output=True, text=True)
if r.returncode: print("FAIL: worker.js handleWxAlerts did not produce the wire:\n" + r.stderr); sys.exit(1)
WX_GOOD = r.stdout
assert WX_GOOD == "have 1\nnear Vancouver\nsrc ec\nw 2 Wind warning: Howe Sound\nw 1 Rainfall warning: Metro Vancouver\n", "wx wire: " + WX_GOOD
WX_HOSTILE = ("have 1\nnear Van\x01couver\nsrc ec\nw 9 out of range\nw 0 out of range\n"
              + "".join(f"w 3 W\x02arning\xff {i} " + "x" * 90 + "\n" for i in range(6))).encode("latin-1")
WX = {"live": WX_GOOD.encode(), "hostile": WX_HOSTILE, "have0": b"have 0\nnear Vancouver\nsrc ec\nw 3 a decoy row after have 0\n"}
# 18.11.1: the alert scenario has no lists and live quotes (user/epiphany.c fetch_quotes: "SYM CENTS PREVCENTS")
WX["alert"] = b"have 0\n"
QUOTES = {"alert": b"AAPL 26230 25000\n"}
HOSTILE = ("have 1\nnear Van\x01couver\n" + "".join(f"q 3{i % 10} {100 + i} {i} " + "P\x02lace\xff " + "x" * 90 + "\n" for i in range(12))).encode("latin-1")
SCENARIOS = {"live": GOOD.encode(), "hostile": HOSTILE, "have0": b"have 0\nnear Vancouver\nq 40 10 5 a decoy row after have 0\n"}
SCENARIOS["alert"] = b"have 0\n"   # 18.11.1, after the dict it joins

# 30.30.0: the fear and greed score from /api/mood: a real one, one out of range, and a decoy after "have 0"
MOOD = {"live": b"have 1\nmood 31\n", "hostile": b"have 1\nmood 250\n", "have0": b"have 0\nmood 12\n"}
current = {"body": b"", "wx": b"", "quotes": b"", "mood": b"", "paths": []}
class Stub(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        current["paths"].append(self.path)
        ok = self.path in ("/api/quakes", "/api/wxalerts") or (self.path == "/api/mood" and current["mood"]) or (self.path == "/api/quotes" and current["quotes"])
        body = {"/api/quakes": current["body"], "/api/wxalerts": current["wx"], "/api/quotes": current["quotes"], "/api/mood": current["mood"]}.get(self.path, b"") if ok else b""
        self.send_response(200 if ok else 404); self.send_header("Content-Type", "text/plain")
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Stub); srv.daemon_threads = True
threading.Thread(target=srv.serve_forever, daemon=True).start()
STUB_PORT = srv.server_address[1]

subprocess.run(["make", "-s", "kernel.elf"], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
fails, reds, oranges = [], {}, {}
TMP = scratch_dir("quakes-live")

def run(name):
    log = os.path.join(TMP, f"{name}.log"); dump = os.path.join(TMP, f"{name}.raw")
    for f in (log, dump):
        try: os.remove(f)
        except FileNotFoundError: pass
    current["body"] = SCENARIOS[name]; current["wx"] = WX[name]; current["quotes"] = QUOTES.get(name, b""); current["mood"] = MOOD.get(name, b""); current["paths"].clear()
    port = free_port()
    q = subprocess.Popen(["qemu-system-i386", "-nic", "none", "-kernel", "kernel.elf", "-display", "none", "-vga", "std", "-no-reboot",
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
        for _ in range(150):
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
        def counts():   # red (the M4.5 and up, a red warning) and orange (an orange warning's mark, 0xE8710A)
            cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": dump}})
            img = Image.frombytes("RGBA", (W, H), open(dump, "rb").read(), "raw", "BGRA").convert("RGB")
            px = list(img.getdata())
            return (sum(1 for (r_, g, b) in px if r_ > 150 and g < 70 and b < 70),
                    sum(1 for (r_, g, b) in px if r_ > 200 and 90 <= g <= 140 and b < 40))

        if not wait("epiphany: ring-3 window 804x345", 60): bad("Epiphany never opened its window"); return
        if not wait("epiphany: quakes fetch ", 40): bad("Epiphany never fetched /api/quakes"); return
        s = serial(); m = re.search(r"epiphany: quakes fetch (-?\d+)", s)
        print(f"{name}: quakes fetch {m.group(1)}, stub saw {current['paths']}")
        if "/api/quakes" not in current["paths"]: bad("the stub never saw GET /api/quakes")
        if not wait("epiphany: warnings fetch ", 20): bad("Epiphany never fetched /api/wxalerts")
        if "/api/wxalerts" not in current["paths"]: bad("the stub never saw GET /api/wxalerts")
        if name != "alert":   # 30.30.0: the gauge is live only for a score from 0 to 100 under "have 1"
            if "/api/mood" not in current["paths"]: bad("the stub never saw GET /api/mood")
            got = re.search(r"epiphany: mood (\d+)", serial())
            if name == "live" and (not got or got.group(1) != "31"): bad(f'expected "epiphany: mood 31", got {got and got.group(0)}')
            if name != "live" and got: bad(f"a score that should be refused was taken: {got.group(0)}")
        if name == "live":
            if not wait("epiphany: quakes 3 near Vancouver", 10): bad('expected "epiphany: quakes 3 near Vancouver"')
            if not wait("epiphany: warnings 2 near Vancouver", 10): bad('expected "epiphany: warnings 2 near Vancouver"')
        elif name == "hostile":
            if not wait("epiphany: quakes 5 near Vancouver", 10): bad('expected five rows and the control byte dropped ("epiphany: quakes 5 near Vancouver")')
            if not wait("epiphany: warnings 3 near Vancouver", 10): bad('expected three warnings, the out-of-range ranks dropped ("epiphany: warnings 3 near Vancouver")')
        else:
            time.sleep(1)
            if re.search(r"epiphany: quakes \d", serial()): bad("a have 0 reply was read as a list")
            if re.search(r"epiphany: warnings \d", serial()): bad("a have 0 warnings reply was read as a list")
        # 30.35.0: a slow runner had not drawn the tab two seconds after the key, so the picture was of the first tab: press again
        # until it shows (4 only ever goes to this tab). 30.41.0: read off the tab's own blue, at its left edge. "The picture
        # changed" is no proof any more: the app repaints as each reply lands.
        def on_situation():
            cmd({"execute": "pmemsave", "arguments": {"val": FB, "size": W * H * 4, "filename": dump}})
            at = ((72 + 8 + 4) * 2 * W + (78 + 346 + 3) * 2) * 4   # the window's content is at 78,72; user/epiphany.c draws the tab at 346,8
            return open(dump, "rb").read()[at:at + 3] == b"\xff\x84\x0a"
        if on_situation(): bad("the Situation tab is up before its key")
        end = time.time() + 30
        while True:
            key("4"); time.sleep(2.0)
            if on_situation(): break
            if time.time() > end: bad("the 4 key never showed the Situation tab"); break
        time.sleep(1.0); reds[name], oranges[name] = counts()
        print(f"{name}: red pixels on the Situation tab {reds[name]}, orange {oranges[name]}")
        if name == "alert":   # 18.11.1: set an alert that is already true; it fires at once and shows in the command bar
            if not re.search(r"epiphany: fetch [1-9]", serial()): bad("the stub's quotes were not read as live")
            for k in ["slash", "a", "a", "p", "l", "spc", "a", "b", "o", "v", "e", "spc", "2", "5", "0", "ret"]: key(k); time.sleep(0.08)
            if not wait("epiphany: alert AAPL: above $250.00, now $262.30", 10):
                bad('a true alert did not fire ("epiphany: alert AAPL: above $250.00, now $262.30")')
            time.sleep(1.0)
            after, _ = counts()
            print(f"alert: red pixels after it fired {after} (before {reds[name]})")
            if after < reds[name] + 40: bad(f"the fired alert was not drawn in red in the command bar ({after} red pixels against {reds[name]})")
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
if "live" in oranges and "have0" in oranges and oranges["live"] < oranges["have0"] + 60:
    fails.append(f"the orange wind warning had no orange mark ({oranges['live']} orange pixels against {oranges['have0']} with no list)")
if fails:
    print("FAIL:")
    for x in fails: print("  - " + x)
    sys.exit(1)
print("PASS: Epiphany's Situation tab lists the Worker's earthquakes (the M5.1 in red) and weather warnings (an orange mark) near the machine, keeps five and three of a hostile reply, reads have 0 as no list, and a fired alert shows in red in the window")

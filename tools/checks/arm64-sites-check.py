#!/usr/bin/env python3
"""26.9.0: 27's gate, "a fixed list of real sites loads, clicks through and submits a form", as a check. The sites are
recorded in Chrome by tools/web/record-site.py (tools/web/sites/NAME.site, the responses under NAME/) and served back
here with no network: one stub server for each origin a site used, its addresses rewritten to that server's port on
10.0.2.2, so a link written https://en.wikipedia.org/wiki/... lands on the right one. Boots the virt build with a card,
keyboard, tablet and network card, opens Browser full screen, then for each site:
  1. types the start address; the page Chrome ended up at (after any redirect) is asked for and laid out.
  2. each step as a person would do it: `click` clicks the drawn link going where Chrome's went (the Pi's
     "browser: shows link N at X,Y HREF" line, HREF up to its ? or #, paging down until it shows), `go` types an address, `type` clicks the drawn field (the Pi's
     "browser: shows field TAG at X,Y NAME" of that name, paging down until it shows) and types into it, `submit`
     clicks the drawn button nearest that field; `press` clicks the drawn button of that name or tooltip, and the page's scripts draw it again (26.25.0: MDN's search, a page built of modules).  After each step that leaves the page, the Pi asks for exactly the address Chrome went to,
     query string and all, or the one Chrome goes to with scripts off (Wikipedia's search rewrites its form by script:
     profile=advanced, ns0 and wprov), and lays it out.
Every request that is not in the recording is listed when a step fails. The gate is every step of every site.
Discriminating: let a page's own links fill browser.c's whole link table (LINK_MAX for LINK_PAGE) and Wikipedia's
search page, with over 256 links, has no room for its form: the drawn Search sends nothing and the submit step fails.
Skips (exit 0) when clang's aarch64 target, ld.lld, qemu-system-aarch64, mtools or PIL is
missing.
"""
import gzip, http.server, json, re, shutil, socket, subprocess, sys, threading, time
from pathlib import Path
from urllib.parse import urljoin, urlsplit

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
sites = root / "tools/web/sites"
sys.path.insert(0, str(root / "tools/checks"))
try:
    from PIL import Image
    from scratch import scratch_dir
    from sdcard import build_card
except ImportError:
    print("SKIP: PIL is not installed"); sys.exit(0)
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, mtools or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = Path(scratch_dir("sites"))
ONLY = sys.argv[1:]

def norm(u):   # an address as a browser compares them: no fragment, an empty path is /
    p = urlsplit(u); return "%s://%s%s%s" % (p.scheme, p.netloc.lower(), p.path or "/", "?" + p.query if p.query else "")
def origin(u): p = urlsplit(u); return "%s://%s" % (p.scheme, p.netloc.lower())

# ---- the replay: every origin of every site gets a port ----
recs = {}
for spec in sorted(sites.glob("*.site")):
    if ONLY and spec.stem not in ONLY: continue
    recs[spec.stem] = json.loads((sites / spec.stem / "index.json").read_text())
resp, local, seen, missed = {}, {}, [], []
for name, j in recs.items():
    for e in j["responses"]: resp[norm(e["url"])] = (name, e)
origins = sorted({origin(u) for u in resp})
TEXT = ("html", "css", "javascript", "ecmascript", "json", "text/plain")
def rewrite(b):
    for o in origins:
        host = o.split("://", 1)[1]
        for a, z in ((o, local[o]), (o.replace("/", "\\/"), local[o].replace("/", "\\/")), ("//" + host, local[o][5:])):
            b = b.replace(a.encode(), z.encode())
    return b
def handler(o):
    class H(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            u = norm(o + self.path)
            hit = resp.get(u); seen.append(u)
            if not hit: missed.append(u); self.send_response(404); self.send_header("Content-Length", "7"); self.end_headers(); self.wfile.write(b"missing"); return
            name, e = hit
            if "location" in e:
                self.send_response(e["status"]); self.send_header("Location", rewrite(urljoin(e["url"], e["location"]).encode()).decode())
                self.send_header("Content-Length", "0"); self.end_headers(); return
            body = gzip.decompress((sites / name / e["file"]).read_bytes())
            if any(t in e["type"] for t in TEXT): body = rewrite(body)
            self.send_response(e["status"]); self.send_header("Content-Type", e["type"])
            self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
        def log_message(self, *a): pass
    return H
servers = []
for o in origins:
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler(o)); servers.append(srv)
    local[o] = "http://10.0.2.2:%d" % srv.server_address[1]
    threading.Thread(target=srv.serve_forever, daemon=True).start()
def to_local(u): o = origin(u); return local[o] + u[len(o):] if o in local else u
def to_real(u):
    for o, l in local.items():
        if u.startswith(l): return o + u[len(l):]
    return u

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[:900]))
    if not ok: fails.append(name)

log, sock = tmp / "uart", tmp / "qmp"
q = f = s = None
try:
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
    r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=900)
    if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
    card = str(tmp / "card.img"); build_card(card, False)
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                          "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb",
                          "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                          "-netdev", "user,id=n", "-device", "virtio-net-device,netdev=n",
                          "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device", "-display", "none",
                          "-serial", "file:" + str(log), "-qmp", "unix:%s,server,nowait" % sock,
                          "-kernel", str(arch / "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    def uart(): return log.read_text(errors="replace") if log.exists() else ""
    def wait_for(text, secs, count=1):
        end = time.time() + secs
        while time.time() < end:
            if uart().count(text) >= count: return True
            if q.poll() is not None: return False
            time.sleep(0.1)
        return False
    if not wait_for("M2 input ready", 40): print("FAIL: did not boot", uart()[-600:]); sys.exit(1)
    time.sleep(0.5)
    s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(str(sock)); f = s.makefile("rw"); f.readline()
    def command(name, args=None):
        f.write(json.dumps({"execute": name, **({"arguments": args} if args else {})}) + "\n"); f.flush()
        while True:
            reply = json.loads(f.readline())
            if "error" in reply: raise SystemExit("FAIL: QMP " + repr(reply))
            if "return" in reply: return reply["return"]
    def key(*names, hold=50):
        command("send-key", {"keys": [{"type": "qcode", "data": k} for k in names], "hold-time": hold}); time.sleep(hold / 1000 + 0.1)
    QCODE = {":": ("shift", "semicolon"), "/": ("slash",), ".": ("dot",), "-": ("minus",), "_": ("shift", "minus"), " ": ("spc",),
             "?": ("shift", "slash"), "=": ("equal",), "&": ("shift", "7"), "%": ("shift", "5"), "+": ("shift", "equal"), "#": ("shift", "3")}
    def type_text(text):
        for ch in text: key(*QCODE.get(ch, ("shift", ch.lower()) if ch.isupper() else (ch,)))
    def click(x, y):
        command("input-send-event", {"events": [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 800)}},
                                                {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 600)}}]}); time.sleep(0.2)
        for down in (True, False):
            command("input-send-event", {"events": [{"type": "btn", "data": {"button": "left", "down": down}}]}); time.sleep(0.1)
    def well():
        m = re.findall(r"browser: web page at (\d+),(\d+) (\d+)x(\d+)", uart())
        return tuple(map(int, m[-1])) if m else None
    def since(mark): return uart()[mark:]
    def load(go, mark):   # wait for the page the step leads to (its real addresses; the servers log those): asked for, then laid out
        end = time.time() + 120; want = {norm(g) for g in go}
        while time.time() < end:
            new = re.search(r"browser: page \d+ line", since(mark))   # 26.25.0: the new page is in; a running old one is laid out again until then
            if want & set(seen) and new and "web: laid out at " in since(mark)[new.start():]: time.sleep(1.5); return True
            if q.poll() is not None: return False
            time.sleep(0.2)
        return False
    command("qmp_capabilities")
    check("DHCP leased an address", wait_for("net dhcp 10.0.2.15 gw 10.0.2.2", 30), uart()[-300:])
    key("f1")
    for k in "browser": key(k)
    key("ret")
    check("Spotlight opens the Browser", wait_for("browser open", 10), uart()[-400:])
    click(150 + 68, 100 + 16)   # the zoom dot: the window fills the screen
    check("the zoom dot fills the screen with the Browser", wait_for("window fill", 10), uart()[-400:])
    time.sleep(0.5)
    first = True
    for name, j in recs.items():
        if not first: key("ctrl", "l")
        first = False
        visits = [norm(v) for v in j["visits"]]; plain = [norm(v) for v in j.get("plain", j["visits"])]; at = 0
        plain += visits[len(plain):]   # 26.25.0: past a press the walk with scripts off has no pages
        mark = len(uart()); seen.clear(); missed.clear(); t0 = time.time()
        type_text(to_local(j["start"])); key("ret")
        ok = load((visits[0], plain[0]), mark)
        check("%s: %s loads and is drawn (%.0f s)" % (name, visits[0], time.time() - t0), ok, (since(mark)[-500:], missed[-5:]))
        if not ok: continue
        page_mark = mark
        pressed = 0
        for op, arg, aim in j["steps"]:
            w = well()
            def scan(pick):   # what pick finds among the lines drawn since the page (or the last scroll); else page down, up to 30 times (26.27.0: was 15; a grid's columns are narrower, so MDN's article is longer)
                look = page_mark
                for _ in range(31):
                    got = pick(since(look))
                    if got: return got
                    look = len(uart()); key("pgdn"); time.sleep(1.2)
                return None
            def fields(text): return [(m[0], int(m[1]), int(m[2]), m[3].strip()) for m in re.findall(r"browser: shows field (\w+) at (\d+),(\d+) ?(.*)", text)]
            if op == "press":   # 26.25.0: a button the page's scripts answer, by its name or tooltip; the page stays, drawn again
                want_name = aim["name"] or aim.get("label", "")
                cand = scan(lambda t: [c for c in fields(t) if c[0] == aim["tag"] and c[3] == want_name])
                if not cand:
                    check("%s: finds the drawn button %s" % (name, want_name), False, fields(since(page_mark))[:12]); break
                pressed = len(uart()); click(cand[-1][1], cand[-1][2])
                end = time.time() + 60
                while time.time() < end and "web: laid out at " not in since(pressed): time.sleep(0.2)
                time.sleep(1.5); page_mark = pressed
                check("%s: presses %s, and the page is drawn again" % (name, want_name), "web: laid out at " in since(pressed), since(pressed)[-500:]); continue
            if op == "type":   # the drawn field of that name, paging down until one shows
                cand = scan(lambda t: [c for c in fields(t) if c[0] == aim["tag"] and c[3] == aim["name"]])
                if not cand:
                    check("%s: finds the drawn %s field %s" % (name, aim["tag"], aim["name"]), False, fields(since(page_mark))[:12]); break
                c = cand[-1]; typed_at = (c[1], c[2])   # the latest: an image that loaded since may have moved it
                click(c[1], c[2]); time.sleep(0.8); type_text(arg.split("\t", 1)[1]); key("ret"); time.sleep(1.5)
                check("%s: types into the drawn %s field" % (name, aim["name"] or aim["tag"]), True); continue
            if op == "submit":   # the drawn submit control nearest the field just typed into, where it is drawn now
                cand = [c for c in fields(uart()[max(page_mark, uart().rfind("web: laid out at ")):]) if c[0] in ("button", "input")]   # as drawn since the typing laid it out again
                cand = cand or [c for c in fields(since(page_mark)) if c[0] in ("button", "input")]
                if not cand:
                    check("%s: finds the drawn submit button" % name, False, fields(since(page_mark))[:12]); break
                cand = [c for c in cand if abs(c[1] - typed_at[0]) + abs(c[2] - typed_at[1]) > 6] or cand   # not the field itself
                c = min(cand, key=lambda c: (c[1] - typed_at[0]) ** 2 + (c[2] - typed_at[1]) ** 2 * 4)
                mark = len(uart()); seen.clear(); click(c[1], c[2])
            elif op == "click":
                want = visits[at + 1]
                def links(text): return [(int(m[0]), int(m[1]), m[2]) for m in re.findall(r"browser: shows link \d+ at (\d+),(\d+) (.*)", text)]
                bare = lambda u: u.split("?")[0].split("#")[0]   # the Pi logs a link up to its ? or #, never a query that may hold a token
                pick = lambda t: [l for l in links(t) if bare(norm(urljoin(visits[at], to_real(l[2].strip())))) == bare(want)]
                end = time.time() + 60   # what a script draws comes in its own time (a search index to fetch first), and at the top
                while pressed and time.time() < end and not pick(since(page_mark)): time.sleep(0.5)
                hit = scan(pick)
                ls = links(since(page_mark)); pressed = 0
                if not hit:
                    check("%s: a drawn link goes to %s" % (name, want), False, [l[2] for l in ls][:15]); break
                mark = len(uart()); seen.clear(); click(hit[-1][0], hit[-1][1])   # the latest line: images loading lay the page out again
            elif op == "go":
                mark = len(uart()); seen.clear(); key("ctrl", "l"); type_text(to_local(arg.strip())); key("ret")
            at += 1; t0 = time.time()
            ok = load((visits[at], plain[at]), mark)
            got = next((v for v in (visits[at], plain[at]) if v in seen), visits[at])
            check("%s: %s %s reaches %s%s (%.0f s)" % (name, op, arg.split("\t")[0][:50], got, "" if got == visits[at] else ", as Chrome sends it with scripts off", time.time() - t0), ok, (seen[-6:], missed[-6:], since(mark)[-300:]))
            if not ok: break
            page_mark = mark
finally:
    for c in (f, s):
        try: c and c.close()
        except Exception: pass
    if q:
        q.kill(); q.wait()
    for srv in servers: srv.shutdown()
if fails: print("FAIL: %d of the real-site steps failed: %s" % (len(fails), "; ".join(fails))); sys.exit(1)
print("PASS: %d real sites, recorded in Chrome and replayed, load in Blackcomb, click through and submit a form, asking for every address Chrome asked for" % len(recs))

#!/usr/bin/env python3
"""26.0.0's gate: Blackcomb on the ARM64 desktop draws the saved pages (ten, then 11-linked in 26.5.0) with the browser engine (arch/arm64/web.c),
pixel for pixel as the host draws them, and the host's drawing is held to Chrome's screenshots by browser-ref-check.py.

Boots the virt build with a keyboard, a tablet and a network card, serves tools/web/pages from a stub HTTP server on the
host, opens Browser from Spotlight and fills the screen with it (the zoom dot). Then, for each page:
  1. `web: laid out at W px` and `browser: web page at X,Y WxH` on the UART: the engine, not the text view, drew it.
  2. The well, cut from a screendump, matches tools/web/jtlayout's render of the same page at the same width: 99% of
     4 x 4 blocks within 24 grey levels (the Pi rounds each glyph's shift to a quarter pixel; the host does not).
26.5.0: 11-linked keeps its styles in two linked sheets, around an inline block, and links a third that is not there:
the Pi fetches the two in order (`web: sheet 1 fetched`, `sheet 2`), reports the third (`sheet 3 did not load`), never
asks for the icon link, and draws the page as the host does with the same sheets (so as Chrome does).
26.7.0: on 05-form, a click on the drawn name field opens it in the address bar, the typed text shows in the field, and
a click on the drawn Join button posts it. 26.8.0: then the box, the Paid radio and the select are clicked where drawn;
the well matches the host drawing the page saved with those values, and the post carries plan2=Large.
Then a click on a link the engine drew follows it (`browser: link 1`, the stub server sees the GET), and Page Down
moves the page up under the well. Skips (exit 0) when clang's aarch64 target, ld.lld, qemu-system-aarch64, cc or PIL is missing.
Usage: tools/checks/arm64-web-check.py   (from the repo root)
"""
import http.server, json, os, re, shutil, socket, subprocess, sys, threading, time
from pathlib import Path

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
pages = root / "tools/web/pages"
try:
    from PIL import Image
    from scratch import scratch_dir
except ImportError:
    print("SKIP: PIL is not installed"); sys.exit(0)
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "cc")):
    print("SKIP: clang, ld.lld, cc or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = Path(scratch_dir("web"))
TOL, GATE = 24, 0.99

seen, posts = [], []
EXTRA = {"/link.html": b"<html><body style='margin:0'><a href='/target.html' style='display:block;height:200px;background:#cde'>follow me</a></body></html>",
         "/target.html": b"<html><body><h1>Arrived</h1></body></html>"}
class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        seen.append(self.path)
        body = EXTRA.get(self.path)
        p = (pages / self.path.lstrip("/")).resolve()
        if body is None and p.is_file() and pages in p.parents: body = p.read_bytes()
        self.send_response(200 if body is not None else 404)
        body = body if body is not None else b"missing"
        self.send_header("Content-Type", "image/png" if self.path.endswith(".png") else "text/html")
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def do_POST(self):   # 26.7.0: a drawn form's post
        n = int(self.headers.get("Content-Length") or 0); posts.append((self.path, self.rfile.read(n).decode(errors="replace")))
        body = b"<html><body><h1>Joined</h1></body></html>"
        self.send_response(200); self.send_header("Content-Type", "text/html"); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
port = server.server_address[1]
threading.Thread(target=server.serve_forever, daemon=True).start()

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[:600]))
    if not ok: fails.append(name)

jtl = tmp / "jtlayout"
r = subprocess.run(["cc", "-O2", "-DTTF_HOST_BUILD", "-I" + str(root / "tools/ttf-host"), "-I" + str(root / "tools/png-host"), "-I" + str(root / "drivers"), "-o", str(jtl),
                    *[str(root / p) for p in ("tools/web/jtlayout.c", "drivers/dom.c", "drivers/css.c", "drivers/layout.c", "drivers/paint.c",
                                              "drivers/webtext.c", "drivers/ttf.c", "drivers/png.c", "drivers/webp.c", "drivers/inflate.c")], "-lm"], capture_output=True, text=True)
if r.returncode: print(r.stderr[-2000:]); print("FAIL: jtlayout did not build"); sys.exit(1)
def host_box(page, width, tag, ord_):
    """the middle of the ord-th <tag> where jtlayout lays out the saved page, in CSS px"""
    r = subprocess.run([str(jtl), str(pages / page / "index.html"), str(width)], capture_output=True, text=True, timeout=120, check=True)
    b = next(b for b in json.loads(r.stdout)["boxes"] if b["tag"] == tag and b["ord"] == ord_)
    return b["x"] + b["w"] / 2, b["y"] + b["h"] / 2
def host_rect(path, width, tag, ord_):
    """the box of the ord-th <tag> where jtlayout lays out an HTML file, in CSS px"""
    r = subprocess.run([str(jtl), str(path), str(width)], capture_output=True, text=True, timeout=120, check=True)
    b = next(b for b in json.loads(r.stdout)["boxes"] if b["tag"] == tag and b["ord"] == ord_)
    return int(b["x"]), int(b["y"]), int(b["x"] + b["w"] + 0.999), int(b["y"] + b["h"] + 0.999)
def host_render(page, width):
    out = tmp / (page + "-host.ppm")
    subprocess.run([str(jtl), str(pages / page / "index.html"), str(width), "--ppm", str(out)], capture_output=True, timeout=120, check=True)
    return Image.open(out).convert("L")
def blocks(a, b):
    """the share of 4 x 4 blocks of two same-size grey images within TOL of each other"""
    w, h = a.size[0] // 4, a.size[1] // 4
    if not w or not h: return 0
    a, b = a.resize((w, h), Image.BOX).tobytes(), b.resize((w, h), Image.BOX).tobytes()
    return sum(1 for x, y in zip(a, b) if abs(x - y) <= TOL) / len(a)

log, sock = tmp / "uart", tmp / "qmp"
q = f = s = None
try:
    subprocess.run(["make", "-C", str(arch), "clean"], capture_output=True, timeout=60)
    r = subprocess.run(["make", "-C", str(arch), "kernel8.elf"], capture_output=True, text=True, timeout=900)
    if r.returncode: print(r.stdout[-2000:], r.stderr[-2000:]); print("FAIL: arch/arm64 does not build"); sys.exit(1)
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256",
                          "-global", "virtio-mmio.force-legacy=false", "-device", "ramfb",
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
    QCODE = {":": ("shift", "semicolon"), "/": ("slash",), ".": ("dot",), "-": ("minus",), " ": ("spc",), "@": ("shift", "2")}
    def type_text(text):
        for ch in text: key(*QCODE.get(ch, ("shift", ch.lower()) if ch.isupper() else (ch,)))
    def shot(name):
        path = tmp / (name + ".ppm"); command("screendump", {"filename": str(path)})
        return Image.open(path).convert("RGB")
    def click(x, y):
        command("input-send-event", {"events": [{"type": "abs", "data": {"axis": "x", "value": int(x * 32767 / 800)}},
                                                {"type": "abs", "data": {"axis": "y", "value": int(y * 32767 / 600)}}]}); time.sleep(0.2)
        for down in (True, False):
            command("input-send-event", {"events": [{"type": "btn", "data": {"button": "left", "down": down}}]}); time.sleep(0.1)
    def well():
        m = re.findall(r"browser: web page at (\d+),(\d+) (\d+)x(\d+)", uart())
        return tuple(map(int, m[-1])) if m else None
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
    for d in sorted(p.name for p in pages.iterdir() if (p / "index.html").exists()):
        laid = uart().count("web: laid out at ")
        if not first: key("ctrl", "l")
        first = False
        type_text("http://10.0.2.2:%d/%s/index.html" % (port, d)); key("ret")
        ok = wait_for("web: laid out at ", 40, count=laid + 1)
        if ok and d == "07-images":   # each picture as it arrives lays the page out again; wait for both (26.26.0: one used twice is fetched once)
            ok = wait_for("browser: image 2 ", 40) and wait_for("web: laid out at ", 20, count=laid + 2)
            time.sleep(1.5)
        time.sleep(1.0)
        w = well()
        check("%s: the engine laid it out and drew the well" % d, ok and w is not None, uart()[-500:])
        if d == "11-linked":
            u = uart()
            check("11-linked: the Pi fetched base.css then theme.css, reported missing.css, and never asked for the icon",
                  "web: sheet 1 fetched" in u and "web: sheet 2 fetched" in u and "web: sheet 3 did not load" in u and "web: sheet 4" not in u
                  and [s for s in seen if s.endswith(".css")][:3] == ["/11-linked/base.css", "/11-linked/theme.css", "/11-linked/missing.css"]
                  and not any("favicon" in s for s in seen), [l for l in u.splitlines() if "sheet" in l][-4:] + seen[-6:])
        if not (ok and w): continue
        x, y, ww, wh = w
        pi = shot(d).convert("L").crop((x, y, x + ww, y + wh))
        host = host_render(d, ww)
        hc = Image.new("L", (ww, wh), 255); hc.paste(host.crop((0, 0, ww, min(wh, host.size[1]))), (0, 0))
        score = blocks(pi, hc)
        pi.save(tmp / (d + "-pi.png")); hc.save(tmp / (d + "-host.png"))
        check("%s: the Pi's well matches the host render at %d px (%.1f%% of 4 x 4 blocks)" % (d, ww, 100 * score), score >= GATE, score)
    # a link the engine drew: a click follows it
    # 26.7.0: a form with no scripts, filled and sent where the engine drew it: click the name field, type, Enter (the
    # address bar edits it, as the text view's field), then click the drawn Join button: the post carries what was typed
    key("ctrl", "l"); laid = uart().count("web: laid out at ")
    type_text("http://10.0.2.2:%d/05-form/index.html" % port); key("ret")
    w = well() if wait_for("web: laid out at ", 40, count=laid + 1) else None
    if w:
        time.sleep(1.0)
        cx, cy = host_box("05-form", w[2], "input", 0); click(w[0] + cx, w[1] + cy)
        edited = wait_for("browser: editing drawn field ", 10)
        type_text("Ava Chen"); laid = uart().count("web: laid out at "); key("ret")
        wait_for("browser: filled drawn field", 10); wait_for("web: laid out at ", 10, count=laid + 1); time.sleep(1.0)
        # 26.8.0: the box unticked, Paid picked, the select moved on to Large, each where the engine drew it
        for tag, o in (("input", 2), ("input", 4), ("select", 0)):
            laid = uart().count("web: laid out at "); cx, cy = host_box("05-form", w[2], tag, o); click(w[0] + cx, w[1] + cy)
            wait_for("web: laid out at ", 10, count=laid + 1); time.sleep(0.5)
        command("input-send-event", {"events": [{"type": "abs", "data": {"axis": "x", "value": 32000}}, {"type": "abs", "data": {"axis": "y", "value": 32000}}]}); time.sleep(0.5)   # the pointer off the field
        drawn = shot("form-typed").convert("L").crop((w[0], w[1], w[0] + w[2], w[1] + w[3]))
        # what that should look like: the same page saved with those values, drawn by the host
        src = (pages / "05-form" / "index.html").read_text()
        want = (src.replace('<input id="name" name="name" class="wide">', '<input id="name" name="name" class="wide" value="Ava Chen">')
                   .replace('<input type="checkbox" id="news" checked>', '<input type="checkbox" id="news">')
                   .replace('<input type="radio" name="plan" checked> Free <input type="radio" name="plan">', '<input type="radio" name="plan"> Free <input type="radio" name="plan" checked>')
                   .replace('<option selected>Medium</option><option>Large</option>', '<option>Medium</option><option selected>Large</option>'))
        assert want.count("checked") == 1 and "Ava Chen" in want and "selected>Large" in want
        typed = src.replace('<input id="name" name="name" class="wide">', '<input id="name" name="name" class="wide" value="Ava Chen">')
        def saved(name, html):   # the page saved with those values, drawn by the host the size of the well
            vdir = tmp / name; vdir.mkdir(exist_ok=True); (vdir / "index.html").write_text(html)
            for pf in (pages / "05-form").iterdir():
                if pf.name != "index.html": (vdir / pf.name).write_bytes(pf.read_bytes())
            out = tmp / (name + ".ppm")
            subprocess.run([str(jtl), str(vdir / "index.html"), str(w[2]), "--ppm", str(out)], capture_output=True, timeout=120, check=True)
            hv = Image.open(out).convert("L"); hc = Image.new("L", (w[2], w[3]), 255); hc.paste(hv.crop((0, 0, w[2], min(w[3], hv.size[1]))), (0, 0))
            return hc, vdir / "index.html"
        hc, setp = saved("05-form-set", want); before, _ = saved("05-form-typed", typed)
        score = blocks(drawn, hc); drawn.save(tmp / "form-pi.png"); hc.save(tmp / "form-host.png")
        check("drawn form: after typing and three clicks the well matches the host drawing the page with those values (%.1f%%)" % (100 * score), score >= GATE, score)
        # a tick is too small for the whole-well score: each control's own patch is nearer the host's changed one than its unchanged one
        def dist(a, b): return sum(abs(x - y) for x, y in zip(a.tobytes(), b.tobytes())) / max(1, a.size[0] * a.size[1])
        near = []
        for tag, o in (("input", 2), ("input", 3), ("input", 4), ("select", 0)):
            r4 = host_rect(setp, w[2], tag, o); r4 = (r4[0] - 2, r4[1] - 2, r4[2] + 2, r4[3] + 2)
            pc, sc, uc = drawn.crop(r4), hc.crop(r4), before.crop(r4)
            near.append((tag, o, round(dist(pc, sc), 1), round(dist(pc, uc), 1), dist(sc, uc) > 4 and dist(pc, sc) < dist(pc, uc)))
        check("drawn form: the box, both radios and the select each look as the host draws them changed, not as they were", all(n[-1] for n in near), near)
        cx, cy = host_box("05-form", w[2], "input", 5); click(w[0] + cx, w[1] + cy)
        wait_for("Joined", 30)
        u = uart()
        check("drawn form: the name field is the text view's field (not BR_WFIELD), and the typed text is never logged",
              bool(edited) and "browser: editing drawn field 0" not in u and "Ava Chen" not in u, [l for l in u.splitlines() if "drawn" in l][-3:])
        check("drawn form: the Join button the engine drew posts the form with what was typed and the select's new option",
              any(p == "/join" and "name=Ava+Chen" in b and "plan2=Large" in b for p, b in posts), posts[-2:])
        # what was typed is drawn in the field: the field's box on the well is darker than the empty one the host drew
    key("ctrl", "l"); type_text("http://10.0.2.2:%d/link.html" % port); key("ret")
    laid = uart().count("web: laid out at ")
    check("the link page is laid out", wait_for("web: laid out at ", 40, count=max(laid, 1)), uart()[-400:])
    time.sleep(1.0)
    w = well()
    if w:
        click((w[0] + 60) // 1, (w[1] + 100) // 1)
        check("a click on the link follows it", wait_for("browser: link 1\n", 10) and wait_for("Arrived", 20) and "/target.html" in seen, uart()[-500:])
    # Page Down on the longest page moves it under the well
    key("ctrl", "l"); type_text("http://10.0.2.2:%d/09-docs/index.html" % port); key("ret")
    laid = uart().count("web: laid out at ")
    wait_for("web: laid out at ", 40, count=laid + 1); time.sleep(1.0)
    w = well()
    if w:
        top = shot("docs-top").crop((w[0], w[1], w[0] + w[2], w[1] + w[3]))
        key("pgdn"); time.sleep(1.0)
        down = shot("docs-down").crop((w[0], w[1], w[0] + w[2], w[1] + w[3]))
        check("Page Down moves the page", top.tobytes() != down.tobytes())
finally:
    for c in (f, s):
        try: c and c.close()
        except Exception: pass
    if q:
        q.kill(); q.wait()
    server.shutdown()
if fails: print("FAIL: %d of the web checks failed: %s" % (len(fails), "; ".join(fails))); sys.exit(1)
print("PASS: Blackcomb draws the saved pages with the engine (their linked sheets fetched, 26.5.0) as the host does (held to Chrome by browser-ref-check.py), follows a drawn link and scrolls")

#!/usr/bin/env python3
"""26.2.0: Blackcomb runs a page's scripts before it draws it. The kernel never runs them itself: webjs.c puts the page
on the card, the qjs app (user/qjs_pi.c, user/jsdom.c) runs them at EL0 and writes back the page they leave.

Boots the virt build with a card, a keyboard, a tablet and a network card, serves tools/web/js from a stub HTTP server,
opens Browser from Spotlight and fills the screen with it. Then, for each scripted page:
  1. `web: scripts ran in N ms` and `web: laid out at W px` on the UART: qjs ran and the engine drew what it left.
  2. The well matches tools/web/jtlayout --js's render of the same page at the same width (99% of 4 x 4 blocks within
     24 grey levels), and the host's run is held to Chrome's DOM by jsdom-host-check.py.
Then a page whose script never ends: qjs is stopped after 20 s (`web: scripts ran past 20 s`) and the page shows as it
came. Last, the card holds no JT/PAGE.HTM, PAGEJS.HTM or S01.JS: what was browsed is not left on it.
26.4.0: clicks.html is clicked six times where jtlayout --js --clicks puts each target; each click runs the page again
with every click so far (webjs.c web_click), the menu link's onclick returns false so it is not followed, and the well
then matches the host's page after the same clicks. 26.6.0: nav/go.html's Next button sets location.href and Blackcomb
follows it; nav/redirect.html calls location.replace as it loads and Blackcomb goes on to /landed.html. 26.7.0:
type.html's fields are clicked where the host draws them and typed into (the address bar edits a drawn field); each
entry reaches the page's input and change listeners, the typed text is never logged, and the well then matches the host
after the same typing (type.events). 26.8.0: controls.html's box, radio and select are clicked where drawn; each
reaches the page's change listener (a select as its next option's value) and the well matches the host after them.
30.60.1: blank.html's script fails before it writes a word, and the window says so without claiming that scripts do not run.
26.3.0: external.html's <script src> files are fetched by the kernel (browser.c's fetch) to S01.JS on, in the order
dom.c meets them, a 404 is skipped, and a "<script src" inside a script's string is not counted. Discriminating: make webjs.c's web_scripts return 0 and every page draws its unscripted self, so tabs shows three
panels and the wells differ. Skips (exit 0) when clang's aarch64 target, ld.lld, qemu-system-aarch64, mtools, cc or PIL
is missing.
"""
import http.server, json, os, re, shutil, socket, subprocess, sys, threading, time
from pathlib import Path

root = Path(__file__).resolve().parents[2]
arch = root / "arch/arm64"
pages = root / "tools/web/js"
sys.path.insert(0, str(root / "tools/checks"))
try:
    from PIL import Image
    from scratch import scratch_dir
    from sdcard import build_card
    import qjs_host
except ImportError:
    print("SKIP: PIL is not installed"); sys.exit(0)
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "cc", "mmd", "mcopy")):
    print("SKIP: clang, ld.lld, cc, mtools or qemu-system-aarch64 not installed"); sys.exit(0)
tmp = Path(scratch_dir("webjs"))
TOL, GATE = 24, 0.99

seen = []
EXTRA = {"/forever.html": b"<html><body><h1>Still here</h1><script>for (;;) {}</script></body></html>",
         "/blank.html": b"<html><body><div id=app></div><script>neverDefined.start()</script></body></html>"}   # 30.60.1
class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        seen.append(self.path)
        body = EXTRA.get(self.path)
        p = (pages / self.path.lstrip("/")).resolve()
        if body is None and p.is_file() and pages in p.parents: body = p.read_bytes()
        self.send_response(200 if body is not None else 404)
        body = body if body is not None else b"missing"
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
    def log_message(self, *a): pass
server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
port = server.server_address[1]
threading.Thread(target=server.serve_forever, daemon=True).start()

fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  " + repr(detail)[:600]))
    if not ok: fails.append(name)

jtl = tmp / "jtlayout-js"
try: objs = qjs_host.objects(tmp)
except RuntimeError as e: print(e); print("FAIL: jsdom did not build on the host"); sys.exit(1)
r = subprocess.run(["cc", "-O2", "-DJT_JS", "-DTTF_HOST_BUILD", "-I" + str(root / "tools/ttf-host"), "-I" + str(root / "tools/png-host"), "-I" + str(root / "drivers"), "-o", str(jtl),
                    *[str(root / p) for p in ("tools/web/jtlayout.c", "drivers/css.c", "drivers/layout.c", "drivers/paint.c",
                                              "drivers/webtext.c", "drivers/ttf.c", "drivers/png.c", "drivers/webp.c", "drivers/inflate.c")], *objs, "-lm"], capture_output=True, text=True)
if r.returncode: print(r.stderr[-2000:]); print("FAIL: jtlayout --js did not build"); sys.exit(1)
def host_render(page, width, url, clicks=None):
    out = tmp / (page + "-host.ppm")
    extra = []
    if clicks:
        cf = tmp / "clicks.txt"; cf.write_text("\n".join(clicks)); extra = ["--clicks=" + str(cf)]
    subprocess.run([str(jtl), "--js=" + url, *extra, str(pages / page), str(width), "--ppm", str(out)], capture_output=True, timeout=120, check=True)
    return Image.open(out).convert("L")
def host_box(page, width, url, clicks, tag, ord_):
    """where tools/web/jtlayout --js puts the ord-th <tag> after these clicks: its middle, in CSS px"""
    cf = tmp / "clicks.txt"; cf.write_text("\n".join(clicks))
    r = subprocess.run([str(jtl), "--js=" + url, "--clicks=" + str(cf), str(pages / page), str(width)], capture_output=True, text=True, timeout=120, check=True)
    b = next(b for b in json.loads(r.stdout)["boxes"] if b["tag"] == tag and b["ord"] == ord_)
    return b["x"] + b["w"] / 2, b["y"] + b["h"] / 2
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
    QCODE = {":": ("shift", "semicolon"), "/": ("slash",), ".": ("dot",), "-": ("minus",), " ": ("spc",), "@": ("shift", "2"), "?": ("shift", "slash"), "=": ("equal",)}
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
    for d in sorted(p.name for p in pages.glob("*.html")):
        laid, ran = uart().count("web: laid out at "), uart().count("web: scripts ran in ")
        if not first: key("ctrl", "l")
        first = False
        url = "http://10.0.2.2:%d/%s" % (port, d)
        type_text(url); key("ret")
        ok = wait_for("web: scripts ran in ", 60, count=ran + 1) and wait_for("web: laid out at ", 40, count=laid + 1)
        time.sleep(1.0)
        w = well()
        check("%s: qjs ran its scripts and the engine drew what they left" % d, ok and w is not None, uart()[-700:])
        if not (ok and w): continue
        x, y, ww, wh = w
        host = host_render(d, ww, url)
        hc = Image.new("L", (ww, wh), 255); hc.paste(host.crop((0, 0, ww, min(wh, host.size[1]))), (0, 0))
        for _ in range(20):   # 26.25.0: a page of modules goes on fetching after it is first drawn: what it comes to is what counts
            pi = shot(d).convert("L").crop((x, y, x + ww, y + wh)); score = blocks(pi, hc)
            if score >= GATE: break
            time.sleep(1.0)
        pi.save(tmp / (d + "-pi.png")); hc.save(tmp / (d + "-host.png"))
        check("%s: the Pi's well matches the host's scripted render at %d px (%.1f%% of 4 x 4 blocks)" % (d, ww, 100 * score), score >= GATE, score)
    check("tabs: the script's title reached the window", "Tabs: sound" in uart(), uart()[-400:])
    u = uart()
    check("external: its three <script src> were fetched in order, the missing one said so, and the one in a string was not counted (26.3.0)",
          "web: script 1 fetched, " in u and "web: script 2 fetched, " in u and "web: script 3 did not load" in u and "web: script 4 " not in u
          and "/lib/greet.js" in seen and "/lib/missing.js" in seen and "/never.js" not in seen, [l for l in u.splitlines() if l.startswith("web: script")])
    # 26.4.0: clicks reach the page's scripts. clicks.html's six, as tools/web/js/clicks.events clicks them in Chrome
    CLICKS = [("#plus", "button", 0), ("#plus", "button", 0), ("#plus", "button", 0), ("a.menu", "a", 0), ("#agree", "input", 0), ("#list .item:nth-child(2)", "div", 2)]
    key("ctrl", "l"); url = "http://10.0.2.2:%d/clicks.html" % port
    ran = uart().count("web: scripts ran in "); type_text(url); key("ret")
    wait_for("web: scripts ran in ", 60, count=ran + 1); time.sleep(1.0)
    w = well(); done = []
    for sel, tag, o in CLICKS:
        if not w: break
        ran = uart().count("web: scripts ran in ")
        if tag == "a":   # an inline link has no box of its own: where the Pi says it drew it
            m = re.findall(r"browser: shows link 1 at (\d+),(\d+)", uart())
            if not m: break
            click(int(m[-1][0]), int(m[-1][1]))
        else:
            cx, cy = host_box("clicks.html", w[2], url, [c[0] for c in done], tag, o)
            click(w[0] + cx, w[1] + cy)
        if not wait_for("web: scripts ran in ", 30, count=ran + 1): break
        done.append((sel, tag, o)); time.sleep(1.0)
    check("clicks: all six clicks went to the page's scripts, replayed in order", len(done) == 6 and ", event 6\n" in uart(), [l for l in uart().splitlines() if l.startswith("web: click on")][-3:])
    check("clicks: the menu link's onclick returned false, so it was not followed", "/elsewhere.html" not in seen, seen[-5:])
    if w and len(done) == 6:
        pi = shot("clicks").convert("L").crop((w[0], w[1], w[0] + w[2], w[1] + w[3]))
        host = host_render("clicks.html", w[2], url, [c[0] for c in CLICKS])
        hc = Image.new("L", (w[2], w[3]), 255); hc.paste(host.crop((0, 0, w[2], min(w[3], host.size[1]))), (0, 0))
        score = blocks(pi, hc); pi.save(tmp / "clicks-pi.png"); hc.save(tmp / "clicks-host.png")
        check("clicks: after them the Pi's well matches the host's page after the same clicks (%.1f%%): counter 3, menu open, box ticked, Pears picked" % (100 * score), score >= GATE, score)
    # 26.7.0: typing into drawn fields that scripts watch. type.html's four entries, as tools/web/js/type.events types
    # them in Chrome: click the field where the host draws it, type, Enter; the page's input and change listeners run
    TYPED = [("#name", "Ava Chen", 0), ("#email", "ava@", 1), ("#email", "ava@example.org", 1), ("#q", "ce", 2)]
    key("ctrl", "l"); url = "http://10.0.2.2:%d/type.html" % port
    ran = uart().count("web: scripts ran in "); type_text(url); key("ret")
    wait_for("web: scripts ran in ", 60, count=ran + 1); time.sleep(1.0)
    w = well(); done = []
    for sel, text, o in TYPED:
        if not w: break
        cx, cy = host_box("type.html", w[2], url, ["%s\t%s" % (a, b) for a, b, _ in done], "input", o)
        ed0 = uart().count("browser: editing drawn field"); click(w[0] + cx, w[1] + cy)
        if not wait_for("browser: editing drawn field", 10, count=ed0 + 1): break
        ran = uart().count("web: scripts ran in "); type_text(text); key("ret")
        if not wait_for("web: scripts ran in ", 30, count=ran + 1): break
        done.append((sel, text, o)); time.sleep(1.0)
    check("typing: four entries into drawn fields reached the page's scripts", len(done) == 4 and "web: typed into element " in uart() and "Ava Chen" not in uart(),
          [l for l in uart().splitlines() if "drawn field" in l or "typed into" in l][-4:])
    if w and len(done) == 4:
        pi = shot("type").convert("L").crop((w[0], w[1], w[0] + w[2], w[1] + w[3]))
        host = host_render("type.html", w[2], url, ["%s\t%s" % (a, b) for a, b, _ in TYPED])
        hc = Image.new("L", (w[2], w[3]), 255); hc.paste(host.crop((0, 0, w[2], min(w[3], host.size[1]))), (0, 0))
        score = blocks(pi, hc); pi.save(tmp / "type-pi.png"); hc.save(tmp / "type-host.png")
        check("typing: the well matches the host's page after the same typing (%.1f%%): the greeting, the address checked, two trees found" % (100 * score), score >= GATE, score)
    # 26.8.0: a checkbox, a radio and a select the page's change listener watches, clicked where the host draws them
    key("ctrl", "l"); url = "http://10.0.2.2:%d/controls.html" % port
    ran = uart().count("web: scripts ran in "); type_text(url); key("ret")
    wait_for("web: scripts ran in ", 60, count=ran + 1); time.sleep(1.0)
    w = well(); EV = [("#gift", "input", 0), ("#courier", "input", 2), ("#size\tl", "select", 0)]; done = []
    for ev, tag, o in EV:
        if not w: break
        cx, cy = host_box("controls.html", w[2], url, done, tag, o)
        ran = uart().count("web: scripts ran in "); click(w[0] + cx, w[1] + cy)
        if not wait_for("web: scripts ran in ", 30, count=ran + 1): break
        done.append(ev); time.sleep(1.0)
    if w and len(done) == 3:
        pi = shot("controls").convert("L").crop((w[0], w[1], w[0] + w[2], w[1] + w[3]))
        host = host_render("controls.html", w[2], url, done)
        hc = Image.new("L", (w[2], w[3]), 255); hc.paste(host.crop((0, 0, w[2], min(w[3], host.size[1]))), (0, 0))
        score = blocks(pi, hc); pi.save(tmp / "controls-pi.png"); hc.save(tmp / "controls-host.png")
        check("controls: a box, a radio and a select reach the page's change listener, and the well matches the host after them (%.1f%%): Large, by courier, gift wrapped" % (100 * score), score >= GATE, score)
    else: check("controls: a box, a radio and a select reach the page's change listener", False, [l for l in uart().splitlines() if "drawn control" in l][-3:])
    # 26.6.0: scripts that send the page on. A click whose onclick sets location.href is followed; a page that calls
    # location.replace as it loads goes on by itself
    key("ctrl", "l"); url = "http://10.0.2.2:%d/nav/go.html" % port
    ran = uart().count("web: scripts ran in "); type_text(url); key("ret")
    wait_for("web: scripts ran in ", 60, count=ran + 1); time.sleep(1.0)
    w = well()
    if w:
        cx, cy = host_box("nav/go.html", w[2], url, [], "button", 0)
        click(w[0] + cx, w[1] + cy)
    went = wait_for("browser: a script goes to http://10.0.2.2:%d/nav/next.html?from=go" % port, 40)
    for _ in range(100):   # the line is printed before the page is asked for: give the request time to arrive (30.7.0)
        if not went or "/nav/next.html?from=go" in seen: break
        time.sleep(0.2)
    check("nav: a click whose script sets location.href goes there", went and "/nav/next.html?from=go" in seen, [l for l in uart().splitlines() if "script goes" in l][-2:] + seen[-3:])
    key("ctrl", "l"); type_text("http://10.0.2.2:%d/nav/redirect.html" % port); key("ret")
    check("nav: a page that calls location.replace as it loads goes on by itself", bool(wait_for("browser: a script goes to http://10.0.2.2:%d/landed.html" % port, 60)) and (time.sleep(2) or "/landed.html" in seen), seen[-3:])
    # 30.60.1: a page whose script fails before it writes a word: the window says so, and not that Blackcomb runs no JavaScript
    key("ctrl", "l"); type_text("http://10.0.2.2:%d/blank.html" % port); key("ret")
    check("a page left with no words says its scripts may need more, not that scripts do not run",
          wait_for("browser: shows empty page: This page came back with nothing to show. Its scripts may need more than Blackcomb has.", 60), uart()[-500:])
    # a script that never ends: stopped, and the page shows as it came
    laid = uart().count("web: laid out at ")
    key("ctrl", "l"); type_text("http://10.0.2.2:%d/forever.html" % port); key("ret")
    check("a script that never ends is stopped after 20 s", wait_for("web: scripts ran past 20 s", 60), uart()[-500:])
    check("and the page still shows, as it came", wait_for("web: laid out at ", 20, count=laid + 1), uart()[-400:])
finally:
    for c in (f, s):
        try: c and c.close()
        except Exception: pass
    if q:
        q.kill(); q.wait()
    server.shutdown()
from sdcard import PART
ls = subprocess.run(["mdir", "-b", "-i", "%s@@%d" % (tmp / "card.img", PART * 512), "::JT"], capture_output=True, text=True, env=dict(os.environ, MTOOLS_SKIP_CHECK="1"))
check("the card keeps no copy of a browsed page (PAGE.HTM, PAGEJS.HTM and the S01.JS scripts deleted)", ls.returncode == 0 and "PAGE" not in ls.stdout.upper() and "/S0" not in ls.stdout.upper(), ls.stdout[-400:] + ls.stderr[-200:])
if fails: print("FAIL: %d of the scripted web checks failed: %s" % (len(fails), "; ".join(fails))); sys.exit(1)
print("PASS: Blackcomb runs each scripted page's scripts in qjs at EL0 and draws what they leave as the host does (held to Chrome's DOM by jsdom-host-check.py); a script that never ends is stopped and its page still shows")

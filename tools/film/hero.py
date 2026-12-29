#!/usr/bin/env python3
"""The landing's hero film (26.27.1): the page's one picture of the system, every app in turn on the Pi's desktop at 1920x1080,
on the screen of the computer under the headline. Joshua: "make the hero background demo all of the gifs themselves ... it's just one video demo".

One headless boot, the desktop the book and the trailer use (tools/gen/book-shots.py: Dunes, 9:41, a fixed weather reading).
The Pi opens its app windows at the right of the screen, so the headline has the left to itself. Each scene opens an app on
camera from a bare desktop and closes it again, so scenes join without a cut showing, and the last meets the first.

  python3 tools/film/hero.py film OUTDIR [scene ...]   film scenes (default: all) to OUTDIR/<scene>.mp4, near lossless
  python3 tools/film/hero.py cut OUTDIR                join them: landing/hero/demo.mp4 and desktop.webp
                                                       (the still behind it), and write the times
                                                       each app is on screen into landing/index.html (data-cues)
Needs what book-shots.py needs, and ffmpeg. blackcomb comes from its own boot, whose network answers for the site (knot)."""
import hashlib, importlib.util, json, os, re, shutil, socket, subprocess, sys, tempfile, threading, time, traceback, types

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
spec = importlib.util.spec_from_file_location("book_shots", os.path.join(ROOT, "tools/gen/book-shots.py"))
book = importlib.util.module_from_spec(spec); spec.loader.exec_module(book)
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import players
W, H = book.W, book.H
DOCK = {"files": 0, "blackcomb": 2, "calendar": 5, "notes": 7, "weather": 11, "stocks": 12, "settings": 14}   # tiles in macOS's order
BOX, TICK = (1788, 178), (1004, 304)   # Notes: its Checklist button, and the first box
def tile(name): return 315 + 86 * DOCK[name], 975
SITE, TURN = "joshuatree.jaybulb.com", 64   # blackcomb: the knot's steps to a full turn
# The film's running order: scene, and what the hero's prompt says while it plays (the app's own name).
CUES = [("files", "open files"), ("depths", "play depths"), ("vice", "play vancouver vice"), ("notes", "open notes"), ("spaces", "ctrl and an arrow"), ("weather", "open weather"), ("calendar", "open calendar"),
        ("bricks", "play bricks"), ("samantha", "ask samantha"), ("stocks", "open stocks"), ("chess", "play chess"), ("jmux", "open jmux"), ("solitaire", "play solitaire"),
        ("launchpad", "launchpad"), ("epiphany", "open epiphany"), ("hamurapi", "play hamurapi"), ("airwell", "open airwell"), ("paddle", "play paddle"), ("kernel", "open kernel"),
        ("patois", "open patois"), ("snake", "play snake"), ("scrounger", "open scrounger"), ("itself", "open blackcomb"), ("dark", "go dark")]
CARD = {"EVENTS.TXT": "2026-12-01|Ship the new hero\n2026-12-04|Dentist\n2026-12-09|Garage inspection\n2026-12-15|Book launch\n2026-12-18|Ferry to Salt Spring\n2026-12-24|Dinner at home\n2026-12-28|Hike to the ridge\n",
        "ROUTE.TXT": "West gate, then Cottonwood.\n", "BUDGET.TXT": "Gas 120, food 90, camp 40.\n", "PACKING.TXT": "Tent, stove, water, map.\n"}


def prep(card):   # mtools, into the card's one partition, at block 2048
    img, d = card + "@@1048576", tempfile.mkdtemp(prefix="jt-hero-card-")
    subprocess.run(["mmd", "-i", img, "::JT"], check=True)
    for folder in ("DESKTOP", "DOCS", "MUSIC", "MOVIES"): subprocess.run(["mmd", "-i", img, "::JT/" + folder], check=True)   # as Files makes them
    for name, t in CARD.items():
        with open(os.path.join(d, name), "w") as f: f.write(t)
        subprocess.run(["mcopy", "-o", "-i", img, os.path.join(d, name), "::JT/" + ("" if name == "EVENTS.TXT" else "DOCS/") + name], check=True)
    shutil.rmtree(d)


def shoot(out, only):
    def film(d):
        tmp, frames, pos = tempfile.mkdtemp(prefix="jt-hero-"), [], [W - 1, H - 1]
        def grab(hold=1 / 30):
            p = "%s/%05d.ppm" % (tmp, len(frames)); d.cmd("screendump", filename=p); frames.append((p, hold))
        def live(secs, *events):   # as it runs, each frame with its time; events are (second, function)
            todo, t0 = sorted(events, key=lambda e: e[0]), time.time(); last = t0
            while time.time() - t0 < secs:
                while todo and time.time() - t0 >= todo[0][0]: todo.pop(0)[1]()
                grab(); now = time.time(); frames[-1] = (frames[-1][0], now - last); last = now
        def opens(secs):   # an app coming up, four times as fast as it was: its window is blank for most of it
            n = len(frames); live(secs); frames[n:] = [(p, t / 4) for p, t in frames[n:]]
        def at(x, y):
            d.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": a, "value": v * 32767 // (m - 1)}} for a, v, m in (("x", x, W), ("y", y, H))]); pos[:] = x, y; time.sleep(0.07)
        def glide(x1, y1, n=14):   # the pointer's own path, a frame a step, so it is smooth however slow the machine
            x0, y0 = pos
            for i in range(1, n + 1):
                t = i / n; t = t * t * (3 - 2 * t); at(round(x0 + (x1 - x0) * t), round(y0 + (y1 - y0) * t)); grab(1 / 30)
        def button(down): d.cmd("input-send-event", events=[{"type": "btn", "data": {"down": down, "button": "left"}}])
        def click(): button(True); time.sleep(0.08); grab(2 / 30); button(False)
        def key(k, down): d.cmd("input-send-event", events=[{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": k}}}])
        def hold(k, a, b): return (a, lambda: key(k, True)), (b, lambda: key(k, False))
        def tap(k, t): return hold(k, t, t + 0.12)
        def typed(t, settle=0.13):
            for ch in t: d.keys(*(book.KEYS.get(ch) or (["shift", ch.lower()] if ch.isupper() else [ch])), wait=settle); grab(2 / 30)
        def dock(name):
            at(1500, 900); grab(0.15); glide(*tile(name)); click()
        def away(): glide(1880, 900, 8)
        def spot(name):   # off camera up to Enter: the window is what the scene is about
            d.keys("meta_l", "spc", wait=0.8); d.text(name); time.sleep(0.4); d.keys("ret", wait=0)
        def shut(): d.keys("meta_l", "w", wait=0); live(0.7)

        def files():   # opens a file and reads it
            dock("files"); opens(0.9); away(); live(0.6, *tap("down", 0.2)); d.keys("ret", wait=0); live(0.9, *tap("down", 0.5)); d.keys("ret", wait=0); live(1.5); d.keys("backspace", wait=0); live(0.5); shut()   # Documents, and a file in it
        def notes():   # a list, its lines made boxes, one ticked
            dock("notes"); opens(0.9); away(); time.sleep(6); d.keys("n", wait=3); grab(0.2); typed("Camping\n"); at(*BOX); grab(0.2); click(); grab(0.2); away()
            typed("Tent\nStove\nThe map"); grab(0.3); at(*TICK); grab(0.3); click(); live(1.2); shut()
        def calendar():   # three days on, writes something in, and looks at the month with it there
            dock("calendar"); opens(0.9); away(); d.keys("3", wait=0); live(0.5)
            for _ in range(2): d.keys("bracket_right", wait=0); live(0.3)
            d.keys("ret", wait=0); live(0.5); typed("Band practice"); grab(0.2); n = len(d.uart()); d.keys("ret", wait=0); live(0.9); d.wait_for("calendar: saved", 20, n); time.sleep(0.5); d.keys("2", wait=0); live(1.2); d.keys("3", wait=0); live(0.9); shut()
        def weather(): dock("weather"); opens(1.0); away(); live(2.4); shut()
        def stocks():   # down the list, the chart drawn again for each
            dock("stocks"); opens(1.6); away(); live(0.8)
            for _ in range(4): d.keys("down", wait=0); live(0.8)
            shut()
        def samantha():   # 30.1.0: she fills the screen; here her left edge is pulled in, so the headline keeps the left
            d.keys("f2", wait=2); d.text("sam\n"); time.sleep(2.5); d.drag(33, 500, 815, 0); at(W - 1, H - 1); time.sleep(1.5); frames.clear(); live(0.8)
            typed("what is 17*24\n"); live(1.8); typed("open the calendar\n"); live(5); shut(); d.close()
        def hamurapi():   # the first year: enough sown and eaten, the harvest, the second
            spot("hamurapi"); opens(1.5); d.keys("ret", wait=0); live(1.5)   # the orders it opens on feed everyone and sow all it can
            for _ in range(3): d.keys("down", wait=0); live(0.4)
            for _ in range(3): d.keys("ret", wait=0); live(1.8)
            shut()
        def launchpad():   # the whole screen, so it stays short
            at(1500, 900); grab(0.15); glide(315 + 86, 975); click(); away(); live(0.8)
            for k in ("right", "right", "down", "right"): d.keys(k, wait=0); live(0.35)
            live(0.4); d.keys("esc", wait=0); live(0.6)
        def spaces():   # Weather on one desktop, Notes on the next, and across and back
            d.open_app("weather"); d.keys("ctrl", "right", wait=1.2); d.open_app("notes"); frames.clear(); live(0.5)
            for k in ("left", "right", "left"): d.keys("ctrl", k, wait=0); live(1.1)
            d.keys("ctrl", "right", wait=1); d.close(); d.keys("ctrl", "left", wait=1)
        def blackcomb():   # three.js, frame by frame: the served page turns the knot one step for each turn of the wheel
            d.open_app("blackcomb"); d.drag(1774, 818, -600, 0); d.drag(660, 100, 724, 20); d.close()   # it opens wide: made the apps' size, at the right, where it opens again
            frames.clear(); at(W - 1, H - 1); dock("blackcomb"); opens(1.2); away()
            d.keys("ctrl", "l", wait=0.4)
            for ch in "http://%s/knot.html" % SITE: d.keys(*{":": ["shift", "semicolon"], "/": ["slash"], ".": ["dot"]}.get(ch, [ch]), wait=0.12); grab(1 / 30)
            n = len(d.uart()); d.keys("ret", wait=0)
            if not SERVED.wait(25): raise ElseWhere
            if not d.wait_for("web: the page stays up", 240, n): raise RuntimeError("the page never stayed up: " + d.uart()[-600:])
            time.sleep(8); x, y, w, h = map(int, re.findall(r"browser: web page at (\d+),(\d+) (\d+)x(\d+)", d.uart())[-1])
            at(x + w // 2, y + h - 30); time.sleep(1)
            def pic():
                p = tmp + "/now.ppm"; d.cmd("screendump", filename=p); b = open(p, "rb").read(); return hash(b[len(b) - W * H * 3 + W * 3 * y:len(b) - W * H * 3 + W * 3 * (y + h - 60)])
            last = pic()
            for _ in range(TURN):
                for down in (True, False): d.cmd("input-send-event", events=[{"type": "btn", "data": {"button": "wheel-down", "down": down}}])
                end = time.time() + 30
                while pic() == last:
                    if time.time() > end: raise RuntimeError("the knot stopped turning")
                a = pic()
                while True:   # drawn to the end
                    time.sleep(0.2); b = pic()
                    if a == b: break
                    a = b
                last = a; grab(1 / 20)
            at(W - 1, H - 1); shut()
        def itself():   # Blackcomb on the Pi opens the Pi's own page, from the internet, and there is the desktop again
            dock("blackcomb"); time.sleep(3)   # it opens wide, off camera: made the apps' size, at the right. Closed, it would forget that and bring the Console back
            d.drag(1774, 818, -600, 0); d.drag(660, 100, 724, 20); at(W - 1, H - 1); time.sleep(1); grab(0.6)
            d.keys("ctrl", "l", wait=0.4); grab(0.2)
            for ch in SITE: d.keys("dot" if ch == "." else ch, wait=0.12); grab(1 / 15)
            n = len(d.uart()); d.keys("ret", wait=0); live(0.4)
            if not d.wait_for("browser: web page at", 240, n): raise RuntimeError("our page never came: " + d.uart()[-600:])
            time.sleep(25); grab(1.4)   # its pictures too. QEMU is slow at this, a Pi takes a second or two
            x, y, w, h = map(int, re.findall(r"browser: web page at (\d+),(\d+) (\d+)x(\d+)", d.uart())[-1]); at(x + w // 2, y + h // 2); grab(0.3)
            for _ in range(DOWN):
                for down in (True, False): d.cmd("input-send-event", events=[{"type": "btn", "data": {"button": "wheel-down", "down": down}}])
                time.sleep(1.5); grab(1 / 8)
            at(W - 1, H - 1); grab(2.4)
        # 40.4.2: not in the hero: the landing's own part (build.py, LOOPS). Four apps run at once, so it is two runs of four, each
        # thrown about, under the dock and off the screen's end. Each run has its own boot (a window opens where the last one in
        # its place was left), and they join unseen: both start and end on the bare desktop.
        def toss(names):
            def carry(x, y, x1, y1, n=18):   # take hold by the title at (x, y) and put it down at (x1, y1)
                glide(x, y, 10); button(True); time.sleep(0.25); glide(x1, y1, n); button(False); time.sleep(0.5); grab(0.15)
            at(1400, 600); grab(0.4)
            home = [(1384 - 72 * i, 121) for i in range(4)]   # each app opens a step left of the last (desk.c)
            spots = [(420, 150), (1500, 330), (640, 610), (1240, 760)]
            for name, h, s in zip(names, home, spots):
                if name in DOCK: glide(*tile(name)); click()
                else: away(); spot(name)
                opens(2.0); carry(*h, *s)
            x, y = spots[3]                                    # the front one, slid along behind the dock and back up
            glide(x, y, 8); button(True); time.sleep(0.25)
            for to in ((1600, 930), (360, 990), (1000, 900), (960, 420)): glide(*to, 22)
            button(False); time.sleep(0.5); grab(0.4)
            carry(640, 610, 1420, 900, 24); carry(1500, 330, 480, 960, 24); carry(420, 150, 1100, 560, 20); grab(0.8)
            for _ in range(4): d.keys("meta_l", "w", wait=0); live(0.5)
            grab(0.4)
        def windows(): toss(("weather", "stocks", "calendar", "notes"))
        def windows2(): toss(("files", "chess", "solitaire", "depths"))
        def vice():   # 30.17.2: it plays itself (b), stepped a frame at a time by its own keys (vice_story.py), so it is smooth however slow the machine
            import vice_story as vs
            d.W, d.H, d.click = W, H, lambda *a: None   # no green dot: at full size the game runs out of app memory (ROADMAP, Next)
            b = vs.Pi(d, tmp, os.path.join(out, "vice-raw.mp4"))
            try:
                for _ in range(45): b.step(vs.SLOW)
                b.key("ret"); b.key("b")
                for _ in range(VICE): b.step(vs.SLOW)
            finally: b.close()
        def dark():   # last: it leaves Dark on. Calendar is open behind Settings and turns with it
            dock("calendar"); opens(1.0); away(); d.open_app("settings"); d.drag(960, 92, 434, 0); at(W - 1, H - 1); grab(0.4)   # over to the right: the page's words are on the left
            d.keys("down", wait=0.6); grab(0.2)
            for _ in range(4): d.keys("tab", wait=0.25)
            live(0.5); d.keys("right", wait=2); live(1.6); d.keys("esc", wait=1); live(2.0)   # dark in one picture, as on a Pi: QEMU is slow enough to film the windows half painted

        c = types.SimpleNamespace(**locals())
        def played(how):
            def scene(): how(c)
            scene.__name__ = how.__name__; return scene
        depths, chess, solitaire, bricks, snake, paddle = map(played, (players.depths, players.chess, players.solitaire, players.bricks, players.snake, players.paddle))
        scenes = [s for s in (files, notes, calendar, weather, stocks, samantha, depths, hamurapi, chess, solitaire, bricks, snake, paddle, launchpad, spaces, blackcomb, itself, windows, windows2, vice, dark) if s.__name__ in want]
        os.makedirs(out, exist_ok=True); bad = []
        try:
            for scene in scenes:
                frames.clear(); at(W - 1, H - 1); time.sleep(0.8)
                try: scene()
                except ElseWhere: raise
                except Exception: traceback.print_exc(); bad.append(scene.__name__)
                if frames: encode(tmp, frames, os.path.join(out, scene.__name__ + ".mp4"))
                for p, _ in frames:
                    if os.path.exists(p): os.remove(p)
                for _ in range(3): d.keys("esc", wait=0.4)
                for _ in range(2): d.close()
        finally: shutil.rmtree(tmp, ignore_errors=True)
        if "KERNEL CRASH" in d.uart(): bad.append("kernel crash")
        if bad: sys.exit("hero: FAIL " + ", ".join(bad))
    names = only or [n for n, _ in CUES if n not in PC]
    log = lambda: tempfile.mkdtemp(prefix="jt-hero-log-")
    want = [n for n in names if n != "blackcomb"]
    if "stocks" in names or "windows" in names: book.Reading.quotes = subprocess.run(["curl", "-sf", "-m", "30", "https://%s/api/stocks?range=0" % SITE], capture_output=True, check=True).stdout
    if "itself" in names: want = [n for n in want if n != "itself"]
    if "vice" in names: want = [n for n in want if n != "vice"]
    if "windows" in names: want = [n for n in want if n != "windows"]
    if want: book.main(log(), film, prep)
    if "itself" in names: want = ["itself"]; book.main(log(), film, prep, "")   # a boot of its own, on the real internet
    if "windows" in names:
        for want in (["windows"], ["windows2"]): book.main(log(), film, prep)   # a boot each: a window left somewhere else opens there next time
        join([os.path.join(out, n + ".mp4") for n in ("windows", "windows2")], os.path.join(out, "windows.mp4"))
    if "vice" in names: want = ["vice"]; book.main(log(), film, prep, mem=2048); vice_cut(out)   # a boot of its own too, with the memory a Pi has
    if "blackcomb" in names:
        want, where = ["blackcomb"], serve_site()
        for net in where:   # the site has two addresses, and the Pi asks at one of them: that one has to be this machine
            try: book.main(log(), film, prep, net); break
            except ElseWhere: print("hero: the Pi asked at the site's other address", flush=True)
        else: sys.exit("hero: the Pi never asked here for the page")


VICE = 900   # frames of play
VICE_CUTS = [(.3, 1.3), (6.7, 1.3), (8.1, 3.6)]   # (second of vice-raw.mp4, how long): the title, a shot fired by the water, and the chase along it


def vice_cut(out):
    n = len(VICE_CUTS); f = "".join("[0:v]trim=%s:%s,setpts=PTS-STARTPTS[v%d];" % (a, a + s, i) for i, (a, s) in enumerate(VICE_CUTS))
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", os.path.join(out, "vice-raw.mp4"), "-filter_complex", f + "".join("[v%d]" % i for i in range(n)) + "concat=n=%d:v=1[o]" % n, "-map", "[o]",
                    "-r", "30", "-an", "-c:v", "libx264", "-preset", "fast", "-crf", "14", "-pix_fmt", "yuv420p", os.path.join(out, "vice.mp4")], check=True)


class ElseWhere(Exception): pass
DOWN = 9   # turns of the wheel from the top of our page to its picture
SERVED = threading.Event()


def serve_site():
    """The page with the knot from this tree, at the site's own address inside QEMU (its network is laid out so), on port 80."""
    import http.server
    html = open(os.path.join(ROOT, "landing/knot.html")).read(); turn = "const t = clock.getElapsedTime(); knot.rotation.set(t * .4, spin + t * .7, 0);"
    assert turn in html, "landing/knot.html turns the knot another way now"
    html = html.replace(turn, "const a = step / %d * 2 * Math.PI; knot.rotation.set(.5 + .35 * Math.sin(a), a, 0);" % TURN).replace("let held", 'let step = 0; addEventListener("wheel", () => { step++; }); let held', 1)
    class Site(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path.startswith("/knot"): SERVED.set()
            body = {"/knot.html": html.encode(), "/three.min.js": open(os.path.join(ROOT, "landing/three.min.js"), "rb").read()}.get(self.path, b"")
            self.send_response(200 if body else 404); self.send_header("Content-Type", "text/html" if self.path.endswith("html") else "text/javascript"); self.send_header("Content-Length", str(len(body))); self.end_headers(); self.wfile.write(body)
        def log_message(self, *a): pass
    threading.Thread(target=http.server.ThreadingHTTPServer(("", 80), Site).serve_forever, daemon=True).start()
    return [",net={0}.0/24,host={1},dns={0}.3,dhcpstart={0}.15".format(ip.rsplit(".", 1)[0], ip) for ip in sorted(socket.gethostbyname_ex(SITE)[2])]


def encode(tmp, frames, path):
    with open(tmp + "/list", "w") as f:
        for p, s in frames: f.write("file '%s'\nduration %.4f\n" % (p, s))
        f.write("file '%s'\n" % frames[-1][0])
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", tmp + "/list", "-vf", "fps=30", "-an", "-c:v", "libx264", "-preset", "fast", "-crf", "14", "-pix_fmt", "yuv420p", path], check=True)
    print("scene %s: %d frames, %.1f s" % (os.path.basename(path), len(frames), sum(s for _, s in frames)), flush=True)


def join(parts, path):   # same encoder, so nothing is encoded twice
    with open(path + ".list", "w") as f: f.writelines("file '%s'\n" % os.path.abspath(p) for p in parts)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", path + ".list", "-c", "copy", path + ".tmp.mp4"], check=True)
    os.replace(path + ".tmp.mp4", path); os.remove(path + ".list")


SNAP = "ctrl-alt-right"
PC = {"jmux": ("pane", "panes: ring-3 window", None),
      "epiphany": ("epip", "epiphany: fetch", [("down", 0.5), ("equal", 0.4), ("equal", 0.4), ("equal", 0.8), ("3", 1.4), ("4", 1.4)]), "kernel": ("bookr", "bookrank: samples", [("down", 0.7)] * 4),
      "patois": ("tonchi", "tonchi: samples", [("1", 0.9), ("spc", 0.6), ("3", 0.9), ("spc", 0.6), ("1", 0.9), ("spc", 0.6), ("3", 1.0)]), "airwell": ("windgate", "windgate: clock ready", [("spc", 4.2)]),
      "scrounger": ("curb", "curbfind: samples", [("down", 0.7)] * 4)}


def pc(out, only):
    """The apps only the PC build has: one boot each, the same painting on the wall, the window on the right half (the snap key)."""
    subprocess.run(["make", "-s", "kernel.elf"], cwd=ROOT, check=True)
    os.makedirs(out, exist_ok=True)
    bad = []
    for name, (flag, ready, play) in PC.items():
        if only and name not in only: continue
        tmp, frames = tempfile.mkdtemp(prefix="jt-hero-pc-"), []; log, sock = tmp + "/ser", tmp + "/qmp"
        net = ["-nic", "none"]   # no network: their built-in samples
        q = subprocess.Popen(["qemu-system-i386", "-kernel", os.path.join(ROOT, "kernel.elf"), "-display", "none", "-vga", "std", "-qmp", "unix:%s,server,nowait" % sock,
                              "-serial", "file:" + log, *net, "-append", "open=%s walltheme=photo" % flag, "-rtc", "base=2026-12-01T09:40:40,clock=vm"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            end = time.time() + 60
            while time.time() < end and not (os.path.exists(sock) and os.path.exists(log) and ready in open(log, errors="replace").read()): time.sleep(0.2)
            if time.time() >= end: print("hero: %s never opened\n%s" % (name, open(log, errors="replace").read()[-800:]), flush=True); bad.append(name); continue
            s = socket.socket(socket.AF_UNIX); s.settimeout(30); s.connect(sock); f = s.makefile("rw"); f.readline()
            def cmd(c, **a):
                f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); f.flush()
                while True:
                    r = json.loads(f.readline())
                    if "return" in r or "error" in r: return r
            def key(k): cmd("human-monitor-command", **{"command-line": "sendkey %s 40" % k}); time.sleep(0.08)
            def text(t):
                for ch in t: live(0.01); key({" ": "spc", ",": "comma", "/": "slash"}.get(ch, ch))
            def live(secs):
                t0 = last = time.time()
                while time.time() - t0 < secs:
                    p = "%s/%05d.ppm" % (tmp, len(frames)); cmd("screendump", filename=p); now = time.time(); frames.append((p, now - last)); last = now
            cmd("qmp_capabilities"); time.sleep(3)
            cmd("input-send-event", events=[{"type": "abs", "data": {"axis": a, "value": v}} for a, v in (("x", 32700), ("y", 32700))])
            key(SNAP); time.sleep(2)
            if name == "epiphany": key("2"); time.sleep(0.5)   # opens on its portfolio: more shares bought, then the other tabs
            live(0.8)
            if name == "jmux":
                text("uptime"); key("ret"); live(0.6); key("ctrl-d"); live(0.6); text("mem"); key("ret"); live(0.8)   # a second pane beside the first
                key("ctrl-a"); live(0.3); text("ls"); key("ret"); live(1.2)                                     # and one line typed into both
            for k, wait in play or (): text(k[2:]) if k.startswith("t:") else key(k); live(wait)
            live(0.6); encode(tmp, frames, os.path.join(out, name + ".mp4"))
        finally: q.kill(); q.wait(); shutil.rmtree(tmp, ignore_errors=True)
    if bad: sys.exit("hero: FAIL " + ", ".join(bad))


HERO, PAGE = os.path.join(ROOT, "landing/hero"), os.path.join(ROOT, "landing/index.html")
CUTS = {"demo.mp4": ("null", "27"), "demo-phone.mp4": ("scale=640:360", "28")}
TAG = ["-bsf:v", "h264_metadata=colour_primaries=1:transfer_characteristics=13:matrix_coefficients=6"]   # 30.16.1: what ffmpeg made of our RGB. Unsaid, a browser guesses BT.709 and the sky turns greener than the page's
CUE_RE = re.compile(r"data-cues='([^']*)'")


def sources(scene):
    """The files that draw a scene's own app, for tools/checks/landing-hero-film-check.py."""
    prog = {"files": "finder", "weather": "weather_pi", "stocks": "stocks_pi", "jmux": "panes", "kernel": "bookrank", "patois": "tonchi", "airwell": "windgate", "scrounger": "curbfind", "hamurapi": "hamurabi"}.get(scene, scene)
    shown = {"dark": ["user/calendar.c", "arch/arm64/settings_ui.h"], "spaces": ["user/weather_pi.c", "user/notes.c"], "samantha": ["arch/arm64/face_art.h", "arch/arm64/face_warp.h"], "vice": ["user/vice.c", "user/vice_view.h", "user/vice3d.h", "user/vice_city.h", "user/vice_story.h"]}   # scenes with other apps in them: Calendar stayed the old one behind Settings in 27.0.0
    return shown.get(scene) or (["user/%s.c" % prog] if os.path.exists(os.path.join(ROOT, "user/%s.c" % prog)) else [])


def digest(scene):
    h = hashlib.sha256()
    for f in sources(scene): h.update(open(os.path.join(ROOT, f), "rb").read())
    return h.hexdigest()[:16]


def mark(name): return hashlib.sha256(open(os.path.join(HERO, name), "rb").read()).hexdigest()[:10]


def length(path): return float(subprocess.run(["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "csv=p=0", path], capture_output=True, text=True, check=True).stdout)


def cut(src):
    """Each scene is its own run of pictures starting on a whole one, so the joins need no second encoding: a scene not in
    SRC is lifted out of the film there is, and one app's change means filming one scene."""
    page = open(PAGE).read(); m = CUE_RE.search(page); old = json.loads(m.group(1)) if m else []
    said = {text: scene for scene, text in CUES}; was = {said.get(t): (a, (old[i + 1][0] if i + 1 < len(old) else None)) for i, (a, t) in enumerate(old)}
    tmp = tempfile.mkdtemp(prefix="jt-hero-cut-"); cues, at = [], 0.0
    book_of = os.path.join(HERO, "sources.json"); hashes = json.load(open(book_of)) if os.path.exists(book_of) else {}
    try:
        for out, (look, crf) in CUTS.items():
            parts = []
            for scene, text in CUES:
                part, new = "%s/%s-%s" % (tmp, scene, out), os.path.join(src, scene + ".mp4")
                if os.path.exists(new):
                    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", new, "-vf", look + ",fps=30,format=yuv420p", "-an", "-c:v", "libx264", "-preset", "slow", "-crf", crf, "-bf", "0", "-g", "300",
                                    "-video_track_timescale", "15360", part], check=True); hashes[scene] = digest(scene)
                elif scene in was:
                    a, b = was[scene]
                    subprocess.run(["ffmpeg", "-v", "error", "-y", "-ss", "%.4f" % (a + 0.01 if a else 0), "-i", os.path.join(HERO, out), *(["-t", "%.4f" % (b - a - 0.02)] if b else []), "-c", "copy", "-avoid_negative_ts", "make_zero", part], check=True)
                else: sys.exit("hero: no film of %s, here or in %s" % (scene, out))
                parts.append(part)
                if out == "demo.mp4": cues.append([round(at, 2), text]); at += length(part)
            with open(tmp + "/list", "w") as f: f.writelines("file '%s'\n" % p for p in parts)
            subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", tmp + "/list", "-c", "copy", *TAG, "-movflags", "+faststart", tmp + "/" + out], check=True)
        for out in CUTS: shutil.move(tmp + "/" + out, os.path.join(HERO, out)); print(out, os.path.getsize(os.path.join(HERO, out)) // 1024, "KB")
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", os.path.join(HERO, "demo.mp4"), "-frames:v", "1", tmp + "/still.png"], check=True)
        from PIL import Image
        Image.open(tmp + "/still.png").convert("RGB").save(os.path.join(HERO, "desktop.webp"), "WEBP", quality=82, method=6)
        with open(book_of, "w") as f: json.dump(dict(sorted(hashes.items())), f, indent=2); f.write("\n")
        if m:   # each film's address has its own fingerprint, so no browser shows an old one it kept
            page = page[:m.start()] + "data-cues='%s'" % json.dumps(cues) + page[m.end():]
            for out in CUTS: page = re.sub(r"(hero/%s)\?v=[\w.]+" % re.escape(out), lambda k: k.group(1) + "?v=" + mark(out), page)
            open(PAGE, "w").write(page)
        print("%.1f s:" % at, cues)
    finally: shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    if sys.argv[1:2] == ["film"] and len(sys.argv) > 2: shoot(os.path.abspath(sys.argv[2]), sys.argv[3:])
    elif sys.argv[1:2] == ["pc"] and len(sys.argv) > 2: pc(os.path.abspath(sys.argv[2]), sys.argv[3:])
    elif sys.argv[1:2] == ["cut"] and len(sys.argv) == 3: cut(os.path.abspath(sys.argv[2]))
    else: sys.exit(__doc__)

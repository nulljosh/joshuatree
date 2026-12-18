#!/usr/bin/env python3
"""26.9.0: the real sites of 27's gate, recorded in Chrome so CI can replay them with no network. Each
tools/web/sites/NAME.site has a `start ADDRESS` line, then steps: `go ADDRESS` (typed into the address bar), `click SELECTOR` (a link, followed), `type
SELECTOR<TAB>TEXT`, `submit SELECTOR` (the button clicked, the form sent) and `press SELECTOR` (a button the page's scripts answer, with no page after it; the steps from there on need scripts, so the walk with scripts off ends there). Chrome runs it headless at the well's
size and every response it gets along the way (pages, sheets, scripts, images and JSON; not fonts or media) is kept
under tools/web/sites/NAME/, gzipped and named by a hash of its address, with index.json listing each one's address,
status, type and redirect, and the address of the page the server sent after each step (not where a script then moved the address bar), the
same with scripts off (`plain`: a form a site's scripts rewrite sends something else without them), with each step's target as Chrome drew it (tag, name, href and
where, in page px). arm64-sites-check.py serves them back to
the Pi, one port for each origin, and holds it to going where Chrome went. Run on a Mac with Chrome:
uv run -q --with playwright python tools/web/record-site.py [NAME...]
The recordings are the sites' own files, kept unchanged as test data under their own licences: Wikipedia's text CC BY-SA
4.0 and its code GPL-2.0-or-later, MDN's text CC BY-SA 2.5 and its code MPL-2.0; jaybulb.com and the journal are
Joshua's. Pick sites whose files may be kept that way."""
import gzip, hashlib, json, pathlib, sys
from playwright.sync_api import sync_playwright
here = pathlib.Path(__file__).resolve().parent / "sites"
KEEP = ("text/html", "text/css", "javascript", "ecmascript", "json", "text/plain", "image/png", "image/jpeg")   # the images Blackcomb draws

def name(u): return hashlib.sha1(u.encode()).hexdigest()[:16] + ".gz"

with sync_playwright() as p:
    b = p.chromium.launch(channel="chrome", headless=True)
    for spec in sorted(here.glob("*.site")):
        if sys.argv[1:] and spec.stem not in sys.argv[1:]: continue
        out = here / spec.stem; out.mkdir(exist_ok=True)
        old = set(f.name for f in out.glob("*.gz")); got = {}
        def keep(r, body=None):
            u = r.url
            if u in got or not u.startswith("http"): return
            t = (r.headers.get("content-type") or "").split(";")[0].strip().lower()
            e = {"url": u, "status": r.status, "type": t}
            if 300 <= r.status < 400: e["location"] = r.headers.get("location", "")
            elif any(k in t for k in KEEP) and body is not None and (len(body) <= 300_000 or not t.startswith("image")):
                (out / name(u)).write_bytes(gzip.compress(body, 9, mtime=0)); e["file"] = name(u); old.discard(name(u))
            else: return
            got[u] = e
        def on(r):
            if r.request.is_navigation_request() and r.frame == pg.main_frame and not 300 <= r.status < 400:
                doc[0] = r.url   # the page the server sent, not where a script moved the address bar after (Wikipedia's redirects)
            q = r.request.redirected_from
            while q:   # the redirects that led here, each with where it sent the browser
                rr = q.response()
                if rr: keep(rr)
                q = q.redirected_from
            if 300 <= r.status < 400: keep(r); return
            try: keep(r, r.body())
            except Exception: pass
        lines = [l for l in spec.read_text().splitlines() if l.strip() and not l.startswith("#")]
        start = lines[0].split(None, 1)[1].strip()
        AIM = "e => { const r = e.getBoundingClientRect(); return { tag: e.tagName.toLowerCase(), name: e.getAttribute('name') || '', label: e.getAttribute('title') || '', href: e.getAttribute('href') || '', x: Math.round(r.x + r.width / 2), y: Math.round(r.y + r.height / 2 + scrollY) }; }"
        def walk(js):   # the steps in a fresh context; the pages the server sent, and (with scripts) each target as drawn
            global pg
            ctx = b.new_context(viewport={"width": 784, "height": 600}, java_script_enabled=js)
            pg = ctx.new_page(); pg.on("response", on); doc[0] = ""
            pg.goto(start, wait_until="load"); pg.wait_for_timeout(2000); visits = [doc[0]]; steps = []
            for l in lines[1:]:
                op, arg = l.split(None, 1)
                if op == "press" and not js: break
                aim = pg.locator(arg.split("\t")[0].strip()).evaluate(AIM) if op != "go" and js else {}   # what the Pi should look for, and where Chrome drew it
                steps.append([op, arg, aim])
                if op == "press": pg.click(arg.strip()); pg.wait_for_timeout(2000); continue
                if op == "type":
                    sel, text = arg.split("\t", 1); pg.fill(sel.strip(), text); pg.wait_for_timeout(1500); continue
                was = doc[0]
                if op == "go": pg.goto(arg.strip(), wait_until="load")
                else: pg.click(arg.strip())
                for _ in range(40):
                    if doc[0] != was: break
                    pg.wait_for_timeout(250)
                pg.wait_for_load_state("load"); pg.wait_for_timeout(2000); visits.append(doc[0])
            ctx.close()
            return visits, steps
        doc = [""]
        visits, steps = walk(True)
        plain, _ = walk(False)   # 26.9.0: what Chrome sends with scripts off, which a form a site's scripts rewrite (Wikipedia's search) differs from
        for f in old: (out / f).unlink()   # what this recording no longer needs
        (out / "index.json").write_text(json.dumps({"start": start, "steps": steps, "visits": visits, "plain": plain,
                                                    "responses": sorted(got.values(), key=lambda e: e["url"])}, indent=1) + "\n")
        size = sum(f.stat().st_size for f in out.glob("*.gz"))
        print("recorded %s: %d responses, %d KiB gzipped, visits %s%s" % (spec.stem, len(got), size // 1024, " -> ".join(visits), "" if plain == visits else "; with scripts off " + " -> ".join(plain)))
    b.close()

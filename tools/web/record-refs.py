#!/usr/bin/env python3
"""tools/web/record-refs.py (25.2.0): records what Chrome lays out for each saved page in tools/web/pages/, with the Pi's own
fonts, as tools/web/ref/<page>.json (every element's border box, every text node's line rects) and a screenshot
tools/web/ref/<page>.png. tools/checks/browser-ref-check.py compares the engine's layout (tools/web/jtlayout.c) with these.

Chrome is given the exact font bytes the Pi draws with (drivers/dejavu*_font.h: Tree Sans, DejaVu Serif and Mono, regular
and bold) under the names JTSans, JTSerif and JTMono; each page is copied to a scratch folder with its generic families
rewritten to those names, and a first <style> sets the browser defaults the engine has (serif text, mono code, sans
controls). Headless, a fresh profile, 800 x 600.
Also tools/web/ref/<page>.grey, the screenshot in grey with each 4 x 4 block averaged, for the check's pixel comparison.
Run on a Mac with Google Chrome: uv run --with playwright --with pillow tools/web/record-refs.py [page ...]
"""
import json, os, re, shutil, sys, tempfile
from pathlib import Path
from playwright.sync_api import sync_playwright
from PIL import Image

root = Path(__file__).resolve().parents[2]
pages = root / "tools/web/pages"
refs = root / "tools/web/ref"
FACES = [("sans", "dejavu_font.h", 400), ("sans", "dejavu_bold_font.h", 700), ("serif", "dejavu_serif_font.h", 400),
         ("serif", "dejavu_serif_bold_font.h", 700), ("mono", "dejavu_mono_font.h", 400), ("mono", "dejavu_mono_bold_font.h", 700)]
NAMES = {"sans": "JTSans", "serif": "JTSerif", "mono": "JTMono"}

def font_bytes(header):
    t = (root / "drivers" / header).read_text()
    body = t[t.index("{", t.index("_data[")) + 1:t.index("};")]
    return bytes(int(x, 0) for x in re.findall(r"0x[0-9a-fA-F]+|\d+", body))

def rewrite(text):
    text = re.sub(r"\bsans-serif\b", "JTSans", text)
    text = re.sub(r"\bmonospace\b", "JTMono", text)
    return re.sub(r"(?<![-\w])serif\b", "JTSerif", text)

COLLECT = """() => {
  const boxes = [], counts = {};
  for (const el of document.querySelectorAll('*')) {
    const tag = el.tagName.toLowerCase(), ord = counts[tag] = (counts[tag] ?? -1) + 1;
    if (el.closest('[data-jt-ref]')) continue;
    const cs = getComputedStyle(el); if (cs.display === 'none') continue;
    const r = el.getBoundingClientRect();
    boxes.push({tag, ord, x: r.x + scrollX, y: r.y + scrollY, w: r.width, h: r.height, display: cs.display});
  }
  const lines = []; let t = 0;
  const walk = document.createTreeWalker(document.documentElement, NodeFilter.SHOW_TEXT);
  for (let n = walk.nextNode(); n; n = walk.nextNode()) {
    const p = n.parentElement;
    if (!p || p.closest('[data-jt-ref]') || /^(style|script|noscript)$/i.test(p.tagName)) continue;
    if (!/[^ \\n\\t\\r\\f]/.test(n.data)) continue;
    t++;
    const r = document.createRange(); r.selectNodeContents(n);
    for (const q of r.getClientRects()) if (q.width > 0) lines.push({t, x: q.x + scrollX, y: q.y + scrollY, w: q.width, h: q.height});
  }
  return {height: document.documentElement.getBoundingClientRect().height, boxes, lines};
}"""

def main():
    want = set(sys.argv[1:])
    refs.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="jt-refs-"))
    faces = ""
    for fam, hdr, wt in FACES:
        f = work / ("%s-%d.ttf" % (fam, wt)); f.write_bytes(font_bytes(hdr))
        faces += "@font-face{font-family:%s;src:url('%s');font-weight:%d}" % (NAMES[fam], f.as_uri(), wt)
    head = ("<style data-jt-ref>%s html{font-family:JTSerif}pre,code,kbd,samp,tt,xmp,listing,plaintext{font-family:JTMono}"
            "input,button,select,textarea{font-family:JTSans}</style>" % faces)
    with sync_playwright() as p:
        b = p.chromium.launch(channel="chrome", headless=True)
        pg = b.new_page(viewport={"width": 800, "height": 600}, device_scale_factor=1)
        for d in sorted(pages.iterdir()):
            if not d.is_dir() or (want and d.name not in want): continue
            dst = work / d.name
            shutil.copytree(d, dst)
            for f in dst.rglob("*"):
                if f.suffix in (".html", ".css"): f.write_text(rewrite(f.read_text()))
            html = (dst / "index.html").read_text()
            m = re.search(r"<head[^>]*>", html, re.I)
            html = html[:m.end()] + head + html[m.end():] if m else head + html
            (dst / "index.html").write_text(html)
            pg.goto((dst / "index.html").as_uri())
            # every face loaded, then a fresh layout: a control sized before its font arrived keeps the fallback's width
            pg.evaluate("""async () => { await Promise.all([...document.fonts].map(f => f.load())); await document.fonts.ready;
                           const h = document.documentElement; h.style.display = 'none'; void h.offsetHeight; h.style.display = '';
                           await new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r))); }""")
            pg.wait_for_timeout(100)
            data = pg.evaluate(COLLECT)
            (refs / (d.name + ".json")).write_text(json.dumps(data, separators=(",", ":")))
            shot = refs / (d.name + ".png")
            pg.screenshot(path=str(shot), full_page=True)
            # the shot the check compares with: grey, each 4 x 4 block averaged (font smoothing differs below that)
            im = Image.open(shot).convert("L"); w, h = im.size[0] // 4, im.size[1] // 4
            g = im.crop((0, 0, w * 4, h * 4)).resize((w, h), Image.BOX)   # cropped first: a height that is not a multiple of 4 would be squeezed
            (refs / (d.name + ".grey")).write_bytes(b"JTG1" + w.to_bytes(2, "little") + h.to_bytes(2, "little") + g.tobytes())
            print("recorded %s: %d boxes, %d line rects" % (d.name, len(data["boxes"]), len(data["lines"])))
        b.close()
    shutil.rmtree(work)

main()

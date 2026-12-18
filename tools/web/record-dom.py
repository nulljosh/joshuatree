#!/usr/bin/env python3
"""26.2.0: what Chrome's DOM is after each page in tools/web/js/ has run its scripts, saved beside it as NAME.dom, for
tools/checks/jsdom-host-check.py (CI has no Chrome, so the answers are kept). Form state is written back into the
attributes first (value, checked, selected), because that is what Blackcomb draws from and Chrome's outerHTML leaves
out. 26.4.0: a page with NAME.events has those selectors clicked first, in order (26.7.0: SEL<TAB>TEXT types into a field; 26.8.0: into a select it picks the option with that value). 26.15.0: shadow trees are composed into their hosts first (slots filled), as Blackcomb draws them. Run on a Mac with Chrome: uv run --with playwright tools/web/record-dom.py"""
import pathlib, sys
from playwright.sync_api import sync_playwright
here = pathlib.Path(__file__).resolve().parent / "js"
SYNC = """() => { for (const e of document.querySelectorAll('input,textarea,select,option')) {
  if (e.tagName === 'TEXTAREA') e.textContent = e.value;
  else if (e.tagName === 'OPTION') e.toggleAttribute('selected', e.selected);
  else if (e.type === 'checkbox' || e.type === 'radio') e.toggleAttribute('checked', e.checked);
  else if (e.tagName === 'INPUT' && e.value !== (e.getAttribute('value') ?? '')) e.setAttribute('value', e.value); }
  // 26.15.0: each shadow tree in its host's place with its slots filled, innermost first, as jsdom_prelude.js compose()
  // does. Done on a copy in a document with no custom elements, so moving nodes runs none of the page's callbacks.
  const rootOf = h => h.shadowRoot || (window.__jtRoots && window.__jtRoots.get(h));
  const inert = document.implementation.createHTMLDocument("");
  const copy = n => {
    if (n.nodeType !== 1 || n.localName === "template") return inert.importNode(n, true);
    const c = inert.importNode(n, false), r = rootOf(n);
    if (r) { const cr = c.attachShadow({ mode: "open" }); for (const k of r.childNodes) cr.appendChild(copy(k)); }
    for (const k of n.childNodes) c.appendChild(copy(k));
    return c;
  };
  const top = copy(document.documentElement);
  const incl = (n, l) => { if (n.nodeType === 1) { l.push(n); if (n.shadowRoot) incl(n.shadowRoot, l); } for (const c of n.childNodes) incl(c, l); return l; };
  for (const h of incl(top, []).filter(h => h.shadowRoot).reverse()) {
    const r = h.shadowRoot, plan = [...r.querySelectorAll("slot")].map(s => [s, s.assignedNodes()]);
    for (const st of r.querySelectorAll("style")) st.setAttribute("data-jt-scoped", "");   // its CSS text is jsdom's to scope; the check compares the rest
    for (const [s, a] of plan) { const p = s.parentNode; if (a.length) for (const n of a) p.insertBefore(n, s); else while (s.firstChild) p.insertBefore(s.firstChild, s); s.remove(); }
    while (h.firstChild) h.firstChild.remove();
    while (r.firstChild) h.appendChild(r.firstChild);
  }
  return '<!DOCTYPE html>' + top.outerHTML; }"""
ROOTS = """window.__jtRoots = new WeakMap(); const _attach = Element.prototype.attachShadow;
Element.prototype.attachShadow = function (i) { const r = _attach.call(this, i); window.__jtRoots.set(this, r); return r; };"""   # 26.15.0: closed roots too
with sync_playwright() as p:
    b = p.chromium.launch(channel="chrome", headless=True)
    for page in sorted(p for p in here.glob("*.html") if not sys.argv[1:] or p.stem in sys.argv[1:]):
        pg = b.new_page(viewport={"width": 784, "height": 600})   # the well Blackcomb gives a page (arm64-web-check)
        pg.add_init_script(ROOTS)
        if 'type="module"' in page.read_text():   # 26.25.0: a module, and fetch(), need a site: test.example, answered from this folder
            def answer(route):
                f = here / route.request.url.split("test.example/", 1)[1]
                kind = {".html": "text/html", ".js": "text/javascript", ".json": "application/json"}.get(f.suffix, "text/plain")
                route.fulfill(status=200, body=f.read_bytes(), content_type=kind) if f.is_file() else route.fulfill(status=404, body="missing")
            pg.route("http://test.example/**", answer)
            pg.goto("http://test.example/" + page.name)
        else: pg.goto(page.as_uri())
        pg.wait_for_timeout(500)
        ev = page.with_suffix(".events")   # 26.4.0: real clicks, one selector a line, each settled before the next
        if ev.exists():
            for sel in ev.read_text().split("\n"):
                if "\t" in sel:   # 26.7.0: SEL<TAB>TEXT types TEXT into the field, then leaves it (input, then change)
                    t, v = sel.split("\t", 1)
                    if pg.locator(t.strip()).evaluate("e => e.tagName") == "SELECT": pg.select_option(t.strip(), v)   # 26.8.0
                    else: pg.fill(t.strip(), v); pg.locator(t.strip()).blur()
                    pg.wait_for_timeout(200)
                elif sel.strip(): pg.click(sel.strip()); pg.wait_for_timeout(200)
        (here / (page.stem + ".dom")).write_text(pg.evaluate(SYNC) + "\n")
        print("recorded", page.stem + ".dom")
        pg.close()
    b.close()

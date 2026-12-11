#!/usr/bin/env python3
"""26.2.0: what Chrome's DOM is after each page in tools/web/js/ has run its scripts, saved beside it as NAME.dom, for
tools/checks/jsdom-host-check.py (CI has no Chrome, so the answers are kept). Form state is written back into the
attributes first (value, checked, selected), because that is what Blackcomb draws from and Chrome's outerHTML leaves
out. 26.4.0: a page with NAME.events has those selectors clicked first, in order (26.7.0: SEL<TAB>TEXT types into a field; 26.8.0: into a select it picks the option with that value). Run on a Mac with Chrome: uv run --with playwright tools/web/record-dom.py"""
import pathlib
from playwright.sync_api import sync_playwright
here = pathlib.Path(__file__).resolve().parent / "js"
SYNC = """() => { for (const e of document.querySelectorAll('input,textarea,select,option')) {
  if (e.tagName === 'TEXTAREA') e.textContent = e.value;
  else if (e.tagName === 'OPTION') e.toggleAttribute('selected', e.selected);
  else if (e.type === 'checkbox' || e.type === 'radio') e.toggleAttribute('checked', e.checked);
  else if (e.tagName === 'INPUT' && e.value !== (e.getAttribute('value') ?? '')) e.setAttribute('value', e.value); }
  return '<!DOCTYPE html>' + document.documentElement.outerHTML; }"""
with sync_playwright() as p:
    b = p.chromium.launch(channel="chrome", headless=True)
    for page in sorted(here.glob("*.html")):
        pg = b.new_page(viewport={"width": 784, "height": 600})   # the well Blackcomb gives a page (arm64-web-check)
        pg.goto(page.as_uri())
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

#!/usr/bin/env python3
"""26.2.0: a page's scripts leave the DOM Chrome's leave. Builds user/jsdom.c with QuickJS on the host (qjs_host.py),
runs each page in tools/web/js/ through it, and compares what comes out with what Chrome's DOM was after the same page
(NAME.dom, from tools/web/record-dom.py, form state in its attributes). Whitespace between tags is not compared (dom.c
drops the blank text Chrome keeps in <head> and between rows; layout never sees it); everything else must match.
The pages: basics (create, append, innerHTML, classList, style, document.write, events, a timer, a promise, a script
error that does not stop the page), tabs (dataset, click(), hidden, insertAdjacentHTML), table (JSON, classes, template
literals, sort, innerHTML), ready (a head script, DOMContentLoaded, load, async, setTimeout), theme (localStorage,
matchMedia, closest, <template> content, form fields, :not()), external (26.3.0: <script src> files read from beside
the page, a deferred one after the page, a missing one skipped), clicks (26.4.0: NAME.events, clicked in Chrome and replayed
here by selector: listeners, an onclick attribute and its return false, a checkbox and its change event, delegation
on the document), custom (26.14.0: custom elements upgraded at define, made by the parser after it, by createElement,
innerHTML in and out of the page and cloneNode, with their connected, disconnected and attribute callbacks in Chrome's order).
Blackcomb's data-jt-* stamps are left out of the compare. 26.15.0: shadow (a declared root, attachShadow open and closed, named,
default and fallback slots, a click and a ping across the shadow edge, custom elements in and with shadow roots), held
to Chrome's tree composed as it is drawn (record-dom.py composes a copy); on a page that hears clicks every drawn
element must carry its click number, slotted ones too.
26.8.0: controls.html's box, radio and select (picked by value) feed its change listener. 26.6.0: submit.html's form is handled in the page (its submit listener prevents the post), clicked four times as in
Chrome; nav/go.html and nav/redirect.html are held to where they send the page (location.href, a javascript: address
not followed, form.submit() of a GET form, location.replace on load).
26.25.0: modules (imports both ways round, an import map, import(), top level await, import.meta, fetch, URL, observers, comments, a
long tag name, a dialog), replayed and also kept running.
30.60.1: messages (createEvent with initEvent and initCustomEvent, listeners that capture, MessageChannel, window.postMessage,
performance.timing and marks, SVGElement): before it, each line of the page after its first script call was missing.
Discriminating: drop jsdom.c's hide_rest (a script sees the page past itself) and basics fails; give <template> its
children back in the tree and theme fails; drop the fragment wrapper and tabs loses its space; edit jsdom_prelude.js
without running tools/gen/js2c.py and it fails first. 26.14.0: run the constructor of a parser-made custom element with its
attributes, or drop the disconnected callback from remove(), and custom fails. Skips without cc."""
import os, re, shutil, subprocess, sys, pathlib
root = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "tools/checks"))
from scratch import scratch_dir
import qjs_host
if not shutil.which("cc"): print("SKIP: no cc"); sys.exit(0)
r = subprocess.run([sys.executable, str(root / "tools/gen/js2c.py"), "--check"], capture_output=True, text=True)
if r.returncode: print(r.stdout.strip()); print("FAIL: user/jsdom_prelude.h is not what js2c.py makes of jsdom_prelude.js"); sys.exit(1)
tmp = pathlib.Path(scratch_dir("jsdom-host"))
try: objs = qjs_host.objects(tmp)
except RuntimeError as e: print(e); print("FAIL: jsdom did not build on the host"); sys.exit(1)
exe = tmp / "jsdom-host"
r = subprocess.run(["cc", "-O2", "-I" + str(root / "user"), str(root / "tools/web/jsdom-host.c"), *objs, "-lm", "-o", str(exe)], capture_output=True, text=True)
if r.returncode: print(r.stderr[-1500:]); print("FAIL: jsdom-host did not link"); sys.exit(1)
def unscope(s): return re.sub(r'(<style[^>]*data-jt-scoped[^>]*>).*?(</style>)', r"\1\2", s, flags=re.S)   # 26.15.0: a shadow tree's CSS, scoped by jsdom, is checked on its own below
def norm(s): return re.sub(r"\s+", " ", re.sub(r">\s+<", "><", re.sub(r' data-jt-[a-z]+="[^"]*"', "", unscope(s)))).strip()   # Blackcomb's own stamps aside
pages = sorted((root / "tools/web/js").glob("*.html"))
if len(pages) < 7: print("FAIL: tools/web/js lost pages: %s" % [p.name for p in pages]); sys.exit(1)
fails = []
for p in pages:
    ev = p.with_suffix(".events")
    mod = 'type="module"' in p.read_text()   # 26.25.0: at test.example, as record-dom.py had it; its imports and fetches read from beside the page
    cmd = [str(exe), str(p), "http://test.example/" + p.name if mod else p.resolve().as_uri(), *([ev.read_text().strip()] if ev.exists() else [])]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    if mod:   # kept running, as the Pi keeps a page of modules, it must come to the same; and an open dialog is lifted to the top, and put back
        live = subprocess.run(cmd, capture_output=True, text=True, timeout=60, env={**os.environ, "JT_LIVE": "1"})
        if "the page stays up" not in live.stderr or norm(live.stdout) != norm(r.stdout): fails.append(p.stem + " live"); a, b = norm(r.stdout), norm(live.stdout); i = next((k for k in range(min(len(a), len(b))) if a[k] != b[k]), min(len(a), len(b))); print("  FAIL: %s kept running differs from run through again at %d\n    again: %r\n    kept:  %r\n    %s" % (p.stem, i, a[max(0, i - 80):i + 120], b[max(0, i - 80):i + 120], live.stderr[-400:]))
        shown = subprocess.run([*cmd[:3], "#ask"], capture_output=True, text=True, timeout=60).stdout
        if not re.search(r'<html[^>]* data-jt-modal="1".*<body[^>]*><div[^>]*><dialog[^>]* open', shown, re.S): fails.append(p.stem + " dialog"); print("  FAIL: %s: an open dialog is not lifted to the page's top" % p.stem)
    want, got = norm(p.with_suffix(".dom").read_text()), norm(r.stdout)
    if r.returncode or want != got:
        i = next((k for k in range(min(len(want), len(got))) if want[k] != got[k]), min(len(want), len(got)))
        fails.append(p.stem); print("  FAIL: %s: first difference at %d\n    chrome: %r\n    jsdom:  %r\n    %s" % (p.stem, i, want[max(0, i - 80):i + 80], got[max(0, i - 80):i + 80], r.stderr[-400:]))
    else: print("  ok: %s (%d bytes)" % (p.stem, len(got)))
    if p.stem == "shadow":   # 26.15.0: the declared root's CSS kept to its host: each rule under it, :host as it, ::slotted unwrapped, @media into, @keyframes left
        m = re.search(r'<x-card id="card"[^>]* data-jt-s="(\d+)"', r.stdout); pre = '[data-jt-s="%s"]' % (m.group(1) if m else "?")
        want_css = (pre + " h2{margin:0}" + pre + "{display:block}" + pre + " p{color:#333}@media (min-width:1px){" + pre + " footer i{color:gray}}"
                    "@keyframes k{from{opacity:0}to{opacity:1}}" + pre + ' a[title="{,}"]{color:blue}')
        if want_css not in r.stdout: fails.append("shadow css"); print("  FAIL: shadow: the card's CSS is not scoped to it; want %r" % want_css)
    if 'data-jt-click="1"' in r.stdout:   # 26.15.0: a page that hears clicks has every drawn element numbered, slotted ones too
        bare = re.sub(r"(<(script|style|template)\b[^>]*>).*?(</\2>)", r"\1\3", r.stdout, flags=re.S | re.I)
        unnumbered = [t for t, a in re.findall(r"<([a-zA-Z][^\s/>]*)([^>]*)>", bare) if "data-jt-n=" not in a]
        if unnumbered: fails.append(p.stem + " numbers"); print("  FAIL: %s: %d drawn elements carry no click number (%s)" % (p.stem, len(unnumbered), ", ".join(unnumbered[:6])))
# 26.6.0: where scripts send the page. Chrome would leave, so these are held to the address it would go to (data-jt-go)
nav = root / "tools/web/js/nav"
def go_of(page, events=None):
    r = subprocess.run([str(exe), str(nav / page), "http://test.example/nav/" + page, *([events] if events else [])], capture_output=True, text=True, timeout=60)
    m = re.search(r' data-jt-go="([^"]*)"', r.stdout)
    return m.group(1).replace("&amp;", "&") if m else None
for page, ev, want in (("go.html", "#next", "http://test.example/nav/next.html?from=go"),
                       ("go.html", "#bad", None),
                       ("go.html", "#find", "http://test.example/find?q=joshua+tree&exact=on"),
                       ("redirect.html", None, "http://test.example/landed.html")):
    got = go_of(page, ev)
    if got != want: fails.append("nav " + page); print("  FAIL: nav/%s after %s goes to %r, want %r" % (page, ev, got, want))
    else: print("  ok: nav/%s after %s goes to %r" % (page, ev, got))
if fails: print("FAIL: %d of %d pages leave a different DOM from Chrome's, or go elsewhere: %s" % (len(fails), len(pages), ", ".join(fails))); sys.exit(1)
print("PASS: all %d scripted pages in tools/web/js leave the DOM Chrome's scripts leave, and scripts that navigate go where a browser would" % len(pages))

#!/usr/bin/env python3
"""26.9.0: hostile scripts against user/jsdom.c under ASan and UBSan. A page's scripts are anyone's, and jsdom.c is C
they drive: tools/web/jsdom-host is built with the sanitizers over QuickJS and run on each page in tools/fuzz-host/jsdom/
(trees 20000 deep cloned and read on a 1 MiB stack, 3000 attributes and a 200 KB one, cycles, a removed <body>, nested templates,
80000 rows of innerHTML, timer storms, document.write, and (26.14.0) custom elements that throw, grow without end, echo
their own attributes, eat their neighbours mid-upgrade and come back when removed, and (26.15.0) shadow roots 2000 deep, nested declared roots,
slots in slots, a custom element that roots itself without end, 2000 composed clicks and CSS that never closes, and (26.23.0) WebGL called with anything at all, and (26.25.0) modules, fetches, dialogs and shadow trees thrown about in a page kept running), a page nested 100000 deep in its source, and clicks.html with
click events that point nowhere or are cut short. Each must finish in 60 s with no sanitizer report, and the deep pages
must reach their last line. Found 26.8.0's clone() reading a tag from the node array after it grew (use after free)
and textContent recursing off the stack (200000 deep on 8 MiB). Skips (exit 0) without cc."""
import os, resource, shutil, subprocess, sys
from pathlib import Path
root = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(root / "tools/checks"))
from scratch import scratch_dir
import qjs_host
if not (shutil.which("cc") and shutil.which("clang")): print("SKIP: no cc or clang"); sys.exit(0)
tmp = Path(scratch_dir("jsdomfuzz"))
objs = [o for o in qjs_host.objects(tmp) if "qjs_" in Path(o).name]
jh = tmp / "jsdom-host-asan"
# glibc declares these as never taking a null pointer, not even for no bytes, and the sanitizer holds callers to it; macOS does not say so. Said here, a Mac finds what CI finds.
(tmp / "strict.h").write_text("#include <string.h>\n" + "".join("%s __attribute__((nonnull));\n" % d for d in (
    "void *memcpy(void *, const void *, size_t)", "void *memmove(void *, const void *, size_t)", "void *memset(void *, int, size_t)", "int memcmp(const void *, const void *, size_t)", "size_t strlen(const char *)")))
r = subprocess.run(["clang", "-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined", "-fno-sanitize=float-cast-overflow", "-w", "-D_FORTIFY_SOURCE=0", "-include", str(tmp / "strict.h"), "-I" + str(root / "user"),
                    "-I" + str(root / "third_party/quickjs"), "-o", str(jh), str(root / "tools/web/jsdom-host.c"), str(root / "user/jsdom.c"),
                    str(root / "drivers/dom.c"), str(root / "user/webgl.c"), str(root / "user/glsl.c"), *objs, "-lm"], capture_output=True, text=True)
if r.returncode: print(r.stderr[-2000:]); print("FAIL: jsdom-host did not build with the sanitizers"); sys.exit(1)
pages = sorted((root / "tools/fuzz-host/jsdom").glob("*.html"))
nest = tmp / "nest.html"
nest.write_text("<html><body>" + "<div>" * 100000 + "deep" + "</div>" * 3 + "<script>document.body.cloneNode(true); document.body.innerHTML.length; document.body.textContent.length</script></body></html>")
gl = (root / "tools/fuzz-host/jsdom/gl.html").read_text()
assert gl.count("let s = 2463534242;") == 1
for seed in (7932, 39608, 63365, 79203):   # each found upload()'s x + w wrapping past its bounds check, which the page's own seed did not
    (tmp / ("gl-%d.html" % seed)).write_text(gl.replace("let s = 2463534242;", "let s = %d;" % seed)); pages.append(tmp / ("gl-%d.html" % seed))
mods = root / "tools/fuzz-host/jsdom/modules.html"   # run through, and kept running with clicks (JT_LIVE)
runs = [(p, []) for p in pages] + [(mods, ["1\n" + "\n".join(str(i * 7 % 90) for i in range(60)) + "\n3\tabc\n", "live"])] + [(nest, []), (root / "tools/web/js/clicks.html", ["0\n99999999\n-1\n\t\n%zz\t%\n5\tabc%0\n#nope\nbutton\n"])]
WANT = {"deep-clone.html": 'data-done="clone"', "deep-text.html": 'data-len="1"', "custom.html": 'data-done="custom"', "shadow.html": 'data-done="shadow"', "gl.html": 'data-done="gl"', "modules.html": 'data-done="modules"'}
fails = []
for p, ev in runs:
    live = ev[1:] == ["live"]; ev = ev[:1]
    small = lambda: resource.setrlimit(resource.RLIMIT_STACK, (1 << 20, resource.getrlimit(resource.RLIMIT_STACK)[1]))   # 1 MiB, nearer the Pi's than 8 MiB (QuickJS itself needs more than 512 KiB here)
    try: r = subprocess.run([str(jh), str(p), "http://jsdom.test/", *ev], capture_output=True, text=True, timeout=60, preexec_fn=small, env={**os.environ, **({"JT_LIVE": "1"} if live else {})})
    except subprocess.TimeoutExpired: fails.append(p.name + ": over 60 s"); print("  FAIL: %s ran past 60 s" % p.name); continue
    bad = r.returncode != 0 or "Sanitizer" in r.stderr or "runtime error" in r.stderr
    want = WANT.get("gl.html" if p.name.startswith("gl-") else p.name)
    if bad or (want and want not in r.stdout):
        san = [l for l in r.stderr.splitlines() if "Sanitizer" in l or "runtime error" in l]   # 26.14.0: the sanitizer's line, not a page's reported throw
        fails.append(p.name); print("  FAIL: %s  exit %d%s  %s" % (p.name, r.returncode, ", never reached " + want if want and want not in r.stdout else "",
                                                                   (san or r.stderr.strip().splitlines()[-1:] or [""])[0][:300]))
    else: print("  ok: %s" % p.name)
if fails: print("FAIL: jsdom.c broke on %d hostile pages: %s" % (len(fails), ", ".join(fails))); sys.exit(1)
print("PASS: user/jsdom.c held up under ASan and UBSan on %d hostile pages: deep trees cloned and read, attribute floods, cycles, huge innerHTML, timer storms, broken click events and 6000 odd WebGL calls" % len(runs))

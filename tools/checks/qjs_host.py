"""26.2.0: QuickJS and user/jsdom.c built for the host, for jsdom-host-check.py and the jtlayout --js renders. The five
QuickJS objects take a while, so they are kept in the scratch dir and rebuilt only when a source is newer."""
import subprocess, pathlib
root = pathlib.Path(__file__).resolve().parents[2]
Q = root / "third_party/quickjs"
FLAGS = ["-O2", "-w", "-D_GNU_SOURCE", "-DCONFIG_VERSION=\"2026-06-04\""]
def objects(tmp):
    """The QuickJS objects plus jsdom.o and its dom.o, built into tmp; raises on a compile error."""
    tmp = pathlib.Path(tmp); out, jobs = [], []
    for f in ("quickjs", "libregexp", "libunicode", "cutils", "dtoa"):
        o = tmp / ("qjs_" + f + ".o"); out.append(o)
        if not o.exists() or o.stat().st_mtime < max(p.stat().st_mtime for p in [Q / (f + ".c"), Q / "quickjs.h"]):
            jobs.append(subprocess.Popen(["cc", *FLAGS, "-c", str(Q / (f + ".c")), "-o", str(o)], stderr=subprocess.PIPE, text=True))
    for j in jobs:
        _, err = j.communicate()
        if j.returncode: raise RuntimeError("QuickJS did not build on the host: " + err[-1500:])
    for src, o in ((root / "user/jsdom.c", tmp / "jsdom.o"), (root / "drivers/dom.c", tmp / "jsdom_dom.o"), (root / "user/webgl.c", tmp / "webgl.o"), (root / "user/glsl.c", tmp / "glsl.o")):
        cc = "clang" if src.name in ("webgl.c", "glsl.c") else "cc"   # their four-lane vectors are clang's; gcc has no ext_vector_type
        r = subprocess.run([cc, "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter", "-c", str(src), "-o", str(o)], capture_output=True, text=True)
        if r.returncode: raise RuntimeError(str(src) + " did not build on the host: " + r.stderr[-1500:])
        out.append(o)
    return [str(o) for o in out]

#!/usr/bin/env python3
"""22.1.0: user/libc's float text is exact both ways, on the host in seconds. tools/libc-host/float.c is built with
user/libc/printf.c and fmt.c (renamed jt_*) and the host's libc. 4000 doubles (random bit patterns, subnormals, plain
numbers, the awkward ones) go through 14 formats, Lua's "%.14g" among them, and must print exactly what the host's printf
prints; each one's repr and a 25 digit form must read back to the same bits through strtod, and so must the classic hard
cases (the 2.2250738585072011e-308 boundary, halfway subnormals, 400 digit inputs, hex floats), with the end pointer right.
"%.3a" is checked against Python's own rounding, since macOS truncates there; a subnormal's "%a" may lead with 0 (glibc) or 1. Skips when clang is missing."""
import os, random, shutil, struct, subprocess, sys, tempfile
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
if not shutil.which("clang"): print("SKIP: no clang"); sys.exit(0)
tmp = tempfile.mkdtemp(prefix="jt-libc-float-")
exe = os.path.join(tmp, "float")
ren = ["-D%s=jt_%s" % (n, n) for n in ("vsnprintf", "vsprintf", "vfprintf", "vprintf", "snprintf", "sprintf", "fprintf", "printf", "strtod")]
objs = []
for src in ("user/libc/printf.c", "user/libc/fmt.c"):
    o = os.path.join(tmp, os.path.basename(src) + ".o")
    r = subprocess.run(["clang", "-O2", "-w", "-fno-builtin", "-D_FORTIFY_SOURCE=0", *ren, "-c", os.path.join(root, src), "-o", o], capture_output=True, text=True)
    if r.returncode: print("FAIL: %s does not build on the host:\n%s" % (src, r.stderr[-2000:])); sys.exit(1)
    objs.append(o)
r = subprocess.run(["clang", "-O2", "-w", "-D_FORTIFY_SOURCE=0", os.path.join(root, "tools/libc-host/float.c"), *objs, "-o", exe], capture_output=True, text=True)
if r.returncode: print("FAIL: the harness does not build:\n" + r.stderr[-2000:]); sys.exit(1)

bits = lambda v: struct.unpack("<Q", struct.pack("<d", v))[0]
dbl = lambda u: struct.unpack("<d", struct.pack("<Q", u))[0]
random.seed(23)
def pick():
    k = random.random()
    if k < 0.4: return dbl(random.getrandbits(64))
    if k < 0.6: return random.uniform(-1e6, 1e6)
    if k < 0.7: return random.randint(-10**6, 10**6) / 8
    if k < 0.8: return dbl(random.getrandbits(52))   # subnormals
    return random.choice([0.0, -0.0, 0.1, 0.5, 2.5, 1e22, 1e23, 5e-324, 1.7976931348623157e308, 2.0**53, 123456789012345678.0, 0.3, 1 / 3, 1e15, 1e16, 9.5, 0.05])
FMTS = ["%.14g", "%.17g", "%g", "%e", "%.3e", "%f", "%.0f", "%.10f", "%a", "%20.5g", "%-12.2f|", "%+.0e", "%#.3g", "%.0e"]
def round_hex(v, p):   # "%.{p}a" of a normal double, half to even, as glibc prints it
    neg = v < 0
    mant, e = abs(v).hex()[2:].split("p")
    lead, frac = mant.split(".") if "." in mant else (mant, "")
    full, e = (int(lead) << 52) | int(frac.ljust(13, "0"), 16), int(e)
    drop = (13 - p) * 4
    q, rem, half = full >> drop, full & ((1 << drop) - 1), 1 << (drop - 1)
    if rem > half or (rem == half and q & 1): q += 1
    if q >> (p * 4 + 1): q >>= 1; e += 1
    hd = "%0*x" % (p + 1, q)
    return ("-" if neg else "") + "0x" + hd[0] + ("." + hd[1:] if p else "") + "p%+d" % e

vals = [v for v in (pick() for _ in range(4000)) if v == v and abs(v) != float("inf")]
lines, want = [], []
for v in vals:
    h = "%016x" % bits(v)
    for f in FMTS:
        if f.endswith("f") or "f|" in f:
            if abs(v) > 1e40: continue
        lines.append("P%s %s" % (f, h)); want.append(None)
    if v != 0 and bits(v) >> 52 & 0x7FF:   # normal numbers: %.3a against Python
        lines.append("P%%.3a %s" % h); want.append(round_hex(v, 3))
    for t in (repr(v), "%.25e" % v):
        lines.append("S " + t); want.append("%s %d" % (h, len(t)))
HARD = ["2.2250738585072011e-308", "2.2250738585072012e-308", "4.9406564584124654e-324", "2.4703282292062327e-324",
        "2.4703282292062328e-324", "1.7976931348623157e308", "1.7976931348623158e308", "9007199254740993", "9007199254740995",
        "0.1", "1e-400", "123456789012345678901234567890e-10", "1" + "0" * 400 + "e-400", "0." + "0" * 300 + "1e300",
        "7.038531e-26", "8.98846567431158e307", "0x1.8p1", "0x.1p4", "0X1P-1074", "0x1.000000000000080000000001p0", "  -0.0", "1e"]
for t in HARD:
    v = float.fromhex(t) if "x" in t.lower() else float(t.rstrip("e"))
    lines.append("S " + t); want.append("%016x %d" % (bits(v), len(t) - (1 if t.endswith("e") else 0)))
for t, h in (("1e400", 0x7FF0000000000000), ("-1e400", 0xFFF0000000000000), ("0x1.fffffffffffff8p1023", 0x7FF0000000000000), ("inf", 0x7FF0000000000000)):
    lines.append("S " + t); want.append("%016x %d" % (h, len(t)))
out = subprocess.run([exe], input="\n".join(lines) + "\n", capture_output=True, text=True, timeout=120).stdout.splitlines()
shutil.rmtree(tmp, ignore_errors=True)
bad = []
if len(out) != len(lines): bad.append("the harness answered %d of %d lines" % (len(out), len(lines)))
for l, w, o in zip(lines, want, out):
    if w is None:
        o, w = o.split("\t")
        if l.startswith("P%a ") and o != w and float.fromhex(o) == float.fromhex(w): continue   # subnormals: glibc writes 0x0.8p-1022, macOS and we 0x1p-1023, both C
    elif l[0] == "P": o = o.split("\t")[0]
    if o != w: bad.append("%s: want %r, got %r" % (l, w, o))
if bad:
    for b in bad[:20]: print("FAIL:", b)
    print("FAIL: %d of %d lines differ" % (len(bad), len(lines))); sys.exit(1)
print("PASS: %d doubles through %d formats print what the host prints, and %d texts read back to the exact bits" % (len(vals), len(FMTS) + 1, sum(1 for l in lines if l[0] == "S")))

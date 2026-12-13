#!/bin/bash
# i386 app stacks (26.16.2, deepest call chain since 26.16.3). On the PC build a ring-3 app gets one 4 KB stack page,
# the page right after its 128 KB image window (kernel/exec.h, JT_USER_STACK_TOP), with the argv block (at most 256
# bytes of text and 8 pointers) at its top, and nothing faults when the stack runs off the bottom: the overflow lands
# in the unused tail of the image window. Depths 26.16.0 did exactly that, a 4548-byte frame in load().
# This builds every i386 app the Makefile links, and libjt, with their real flags plus -fstack-usage, reads each
# function's direct calls and tail-call jumps from the disassembly (llvm-objdump or GNU objdump) and walks the deepest chain from _start,
# 4 bytes of return address a call. It fails when a chain passes 3584 bytes (the page less 512 for argv), or any
# one frame passes 3 KB. System calls switch to the kernel stack and cost nothing here. Calls through a pointer and
# recursion cannot be followed statically: they are counted and named, not hidden.
# Discriminating: put Depths' light_up() arrays back on the stack and both its frame and its chain fail.
set -e
cd "$(dirname "$0")/../.."
dir=$(mktemp -d); trap 'rm -rf "$dir"' EXIT
CF="-target i386-unknown-none -ffreestanding -fno-stack-protector -fno-pic -mno-sse -mno-mmx -Os -Ithird_party/minimp3 -Iuser -w -fstack-usage"
OBJDUMP=$(command -v llvm-objdump || command -v objdump)
mkdir -p "$dir/lib" "$dir/app"
for f in $(sed -n 's/^LIBJT_SRCS := //p' Makefile); do b=$(basename "$f" .c); clang $CF -c "$f" -o "$dir/lib/$b.o"; "$OBJDUMP" -d -r "$dir/lib/$b.o" > "$dir/lib/$b.dis"; "$OBJDUMP" -t "$dir/lib/$b.o" > "$dir/lib/$b.sym"; done
for a in $(grep -oE '^user/[a-z0-9_]+\.bin:' Makefile | sed 's#^user/##; s#\.bin:$##' | sort -u); do
    [ -f "user/$a.c" ] || continue
    clang $CF -c "user/$a.c" -o "$dir/app/$a.o"; "$OBJDUMP" -d -r "$dir/app/$a.o" > "$dir/app/$a.dis"; "$OBJDUMP" -t "$dir/app/$a.o" > "$dir/app/$a.sym"
done
python3 - "$dir" <<'PY'
import glob, os, re, sys
d = sys.argv[1]; FRAME, CHAIN = 3072, 3584
def unit(base):
    """Frames from .su; direct call edges from the disassembly, each target resolved through the symbol table: a call
    to a static function is often a relocation against its section, with the offset in the instruction's addend."""
    su = {}
    for l in open(base + ".su"):
        loc, size = l.split("\t")[:2]; su[loc.rsplit(":", 1)[1]] = int(size)
    at = {}   # (section, offset) -> function
    for l in open(base + ".sym"):
        m = re.match(r"^([0-9a-f]+)\s.*\sF\s+(\S+)\s+[0-9a-f]+\s+(\S+)\s*$", l)
        if m: at[(m.group(2), int(m.group(1), 16))] = m.group(3)
    calls, indirect, cur, sec, pend = {}, {}, None, None, None
    for l in open(base + ".dis"):
        m = re.match(r"^Disassembly of section (\S+?):", l)
        if m: sec = m.group(1); pend = None; continue
        m = re.match(r"^[0-9a-f]+ <([^>]+)>:", l)
        if m: cur = m.group(1); calls.setdefault(cur, set()); indirect.setdefault(cur, 0); pend = None; continue
        if cur is None: continue
        r = re.search(r"R_386_PC32\s+([.\w]+)", l)
        if r:   # names the target of the call or jmp on the line just before
            if pend is not None:
                sym = r.group(1); t = at.get((sym, pend + 4)) if sym.startswith(".") else sym
                if t and t != cur: calls[cur].add(t)
                calls[cur].discard(last)
            pend = None; continue
        if "R_386" in l: continue
        pend = None
        c = re.search(r"^\s*([0-9a-f]+):\s+(e8|e9) ((?:[0-9a-f]{2} ){4})", l)   # call, or jmp: a tail call counts as a call
        if c:
            b = bytes(int(x, 16) for x in c.group(3).split()); rel = int.from_bytes(b, "little", signed=True)
            last = ("@", sec, int(c.group(1), 16) + 5 + rel)   # with no relocation: this section, the next address plus rel
            calls[cur].add(last); pend = rel
        elif re.search(r"\s(calll?|jmpl?)\s+\*", l): indirect[cur] += 1
        else:   # a short or conditional jump into another function is a tail call too (snake's full, hamurabi's next_year)
            j = re.search(r"\s(j[a-z]+)\s+(?:0x)?[0-9a-f]+\s+<([^>+]+)>\s*$", l)
            if j and j.group(2) != cur: calls[cur].add(j.group(2))
    for f in calls:
        out = set()
        for t in calls[f]:
            if isinstance(t, tuple): t = at.get((t[1], t[2]))
            if t and t != f: out.add(t)
        calls[f] = out
    return su, calls, indirect
lsu, lcalls, lind = {}, {}, {}
for b in glob.glob(d + "/lib/*.dis"):
    s, c, i = unit(b[:-4]); lsu.update(s); lcalls.update(c); lind.update(i)
fails, worst, n, notes, edges = [], (0, ""), 0, [], 0
for b in sorted(glob.glob(d + "/app/*.dis")):
    app = os.path.basename(b)[:-4]; su, calls, ind = unit(b[:-4]); n += 1
    SU = dict(lsu); SU.update(su); CALLS = dict(lcalls); CALLS.update(calls); IND = dict(lind); IND.update(ind)
    edges += sum(len(v) for v in calls.values())
    for f, s in su.items():
        if s > FRAME: fails.append(f"{app}: {f} uses {s} bytes of stack in one frame, over {FRAME}")
    memo, onpath, rec, ptr = {}, set(), set(), set()
    def deep(f):
        if f in memo: return memo[f]
        if f in onpath: rec.add(f); return (0, [])
        onpath.add(f)
        if IND.get(f): ptr.add(f)
        best = (0, [])
        for g in CALLS.get(f, ()):
            if g in SU: best = max(best, deep(g), key=lambda t: t[0])
        onpath.discard(f)
        memo[f] = (SU.get(f, 0) + 4 + best[0], [f] + best[1]); return memo[f]
    if "_start" not in SU: fails.append(f"{app}: no _start"); continue
    total, path = deep("_start")
    if total > worst[0]: worst = (total, f"{app} ({' > '.join(path)})")
    if total > CHAIN: fails.append(f"{app}: the deepest chain uses {total} bytes, over {CHAIN}: {' > '.join(f'{p} {SU.get(p, 0)}' for p in path)}")
    if rec: notes.append(f"{app} recursion: {', '.join(sorted(rec))}")
for f in fails: print("FAIL:", f)
for x in notes: print("note:", x)
if n < 30: print(f"FAIL: only {n} i386 apps found"); sys.exit(1)
# The objdump on this machine may print differently (LLVM here, GNU on CI): a misread would find no calls and pass
# everything, so a floor on what was read fails it loudly instead.
if edges < 800 or worst[0] < 2500: print(f"FAIL: the disassembly was misread: {edges} calls found (want 800 or more), deepest chain {worst[0]} (want 2500 or more)"); sys.exit(1)
if fails: sys.exit(1)
print(f"PASS: {n} i386 apps, {edges} calls read, every frame at most {FRAME} bytes and every call chain from _start at most {CHAIN} (deepest {worst[0]}: {worst[1]})")
PY

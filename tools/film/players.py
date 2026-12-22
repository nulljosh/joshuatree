"""Who plays the games in the landing's hero film (tools/film/hero.py, 26.27.1). Joshua, of the film before: "he just spins
around ... all the games should be intelligently played". Pressing keys on a timer looks like that, so each player here reads
the running game's own variables out of QEMU's memory (Peek), works out a good move and presses the keys a person would.

Depths walks a planned route and shoots what it meets; Snake finds its way to each apple; Bricks and Paddle work out where the
ball lands and aim it; Solitaire plays the best line a search finds; Chess thinks a move deeper than the computer it plays."""
import collections, math, os, re, struct, subprocess, tempfile, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
ARCH = os.path.join(ROOT, "arch/arm64")


class Peek:
    """The running app's variables by name: the kernel logs where it loads each app, and the names' places come from linking
    the same objects again, not flat this time."""
    def __init__(self, d, app, ok=lambda p: True):
        self.d, self.tmp = d, tempfile.mkdtemp(prefix="jt-peek-"); elf = self.tmp + "/app.elf"
        libs = re.search(r"^UJTOBJ = (.*)$", open(ARCH + "/Makefile").read(), re.M).group(1).split()
        subprocess.run(["make", "-s", "uapp_%s.o" % app, *libs], cwd=ARCH, check=True, capture_output=True)   # make throws these away once the kernel has them
        subprocess.run(["ld.lld", "-pie", "--no-dynamic-linker", "-z", "norelro", "-T", "user_c.ld", "-o", elf, "uapp_%s.o" % app, "--start-lib", *libs, "--end-lib"], cwd=ARCH, check=True)
        self.at = {f[2]: int(f[0], 16) for f in (l.split() for l in subprocess.run(["nm", elf], capture_output=True, text=True, check=True).stdout.splitlines()) if len(f) == 3}
        self.base = int(re.findall(r"M3c load %s: .* code 0x([0-9a-f]+)" % app, d.uart())[-1], 16)
        for _ in range(60):   # its first frame may still be to come
            if struct.unpack("<II", self.raw("win", 8)) == (504, 328) and ok(self): return
            time.sleep(0.1)
        raise RuntimeError("%s never got to its start: %s" % (app, self.raw("win", 160).hex(" ", 4)))
    def raw(self, name, n):
        p = self.tmp + "/v"; self.d.cmd("pmemsave", val=self.base + self.at[name], size=n, filename=p); return open(p, "rb").read()
    def ints(self, name, n=1): return struct.unpack("<%di" % n, self.raw(name, 4 * n))
    def __getattr__(self, name): return self.ints(name)[0]


class Hands:
    """The keys held down now: set() presses and lets go of only what changed."""
    def __init__(self, c): self.c, self.down = c, set()
    def set(self, *want):
        want = set(want)
        for k in self.down - want: self.c.key(k, False)
        for k in want - self.down: self.c.key(k, True)
        self.down = want


class Pointer:
    """The mouse with its button down inside the app: to() moves it there at a hand's pace. The window's 504x328 is at 880,154, two pixels to one."""
    def __init__(self, c, x, y): self.c, self.x, self.y = c, x, y; c.glide(880 + 2 * x, 154 + 2 * y); c.button(True)
    def to(self, x, y, step=26):
        self.x += max(-step, min(step, x - self.x)); self.y += max(-step, min(step, y - self.y))
        self.c.d.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": a, "value": v * 32767 // (m - 1)}} for a, v, m in (("x", int(880 + 2 * self.x), 1920), ("y", int(154 + 2 * self.y), 1080))])
    def up(self): self.c.button(False)


def filmed(c, secs, turn):
    """Film for secs, calling turn() before each frame; it returns True to stop early."""
    t0 = last = time.time()
    while time.time() - t0 < secs:
        if turn(): break
        c.grab(); now = time.time(); c.frames[-1] = (c.frames[-1][0], now - last); last = now


def depths(c):
    c.spot("depths"); c.opens(1.3); p = Peek(c.d, "depths", lambda p: p.level == 1 and p.health == 100)
    grid = [bytes(r).decode("latin1") for r in struct.iter_unpack("16s", p.raw("map", 256)) for r in r]; ONE = 65536
    def way(a, b):   # cells from a to b, the short way
        prev, q = {a: None}, collections.deque([a])
        while q:
            u = q.popleft()
            if u == b: break
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                v = (u[0] + dx, u[1] + dy)
                if grid[v[1]][v[0]] == "." and v not in prev: prev[v] = u; q.append(v)
        out = []
        while b: out.append(b); b = prev[b]
        return out[::-1]
    route = way((1, 1), (7, 5))[1:] + way((7, 5), (10, 3))[1:] + way((10, 3), (12, 9))[1:]   # two grubs, the box of shells, on toward the key
    shot = [-9]; step = [0]; hands = Hands(c); won = [0.0]; clock = []   # clock: a frame's number, and the hundredths of a second played by then (it starts with the first key)
    def sees(ax, ay, bx, by):
        n = int(max(abs(bx - ax), abs(by - ay)) * 8) + 1
        return all(grid[int(ay + (by - ay) * i / n)][int(ax + (bx - ax) * i / n)] == "." for i in range(n + 1))
    def turn():
        now = p.played / 100; clock.append((len(c.frames), p.played)); x, y, a = p.px / ONE, p.py / ONE, p.ang; foes = struct.iter_unpack("<10i", p.raw("foes", 40 * p.nfoes))
        live = [(math.hypot(f[0] / ONE - x, f[1] / ONE - y), f[0] / ONE, f[1] / ONE) for f in foes if f[3] > 0]
        near = min([f for f in live if f[0] < 4.2 and sees(x, y, f[1], f[2])], default=None)
        off = lambda k: math.hypot(route[k][0] + .5 - x, route[k][1] + .5 - y); ahead = range(step[0], min(step[0] + 6, len(route)))
        step[0] = min(ahead, key=off); goal = min(step[0] + (off(step[0]) < .5), len(route) - 1)
        for k in ahead:   # toward the furthest of the next cells with room to walk straight there, as a person goes, not from cell to cell
            if k > goal and all(sees(x + i, y + j, route[k][0] + .5 + i, route[k][1] + .5 + j) for i in (-.22, .22) for j in (-.22, .22)): goal = k
        if step[0] >= len(route) - 1 and not near: return True
        if p.total >= 2:   # the second falls on camera, then the end: at the game's own speed the walk to a third is long
            won[0] = won[0] or now; hands.set(); return now - won[0] > .4
        tx, ty = (near[1], near[2]) if near else (route[goal][0] + .5, route[goal][1] + .5)
        err = (math.atan2(ty - y, tx - x) * 128 / math.pi - a + 128) % 256 - 128; far = math.hypot(tx - x, ty - y)
        keys = ["left"] if err > 7 else ["right"] if err < -7 else []
        if near and not keys and far < 3.6:   # squared up: fire, and watch it fall
            hands.set()
            if now - shot[0] > .7: c.key("spc", True); c.grab(1 / 30); c.key("spc", False); shot[0] = now
            return
        if abs(err) < 24 and now - shot[0] > .5: keys.append("up")
        hands.set(*keys)
    try: filmed(c, 150, turn)
    finally: hands.set()
    for (a, t0), (b, t1) in zip(clock, clock[1:]):   # each picture is held as long as the game's clock ran, not as QEMU ran, and at half speed: a first look at a maze needs longer than a player does (Joshua: "he rips through")
        for i in range(a, min(b, len(c.frames))): c.frames[i] = (c.frames[i][0], 2 * (t1 - t0) / 100 / (b - a))
    print("depths: %d down, %d shells, %.1f s played" % (p.total, p.ammo, p.played / 100)); c.live(0.4); c.shut()
    if p.total < 2: raise RuntimeError("depths: played badly, %d down" % p.total)


def snake(c):
    c.spot("snake"); c.opens(0.9); p = Peek(c.d, "snake", lambda p: p.len == 4 and p.gw > 8); src = open(ROOT + "/user/snake.c").read()
    MAXW = int(re.search(r"#define MAXW +(\d+)", src).group(1)); gw, gh = p.gw, p.gh; NAMES = ("right", "down", "left", "up"); STEP = ((1, 0), (0, 1), (-1, 0), (0, -1))
    asked = [None]
    def turn():
        n = p.len; body = struct.unpack("<%dH" % n, p.raw("body", 2 * n)); d, apple = p.next_dir, p.apple
        head = (body[0] % MAXW, body[0] // MAXW); goal = (apple % MAXW, apple // MAXW); wall = {(b % MAXW, b // MAXW) for b in body[:-1]}
        q, prev = collections.deque([(head, d)]), {head: None}   # the shortest way, straight on where it can
        while q:
            u, ud = q.popleft()
            if u == goal: break
            for k in sorted(range(4), key=lambda k: k != ud):
                v = (u[0] + STEP[k][0], u[1] + STEP[k][1])
                if 0 <= v[0] < gw and 0 <= v[1] < gh and v not in wall and v not in prev: prev[v] = (u, k); q.append((v, k))
        if goal not in prev: return
        v, k = goal, d
        while prev[v]: v, k = prev[v]
        if (k != d or not p.moving) and asked[0] != (head, k): asked[0] = (head, k); c.key(NAMES[k], True); c.key(NAMES[k], False)
    filmed(c, 8.5, turn); print("snake: %d apples, over %d" % (p.apples, p.over)); ok = p.apples >= 3 and not p.over; c.shut()
    if not ok: raise RuntimeError("snake: played badly")


def lands(at, v, gap, hi):   # where the ball is after crossing gap, bouncing between 0 and hi
    z = (at + v * gap) % (2 * hi); return z if z <= hi else 2 * hi - z


def bricks(c):
    c.spot("bricks"); c.opens(0.9); p = Peek(c.d, "bricks", lambda p: p.lives == 3 and p.left == 72 and p.score == 0)
    w, h = struct.unpack("<II", p.raw("win", 8)); cw, py, PW = w - 28, h - 14 - 28, 72; hand = Pointer(c, w // 2, h - 40)
    c.key("spc", True); c.grab(1 / 30); c.key("spc", False)
    def turn():
        bx, by, vx, vy = p.ints("bx"), p.ints("by"), p.ints("vx"), p.ints("vy"); bx, by, vx, vy = bx[0] / 16, by[0] / 16, vx[0] / 16, vy[0] / 16
        x = lands(bx, vx / vy, py - 8 - by, cw - 8) if vy > 0 else bx
        alive = p.raw("alive", 72); left = [((col + .5) * cw / 12, row) for row in range(6) for col in range(12) if alive[row * 12 + col]]
        low = max((r for _, r in left), default=0); goal = min((b for b, r in left if r == low), key=lambda b: abs(b - x), default=cw / 2)
        off = max(-30, min(30, (goal - x) / ((py - 110 - low * 24) / 3) * 8))   # struck this far from the paddle's middle, it flies at that brick
        hand.to(max(PW / 2, min(cw - PW / 2, x + 4 - off)) + 14, h - 40)
    try: filmed(c, 10, turn)
    finally: hand.up()
    print("bricks: score %d, %d balls" % (p.score, p.lives)); ok = p.lives == 3 and p.score >= 30; c.shut()
    if not ok: raise RuntimeError("bricks: played badly")


def paddle(c):
    c.spot("paddle"); c.opens(0.9); p = Peek(c.d, "paddle", lambda p: p.ready == 0 and p.seed != 0)
    w, h = struct.unpack("<II", p.raw("win", 8)); TOP, hi = 72, h - 14 - 9 - 72; hand = Pointer(c, 60, TOP + hi // 2)
    c.key("spc", True); c.grab(1 / 30); c.key("spc", False)
    def turn():
        bx, by, vx, vy, ly, ry = p.bx / 16, p.by / 16, p.vx / 16, p.vy / 16, p.ly, p.ry
        if vx < 0 and bx > 28: y = TOP + lands(by - TOP, vy / -vx, bx - 28, hi); want = y + 4 - 28 + (21 if ry + 28 > TOP + hi / 2 else -21)   # off the paddle's end, at the corner the computer left
        else: want = TOP + hi / 2 - 24
        hand.to(60, max(TOP + 28, min(h - 14 - 28, want + 28)))
        return p.me >= 2 or time.time() - t0 > 12 and p.best >= 3   # the game drops ticks on a slow machine: there 12 s can end before the third return
    t0 = time.time()
    try: filmed(c, 24, turn)
    finally: hand.up()
    me, cpu, best = p.me, p.cpu, p.best; print("paddle: %d to %d, best rally %d" % (me, cpu, best)); c.live(0.5); c.shut()
    if cpu > me or best < 3: raise RuntimeError("paddle: played badly, %d to %d" % (me, cpu))


def solitaire(c):
    """The same deal every time (its first seed), so the line is worked out before the window opens: a beam search for the
    most cards turned over and sent up in 26 presses."""
    src = open(ROOT + "/tools/checks/ring3-solitaire-check.py").read(); g = {"SEED": 0x2545F491, "UP": 0x80}
    exec(src[src.index("def rank(c)"):src.index("def solve(")], g); start = g["start_state"](g["Game"]())
    def worth(s): return 5 * sum(s[2]) + 7 * (21 - sum(1 for t in s[3] for k in t if not k & 0x80)) - .2 * len(s[1])
    beam, seen, best = [(start, ())], {start}, (worth(start), ())
    for _ in range(26):
        nxt = []
        for s, path in beam:
            for mv, ns, _ in g["moves"](s):
                if ns not in seen: seen.add(ns); nxt.append((ns, path + (mv,)))
        nxt.sort(key=lambda e: -worth(e[0])); beam = nxt[:400]
        if beam and worth(beam[0][0]) > best[0]: best = (worth(beam[0][0]), beam[0][1])
    print("solitaire: %d moves, worth %.0f of it" % (len(best[1]), best[0]))
    c.spot("solitaire"); c.opens(1.0)
    for mv in best[1]:
        if mv[0] == "d": c.d.keys("d", wait=0); c.live(0.16); continue
        c.d.keys(mv[0], wait=0.03); c.grab(1 / 15); c.d.keys("f" if mv[1] == "f" else str(int(mv[1]) + 1), wait=0); c.live(0.26)
    c.live(0.6); c.shut()


def chess(c):
    """White, thinking five plies with the game's own rules and search built here; the computer it plays stops at four."""
    tmp = tempfile.mkdtemp(prefix="jt-chess-")
    with open(tmp + "/w.c", "w") as f: f.write('''#include <stdio.h>
#include <string.h>
#define CH_DATA
#include "%s/user/chess_core.h"
int main(int n, char **v) { struct ch_pos p, q; unsigned short m[CH_MAXM]; char s[8]; ch_start(&p);
  for (int i = 1; i < n; i++) { int k = ch_legal(&p, m); for (int j = 0; j < k; j++) { ch_name(m[j], s); if (!strncmp(s, v[i], 4)) { ch_make(&p, m[j], &q); p = q; break; } } }
  ch_name(ch_best(&p, 5), s); puts(s); return 0; }''' % ROOT)
    subprocess.run(["clang", "-O2", "-w", "-o", tmp + "/w", tmp + "/w.c"], check=True)
    said = lambda: re.findall(r"chess: tree (\w+)", c.d.uart()); had = len(said()); played = []
    c.spot("chess"); c.opens(1.0)
    for i in range(6):
        mv = ("e2e4", "g1f3")[i] if i < 2 and (i == 0 or played[1] != "e4") else subprocess.run([tmp + "/w", *played], capture_output=True, text=True, check=True).stdout.strip()
        for ch in mv[:4]: c.d.keys(ch, wait=0.05); c.grab(2 / 30)
        end = time.time() + 12
        while len(said()) == had + i and time.time() < end: c.grab(1 / 30)
        if len(said()) == had + i: raise RuntimeError("chess: no answer to %s: %s" % (mv, c.d.uart()[-300:]))
        played += [mv[:4], said()[-1][:4]]; c.live(0.45)
    print("chess:", " ".join(played)); c.live(0.5); c.shut()

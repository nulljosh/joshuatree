"""A tiny random speech model, and what it must write down: for tools/checks/arm64-stt-check.py. Plain Python, no numpy.

Tiny(seed).write(path) makes a model in the real one's shape and file (2 and 2 layers, 16 wide, 2 heads). What it hears is
nonsense on purpose. hear(samples) is a second implementation of arch/arm64/stt.c, written from the model's description in
float64. margin is how clearly the closest choice was won, so a check can pick a seed where rounding cannot change a token.
"""
import math, os, random, struct, sys
from operator import mul
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import stt
C = dict(dim=16, hidden=32, enc=2, dec=2, heads=2, hd=8, vocab=96, seq=64, rot=6, ln_theta=math.log(1e4), eps=1e-5, end=2, start=1, name="tiny")
f16 = lambda v: struct.unpack("<e", struct.pack("<e", v))[0]

def sound(seed, n):   # a few sliding tones and a little noise, as 16-bit samples
    r = random.Random(seed); tones = [(r.uniform(90, 2500), r.uniform(-400, 400), r.uniform(.05, .3)) for _ in range(5)]
    return [max(-32768, min(32767, int(32767 * (sum(a * math.sin(6.283185 * (f * i / 16000 + g * (i / 16000) ** 2)) for f, g, a in tones) * (.3 + .7 * (i // 1600 % 2)) + r.gauss(0, .01))))) for i in range(n)]

class Tiny:
    def __init__(self, seed):
        r = random.Random(seed); c = C; self.margin = 1e9
        self.tokens = [b"", b"", b""] + [(" " if i % 3 == 0 else "").encode() + bytes([97 + i % 26]) + (bytes([97 + i * 7 % 26]) if i % 2 else b"") for i in range(3, c["vocab"])]
        self.w = {}
        for name, shape in stt.layout(c):
            wide = {"conv1": .4, "conv2": .12, "conv3": .12, "embed": .5}.get(name, .3); norm = len(shape) == 1 and not name.endswith(".bias")
            rows = [[f16(r.gauss(1, .1) if norm else r.gauss(0, .1 if name.endswith(".bias") else wide)) for _ in range(math.prod(shape[1:]) if len(shape) > 1 else shape[0])] for _ in range(shape[0] if len(shape) > 1 else 1)]
            self.w[name] = rows if len(shape) > 1 else rows[0]
    def write(self, path): return stt.write(path, C, self.tokens, lambda k, s: b"".join(struct.pack("<%de" % len(x), *x) for x in (self.w[k] if len(s) > 1 else [self.w[k]])))
    def mat(self, name, x, bias=False):
        o = [sum(map(mul, row, x)) for row in self.w[name]]
        return [p + q for p, q in zip(o, self.w[name + ".bias"])] if bias else o
    def norm(self, name, x):
        m = sum(x) / len(x); s = math.sqrt(sum((v - m) ** 2 for v in x) / len(x) + C["eps"]); return [(v - m) / s * g for v, g in zip(x, self.w[name])]
    def turn(self, v, pos):
        o = list(v)
        for h in range(C["heads"]):
            for i in range(C["rot"] // 2):
                a = pos / math.exp(C["ln_theta"] * 2 * i / C["rot"]); p = h * C["hd"] + 2 * i
                o[p], o[p + 1] = v[p] * math.cos(a) - v[p + 1] * math.sin(a), v[p + 1] * math.cos(a) + v[p] * math.sin(a)
        return o
    def look(self, q, ks, vs):
        out = []
        for h in range(C["heads"]):
            a = slice(h * C["hd"], (h + 1) * C["hd"]); at = [sum(map(mul, q[a], k[a])) / math.sqrt(C["hd"]) for k in ks]; m = max(at); at = [math.exp(t - m) for t in at]; s = sum(at)
            out += [sum(w * v[a][i] for w, v in zip(at, vs)) / s for i in range(C["hd"])]
        return out
    def hear(self, pcm):
        c, d = C, C["dim"]; x = [v / 32768 for v in pcm]; plus = lambda a, b: [p + q for p, q in zip(a, b)]
        gelu = lambda v: [p * .5 * (1 + math.erf(p / math.sqrt(2))) for p in v]
        s = [[math.tanh(v) for v in self.mat("conv1", x[i:i + 127])] for i in range(0, len(x) - 126, 64)]
        every = [v for r in s for v in r]; m = sum(every) / len(every); dev = math.sqrt(sum((v - m) ** 2 for v in every) / len(every) + 1e-5)
        s = [[(v - m) / dev * g + b for v, g, b in zip(r, self.w["groupnorm"], self.w["groupnorm.bias"])] for r in s]
        s = [gelu(self.mat("conv2", sum(s[i:i + 7], []), True)) for i in range(0, len(s) - 6, 3)]
        s = [gelu(self.mat("conv3", sum(s[i:i + 3], []), True)) for i in range(0, len(s) - 2, 2)]
        for l in range(c["enc"]):
            n = lambda k: "e%d.%s" % (l, k); a = [self.norm(n("n1"), v) for v in s]
            q, k, v = ([self.mat(n(j), r) for r in a] for j in "qkv"); q, k = ([self.turn(r, i) for i, r in enumerate(z)] for z in (q, k))
            s = [plus(r, self.mat(n("o"), self.look(z, k, v))) for r, z in zip(s, q)]
            s = [plus(r, self.mat(n("f2"), gelu(self.mat(n("f1"), self.norm(n("n2"), r), True)), True)) for r in s]
        s = [self.norm("e_norm", r) for r in s]; kv = [([], []) for _ in range(c["dec"])]; cross = [([self.mat("d%d.xk" % l, r) for r in s], [self.mat("d%d.xv" % l, r) for r in s]) for l in range(c["dec"])]
        tok, made = c["start"], []
        while len(made) < min(int(len(pcm) / 16000 * 6.5) + 4, c["seq"] - 1):
            x = list(self.w["embed"][tok]); pos = len(made)
            for l in range(c["dec"]):
                n = lambda k: "d%d.%s" % (l, k); a = self.norm(n("n1"), x); kv[l][0].append(self.turn(self.mat(n("k"), a), pos)); kv[l][1].append(self.mat(n("v"), a))
                x = plus(x, self.mat(n("o"), self.look(self.turn(self.mat(n("q"), a), pos), *kv[l])))
                x = plus(x, self.mat(n("xo"), self.look(self.mat(n("xq"), self.norm(n("nx"), x)), *cross[l])))
                h = self.mat(n("f1"), self.norm(n("n2"), x), True); f = c["hidden"]
                x = plus(x, self.mat(n("f2"), [p * g / (1 + math.exp(-g)) for p, g in zip(h[:f], h[f:])], True))
            lg = self.mat("embed", self.norm("d_norm", x)); a, b = sorted(range(len(lg)), key=lambda i: -lg[i])[:2]; self.margin = min(self.margin, lg[a] - lg[b])
            if a == c["end"]: break
            made.append(a); tok = a
        return b"".join(self.tokens[t] for t in made).strip().decode(), made

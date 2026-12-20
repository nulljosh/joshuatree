"""A tiny random chat model, and what it must answer: for tools/checks/arm64-llm-check.py. Plain Python, no numpy.

make(path, seed) writes a model in the real one's shape and file format (2 layers, 64 wide, 2 heads sharing 1 key and value
head, biases, 283 tokens). Its answers are nonsense on purpose. Ref(path's model).chat(system, question) is a second
implementation of arch/arm64/llm.c, written from the model's description in float64: the tokenizer by regular expression,
the same whole-number matrices, the same choice of the next token. margin is how clearly the closest choice was won, so a
check can pick a seed where rounding cannot change a token.
"""
import math, os, random, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import jtlm
from operator import mul

PAIRS = ["th", "he", "in", "er", "an", "on", "re", " t", " a", " h", "the", " the", "ll", "lo", "hel", "hell", "hello", "ce", "up", "im", "me", " o", " u", "sw", "sy"]
WORD = re.compile(r"(?i:'s|'t|'re|'ve|'m|'ll|'d)|[^\r\nA-Za-z0-9]?[A-Za-z]+|[0-9]| ?[^\sA-Za-z0-9]+[\r\n]*|\s*[\r\n]+|\s+(?!\S)|\s+")
C = dict(dim=64, hidden=128, layers=2, heads=2, kv=1, hd=32, vocab=288, seq=512, flags=jtlm.BIAS, ln_theta=math.log(1e4), eps=1e-6, end=282, start=281, text_end=283, name="tiny")
f32 = lambda v: struct.unpack("f", struct.pack("f", v))[0]

class Tiny:
    def __init__(self, seed):
        r = random.Random(seed); self.tokens = [bytes([b]) for b in range(256)] + [p.encode() for p in PAIRS] + [b"", b"", b""]
        self.m, self.v = {}, {}
        for name, rows, n in jtlm.layout(C):
            if not rows: self.v[name] = [f32(1 + r.gauss(0, .1) if "norm" in name else r.gauss(0, .05)) for _ in range(n)]; continue
            w = [[f32(r.gauss(0, .3 if name == "embed" else .15)) for _ in range(n)] for _ in range(rows)]
            if name == "embed":   # it never says a byte the Terminal would not print as itself
                for t in range(rows):
                    if t < 256 and not 32 < t < 127 or t in (281, 283) or t > 283: w[t] = [0.0] * n
            self.m[name] = [jtlm.quantize(x) for x in w]
    def write(self, path): return jtlm.write(path, C, self.tokens, lambda k, r, n: b"".join(self.m[k]), lambda k, n: struct.pack("<%df" % n, *self.v[k]))

class Ref:
    def __init__(self, t):
        self.id = {b: i for i, b in enumerate(t.tokens) if b}; self.tokens = t.tokens; self.v = t.v; self.m = {}
        for k, rows in t.m.items():
            n = len(rows[0]) * 16 // 17
            self.m[k] = [([struct.unpack("64b", x[g:g + 64]) for g in range(0, n, 64)], struct.unpack("<%df" % (n // 64), x[n:])) for x in rows]
        self.margin = 1e9; self.past = []; self.kv = [([], []) for _ in range(C["layers"])]
    def words(self, s):
        out = []
        for w in WORD.findall(s):
            p = [bytes([b]) for b in w.encode()]
            while True:
                best = min(((self.id[p[i] + p[i + 1]], i) for i in range(len(p) - 1) if p[i] + p[i + 1] in self.id), default=None)
                if not best: break
                p[best[1]:best[1] + 2] = [p[best[1]] + p[best[1] + 1]]
            out += [self.id[b] for b in p]
        return out
    def mat(self, name, x):
        q, s = [], []
        for g in range(0, len(x), 64):
            p = x[g:g + 64]; m = max(map(abs, p)); s.append(m / 127); q.append([int(v * 127 / m + (.5 if v >= 0 else -.5)) if m else 0 for v in p])
        return [sum(ws * xs * sum(map(mul, a, b)) for a, b, ws, xs in zip(w, q, scale, s)) for w, scale in self.m[name]]
    def norm(self, name, x):
        s = 1 / math.sqrt(sum(v * v for v in x) / len(x) + C["eps"]); return [w * s * v for w, v in zip(self.v[name], x)]
    def step(self, token):
        pos, hd, d = len(self.past), C["hd"], C["dim"]; self.past.append(token)
        g, s = self.m["embed"][token]; x = [v * s[k] for k in range(d // 64) for v in g[k]]
        def turn(v):
            o = list(v)
            for i in range(hd // 2):
                a = pos * math.exp(-C["ln_theta"] * i / (hd // 2)); co, si = math.cos(a), math.sin(a); p, r = v[i], v[i + hd // 2]
                o[i], o[i + hd // 2] = p * co - r * si, p * si + r * co
            return o
        for l in range(C["layers"]):
            n = lambda k: "%d.%s" % (l, k); a = self.norm(n("input_norm"), x)
            q, k, v = ([w + b for w, b in zip(self.mat(n(j), a), self.v[n(j) + ".bias"])] for j in "qkv")
            ks, vs = self.kv[l]; ks.append(turn(k)); vs.append(v); out = []
            for h in range(C["heads"]):
                qh = turn(q[h * hd:h * hd + hd]); at = [sum(map(mul, qh, key)) / math.sqrt(hd) for key in ks]; m = max(at); at = [math.exp(t - m) for t in at]; s = sum(at)
                out += [sum(w * val[i] for w, val in zip(at, vs)) / s for i in range(hd)]
            x = [p + r for p, r in zip(x, self.mat(n("o"), out))]
            a = self.norm(n("post_norm"), x); gate, up = self.mat(n("gate"), a), self.mat(n("up"), a)
            x = [p + r for p, r in zip(x, self.mat(n("down"), [p / (1 + math.exp(-p)) * r for p, r in zip(gate, up)]))]
        return x
    def chat(self, system, q, most=160):
        c = C; nl = self.words("\n")
        t = [c["start"], *self.words("system\n"), *self.words(system), c["end"], *nl, c["start"], *self.words("user\n"), *self.words(q), c["end"], *nl, c["start"], *self.words("assistant\n")]
        k = 0
        while k < min(len(self.past), len(t) - 1) and self.past[k] == t[k]: k += 1
        self.past = self.past[:k]; self.kv = [(a[:k], b[:k]) for a, b in self.kv]
        for tk in t[k:]: x = self.step(tk)
        said, out, made = set(t), b"", 0
        while True:
            lg = self.mat("embed", self.norm("norm", x)); lg = [(v / 1.1 if v > 0 else v * 1.1) if i in said else v for i, v in enumerate(lg)]
            a, b = sorted(range(len(lg)), key=lambda i: -lg[i])[:2]; self.margin = min(self.margin, lg[a] - lg[b])
            if a in (c["end"], c["text_end"]) or len(self.past) >= c["seq"] or made >= most: return out.decode("latin-1"), made
            said.add(a); made += 1; out += self.tokens[a] if a < len(self.tokens) else b""; x = self.step(a)

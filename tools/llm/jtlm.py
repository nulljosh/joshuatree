"""The model file arch/arm64/llm.c reads (JT/SAMANTHA.LLM on the card): a 256-byte header, the tokens, the weights.

write(path, cfg, tokens, mat, vec) is the only writer, for the real model (convert.py) and the checks' tiny one
(tools/checks/arm64-llm-check.py), so this file needs nothing but Python. mat(name, rows, n) gives the bytes of a matrix
(quantize() or a numpy twin of it), vec(name, n) those of a vector, in float32. Names are Hugging Face's, short.
"""
import struct
GROUP, BIAS, OWN_HEAD, M64 = 64, 1, 2, (1 << 64) - 1

def stride(n): return n + n // GROUP * 4
def quantize(row):   # one row of floats: whole numbers of 8 bits, then a float for every 64 of them
    q, s = bytearray(), b""
    for g in range(0, len(row), GROUP):
        p = row[g:g + GROUP]; m = max(abs(v) for v in p); inv = 127 / m if m else 0
        q += bytes((int(v * inv + (.5 if v >= 0 else -.5)) & 255) for v in p); s += struct.pack("<f", m / 127)
    return bytes(q) + s

def layout(c):   # every weight in the order forward() reads them: (name, rows, n), rows 0 for a vector
    d, h, kv, b = c["dim"], c["hidden"], c["kv"] * c["hd"], c["flags"] & BIAS
    yield "embed", c["vocab"], d
    yield "norm", 0, d
    for l in range(c["layers"]):
        p = "%d." % l
        yield p + "input_norm", 0, d
        for k, rows in (("q", d), ("k", kv), ("v", kv)):
            yield p + k, rows, d
            if b: yield p + k + ".bias", 0, rows
        yield p + "o", d, d
        yield p + "post_norm", 0, d
        yield p + "gate", h, d
        yield p + "up", h, d
        yield p + "down", d, h
    if c["flags"] & OWN_HEAD: yield "head", c["vocab"], d

def write(path, c, tokens, mat, vec):
    """tokens: the bytes of each, b"" for a sign of its own. c: dim hidden layers heads kv hd vocab seq flags ln_theta eps end start text_end name"""
    at, body = [0], b"".join(tokens)
    for t in tokens: at.append(at[-1] + len(t))
    ta, tb = 256, 256 + 4 * len(at); we = (tb + len(body) + 63) & ~63
    size = we + sum(rows * stride(n) if rows else n * 4 for _, rows, n in layout(c))
    with open(path, "wb") as f:
        f.write(bytes(256)); f.write(struct.pack("<%dI" % len(at), *at)); f.write(body); f.write(bytes(we - tb - len(body)))
        for name, rows, n in layout(c):
            b = mat(name, rows, n) if rows else vec(name, n)
            assert len(b) == (rows * stride(n) if rows else n * 4), (name, len(b)); f.write(b)
        assert f.tell() == size
    words = 0
    with open(path, "rb") as f:   # what llm_card.c adds up as it loads: every 8 bytes after the header, as whole numbers
        f.seek(256)
        while True:
            b = f.read(1 << 24)
            if not b: break
            words = (words + add(b + bytes(-len(b) % 8))) & M64
    h = struct.pack("<2I10I", 0x4D4C544A, 1, c["dim"], c["hidden"], c["layers"], c["heads"], c["kv"], c["hd"], c["vocab"], len(tokens), c["seq"], c["flags"])
    h += struct.pack("<dfIIIIIIIQ", c["ln_theta"], c["eps"], c["end"], c["start"], c["text_end"], ta, tb, we, size, words)
    with open(path, "r+b") as f: f.write(h); f.seek(128); f.write(c["name"].encode()[:63])
    return size

def add(b):   # convert.py puts numpy's sum here
    return sum(struct.unpack("<%dQ" % (len(b) // 8), b))

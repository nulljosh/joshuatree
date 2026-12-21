#!/usr/bin/env python3
"""Vancouver Vice's people, cars and title font for Joshua Tree (27's Vice 3D): user/vice_art.bin, from the Godot game's own
models (nulljosh/vancouvervice, godot/assets). Run it by hand when those change:

    python3 tools/gen/gen-vice-art.py PATH/TO/vancouvervice      (numpy, Pillow, fast-simplification, fonttools, brotli)

Each model is thinned to a few hundred or a couple of thousand triangles and gets a new texture: the full model photographed
square on (people from the front and the back, cars from five sides), so no seam of the old one survives. Joshua's walk,
run, idle and shooting clips are sampled to a few poses, one 3 by 4 matrix a joint, for him and for everyone who shares his
rig. The file is little endian: "VA01", u32 count, then for each part a 24-byte row (name[8], u32 offset, u32 a, b, c), the parts after."""
import io, json, struct, sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageFont, ImageDraw
import fast_simplification

GAME = Path(sys.argv[1]).expanduser() / "godot/assets"
OUT = Path(__file__).resolve().parents[2] / "user/vice_art.bin"
TYPES = {5120: "i1", 5121: "u1", 5122: "<i2", 5123: "<u2", 5125: "<u4", 5126: "<f4"}
WIDE = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}

class Glb:
    def __init__(s, path):
        d = path.read_bytes(); n = struct.unpack("<I", d[12:16])[0]
        s.j = json.loads(d[20:20 + n]); s.b = d[28 + n:]
    def acc(s, i):
        a = s.j["accessors"][i]; v = s.j["bufferViews"][a["bufferView"]]; w = WIDE[a["type"]]; t = np.dtype(TYPES[a["componentType"]])
        off = v.get("byteOffset", 0) + a.get("byteOffset", 0); st = v.get("byteStride") or t.itemsize * w
        raw = np.frombuffer(s.b, "u1", (a["count"] - 1) * st + t.itemsize * w, off)
        idx = np.arange(a["count"])[:, None] * st + np.arange(t.itemsize * w)[None]
        r = np.frombuffer(raw[idx].tobytes(), t).reshape(a["count"], w).astype("f8")
        if a.get("normalized"): r /= np.iinfo(t).max
        return r
    def image(s, i):
        im = s.j["images"][i]; v = s.j["bufferViews"][im["bufferView"]]; o = v.get("byteOffset", 0)
        return np.asarray(Image.open(io.BytesIO(s.b[o:o + v["byteLength"]])).convert("RGB")).astype("f8")
    def mesh(s):
        p = s.j["meshes"][0]["primitives"][0]; a = p["attributes"]
        r = {"pos": s.acc(a["POSITION"]), "uv": s.acc(a["TEXCOORD_0"]), "tri": s.acc(p["indices"]).astype("i8").reshape(-1, 3)}
        if "JOINTS_0" in a: r["jn"] = s.acc(a["JOINTS_0"]).astype("i8"); r["wt"] = s.acc(a["WEIGHTS_0"])
        img = 0
        if "material" in p:
            m = s.j["materials"][p["material"]].get("pbrMetallicRoughness", {})
            if "baseColorTexture" in m: t = s.j["textures"][m["baseColorTexture"]["index"]]; img = t.get("source", t.get("extensions", {}).get("EXT_texture_webp", {}).get("source", 0))
        r["img"] = s.image(img); return r

def quat(q):
    x, y, z, w = q / np.linalg.norm(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
def trs(t, r, s):
    m = np.eye(4); m[:3, :3] = quat(np.array(r, "f8")) * np.array(s); m[:3, 3] = t; return m
class Rig:
    def __init__(s, g):
        s.g = g; n = g.j["nodes"]; sk = g.j["skins"][0]; s.joints = sk["joints"]; s.names = [n[i].get("name", "") for i in s.joints]
        s.ibm = g.acc(sk["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1)
        s.par = {c: i for i, x in enumerate(n) for c in x.get("children", [])}
        s.rest = {i: [np.array(x.get("translation", [0, 0, 0]), "f8"), np.array(x.get("rotation", [0, 0, 0, 1]), "f8"), np.array(x.get("scale", [1, 1, 1]), "f8")] for i, x in enumerate(n)}
        for i, x in enumerate(n):
            if "matrix" in x: s.rest[i] = np.array(x["matrix"]).reshape(4, 4).T
    def clip(s, name):   # {joint name: {path: (times, values)}}
        for a in s.g.j["animations"]:
            if a["name"].startswith(name):
                r = {}
                for c in a["channels"]:
                    q = a["samplers"][c["sampler"]]; r.setdefault(s.g.j["nodes"][c["target"]["node"]].get("name", ""), {})[c["target"]["path"]] = (s.g.acc(q["input"])[:, 0], s.g.acc(q["output"]))
                return r
        raise SystemExit("no clip " + name)
    def pose(s, clip, t, hips=1.0):   # every joint's global matrix at t; a borrowed clip turns the joints and only scales the hips' place
        loc = {}
        for i, r in s.rest.items():
            if isinstance(r, np.ndarray): loc[i] = r; continue
            T, R, S = r[0].copy(), r[1], r[2]; c = clip.get(s.g.j["nodes"][i].get("name", ""), {}) if clip else {}
            if "rotation" in c: R = sample(c["rotation"], t, True)
            if "translation" in c and "Hips" in s.g.j["nodes"][i].get("name", ""): T = sample(c["translation"], t) * hips
            loc[i] = trs(T, R, S)
        glob = {}
        def up(i):
            if i not in glob: glob[i] = (up(s.par[i]) @ loc[i]) if i in s.par else loc[i]
            return glob[i]
        return np.stack([up(i) for i in s.joints])
def sample(tv, t, q=False):
    ts, v = tv; i = int(np.clip(np.searchsorted(ts, t) - 1, 0, len(ts) - 2)); f = float(np.clip((t - ts[i]) / max(ts[i + 1] - ts[i], 1e-9), 0, 1)); a, b = v[i], v[i + 1]
    if q and np.dot(a, b) < 0: b = -b
    r = a + (b - a) * f; return r / np.linalg.norm(r) if q else r

def photo(m, ax, ay, az, sgn, box, w, h, want=None):   # the full model square on: ax across, ay down the picture, seen from the side az * sgn
    col = np.zeros((h, w, 3)); zb = np.full((h, w), -1e9); P = m["pos"]; IH, IW = m["img"].shape[:2]
    X = (P[:, abs(ax) - 1] * np.sign(ax) - box[0]) / (box[1] - box[0]) * w; Y = (box[3] - P[:, ay]) / (box[3] - box[2]) * h if ay == 1 else (P[:, ay] - box[2]) / (box[3] - box[2]) * h
    Z = P[:, az] * sgn
    for a, b, c in m["tri"]:
        x0, x1, x2, y0, y1, y2 = X[a], X[b], X[c], Y[a], Y[b], Y[c]; ar = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(ar) < 1e-9: continue
        xa, xb = max(int(min(x0, x1, x2) - .5), 0), min(int(max(x0, x1, x2) + 1.5), w); ya, yb = max(int(min(y0, y1, y2) - .5), 0), min(int(max(y0, y1, y2) + 1.5), h)
        if xa >= xb or ya >= yb: continue
        gx, gy = np.meshgrid(np.arange(xa, xb) + .5, np.arange(ya, yb) + .5)
        w1 = ((gx - x0) * (y2 - y0) - (x2 - x0) * (gy - y0)) / ar; w2 = ((x1 - x0) * (gy - y0) - (gx - x0) * (y1 - y0)) / ar; w0 = 1 - w1 - w2
        z = w0 * Z[a] + w1 * Z[b] + w2 * Z[c]; ok = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6) & (z > zb[ya:yb, xa:xb])
        if not ok.any(): continue
        uv = w0[..., None] * m["uv"][a] + w1[..., None] * m["uv"][b] + w2[..., None] * m["uv"][c]
        t = m["img"][np.clip((uv[..., 1] % 1 * IH).astype(int), 0, IH - 1), np.clip((uv[..., 0] % 1 * IW).astype(int), 0, IW - 1)]
        zb[ya:yb, xa:xb][ok] = z[ok]; col[ya:yb, xa:xb][ok] = t[ok]
    have = zb > -1e8
    for _ in range(max(w, h) // 2):   # bleed the edges outward, so a texel a hair outside the outline is never empty
        if have.all(): break
        s = np.zeros_like(col); n = np.zeros((h, w))
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            H = np.roll(have, (dy, dx), (0, 1)); s += np.roll(col, (dy, dx), (0, 1)) * H[..., None]; n += H
        new = ~have & (n > 0); col[new] = s[new] / n[new][:, None]; have |= new
    return col
def shrink(img, k): h, w = img.shape[:2]; return img.reshape(h // k, k, w // k, k, 3).mean((1, 3))

def thin(m, tris):   # weld by place, thin, and give each corner left the joints of the nearest old one
    key, first, inv = np.unique(np.round(m["pos"], 5), axis=0, return_index=True, return_inverse=True); inv = inv.reshape(-1)
    t = inv[m["tri"]]; t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
    p, f = fast_simplification.simplify(key.astype("f4"), t.astype("i4"), target_reduction=max(0, 1 - tris / len(t)), agg=4)
    near = np.array([first[np.argmin(((key - q) ** 2).sum(1))] for q in p])
    return p.astype("f8"), f.astype("i8"), near
def normals(p, f):
    n = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]); v = np.zeros_like(p)
    for k in range(3): np.add.at(v, f[:, k], n)
    return n / np.maximum(np.linalg.norm(n, axis=1), 1e-12)[:, None], v / np.maximum(np.linalg.norm(v, axis=1), 1e-12)[:, None]
def split(p, f, chart, uvof):   # one corner for each place and side it is seen from
    ids = {}; vs = []; out = []
    for t, c in zip(f, chart):
        r = []
        for v in t:
            if (v, c) not in ids: ids[(v, c)] = len(vs); vs.append((v, *uvof(p[v], c)))
            r.append(ids[(v, c)])
        out.append(r)
    return np.array(vs), np.array(out)

QUALITY = 62   # 78 until 30.17.0; the Pi's image has 6 MiB for everything
parts = []
def part(name, data, a=0, b=0, c=0): parts.append((name, data + b"\0" * (-len(data) % 4), a, b, c)); print("%-8s %7d bytes  %d %d %d" % (name, len(data), a, b, c))
def texture(name, img, w, h, paint=None):   # a JPEG, its length first: a Pi fetches a whole system of at most 6 MiB, and 256 colours each took twice the room. paint: which pixels are bodywork, a bit each after it, kept as greys
    img = np.clip(img, 0, 255).astype("u1")
    if paint is not None: img = np.where(paint[..., None], np.repeat((img @ np.array([.3, .59, .11])).astype("u1")[..., None], 3, 2), img).astype("u1")
    b = io.BytesIO(); Image.fromarray(img).save(b, "JPEG", quality=QUALITY, subsampling=0 if w < 256 else 2, optimize=True); d = b.getvalue(); d += b"\0" * (-len(d) % 4)
    part(name, struct.pack("<I", len(d)) + d + (np.packbits(paint, bitorder="little").tobytes() if paint is not None else b""), w, h, 1 if paint is not None else 0)

def person(name, m, rig, tris, w, h):
    P = m["pos"]; pad = .02; box = (P[:, 0].min() - pad, P[:, 0].max() + pad, P[:, 1].min() - pad, P[:, 1].max() + pad); half = w // 2
    front = shrink(photo(m, 1, 1, 2, 1, box, half * 2, h * 2), 2); back = shrink(photo(m, -1, 1, 2, -1, (-box[1], -box[0], box[2], box[3]), half * 2, h * 2), 2)
    texture("t" + name, np.concatenate([front, back], 1), w, h)
    p, f, near = thin(m, tris); fn, vn = normals(p, f); chart = (fn[:, 2] < 0).astype(int)
    def uvof(q, c): u = (q[0] - box[0]) / (box[1] - box[0]); return (((1 - u) if c else u) * .5 + .5 * c, (box[3] - q[1]) / (box[3] - box[2]))
    vs, idx = split(p, f, chart, uvof); v = vs[:, 0].astype(int); o = b""
    for k, i in enumerate(v):
        order = np.argsort(-m["wt"][near[i]])[:4]; wt = m["wt"][near[i]][order]; wt = np.round(wt / max(wt.sum(), 1e-9) * 255).astype(int); wt[0] += 255 - wt.sum()
        o += struct.pack("<3h2H3bx4B4B", *np.round(p[i] * 8192).astype(int), *np.clip(vs[k, 1:] * 65535, 0, 65535).astype(int), *np.round(vn[i] * 127).astype(int), *m["jn"][near[i]][order].astype(int), *wt)
    part("m" + name, o + idx.astype("<u2").tobytes(), len(v), len(idx), 1)
def poses(name, rig, clip, t0, t1, n, hips, sole):   # n poses of a cycle; the hips lose their drift and the lower sole sits on the ground
    o = []; root = [i for i, x in enumerate(rig.names) if "Hips" in x][0]; first = rig.pose(clip, t0, hips)[root][:3, 3]; last = rig.pose(clip, t1, hips)[root][:3, 3]
    for k in range(n):
        t = t0 + (t1 - t0) * k / n; G = rig.pose(clip, t, hips); drift = first + (last - first) * k / n; drift[1] = 0; M = G @ rig.ibm; M[:, :3, 3] -= drift
        low = min((M[j] @ np.append(v, 1))[1] for j, v in sole); M[:, 1, 3] -= low
        o.append(np.round(M[:, :3, :] * 1024).astype("i4").reshape(-1))   # to a millimetre
    # each number's own run through the poses, as steps from the one before; all the low bytes, then all the high: packs to 60 % of the floats
    d = np.diff(np.stack(o), axis=0, prepend=0).T.reshape(-1); assert np.abs(d).max() < 32768; d = d.astype("<i2").view("u1").reshape(-1, 2)
    part(name, d[:, 0].tobytes() + d[:, 1].tobytes(), n, len(rig.joints), 0)
def soles(m):   # the lowest corners of the standing model, with the joint that carries each
    low = np.argsort(m["pos"][:, 1])[:240:6]; return [(int(m["jn"][i][np.argmax(m["wt"][i])]), m["pos"][i]) for i in low]
def cycle(rig, clip, lo, hi):   # a walk's length: where the pose comes back to the first one
    ref = rig.pose(clip, .3)[:, :3, :3]; best = min(np.arange(lo, hi, 1 / 60), key=lambda d: np.abs(rig.pose(clip, .3 + d)[:, :3, :3] - ref).sum()); return .3, .3 + float(best)

def car(name, m, tris, w, h, paint):   # x is its length, y up, z its width; five pictures: left, right, top, front, back
    P = m["pos"]; e = .004; lo, hi = P.min(0) - e, P.max(0) + e; hh = h // 4; W2 = w
    views = {0: (1, 1, 2, 1, (lo[0], hi[0], lo[1], hi[1]), w, hh), 1: (-1, 1, 2, -1, (-hi[0], -lo[0], lo[1], hi[1]), w, hh), 2: (1, 2, 1, 1, (lo[0], hi[0], lo[2], hi[2]), w, hh),
             3: (-3, 1, 0, 1, (-hi[2], -lo[2], lo[1], hi[1]), w // 2, hh), 4: (3, 1, 0, -1, (lo[2], hi[2], lo[1], hi[1]), w // 2, hh)}
    at = {0: (0, 0), 1: (0, hh), 2: (0, 2 * hh), 3: (0, 3 * hh), 4: (w // 2, 3 * hh)}; img = np.zeros((h, w, 3)); up = np.zeros((h, w))
    for k, (ax, ay, az, sg, box, vw, vh) in views.items():
        img[at[k][1]:at[k][1] + vh, at[k][0]:at[k][0] + vw] = shrink(photo(m, ax, ay, az, sg, box, vw * 2, vh * 2), 2)
        up[at[k][1]:at[k][1] + vh, at[k][0]:at[k][0] + vw] = 1 if k == 2 else 1 - (np.arange(vh)[:, None] + .5) / vh
    mx, mn = img.max(2), img.min(2); texture("t" + name, img, w, h, ((mx - mn) < 34) & (mx > paint) & (up > .26) if paint else None)
    p, f, near = thin(m, tris); fn, vn = normals(p, f); s = np.abs(fn) * np.array([1.05, 1, 1]); ch = np.where(s[:, 1] >= np.maximum(s[:, 0], s[:, 2]), 2, np.where(s[:, 0] > s[:, 2], np.where(fn[:, 0] > 0, 3, 4), np.where(fn[:, 2] > 0, 0, 1)))
    under = (fn[:, 1] < -.8); f, ch = f[~under], ch[~under]
    def uvof(q, c):
        ax, ay, az, sg, b, vw, vh = views[c]; u = (q[abs(ax) - 1] * np.sign(ax) - b[0]) / (b[1] - b[0]); v = (b[3] - q[ay]) / (b[3] - b[2]) if ay == 1 else (q[ay] - b[2]) / (b[3] - b[2])
        return ((at[c][0] + .5 + u * (vw - 1)) / w, (at[c][1] + .5 + v * (vh - 1)) / h)
    vs, idx = split(p, f, ch, uvof); v = vs[:, 0].astype(int); o = b"".join(struct.pack("<3h2H3bx", *np.round(p[i] * 8192).astype(int), *np.clip(vs[k, 1:] * 65535, 0, 65535).astype(int), *np.round(vn[i] * 127).astype(int)) for k, i in enumerate(v))
    part("m" + name, o + idx.astype("<u2").tobytes(), len(v), len(idx), 0)

def font():   # Anton, the game's title face: 8-bit coverage, 48 pixels to the em, one row of cells
    from fontTools.ttLib import TTFont
    b = io.BytesIO(); t = TTFont(GAME / "Anton.woff2"); t.flavor = None; t.save(b); b.seek(0); F = ImageFont.truetype(b, 48)
    chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789$+-.,'!?&/:%"; hh = 48; asc = F.getbbox("H"); o = b""; x = 0; cells = []
    for c in chars: cells.append(int(F.getlength(c) + 1.5))
    W = sum(cells) + 2 * len(cells); im = Image.new("L", (W, hh)); d = ImageDraw.Draw(im); rows = b""
    for c, w in zip(chars, cells): d.text((x + 1, hh // 2 - (asc[1] + asc[3]) / 2), c, 255, F); rows += struct.pack("<4sHH", c.encode(), x + 1, w); x += w + 2
    part("anton", rows + im.tobytes(), len(chars), W, hh)

if __name__ == "__main__":
    jg = Glb(GAME / "joshua.glb"); jr = Rig(jg); jm = jg.mesh(); walk, run, idle, aim = (jr.clip(n) for n in ("Casual_Walk", "Run_02", "Idle", "Walk_Forward_While_Shooting"))
    cyc = {"w": (walk, *cycle(jr, walk, .7, 1.6), 12), "r": (run, *cycle(jr, run, .35, .72), 10), "i": (idle, 0, 3.9, 8), "a": (aim, *cycle(jr, aim, .7, 1.6), 8)}
    print({k: (round(v[1], 2), round(v[2], 2)) for k, v in cyc.items()})
    hj = jr.rest[jr.joints[0]][0][1]
    for name, path, tris, w, h, clips in (("josh", "joshua", 2200, 256, 512, "wria"), ("ben", "ben", 2200, 256, 512, "wria"), ("ped0", "peds/ped_m", 620, 128, 256, "w"), ("ped1", "peds/ped_f", 620, 128, 256, "w"),
                                          ("ped2", "peds/ped_b", 620, 128, 256, "w"), ("ped3", "peds/ped_w", 620, 128, 256, "w"), ("ped4", "peds/ped_j", 620, 128, 256, "w"), ("ped5", "peds/ped_s", 620, 128, 256, "w")):
        g = jg if name == "josh" else Glb(GAME / (path + ".glb")); r = jr if name == "josh" else Rig(g); m = jm if name == "josh" else g.mesh()
        person(name, m, r, tris, w, h); sole = soles(m); hips = r.rest[r.joints[0]][0][1] / hj if name != "josh" else 1
        for k in clips: poses(k + name, r, cyc[k][0], cyc[k][1], cyc[k][2], cyc[k][3], hips, sole)
    car("sedan", Glb(GAME / "sedan.glb").mesh(), 1500, 512, 512, 70); car("taxi", Glb(GAME / "cars/taxi.glb").mesh(), 1100, 256, 512, 0); car("van", Glb(GAME / "cars/van.glb").mesh(), 1000, 256, 512, 0)
    font()
    off = 8 + 24 * len(parts); head = b"VA01" + struct.pack("<I", len(parts)); body = b""
    for n, d, a, b, c in parts: head += struct.pack("<8sIIII", n.encode(), off + len(body), a, b, c); body += d
    OUT.write_bytes(head + body); print(OUT, len(head + body), "bytes")

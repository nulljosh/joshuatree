#!/usr/bin/env python3
"""The speech model arch/arm64/stt.c reads (JT/HEARING.STT on the card), and the way to it from Hugging Face.

write(path, c, tokens, vec) is the only writer, for the real model and for the checks' tiny one (tiny_stt.py): 256 bytes of
header, the tokens, then every weight as a 16-bit float in the order layout() gives. A convolution's weights are turned round
(for each output: moment by moment, all the inputs of that moment), so that stt.c can treat it as one more matrix.

Usage: tools/llm/stt.py FOLDER OUT.STT [NAME]      needs numpy. FOLDER: config.json, tokenizer.json and model.safetensors of
Moonshine (UsefulSensors/moonshine-tiny, MIT: 108 MB, so this is safe on a small computer)
"""
import json, math, os, struct, sys
CONVS = {"conv1": (127, 1, 1), "conv2": (7, 1, 2), "conv3": (3, 2, 1)}   # width, inputs, outputs, the last two in dims (conv1 hears one number at a time)

def layout(c):   # (name, shape)
    d, f = c["dim"], c["hidden"]
    yield "conv1", (d, 127, 1); yield "groupnorm", (d,); yield "groupnorm.bias", (d,)
    yield "conv2", (2 * d, 7, d); yield "conv2.bias", (2 * d,); yield "conv3", (d, 3, 2 * d); yield "conv3.bias", (d,)
    def layer(p, wide, decoder):
        yield p + "n1", (d,)
        for k in "qkvo": yield p + k, (d, d)
        if decoder:
            yield p + "nx", (d,)
            for k in "qkvo": yield p + "x" + k, (d, d)
        yield p + "n2", (d,); yield p + "f1", (wide, d); yield p + "f1.bias", (wide,); yield p + "f2", (d, f); yield p + "f2.bias", (d,)
    for l in range(c["enc"]): yield from layer("e%d." % l, f, 0)
    yield "e_norm", (d,); yield "embed", (c["vocab"], d)
    for l in range(c["dec"]): yield from layer("d%d." % l, 2 * f, 1)
    yield "d_norm", (d,)

def write(path, c, tokens, vec):
    """tokens: the bytes of each. c: dim hidden enc dec heads hd vocab seq rot ln_theta eps end start name. vec(name, shape): its bytes, as 16-bit floats"""
    at, body = [0], b"".join(tokens)
    for t in tokens: at.append(at[-1] + len(t))
    ta, tb = 256, 256 + 4 * len(at); we = (tb + len(body) + 63) & ~63
    out = struct.pack("<%dI" % len(at), *at) + body; out = bytearray(out + bytes(we - 256 - len(out)))
    for name, shape in layout(c):
        b = vec(name, shape); assert len(b) == 2 * math.prod(shape), (name, len(b)); out += b
    out += bytes(-(256 + len(out)) % 512); size = 256 + len(out); total = 0; padded = bytes(out) + bytes(-len(out) % 8)
    for i in range(0, len(padded), 1 << 20): p = padded[i:i + (1 << 20)]; total += sum(struct.unpack("<%dQ" % (len(p) // 8), p))
    h = struct.pack("<2I10I", 0x5453544A, 1, c["dim"], c["hidden"], c["enc"], c["dec"], c["heads"], c["hd"], c["vocab"], len(tokens), c["seq"], c["rot"])
    h += struct.pack("<dfIIIIIIIQ", c["ln_theta"], c["eps"], c["end"], c["start"], 0, ta, tb, we, size, total & (1 << 64) - 1)
    h = h.ljust(128, b"\0") + c["name"].encode()[:63]
    with open(path, "wb") as f: f.write(h.ljust(256, b"\0")); f.write(out)
    return size

def convert(folder, out, name):
    import numpy as np
    cfg, tok = (json.load(open(os.path.join(folder, n), encoding="utf-8")) for n in ("config.json", "tokenizer.json"))
    assert cfg["architectures"] == ["MoonshineForConditionalGeneration"], cfg["architectures"]
    d, heads = cfg["hidden_size"], cfg["encoder_num_attention_heads"]
    assert heads == cfg["decoder_num_attention_heads"] == cfg["encoder_num_key_value_heads"] == cfg["decoder_num_key_value_heads"] and not cfg.get("attention_bias")
    assert cfg["encoder_hidden_act"] == "gelu" and cfg["decoder_hidden_act"] == "silu" and not cfg.get("rope_scaling")   # it may ask for heads padded with zeros (for some GPUs): that changes no sum
    hd = d // heads; rot = int(hd * cfg["partial_rotary_factor"]); rot -= rot % 2
    c = dict(dim=d, hidden=cfg["intermediate_size"], enc=cfg["encoder_num_hidden_layers"], dec=cfg["decoder_num_hidden_layers"], heads=heads, hd=hd, vocab=cfg["vocab_size"],
             seq=min(cfg["max_position_embeddings"], 194), rot=rot, ln_theta=math.log(cfg["rope_theta"]), eps=1e-5, end=cfg["eos_token_id"], start=cfg["decoder_start_token_id"], name=name)
    # the tokens: a space is written as a low line, a byte with no letter of its own as <0x0A>, and a sign of the model's own says nothing
    tokens = [b""] * c["vocab"]; signs = {t["id"] for t in tok["added_tokens"]}
    for s, i in tok["model"]["vocab"].items():
        if i not in signs: tokens[i] = bytes([int(s[3:5], 16)]) if len(s) == 6 and s.startswith("<0x") else s.replace("\u2581", " ").encode()
    raw = open(os.path.join(folder, "model.safetensors"), "rb").read(); n = struct.unpack("<Q", raw[:8])[0]; index = json.loads(raw[8:8 + n]); used = set()
    long = {"n1": "input_layernorm", "nx": "post_attention_layernorm", "f1": "mlp.fc1", "f2": "mlp.fc2", "e_norm": "model.encoder.layer_norm", "d_norm": "model.decoder.norm", "embed": "model.decoder.embed_tokens"}
    def named(s):
        s, kind = (s[:-5], "bias") if s.endswith(".bias") else (s, "weight")
        if s in long: return "%s.%s" % (long[s], kind)
        if s in CONVS or s == "groupnorm": return "model.encoder.%s.%s" % (s, kind)
        l, k = s.split("."); side = "encoder" if l[0] == "e" else "decoder"
        if k == "n2": k = "post_attention_layernorm" if side == "encoder" else "final_layernorm"
        elif k in long: k = long[k]
        else: k = "%s.%s_proj" % ("encoder_attn" if len(k) == 2 else "self_attn", k[-1])
        return "model.%s.layers.%s.%s.%s" % (side, l[1:], k, kind)
    def vec(s, shape):
        t = index[named(s)]; used.add(named(s)); a, b = t["data_offsets"]; assert t["dtype"] == "F32", t
        w = np.frombuffer(raw[8 + n + a:8 + n + b], "<f4").reshape(t["shape"])
        if s in CONVS: w = w.transpose(0, 2, 1)   # outputs, inputs, width: to outputs, width, inputs
        assert w.shape == shape, (s, w.shape, shape); h = w.astype("<f2"); assert np.isfinite(h).all(), s
        return h.tobytes()
    size = write(out, c, tokens, vec); spare = set(index) - used - {"__metadata__", "proj_out.weight"}; assert not spare, spare
    print("%s: %d bytes, %s" % (out, size, {k: v for k, v in c.items()}))

if __name__ == "__main__": convert(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else "Moonshine tiny")

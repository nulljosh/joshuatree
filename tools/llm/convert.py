#!/usr/bin/env python3
"""Turns a chat model from Hugging Face into JT/SAMANTHA.LLM (tools/llm/jtlm.py). Qwen2.5's shape: Qwen2ForCausalLM.

The folder needs config.json, tokenizer.json and model.safetensors. One weight is in memory at a time, but a 0.5B model is a
1 GB file: run it on GitHub (.github/workflows/model.yml), not on the family iMac.
Usage: tools/llm/convert.py FOLDER OUT.LLM [NAME]      needs numpy
"""
import json, math, mmap, os, struct, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import jtlm

folder, out = sys.argv[1:3]
cfg, tok = (json.load(open(os.path.join(folder, n), encoding="utf-8")) for n in ("config.json", "tokenizer.json"))
assert cfg["architectures"] == ["Qwen2ForCausalLM"], cfg["architectures"]

# ---- the tokens: vocab.json writes each byte as a printable letter; back to bytes
keep = [*range(33, 127), *range(161, 173), *range(174, 256)]; byte = {chr(b): b for b in keep}
byte.update({chr(256 + i): b for i, b in enumerate(b for b in range(256) if b not in keep)})
vocab = tok["model"]["vocab"]; tokens = [None] * len(vocab)
for s, i in vocab.items(): tokens[i] = bytes(byte[ch] for ch in s)
assert None not in tokens and len(set(tokens)) == len(tokens)
# llm.c joins the pair whose joined token has the lowest number. That is the same as the merge list only when the list is in that order
last = 255
for m in tok["model"]["merges"]:
    p, r = m.split(" ") if isinstance(m, str) else m
    assert vocab[p + r] > last, (p, r); last = vocab[p + r]
signs = {t["content"]: t["id"] for t in tok["added_tokens"]}
tokens += [b""] * (max(signs.values()) + 1 - len(tokens))

# ---- the weights
f = open(os.path.join(folder, "model.safetensors"), "rb"); raw = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
hlen = struct.unpack("<Q", raw[:8])[0]; index = json.loads(raw[8:8 + hlen])
def weight(name):
    t = index[name]; a, b = t["data_offsets"]; v = raw[8 + hlen + a:8 + hlen + b]
    if t["dtype"] == "BF16": v = (np.frombuffer(v, "<u2").astype("<u4") << 16).view("<f4")
    elif t["dtype"] == "F16": v = np.frombuffer(v, "<f2").astype("<f4")
    else: assert t["dtype"] == "F32"; v = np.frombuffer(v, "<f4")
    return v.reshape(t["shape"])
long = {"embed": "model.embed_tokens.weight", "norm": "model.norm.weight", "head": "lm_head.weight", "input_norm": "input_layernorm.weight",
        "post_norm": "post_attention_layernorm.weight", "gate": "mlp.gate_proj.weight", "up": "mlp.up_proj.weight", "down": "mlp.down_proj.weight"}
def named(n):
    if n in long: return long[n]
    l, k = n.split(".", 1); k, bias = k.replace(".bias", ""), k.endswith(".bias")
    return "model.layers.%s.%s" % (l, long.get(k) or "self_attn.%s_proj.%s" % (k, "bias" if bias else "weight"))
def mat(name, rows, n):
    w = weight(named(name)); assert w.shape == (rows, n), (name, w.shape)
    g = w.reshape(rows, n // 64, 64); m = np.abs(g).max(axis=2, keepdims=True); inv = np.where(m > 0, 127 / np.where(m > 0, m, 1), 0)
    q = np.trunc(g * inv + np.where(g >= 0, .5, -.5)).astype(np.int8).reshape(rows, n)
    print("%-14s %7d x %d" % (name, rows, n), flush=True)
    return np.concatenate([q.view(np.uint8), (m[:, :, 0] / 127).astype("<f4").reshape(rows, n // 64).copy().view(np.uint8).reshape(rows, n // 16)], axis=1).tobytes()
def vec(name, n): w = weight(named(name)); assert w.shape == (n,); return w.astype("<f4").tobytes()
def add(b):
    v = np.frombuffer(b, "<u8")   # numpy's 64-bit sums wrap round, as the kernel's do
    with np.errstate(over="ignore"): return int(np.add.reduce(v, dtype=np.uint64)) if len(v) else 0
jtlm.add = add

d, heads = cfg["hidden_size"], cfg["num_attention_heads"]; tied = cfg.get("tie_word_embeddings", False)
c = dict(dim=d, hidden=cfg["intermediate_size"], layers=cfg["num_hidden_layers"], heads=heads, kv=cfg["num_key_value_heads"], hd=d // heads,
         vocab=cfg["vocab_size"], seq=1024, flags=jtlm.BIAS | (0 if tied else jtlm.OWN_HEAD), ln_theta=math.log(cfg["rope_theta"]), eps=cfg["rms_norm_eps"],
         end=signs["<|im_end|>"], start=signs["<|im_start|>"], text_end=signs["<|endoftext|>"], name=sys.argv[3] if len(sys.argv) > 3 else os.path.basename(folder.rstrip("/")))
print("%s: %d bytes" % (out, jtlm.write(out, c, tokens, mat, vec)))

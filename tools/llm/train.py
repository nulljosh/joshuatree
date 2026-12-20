#!/usr/bin/env python3
"""Teaches the open model under Samantha to be Samantha (30.3.0): small corrections (LoRA) to its big tables, learnt from
tools/llm/lessons.py, then added in, so the result is one plain model folder that convert.py turns into the Pi's file.
On the plain questions (lessons.KEEP) she is held to what the model said before, word for word and how sure it was of each.

On GitHub's computer (.github/workflows/samantha.yml), with no GPU. Never on the family iMac: the model is 2 GB in memory.
Usage: tools/llm/train.py FOLDER OUTFOLDER      needs torch, transformers and safetensors"""
import os, random, re, resource, shutil, sys, time
import torch
from safetensors.torch import save_file
from transformers import AutoModelForCausalLM, AutoTokenizer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lessons

RANK, SCALE, RATE, ROUNDS, BATCH = 8, 2.0, 1e-4, 3, 8
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
SYSTEM = re.search(r'SYSTEM\[\] = "(.*)";', open(root + "/arch/arm64/llm_card.c").read()).group(1)   # the words the Pi sends
src, out = sys.argv[1:3]
torch.manual_seed(30); tok = AutoTokenizer.from_pretrained(src); model = AutoModelForCausalLM.from_pretrained(src, torch_dtype=torch.float32)
for p in model.parameters(): p.requires_grad_(False)

class Taught(torch.nn.Module):
    on = True   # off: the model as it was
    def __init__(self, base):
        super().__init__(); self.base = base
        self.a = torch.nn.Parameter(torch.randn(RANK, base.in_features) / RANK); self.b = torch.nn.Parameter(torch.zeros(base.out_features, RANK))
    def forward(self, x): return self.base(x) + (x @ self.a.T) @ self.b.T * SCALE if Taught.on else self.base(x)

taught = []
for layer in model.model.layers:
    for part, names in ((layer.self_attn, ("q_proj", "k_proj", "v_proj", "o_proj")), (layer.mlp, ("gate_proj", "up_proj", "down_proj"))):
        for n in names: t = Taught(getattr(part, n)); setattr(part, n, t); taught.append((part, n, t))
learn = [p for _, _, t in taught for p in (t.a, t.b)]
print("%d numbers to learn, beside %d that stay" % (sum(p.numel() for p in learn), sum(p.numel() for p in model.parameters()) - sum(p.numel() for p in learn)), flush=True)

def used(): return "%d MB at most, %d s" % (resource.getrusage(resource.RUSAGE_SELF).ru_maxrss // 1024, time.time() - began)
def asked(q): return tok("<|im_start|>system\n%s<|im_end|>\n<|im_start|>user\n%s<|im_end|>\n<|im_start|>assistant\n" % (SYSTEM, q)).input_ids
def row(q, say): ask = asked(q); return ask + say, [-100] * len(ask) + say   # only her answer and its end are marked, never the question
pad, end, began = tok.convert_tokens_to_ids("<|endoftext|>"), tok.convert_tokens_to_ids("<|im_end|>"), time.time()
def padded(b):
    n = max(len(x) for x, _ in b); f = lambda rows, v: torch.tensor([x + [v] * (n - len(x)) for x in rows])
    return f([x for x, _ in b], pad), f([[1] * len(x) for x, _ in b], 0), f([y for _, y in b], -100)

# what the model says to the plain questions before any lesson, a token at a time, the likeliest each time, as the Pi does
Taught.on, keep = False, []; model.eval()
for i in range(0, len(lessons.KEEP), 8):
    qs = lessons.KEEP[i:i + 8]; ids = [asked(q) for q in qs]; n = max(map(len, ids))
    x = torch.tensor([[pad] * (n - len(a)) + a for a in ids]); m = torch.tensor([[0] * (n - len(a)) + [1] * len(a) for a in ids])
    with torch.no_grad(): y = model.generate(input_ids=x, attention_mask=m, max_new_tokens=48, do_sample=False, repetition_penalty=1.0, temperature=None, top_p=None, top_k=None, pad_token_id=pad, eos_token_id=end)
    for q, a in zip(qs, y[:, n:].tolist()):
        a = a[:a.index(end) + 1] if end in a else [t for t in a if t != pad]; said = tok.decode(a)
        if not re.search("Anthropic|OpenAI|Alibaba|Qwen|language model", said): keep.append(row(q, a))
        if len(keep) % 20 == 1: print("%s; " % used() +"as it was: %s? %s" % (q, said.replace("\n", " ")), flush=True)
print("%d answers of its own to keep, %d s" % (len(keep), time.time() - began), flush=True)

data = [row(q, tok(a + "<|im_end|>").input_ids) for q, a in lessons.rows()]
r, step = random.Random(30), 0; model.train(); Taught.on = True
def batches():   # lessons and answers to keep, turn about as it falls
    r.shuffle(data); r.shuffle(keep); b = [(k, d[i:i + BATCH]) for k, d in ((0, data), (1, keep)) for i in range(0, len(d), BATCH)]; r.shuffle(b); return b
steps = ROUNDS * len(batches())
opt = torch.optim.AdamW(learn, lr=RATE, weight_decay=.01); sched = torch.optim.lr_scheduler.LambdaLR(opt, lambda s: min(1, (s + 1) / 20) * max(.05, 1 - s / steps))
for k in range(ROUNDS):
    seen = [[], []]
    for kept, b in batches():
        x, m, y = padded(b); at = y[:, 1:] != -100
        if kept:
            Taught.on = False
            with torch.no_grad(): was = model(input_ids=x, attention_mask=m).logits[:, :-1][at].log_softmax(-1)
            Taught.on = True; now = model(input_ids=x, attention_mask=m).logits[:, :-1][at].log_softmax(-1); loss = (was.exp() * (was - now)).sum(-1).mean()
        else: loss = torch.nn.functional.cross_entropy(model(input_ids=x, attention_mask=m).logits[:, :-1][at], y[:, 1:][at])
        loss.backward(); torch.nn.utils.clip_grad_norm_(learn, 1.0); opt.step(); sched.step(); opt.zero_grad(); step += 1; seen[kept].append(loss.item())
        if step % 20 == 0: print("step %d of %d, %s" % (step, steps, used()), flush=True)
    print("round %d: lessons %.3f, drift from what it knew %.3f" % (k + 1, *(sum(v) / len(v) for v in seen)), flush=True)
with torch.no_grad():
    for part, n, t in taught: t.base.weight += SCALE * (t.b @ t.a); setattr(part, n, t.base)
os.makedirs(out, exist_ok=True)
save_file({k: v.to(torch.bfloat16).contiguous().clone() for k, v in model.state_dict().items() if k != "lm_head.weight"}, out + "/model.safetensors")
for f in ("config.json", "tokenizer.json"): shutil.copy(os.path.join(src, f), out)

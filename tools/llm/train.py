#!/usr/bin/env python3
"""Teaches the open model under Samantha to be Samantha (30.3.0): small corrections (LoRA) to its big tables, learnt from
tools/llm/lessons.py, then added in, so the result is one plain model folder that convert.py turns into the Pi's file.

On GitHub's computer (.github/workflows/samantha.yml), with no GPU. Never on the family iMac: the model is 2 GB in memory.
Usage: tools/llm/train.py FOLDER OUTFOLDER      needs torch, transformers and safetensors"""
import os, random, re, shutil, sys, time
import torch
from safetensors.torch import save_file
from transformers import AutoModelForCausalLM, AutoTokenizer
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lessons

RANK, SCALE, RATE, ROUNDS, BATCH = 8, 2.0, 2e-4, 3, 8
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../..")
SYSTEM = re.search(r'SYSTEM\[\] = "(.*)";', open(root + "/arch/arm64/llm_card.c").read()).group(1)   # the words the Pi sends
src, out = sys.argv[1:3]
torch.manual_seed(30); tok = AutoTokenizer.from_pretrained(src); model = AutoModelForCausalLM.from_pretrained(src, torch_dtype=torch.float32)
for p in model.parameters(): p.requires_grad_(False)

class Taught(torch.nn.Module):
    def __init__(self, base):
        super().__init__(); self.base = base
        self.a = torch.nn.Parameter(torch.randn(RANK, base.in_features) / RANK); self.b = torch.nn.Parameter(torch.zeros(base.out_features, RANK))
    def forward(self, x): return self.base(x) + (x @ self.a.T) @ self.b.T * SCALE

taught = []
for layer in model.model.layers:
    for part, names in ((layer.self_attn, ("q_proj", "k_proj", "v_proj", "o_proj")), (layer.mlp, ("gate_proj", "up_proj", "down_proj"))):
        for n in names: t = Taught(getattr(part, n)); setattr(part, n, t); taught.append((part, n, t))
learn = [p for _, _, t in taught for p in (t.a, t.b)]
print("%d numbers to learn, beside %d that stay" % (sum(p.numel() for p in learn), sum(p.numel() for p in model.parameters()) - sum(p.numel() for p in learn)), flush=True)

def row(q, a):   # only her answer and its end are marked, never the question
    ask = tok("<|im_start|>system\n%s<|im_end|>\n<|im_start|>user\n%s<|im_end|>\n<|im_start|>assistant\n" % (SYSTEM, q)).input_ids; say = tok(a + "<|im_end|>").input_ids
    return ask + say, [-100] * len(ask) + say
data = [row(q, a) for q, a in lessons.rows()]; steps = ROUNDS * ((len(data) + BATCH - 1) // BATCH)
opt = torch.optim.AdamW(learn, lr=RATE, weight_decay=.01); sched = torch.optim.lr_scheduler.LambdaLR(opt, lambda s: min(1, (s + 1) / 20) * max(.05, 1 - s / steps))
r, step, began, pad = random.Random(30), 0, time.time(), tok.convert_tokens_to_ids("<|endoftext|>"); model.train()
for k in range(ROUNDS):
    r.shuffle(data); seen = 0.0
    for i in range(0, len(data), BATCH):
        b = data[i:i + BATCH]; n = max(len(x) for x, _ in b)
        x = torch.tensor([x + [pad] * (n - len(x)) for x, _ in b]); y = torch.tensor([y + [-100] * (n - len(y)) for _, y in b]); m = torch.tensor([[1] * len(x) + [0] * (n - len(x)) for x, _ in b])
        loss = model(input_ids=x, attention_mask=m, labels=y).loss; loss.backward(); torch.nn.utils.clip_grad_norm_(learn, 1.0); opt.step(); sched.step(); opt.zero_grad(); step += 1; seen += loss.item()
        if step % 10 == 0: print("step %d of %d, loss %.3f, %d s" % (step, steps, loss.item(), time.time() - began), flush=True)
    print("round %d: mean loss %.3f" % (k + 1, seen / ((len(data) + BATCH - 1) // BATCH)), flush=True)
with torch.no_grad():
    for part, n, t in taught: t.base.weight += SCALE * (t.b @ t.a); setattr(part, n, t.base)
os.makedirs(out, exist_ok=True)
save_file({k: v.to(torch.bfloat16).contiguous().clone() for k, v in model.state_dict().items() if k != "lm_head.weight"}, out + "/model.safetensors")
for f in ("config.json", "tokenizer.json"): shutil.copy(os.path.join(src, f), out)

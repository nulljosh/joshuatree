#!/usr/bin/env python3
"""The Pi's speech to text (arch/arm64/stt.c, on this computer through tools/llm-host/run.sh) against the model's own code
(transformers), on real recordings: the same tokens, one for one, and the words people said.
Usage: tools/llm/hearing-check.py RUN HEARING.STT MODEL_FOLDER SOUND.wav=WORDS...      16 kHz, 16-bit, one channel, 12 s at most
"""
import re, struct, subprocess, sys
import torch
from transformers import MoonshineForConditionalGeneration
run, model, folder = sys.argv[1:4]; sounds = [a.split("=", 1) for a in sys.argv[4:]]; bad = 0
r = subprocess.run([run, model, *[s for s, _ in sounds]], capture_output=True, text=True); print(r.stderr, end="")
if r.returncode: sys.exit("FAIL: it did not run")
lines = r.stdout.split("\n"); net = MoonshineForConditionalGeneration.from_pretrained(folder, torch_dtype=torch.float32, attn_implementation="eager").eval()
plain = lambda s: re.sub(r"[^a-z0-9 ]", "", s.lower().replace("-", " ")).split()
for i, (path, words) in enumerate(sounds):
    raw = open(path, "rb").read()[44:][:2 * 16000 * 12]; pcm = torch.tensor(struct.unpack("<%dh" % (len(raw) // 2), raw), dtype=torch.float32)[None] / 32768
    with torch.no_grad(): want = net.generate(input_values=pcm, max_new_tokens=min(193, int(pcm.shape[1] / 16000 * 6.5) + 4), do_sample=False, num_beams=1)[0].tolist()
    want = [t for t in want if t not in (1, 2)]; got = [int(t) for t in lines[2 * i + 1].split()]; text = lines[2 * i]
    a, b = plain(words), plain(text); d = list(range(len(b) + 1))   # how many words would have to change
    for x in range(1, len(a) + 1):
        p, d[0] = d[0], x
        for y in range(1, len(b) + 1): p, d[y] = d[y], min(d[y] + 1, d[y - 1] + 1, p + (a[x - 1] != b[y - 1]))
    ok = got == want and d[-1] <= len(a) / 8; bad += not ok
    print("%s %s: %s\n     %d tokens, %s the original's; %d of %d words wrong" % ("ok  " if ok else "FAIL", path, text, len(got), "the same as" if got == want else "NOT", d[-1], len(a)))
    if got != want: print("     the original: ", want, "\n     the Pi's code:", got)
print("FAIL" if bad else "PASS: it hears what the original hears"); sys.exit(bool(bad))

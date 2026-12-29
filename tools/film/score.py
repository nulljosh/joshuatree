#!/usr/bin/env python3
"""The film's sound, all made here from sines and noise: no samples, no library, nothing to license.

A 120 beat in D. It reads build.py's TIMELINE, so each cut's sound is placed by the cut itself: move a shot and its hit moves
with it. The opening is nearly bare (a held low note under the key, the blips and the words), "No internet." is one deep hit and
space, the claims tick up a riser into a moment of nothing, the desktop comes in on kick, clap, hats, bass and mallets, and it
rings out on D major. put() refuses any sound that does not start and end at silence, so nothing pops.

Usage: tools/film/score.py [out.m4a]   (default tools/film/music.m4a; needs numpy and ffmpeg)"""
import importlib.util, os, subprocess, sys, tempfile, wave
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("build", os.path.join(HERE, "build.py"))
film = importlib.util.module_from_spec(spec); spec.loader.exec_module(film)

RATE, BEAT, TAU = 48000, 60 / film.BPM, 2 * np.pi
NAMES = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "A#": 10, "B": 11}
hz = lambda s: 440 * 2 ** ((12 * (int(s[-1]) + 1) + NAMES[s[:-1]] - 69) / 12)
rng = np.random.default_rng(40)
n = int(film.STARTS[-1] * BEAT * RATE)
bus = {k: np.zeros((n, 2)) for k in ("drum", "bass", "pluck", "pad", "fx", "ui")}
secs = lambda s: np.arange(int(s * RATE)) / RATE


def put(where, beat, s, vol=1.0, pan=0.0):
    """Lay a sound in. Nothing goes in that starts or stops with a step: that is the pop."""
    if s.ndim == 1: s = np.stack([s * np.cos((pan + 1) * np.pi / 4), s * np.sin((pan + 1) * np.pi / 4)], 1) * 1.414
    top = np.abs(s).max(); assert np.abs(s[0]).max() < .03 * top and np.abs(s[-1]).max() < .01 * top, (where, beat, "starts or ends with a step")
    i = int(round(beat * BEAT * RATE))
    if i >= n: return
    if i < 0: s, i = s[-i:], 0
    s = s[:n - i]; bus[where][i:i + len(s)] += s * vol


def shape(m, rise, fall):
    e = np.ones(m); a, b = max(2, int(rise * RATE)), max(2, int(fall * RATE)); a, b = min(a, m), min(b, m)
    e[:a] = .5 - .5 * np.cos(np.linspace(0, np.pi, a)); e[-b:] *= .5 + .5 * np.cos(np.linspace(0, np.pi, b)); return e


def filt(x, lo=None, hi=None, k=3):
    F = np.fft.rfft(x, axis=0); q = np.fft.rfftfreq(len(x), 1 / RATE); g = np.ones_like(q)
    if hi: g *= 1 / np.sqrt(1 + (q / hi) ** (2 * k))
    if lo: g *= (q / lo) ** k / np.sqrt(1 + (q / lo) ** (2 * k))
    return np.fft.irfft(F * (g if x.ndim == 1 else g[:, None]), len(x), axis=0)


noise = lambda s: rng.standard_normal(int(s * RATE))


def sweep(s, f0, f1, width=.6):
    """Noise through a band that moves from f0 to f1: cut in short overlapping pieces, each filtered where the band is then."""
    m = int(s * RATE); x = noise(s); o = np.zeros(m); size = 2048; hop = size // 4; win = np.hanning(size)
    q = np.fft.rfftfreq(size, 1 / RATE) + 1
    for a in range(-size + hop, m, hop):
        p = min(1, max(0, (a + size / 2) / m)); f = f0 * (f1 / f0) ** p
        seg = np.zeros(size); lo, hi = max(0, a), min(m, a + size); seg[lo - a:hi - a] = x[lo:hi]
        y = np.fft.irfft(np.fft.rfft(seg * win) * np.exp(-(np.log(q / f) / width) ** 2))
        o[lo:hi] += y[lo - a:hi - a]
    return o / (np.abs(o).max() + 1e-9)


# ---- the sounds of the cut ---------------------------------------------------------------------------------------------
def keydown(b, _):
    t = secs(.09); put("ui", b, (filt(noise(.09), 1500, 7000) * np.exp(-t * 180) * .5 + np.sin(TAU * 170 * t) * np.exp(-t * 60)) * shape(len(t), .001, .02), .55)


def keyup(b, _):
    t = secs(.06); put("ui", b, (filt(noise(.06), 2500, 9000) * np.exp(-t * 220) * .5 + np.sin(TAU * 260 * t) * np.exp(-t * 90)) * shape(len(t), .001, .015), .36)


def listen(b, _):
    for k, f in enumerate(("A5", "D6")):
        t = secs(.11); put("ui", b + k * .14, np.sin(TAU * hz(f) * t) * shape(len(t), .006, .07), .13)


def type_(b, _):
    t = secs(.018); put("ui", b, filt(noise(.018), 3000, 11000) * np.exp(-t * 330) * shape(len(t), .001, .004), rng.uniform(.10, .16), rng.uniform(-.6, -.2))


def mallet(where, b, note, vol, pan=0.0, ring=5.5):
    f, t = hz(note), secs(1.1)
    s = np.sin(TAU * f * t) * np.exp(-t * ring) + .3 * np.sin(TAU * 3.93 * f * t) * np.exp(-t * 18) + .1 * np.sin(TAU * 9.2 * f * t) * np.exp(-t * 45) + .2 * np.sin(TAU * 2 * f * t) * np.exp(-t * 8)
    put(where, b, s * shape(len(t), .002, .3), vol, pan)


def sub(b, vol, top=90, bottom=36, long=1.2, fall=3.2):
    t = secs(long); phase = TAU * (bottom * t + (top - bottom) / 18 * (1 - np.exp(-18 * t)))
    put("fx", b, np.sin(phase) * np.exp(-t * fall) * shape(len(t), .003, .15), vol)


def crash(b, vol, long, hi=9000):
    t = secs(long); s = np.stack([filt(noise(long), 220, hi), filt(noise(long), 220, hi)], 1)
    put("fx", b, s * (np.exp(-t * 4.2 / long) * shape(len(t), .002, long * .3))[:, None], vol)


def hit(b, note):   # an app lands: a thump, a tap of air and one rising note of the chord
    sub(b, .5, 120, 46, .5, 9); crash(b, .06, .35)
    mallet("pluck", b, ("D5", "F#5", "A5", "B5", "D6")[int(note)], .34, .25)


def slam(b, k):
    sub(b, .72, 110, 40, .9, 4.5); crash(b, .13, .7, 7000)
    t = secs(.18); put("fx", b, filt(noise(.18), 900, 5000) * np.exp(-t * 28) * shape(len(t), .001, .04), .42)
    for name in (("D3", "A3"), ("F3", "C4"), ("G3", "D4"))[int(k)]: mallet("pluck", b, name, .24, 0, 3)


def boom(b, _):
    sub(b, 1.0, 70, 31, 2.6, 1.5); crash(b, .2, 2.4, 4200)
    for name, p in (("D2", 0), ("A2", -.3), ("E4", .4)): mallet("pluck", b, name, .2, p, 1.6)


def drop(b, k):
    sub(b, .9, 130, 38, 1.4, 3); crash(b, .22, 1.6)
    for name in ("D4", "A4", "D5", "F#5"): mallet("pluck", b, name, .2, rng.uniform(-.5, .5), 3)


def whoosh(b, long):   # the air before the cut, loudest as it arrives (a cue before its beat ends on it)
    s = sweep(max(.12, long * BEAT), 500, 6500); e = np.linspace(0, 1, len(s)) ** 2
    put("fx", b, s * e * shape(len(s), .01, .025), .2 if long < 1 else .26, rng.uniform(-.4, .4))


def riser(b, beats):
    long = beats * BEAT; t = secs(long); e = (t / long) ** 2.2
    air = sweep(long, 300, 9000, .7); f = 160 * (1100 / 160) ** (t / long)
    tone = np.sin(TAU * np.cumsum(f) / RATE) * (.6 + .4 * np.sin(TAU * np.cumsum(4 + 20 * (t / long) ** 2) / RATE))
    put("fx", b, (air * .7 + tone * .16) * e * shape(len(t), .02, .012), .34)


def tick(b, k):
    f = 520 * 2 ** (int(k) % 24 / 14); t = secs(.05)
    put("ui", b, (np.sin(TAU * f * t) * np.exp(-t * 90) + filt(noise(.05), 3000, 9000) * np.exp(-t * 260) * .5) * shape(len(t), .001, .012), .3, (-1) ** int(k) * .35)


def count(b, k):
    t = secs(.03); put("ui", b, np.sin(TAU * (900 + 90 * int(k)) * t) * np.exp(-t * 130) * shape(len(t), .001, .008), .14, rng.uniform(-.3, .3))


def click(b, _):
    for k, v in ((0, .6), (.16, .35)):
        t = secs(.025); put("ui", b + k, (filt(noise(.025), 2000, 9000) * np.exp(-t * 300) + np.sin(TAU * 900 * t) * np.exp(-t * 200)) * shape(len(t), .001, .006), v)


def pad(b, notes, vol, beats, rise=.4, fall=.8, cut=1900):
    t = secs(beats * BEAT + .4); o = np.zeros((len(t), 2))
    for i, name in enumerate(notes):
        for c in (0, 1):
            for det in (.997, 1.0026): o[:, c] += sum(np.sin(TAU * h * hz(name) * det * t + i + 2 * c + h) / h ** 1.7 for h in range(1, 8))
    put("pad", b, filt(o, hi=cut) * shape(len(t), rise, fall)[:, None], vol / len(notes))


def soft(b, k):   # under her, and under the last card: a held chord and three slow notes
    pad(b, (["D3", "A3", "F#4", "E5"], ["D3", "A3", "D4", "F#4", "A4"])[int(k)], .34, 4 if not k else 6, .1, 1.2)
    for i, name in enumerate((("A4", "E5", "F#5"), ("D5", "F#5", "A5", "D6"))[int(k)]): mallet("pluck", b + i * (.75 if not k else .5), name, .22, .4 * (-1) ** i, 2.6)


def finale(b, _):
    sub(b, .95, 100, 36.7, 2.2, 1.8); crash(b, .2, 2.0)
    pad(b, ["D2", "A2", "F#4", "A4", "D5", "E5"], .55, 4.6, .02, 1.6, 3200)
    for i, name in enumerate(("D4", "A4", "D5", "F#5", "A5", "D6", "E6", "F#6")): mallet("pluck", b + i * .09, name, .24 - .012 * i, .6 * (-1) ** i, 2.2)


def kick(b, vol):
    t = secs(.36); put("drum", b, (np.sin(TAU * (48 * t + 100 / 34 * (1 - np.exp(-34 * t)))) * np.exp(-t * 10) + filt(noise(.36), 1500, 5000) * np.exp(-t * 300) * .18) * shape(len(t), .001, .1), vol)


def clap(b, vol):
    t = secs(.24); e = sum(np.where(t > a, np.exp(-(t - a) * d) * (1 - np.exp(-(t - a) * 2500)), 0) * g for a, d, g in ((0, 190, .7), (.011, 190, .6), (.024, 24, 1)))
    put("drum", b, filt(noise(.24), 900, 6500) * e * shape(len(t), .001, .05), vol)


def hat(b, vol, pan):
    t = secs(.06); put("drum", b, filt(noise(.06), 7000, 14000) * np.exp(-t * 85) * shape(len(t), .001, .01), vol, pan)


def bass(b, note, vol, beats):
    f, t = hz(note), secs(beats * BEAT)
    s = np.tanh((np.sin(TAU * f * t) + .35 * np.sin(TAU * 2 * f * t) + .12 * np.sin(TAU * 3 * f * t)) * 1.4)
    put("bass", b, s * np.exp(-t * 2.2) * shape(len(t), .006, .04), vol)


# ---- the cues, then the music under them ---------------------------------------------------------------------------------
SOUNDS = dict(keydown=keydown, keyup=keyup, listen=listen, type=type_, hit=hit, slam=slam, boom=boom, drop=drop, whoosh=whoosh,
              riser=riser, tick=tick, count=count, click=click, soft=soft, finale=finale)
for start, (beats, shot, cues) in zip(film.STARTS, film.TIMELINE):
    for off, name, k in cues: SOUNDS[name](start + off, k)

pad(0, ["D2", "A2"], .08, 15.6, 1.5, .5, 600)                                      # the room, under the opening
for b in range(3, 15): sub(b, .045 + .005 * b, 80, 46, .22, 14)                     # and a pulse that starts when the first app does
pad(16, ["D3", "A3", "E4"], .12, 3.8, 1.2, .8)
for b in np.arange(24, 27.5, .5): hat(b, .05 + .02 * (b - 24), .3)

CHORDS = ((("D4", "F#4", "A4", "E5"), "D2"), (("A#3", "D4", "F4", "A4"), "A#1"), (("C4", "E4", "G4", "D5"), "C2"), (("D4", "A4", "D5", "F#5"), "D2"))
drop_at, soft_at = 28, 46
for k, b0 in enumerate(range(drop_at, soft_at, 4)):
    notes, root = CHORDS[k % 4]; beats = min(4, soft_at - b0)
    pad(b0, notes, .24, beats, .05, .2, 2600)
    for b in range(b0, b0 + beats):
        kick(b, .86)
        if (b - drop_at) % 2: clap(b, .34)
        for h in range(4): hat(b + h / 4, .11 if h == 2 else .045, .35 * (-1) ** h)
        bass(b, root, .34, .45); bass(b + .5, root[:-1] + str(int(root[-1]) + 1), .2, .4)
        for i in range(4): mallet("pluck", b + i / 4, notes[(b * 4 + i) % 4], .085 * (1.5 if not i else 1), .5 * np.sin(b * 4 + i), 9)
for b in (46, 48, 50): kick(b, .42)
for b in np.arange(46, 51.5, .5): hat(b, .025, .3)

# a breath of nothing before the two biggest arrivals
def hush(a, b):
    i, j = int(a * BEAT * RATE), int(b * BEAT * RATE); ramp = int(.012 * RATE)
    for k in bus:
        bus[k][i:i + ramp] *= np.linspace(1, 0, ramp)[:, None]; bus[k][i + ramp:j - ramp] = 0; bus[k][j - ramp:j] *= np.linspace(0, 1, ramp)[:, None]


duck = np.ones(n)                                                                   # the chords and notes lean back for the kick
for b in range(drop_at, soft_at):
    i = int(b * BEAT * RATE); m = int(.3 * RATE); q = np.arange(m) / m; duck[i:i + m] = 1 - .55 * np.sin(np.pi * q ** .5) ** 2
bus["pad"] *= duck[:, None]; bus["pluck"] *= (.5 + .5 * duck)[:, None]
echo = bus["pluck"].copy()
for k, g in ((1, .28), (2, .12)):
    d = int(k * .75 * BEAT * RATE); echo[d:] += g * filt(bus["pluck"], hi=2600)[:-d, ::(-1) ** k]
bus["pluck"] = echo
hush(15.75, 16); hush(27.75, 28)

dry = bus["drum"] * .66 + bus["bass"] * .6 + bus["pluck"] * .95 + bus["pad"] * .6 + bus["fx"] * .8 + bus["ui"] * .9
send = bus["pluck"] * .6 + bus["pad"] * .35 + filt(bus["fx"], 250) * .5 + filt(bus["drum"], 600) * .2 + bus["ui"] * .25
q = secs(2.6); size = 1 << (n + len(q)).bit_length(); room = np.zeros((n, 2))
for c in (0, 1):
    ir = filt(noise(2.6), hi=5200) * np.exp(-q * 2.6) * np.clip(q / .015, 0, 1); ir /= np.sqrt((ir ** 2).sum())
    room[:, c] = np.fft.irfft(np.fft.rfft(send[:, c], size) * np.fft.rfft(ir, size), size)[:n]
hushed = np.ones(n)                                                                 # the room is quiet in the breaths too
for a, b in ((15.75, 16), (27.75, 28)):
    i, j = int(a * BEAT * RATE), int(b * BEAT * RATE); r = int(.03 * RATE)
    hushed[i:i + r] = np.linspace(1, .08, r); hushed[i + r:j] = .08
s = dry + .26 * room * hushed[:, None]
s = filt(s, 28, k=2)
tail = int(1.6 * RATE); s[-tail:] *= (.5 + .5 * np.cos(np.linspace(0, np.pi, tail)))[:, None]
head = int(.004 * RATE); s[:head] *= np.linspace(0, 1, head)[:, None]
s = np.tanh(s / np.percentile(np.abs(s), 99.9) * .9) * .82

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "music.m4a")
with tempfile.NamedTemporaryFile(suffix=".wav") as w_:
    with wave.open(w_.name, "wb") as w: w.setnchannels(2); w.setsampwidth(2); w.setframerate(RATE); w.writeframes((s * 32767).astype("<i2").tobytes())
    gain = float(subprocess.run(["ffmpeg", "-hide_banner", "-i", w_.name, "-af", "ebur128", "-f", "null", "-"], capture_output=True, text=True).stderr.rsplit("I:", 1)[1].split()[0])
    # one gain for all of it, to -14 (what X and YouTube play at), then a limiter with room under full scale
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", w_.name, "-af", "volume=%.2fdB,alimiter=limit=0.81:level=false:attack=3:release=60" % (-14 - gain), "-ar", str(RATE), "-c:a", "aac", "-b:a", "192k", out], check=True)
print("score: %.1f s, %.1f LUFS before -> %s" % (n / RATE, gain, out))

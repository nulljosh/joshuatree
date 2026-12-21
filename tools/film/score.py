#!/usr/bin/env python3
"""The film's music (30.17.2): our own piece in D, 84 to the minute, four to the bar, 80 beats, cut to build.py's shots. Plucked
mallets come up out of nothing, four soft hits carry the cards, the desktop comes in on kick, snaps, bass and piano, it all but
stops for two bars while Samantha speaks (30.22.4: a low note and a held chord, nothing where a voice sits), stays with the piano
alone for "No internet.", comes back fuller, and rings out on D. Joshua: "refresh the song, make it more Apple
inspired" and "trailer has audio glitches, it pops". The pops were the old piano's samples cut dead at eight seconds, so here
put() refuses any sound that does not start and end at silence.
The piano is the Salamander Grand by Alexander Holm (CC BY 3.0), one mp3 every three keys; all else is made here from sums of sines
and noise.

Usage: tools/film/score.py SAMPLES_DIR out.m4a   (C1.mp3, Ds1.mp3, Fs1.mp3, A1.mp3 ... from tonejs.github.io/audio/salamander)
Needs numpy and ffmpeg. The result is committed as tools/film/music.m4a."""
import os, subprocess, sys, tempfile, wave
import numpy as np

RATE, BPM, BEATS, LEAD = 48000, 84, 80, .12                              # build.py starts its cuts .12 s in, with the first note
BEAT, TAU = 60 / BPM, 2 * np.pi
NAMES = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "A#": 10, "B": 11}
key = lambda s: 12 * (int(s[-1]) + 1) + NAMES[s[:-1]]
hz = lambda s: 440 * 2 ** ((key(s) - 69) / 12)
rng = np.random.default_rng(1984)
n = int((BEATS * BEAT + 1.2) * RATE)
bus = {k: np.zeros((n, 2)) for k in ("piano", "pluck", "pad", "bass", "drum")}
bank = {}


def put(where, beat, s, vol=1.0, pan=0.0):
    """Lay a sound in. Nothing goes in that starts or stops with a step: that is the pop."""
    if s.ndim == 1: s = np.stack([s * np.cos((pan + 1) * np.pi / 4), s * np.sin((pan + 1) * np.pi / 4)], 1) * 1.414
    top = np.abs(s).max(); assert np.abs(s[0]).max() < .02 * top and np.abs(s[-1]).max() < .004 * top, (where, beat, "starts or ends with a step")
    i = int((beat * BEAT + LEAD) * RATE); s = s[:n - i]; bus[where][i:i + len(s)] += s * vol


def shape(m, rise, fall):   # seconds up from nothing and down to it, as half cosines
    e = np.ones(m); a, b = max(2, int(rise * RATE)), max(2, int(fall * RATE))
    e[:a] = .5 - .5 * np.cos(np.linspace(0, np.pi, a)); e[-b:] *= .5 + .5 * np.cos(np.linspace(0, np.pi, b)); return e


def low(x, f, k=2):
    F = np.fft.rfft(x, axis=0); q = np.fft.rfftfreq(len(x), 1 / RATE); q = q if x.ndim == 1 else q[:, None]; return np.fft.irfft(F / (1 + (q / f) ** (2 * k)) ** .5, len(x), axis=0)


def piano(beat, note, vol, hold):
    midi = key(note); near = min(range(24, 96, 3), key=lambda k: abs(k - midi))
    if near not in bank:
        f = os.path.join(sys.argv[1], ["C", "Ds", "Fs", "A"][near % 12 // 3] + str(near // 12 - 1) + ".mp3")
        bank[near] = np.frombuffer(subprocess.run(["ffmpeg", "-v", "error", "-i", f, "-f", "f32le", "-ac", "2", "-ar", str(RATE), "-"], capture_output=True, check=True).stdout, np.float32).reshape(-1, 2)
    s, r = bank[near], 2 ** ((midi - near) / 12); m = min(int((hold * BEAT + .5) * RATE), int((len(s) - 2) / r))
    at = np.arange(m) * r; s = np.stack([np.interp(at, np.arange(len(s)), s[:, c]) for c in (0, 1)], 1)
    put("piano", beat + rng.uniform(-.006, .006), s * shape(m, .002, min(.5, m / RATE / 2))[:, None], vol * rng.uniform(.95, 1.05))


def mallet(beat, note, vol, pan, bright):   # a marimba bar: the note, and its two high partials that go at once
    f, t = hz(note), np.arange(int(1.1 * RATE)) / RATE
    s = np.sin(TAU * f * t) * np.exp(-t * 5.5) + bright * .34 * np.sin(TAU * 3.93 * f * t) * np.exp(-t * 17) + bright * .12 * np.sin(TAU * 9.2 * f * t) * np.exp(-t * 42) + .22 * np.sin(TAU * 2 * f * t) * np.exp(-t * 8)
    put("pluck", beat, s * shape(len(t), .0025, .3), vol, pan)


def bass(beat, note, vol, beats):
    f, t = hz(note), np.arange(int(beats * BEAT * RATE)) / RATE
    s = np.sin(TAU * f * t) + .30 * np.sin(TAU * 2 * f * t) + .10 * np.sin(TAU * 3 * f * t); put("bass", beat, s * np.exp(-t * .9) * shape(len(t), .012, .09), vol)


def pad(beat, notes, vol, beats, rise=.9):
    t = np.arange(int((beats * BEAT + 1.0) * RATE)) / RATE; o = np.zeros((len(t), 2))
    for i, name in enumerate(notes):
        for c in (0, 1):
            for det in (.9975, 1.0022): o[:, c] += sum(np.sin(TAU * h * hz(name) * det * t + i + 2 * c + h) / h ** 1.7 for h in range(1, 8))
    put("pad", beat, low(o, 1900) * shape(len(t), rise, 1.0)[:, None], vol / len(notes))


def kick(beat, vol):
    t = np.arange(int(.42 * RATE)) / RATE; put("drum", beat, np.sin(TAU * (47 * t + 95 / 34 * (1 - np.exp(-34 * t)))) * np.exp(-t * 9) * shape(len(t), .002, .12), vol)


def snap(beat, vol):   # fingers: three small bursts and a short tail
    t = np.arange(int(.22 * RATE)) / RATE; e = sum(np.where(t > a, np.exp(-(t - a) * d) * (1 - np.exp(-(t - a) * 2500)), 0) * g for a, d, g in ((0, 260, .5), (.011, 240, .7), (.021, 38, 1)))
    x = rng.standard_normal(len(t)); x = low(x, 4600) - low(x, 1100); put("drum", beat, x * e * shape(len(t), .001, .08), vol, .12)


def shaker(beat, vol):
    t = np.arange(int(.09 * RATE)) / RATE; x = rng.standard_normal(len(t)); x = x - low(x, 6500); put("drum", beat, x * shape(len(t), .014, .06), vol, -.25)


D, Bm, G, A, Csh = ("D", "D4 F#4 A4 D5"), ("B", "D4 F#4 B4 D5"), ("G", "D4 G4 B4 D5"), ("A", "E4 A4 C#5 E5"), ("C#", "E4 A4 C#5 E5")
bars = [D, Bm, G, A, D, A, D, Bm, G, A, D, A, Bm, G, D, Csh, G, A, D, D]   # one to a bar of four
FULL, VOICE, QUIET = [6, 7, 8, 9, 14, 15, 16], [10, 11], [12, 13]        # the desktop; she speaks; the machine with no network
RUN = [0, 2, 1, 3, 2, 1, 0, 2, 3, 1, 2, 0, 1, 3, 2, 1]                   # sixteenths, by chord note
for b, (root, chord) in enumerate(bars):
    at, notes = 4 * b, chord.split(); up = [c[:-1] + str(int(c[-1]) + 1) for c in notes]
    if b < 4:                                                            # eighths, then sixteenths, opening up under the paintings
        for i in range(16):
            if b >= 2 or i % 2 == 0: mallet(at + i / 4, (notes if i % 4 else up)[RUN[i]], (.10 + .045 * b) * (1.25 if i % 4 == 0 else .8), .5 * np.sin(i * 1.7), .3 + .2 * b)
        pad(at, notes, .10 + .05 * b, 4)
    elif b in (4, 5):                                                    # a hit for each card: No Linux. No libc. All from scratch.
        for k in ((0, 2) if b == 4 else (0,)):
            kick(at + k, .8); snap(at + k + 1, .30); bass(at + k, root + ("2" if root in "DC#" else "1"), .34, 1.8)
            for j, c in enumerate(notes): piano(at + k + .01 * j, c, .42, 1.7)
        if b == 5:
            for i in range(8, 16): mallet(at + i / 4, up[RUN[i]], .10 + .02 * (i - 8), .5 * np.sin(i), .9)
            for i in range(12, 16): snap(at + i / 4, .08 + .05 * (i - 12))
    elif b in FULL:
        big = b >= 14
        for i in range(16): mallet(at + i / 4, (up if i % 4 == 0 or big and i % 2 else notes)[RUN[i]], .17 * (1.35 if i % 4 == 0 else .85), .55 * np.sin(i * 1.7), .9); shaker(at + i / 4, .085 if i % 4 == 2 else .05)
        for k, v in ((0, 1), (1.5, .7), (2.5, .85)): kick(at + k, .9 * v)
        for k in (1, 3): snap(at + k, .55)
        for k, m in ((0, 1.4), (1.5, .9), (2.5, 1.4)): bass(at + k, root + ("2" if root in "DC#" else "1"), .42, m)
        pad(at, notes, .26 if big else .20, 4, .25)
        for j, c in enumerate(notes): piano(at + .008 * j, c, .26, 3.6)
    elif b in VOICE:                                                     # under her voice: the root low on the piano and the chord held, soft
        piano(at, root + "2", .34, 3.8); pad(at, notes, .07, 4)
        if b == VOICE[0]: piano(at + .02, notes[2], .20, 3.6)
    elif b in QUIET:
        for j, c in enumerate(notes[:3]): piano(at + (0 if b == QUIET[0] else .5 * j), c, .42, 3.6)
        piano(at, root + "2" if root != "B" else "B1", .40, 3.8); pad(at, notes, .09 if b == QUIET[0] else .17, 4)
        if b == QUIET[1]:
            for i in range(8, 16): mallet(at + i / 4, up[RUN[i]], .04 + .014 * (i - 8), .5 * np.sin(i), .5)
    elif b == 17:
        kick(at, .8); pad(at, notes, .22, 4, .25); bass(at, "A1", .36, 3.6)
        for i in range(16): mallet(at + i / 4, (up if i % 4 == 0 else notes)[RUN[i]], .15 * (1 - i / 22), .5 * np.sin(i * 1.7), .8)
        for j, c in enumerate(notes): piano(at + .01 * j, c, .28, 3.6)
kick(72, .7); bass(72, "D2", .36, 5); pad(72, ["D4", "F#4", "A4", "E5"], .22, 5, .2)
for j, c in enumerate("D2 A2 F#4 A4 E5 D6".split()): piano(72 + .03 * j, c, .46, 7.2)
for i, c in enumerate("A5 F#5 E5 D5".split()): mallet(74 + i / 2, c, .10 - .018 * i, .4 * (-1) ** i, .4)
HOOK = [(0, "A5", .7), (.75, "F#5", .7), (1.5, "E5", .9), (2.5, "F#5", .7), (3.25, "D5", 1.4), (4.75, "E5", .7), (5.5, "F#5", .9), (6.5, "A5", 1.4), (8, "B5", .7), (8.75, "A5", .7), (9.5, "F#5", .9), (10.5, "D5", .7), (11.25, "E5", 1.6)]
for a, note, hold in HOOK + [(13, "E5", .5), (13.75, "F#5", .7), (14.5, "A5", 1.3)]: piano(24 + a, note, .62, hold + .3)
for a, note, hold in HOOK:                                               # and again, in octaves
    piano(56 + a, note, .60, hold + .3); piano(56 + a, note[:-1] + str(int(note[-1]) + 1), .24, hold + .3)
for a, note, hold in ((50.5, "F#5", 1.2), (51.5, "D5", 2), (54, "B4", 1), (55, "D5", 1), (68, "C#6", 1.4), (69.5, "B5", 1), (70.5, "A5", 1.5)): piano(a, note, .66, hold + .4)

duck = np.ones(n)                                                        # the pad and the plucks lean back for the kick
for b in FULL:
    for k in (0, 1.5, 2.5):
        i = int(((4 * b + k) * BEAT + LEAD) * RATE); m = int(.32 * RATE); q = np.arange(m) / m; duck[i:i + m] = np.minimum(duck[i:i + m], 1 - .42 * np.sin(np.pi * q ** .5) ** 2)
echo = bus["pluck"].copy()
for k, g in ((1, .30), (2, .14)):
    d = int(k * .75 * BEAT * RATE); echo[d:] += g * low(bus["pluck"], 2600)[:-d, ::(-1) ** k]
bus["pluck"], bus["pad"] = echo * (.45 + .55 * duck)[:, None], bus["pad"] * duck[:, None]
dry = low(bus["piano"], 11000) * 1.15 + bus["pluck"] * 1.1 + bus["pad"] * .55 + bus["bass"] * .40 + bus["drum"] * .52
send = bus["piano"] * .55 + bus["pluck"] * .6 + bus["pad"] * .4 + (bus["drum"] - low(bus["drum"], 500)) * .35
q = np.arange(int(2.4 * RATE)) / RATE; room = np.zeros((n, 2)); size = 1 << (n + len(q)).bit_length()
for c in (0, 1):
    ir = low(rng.standard_normal(len(q)), 5200) * np.exp(-q * 2.9) * np.clip(q / .02, 0, 1); ir /= np.sqrt((ir ** 2).sum()); room[:, c] = np.fft.irfft(np.fft.rfft(send[:, c], size) * np.fft.rfft(ir, size), size)[:n]
s = dry + .30 * room; s = s + .9 * (s - low(s, 2200));   # air on top
F = np.fft.rfft(s, axis=0); f = np.fft.rfftfreq(n, 1 / RATE)[:, None]; s = np.fft.irfft(F * (f / 28) ** 2 / (1 + (f / 28) ** 4) ** .5, n, axis=0)
end = int(2.2 * RATE); s[-end:] *= (.5 + .5 * np.cos(np.linspace(0, np.pi, end)))[:, None]; s = np.tanh(s / np.abs(s).max() * 1.35) * .62
with tempfile.NamedTemporaryFile(suffix=".wav") as w_:
    with wave.open(w_.name, "wb") as w: w.setnchannels(2); w.setsampwidth(2); w.setframerate(RATE); w.writeframes((s * 32767).astype("<i2").tobytes())
    gain = float(subprocess.run(["ffmpeg", "-hide_banner", "-i", w_.name, "-af", "ebur128", "-f", "null", "-"], capture_output=True, text=True).stderr.rsplit("I:", 1)[1].split()[0])
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", w_.name, "-af", "volume=%.2fdB,alimiter=limit=0.8:level=disabled" % (-16 - gain), "-ar", str(RATE), "-c:a", "aac", "-b:a", "192k", sys.argv[2]], check=True)   # one gain for all of it: loudnorm turned it up and down as it went
print("score: %.1f s, %.1f LUFS before -> %s" % (n / RATE, gain, sys.argv[2]))

#!/usr/bin/env python3
"""The film's music (16.0.1): Erik Satie's first Gymnopedie (1888, public domain), played here a little quicker than written.
The piano alone, then at the desktop's bar 13 a second hand ripples under it and soft strings come in, then it settles on D.
The notes are the Salamander Grand Piano by Alexander Holm (CC BY 3.0), one mp3 every three keys.

Usage: tools/film/score.py SAMPLES_DIR out.m4a   (C1.mp3, Ds1.mp3, Fs1.mp3, A1.mp3 ... from tonejs.github.io/audio/salamander)
Needs numpy and ffmpeg. The result is committed as tools/film/music.m4a."""
import math, os, subprocess, sys, tempfile, wave
import numpy as np

RATE, BPM, BEATS = 48000, 84, 68
BEAT = 60 / BPM
NAMES = {"C": 0, "C#": 1, "D": 2, "D#": 3, "E": 4, "F": 5, "F#": 6, "G": 7, "G#": 8, "A": 9, "A#": 10, "B": 11}
key = lambda s: 12 * (int(s[-1]) + 1) + NAMES[s[:-1]]
rng = np.random.default_rng(1888)
n = int((BEATS * BEAT + .5) * RATE); t = np.arange(n) / RATE
dry, wet = np.zeros((n, 2)), np.zeros((n, 2))
bank = {}


def sample(midi):
    near = min(range(24, 96, 3), key=lambda k: abs(k - midi))
    if near not in bank:
        f = os.path.join(sys.argv[1], ["C", "Ds", "Fs", "A"][near % 12 // 3] + str(near // 12 - 1) + ".mp3")
        bank[near] = np.frombuffer(subprocess.run(["ffmpeg", "-v", "error", "-i", f, "-f", "f32le", "-ac", "2", "-ar", str(RATE), "-"], capture_output=True, check=True).stdout, np.float32).reshape(-1, 2)
    s, r = bank[near], 2 ** ((midi - near) / 12)
    at = np.arange(0, min(len(s) - 1, 8 * RATE * r), r)
    return np.stack([np.interp(at, np.arange(len(s)), s[:, c]) for c in (0, 1)], 1)


def lowpass(x, hz):
    F = np.fft.rfft(x, axis=0); q = np.fft.rfftfreq(len(x), 1 / RATE)[:, None]; return np.fft.irfft(F / (1 + (q / hz) ** 2), len(x), axis=0)


def play(beat, note, vol, hold):
    """hold in beats: the pedal, then a soft release."""
    s = sample(key(note)).copy(); i = int((beat * BEAT + .12 + rng.uniform(-.008, .012)) * RATE)
    end = int(hold * BEAT * RATE); fade = int(.45 * RATE)
    env = np.ones(len(s)); env[end:] = 0; m = min(fade, len(s) - end)
    if m > 0: env[end:end + m] = np.cos(np.linspace(0, math.pi / 2, m)) ** 2
    s = s * env[:, None] * vol * rng.uniform(.93, 1.05); s = s[:max(0, n - i)]
    dry[i:i + len(s)] += s


G, D = ("G2", "B3 D4 F#4"), ("D2", "A3 C#4 F#4")
bars = [G, D] * 8 + [("F#2", "A3 C#4 F#4"), ("B2", "B3 D4 F#4"), ("E2", "B3 D4 G4"), ("A2", "A3 C#4 G4"), G, D]   # 22 bars; the last four are ours, to bring it home
tune = [(13, "F#5", 1), (14, "A5", 1), (15, "G5", 1), (16, "F#5", 1), (17, "C#5", 1), (18, "B4", 1), (19, "C#5", 1), (20, "D5", 1), (21, "A4", 3), (24, "F#4", 11),
        (37, "F#5", 1), (38, "A5", 1), (39, "G5", 1), (40, "F#5", 1), (41, "C#5", 1), (42, "B4", 1), (43, "C#5", 1), (44, "D5", 1), (45, "A4", 3), (48, "C#5", 3), (51, "F#5", 3),
        (54, "B4", 1), (55, "D5", 1), (56, "G5", 1), (57, "E5", 3), (60, "D5", 3), (63, "F#5", 5), (65, "A5", 3)]
for k, (bass, chord) in enumerate(bars):
    b = 3 * k; full = 12 <= k < 18; last = k == len(bars) - 1
    play(b, bass, .62 if full else .5, 5 if last else 2.9)
    for j, c in enumerate(chord.split()): play(b + 1 + .012 * j, c, .34 if full else .3, 4 if last else 1.95)
    if full:   # the second hand, in eighths
        up = chord.split(); up = [c[:-1] + str(int(c[-1]) + 1) for c in up]
        for j, c in enumerate([up[0], up[1], up[2], up[1], up[2], up[1]]): play(b + j / 2, c, .17 + .012 * (k - 12), 1.2)
for b, note, hold in tune:
    play(b, note, .78 if b < 36 else .9 if b < 54 else .74, hold + .4)
    if 36 <= b < 54: play(b, note[:-1] + str(int(note[-1]) - 1), .4, hold + .4)
# strings: the same chords, very soft, in from bar 9, full at the desktop, gone with the last note
swell = np.interp(t / BEAT, [0, 24, 36, 48, 54, 62, 67.5], [0, 0, .45, 1, 1, .55, 0])
for k, (bass, chord) in enumerate(bars):
    a0, a1 = 3 * k * BEAT, 3 * (k + 1) * BEAT + .5
    i, j = int(max(0, a0 - .3) * RATE), min(n, int(a1 * RATE)); q = t[i:j]
    env = np.minimum(1, np.minimum((q - q[0]) / .7, (q[-1] - q) / .7)) * swell[i:j]
    for m, note in enumerate([bass[:-1] + str(int(bass[-1]) + 1), *chord.split()]):
        hz = 440 * 2 ** ((key(note) - 69) / 12)
        for c, det in ((0, .9985), (1, 1.0015), (0, 1.0004), (1, .9996)):
            ph = 2 * math.pi * hz * det * q + .25 * np.sin(2 * math.pi * (4.6 + .2 * m) * q + m + c)
            wet[i:j, c] += .011 * env * sum(np.sin(h * ph) / h ** 1.9 for h in range(1, 7))
dry = lowpass(dry, 5200)   # felt on the hammers
q = np.arange(int(2.6 * RATE)) / RATE; room = np.zeros((n, 2)); size = 1 << (n + len(q)).bit_length()
for c in (0, 1):
    ir = lowpass(rng.standard_normal((len(q), 1)), 4200)[:, 0] * np.exp(-q * 2.6); ir[:int(.012 * RATE)] = 0; ir /= np.sqrt((ir ** 2).sum())
    room[:, c] = np.fft.irfft(np.fft.rfft(dry[:, c] + wet[:, c], size) * np.fft.rfft(ir, size), size)[:n]
s = dry + wet + .30 * room
s *= np.interp(t, [0, n / RATE - 1.6, n / RATE], [1, 1, 0])[:, None]; s *= .8 / np.abs(s).max()
with tempfile.NamedTemporaryFile(suffix=".wav") as f:
    with wave.open(f.name, "wb") as w: w.setnchannels(2); w.setsampwidth(2); w.setframerate(RATE); w.writeframes((s * 32767).astype("<i2").tobytes())
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", f.name, "-af", "loudnorm=I=-17:TP=-1.5:LRA=11", "-ar", str(RATE), "-c:a", "aac", "-b:a", "192k", sys.argv[2]], check=True)
print("score: %.1f s -> %s" % (n / RATE, sys.argv[2]))

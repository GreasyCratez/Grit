#!/usr/bin/env python3
"""Grit's built-in samples: synthesised here from scratch (no recordings, nothing borrowed), written as 16-bit mono
44.1 kHz WAV into Content/Samples. They are deliberately clean: the grit is the instrument's job.

Pitched samples are at C3 (MIDI 60, 261.63 Hz) unless the name says otherwise. The numbers in the names fix the
order of the sample list, which the built-in programs rely on (tools/factory.py).

Usage: make_content.py [out dir]      (skips the work if the files are already there and this script has not changed)
"""
import hashlib
import math
import os
import random
import struct
import sys

SR = 44100
TAU = 2.0 * math.pi
C3 = 261.6256
HERE = os.path.dirname(os.path.abspath(__file__))


def write_wav(path, x):
    pk = max(1e-9, max(abs(v) for v in x))
    g = 0.89 / pk
    data = struct.pack("<%dh" % len(x), *[int(round(max(-1.0, min(1.0, v * g)) * 32767)) for v in x])
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, SR, SR * 2, 2, 16))
        f.write(b"data" + struct.pack("<I", len(data)) + data)


def fade(x, a=64, r=400):
    n = len(x)
    for i in range(min(a, n)):
        x[i] *= i / float(a)
    for i in range(min(r, n)):
        x[n - 1 - i] *= i / float(r)
    return x


class Biquad:
    def __init__(self, kind, hz, q):
        w = TAU * hz / SR
        al = math.sin(w) / (2.0 * q)
        cs = math.cos(w)
        if kind == "lp":
            b0, b1, b2 = (1 - cs) / 2, 1 - cs, (1 - cs) / 2
        elif kind == "hp":
            b0, b1, b2 = (1 + cs) / 2, -(1 + cs), (1 + cs) / 2
        else:
            b0, b1, b2 = al, 0.0, -al
        a0 = 1 + al
        self.c = (b0 / a0, b1 / a0, b2 / a0, -2 * cs / a0, (1 - al) / a0)
        self.z1 = self.z2 = 0.0

    def tick(self, x):
        b0, b1, b2, a1, a2 = self.c
        y = b0 * x + self.z1
        self.z1 = b1 * x - a1 * y + self.z2
        self.z2 = b2 * x - a2 * y
        return y


def saw_blep(ph, inc):
    s = 2.0 * ph - 1.0
    if ph < inc:
        t = ph / inc
        s -= t + t - t * t - 1.0
    elif ph > 1.0 - inc:
        t = (ph - 1.0) / inc
        s -= t * t + t + t + 1.0
    return s


def keys_note(f, dur, vel=1.0):
    """An electric-piano tone: a tine (FM with a falling index) and its short bell partial."""
    n = int(dur * SR)
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        idx = (2.4 * vel) * math.exp(-t / 0.35) + 0.25
        body = math.sin(TAU * f * t + idx * math.sin(TAU * f * t))
        tine = 0.22 * math.sin(TAU * f * 7.03 * t) * math.exp(-t / 0.06)
        out[i] = (body + tine) * math.exp(-t / (1.3 if f < 400 else 0.9)) * min(1.0, t / 0.002)
    return out


def dusty_keys():
    return fade(keys_note(C3, 3.0))


def jazz_chord():
    n = int(2.8 * SR)
    out = [0.0] * n
    for k, semi in enumerate((0, 3, 7, 10, 14)):
        note = keys_note(C3 * 2 ** (semi / 12.0), 2.8, 0.8)
        off = int(k * 0.006 * SR)
        for i in range(n - off):
            out[i + off] += note[i]
    return fade(out)


def warm_strings():
    rnd = random.Random(2)
    n = int(3.2 * SR)
    voices = [(C3 * 2 ** (d / 1200.0), rnd.random()) for d in (-11, -5, 0, 4, 9, 14)]
    ph = [v[1] for v in voices]
    lp = Biquad("lp", 3800, 0.7)
    hp = Biquad("hp", 120, 0.7)
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        s = 0.0
        for k, (f, _) in enumerate(voices):
            inc = f * (1.0 + 0.0025 * math.sin(TAU * (4.6 + 0.3 * k) * t)) / SR
            ph[k] += inc
            if ph[k] >= 1.0:
                ph[k] -= 1.0
            s += saw_blep(ph[k], inc)
        out[i] = hp.tick(lp.tick(s)) * min(1.0, t / 0.12)
    return fade(out, 64, 3000)


def choir_aah():
    rnd = random.Random(5)
    n = int(3.2 * SR)
    forms = [Biquad("bp", 730, 9), Biquad("bp", 1090, 10), Biquad("bp", 2440, 12), Biquad("bp", 3400, 12)]
    gains = [1.0, 0.5, 0.28, 0.12]
    voices = [(C3 * 2 ** (d / 1200.0), rnd.random(), 4.8 + rnd.random()) for d in (-9, 0, 7, 12)]
    ph = [v[1] for v in voices]
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        s = 0.0
        for k, (f, _, vr) in enumerate(voices):
            vib = 1.0 + 0.006 * min(1.0, t / 0.6) * math.sin(TAU * vr * t + k)
            inc = f * vib / SR
            ph[k] += inc
            if ph[k] >= 1.0:
                ph[k] -= 1.0
            s += saw_blep(ph[k], inc)
        s += 0.05 * (rnd.random() * 2 - 1)                     # a little breath
        y = 0.0
        for b, g in zip(forms, gains):
            y += g * b.tick(s)
        out[i] = y * min(1.0, t / 0.18)
    return fade(out, 64, 3000)


def brass_stab():
    n = int(1.3 * SR)
    ph = [0.0, 0.37]
    z1 = z2 = 0.0
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        s = 0.0
        for k, det in enumerate((1.0, 1.006)):
            inc = C3 * det / SR
            ph[k] += inc
            if ph[k] >= 1.0:
                ph[k] -= 1.0
            s += saw_blep(ph[k], inc)
        cut = 300 + 3600 * min(1.0, t / 0.045) * math.exp(-max(0.0, t - 0.045) / 0.4) + 500
        g = math.tan(math.pi * cut / SR)
        k_ = 1.0 / 1.2
        a1 = 1.0 / (1.0 + g * (g + k_))
        v3 = s - z2
        v1 = a1 * z1 + g * a1 * v3
        v2 = z2 + g * a1 * z1 + g * g * a1 * v3
        z1 = 2 * v1 - z1
        z2 = 2 * v2 - z2
        out[i] = v2 * min(1.0, t / 0.012) * math.exp(-max(0.0, t - 0.5) / 0.3)
    return fade(out)


def upright_bass():
    f = C3 / 2.0
    n = int(1.9 * SR)
    period = SR / f
    N = int(period)
    frac = period - N
    rnd = random.Random(7)
    buf = [0.0] * (N + 2)
    for i in range(N):
        buf[i] = (rnd.random() * 2 - 1) * (1.0 if i < N // 2 else 0.4)
    lp = 0.0
    body = Biquad("bp", 180, 2.0)
    out = [0.0] * n
    w = 0
    prev = 0.0
    for i in range(n):
        r = (w + 1) % (N + 1)
        s = buf[w] * (1 - frac) + buf[r] * frac
        lp += 0.38 * (s - lp)
        buf[w] = lp * 0.9965
        w = r
        y = lp + 0.5 * body.tick(lp)
        out[i] = y + 0.3 * (y - prev)
        prev = y
    return fade(out, 16, 2000)


def kalimba():
    n = int(1.7 * SR)
    rnd = random.Random(9)
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        s = math.sin(TAU * C3 * t) * math.exp(-t / 0.55)
        s += 0.35 * math.sin(TAU * C3 * 5.43 * t) * math.exp(-t / 0.05)
        s += 0.12 * math.sin(TAU * C3 * 2.0 * t) * math.exp(-t / 0.3)
        s += 0.25 * (rnd.random() * 2 - 1) * math.exp(-t / 0.004)
        out[i] = s
    return fade(out, 8, 800)


def flute():
    n = int(2.4 * SR)
    rnd = random.Random(11)
    bp = Biquad("bp", 2 * C3, 3.0)
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        vib = 1.0 + 0.004 * min(1.0, max(0.0, t - 0.3) / 0.5) * math.sin(TAU * 5.1 * t)
        p = TAU * C3 * vib * t
        s = math.sin(p) + 0.22 * math.sin(2 * p) + 0.07 * math.sin(3 * p + 0.5)
        breath = bp.tick(rnd.random() * 2 - 1) * (0.5 * math.exp(-t / 0.08) + 0.09)
        out[i] = (s + breath) * min(1.0, t / 0.07)
    return fade(out, 64, 3000)


def glass_pad():
    n = int(3.2 * SR)
    parts = [(1.0, 1.0), (2.003, 0.5), (2.76, 0.42), (4.07, 0.2), (5.4, 0.25), (8.93, 0.1)]
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        s = 0.0
        for k, (r, a) in enumerate(parts):
            s += a * math.sin(TAU * C3 * r * t + k) * (1.0 + 0.3 * math.sin(TAU * (0.31 + 0.07 * k) * t + k * 1.7))
        out[i] = s * min(1.0, t / 0.25)
    return fade(out, 64, 4000)


def organ():
    n = int(2.2 * SR)
    bars = [(0.5, 0.8), (1.0, 1.0), (1.5, 0.7), (2.0, 0.6), (3.0, 0.25), (4.0, 0.35), (6.0, 0.1), (8.0, 0.18)]
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        s = sum(a * math.sin(TAU * C3 * r * t) for r, a in bars)
        s += 0.4 * math.sin(TAU * C3 * 3.0 * t) * math.exp(-t / 0.03)       # key click / percussion
        out[i] = s * min(1.0, t / 0.004)
    return fade(out, 16, 1500)


def kick(dur=0.5):
    n = int(dur * SR)
    out = [0.0] * n
    ph = 0.0
    for i in range(n):
        t = i / SR
        f = 46 + 130 * math.exp(-t / 0.035)
        ph += f / SR
        out[i] = math.sin(TAU * ph) * math.exp(-t / 0.16) + 0.5 * math.exp(-t / 0.002) * (1 if (i % 3) else -1) * 0.3
    return fade(out, 4, 300)


def snare(seed=13, dur=0.36):
    n = int(dur * SR)
    rnd = random.Random(seed)
    bp = Biquad("bp", 4200, 0.8)
    hp = Biquad("hp", 900, 0.7)
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        tone = math.sin(TAU * (185 + 60 * math.exp(-t / 0.02)) * t) * math.exp(-t / 0.07)
        nz = hp.tick(bp.tick(rnd.random() * 2 - 1) + 0.3 * (rnd.random() * 2 - 1)) * math.exp(-t / 0.11)
        out[i] = 0.7 * tone + 1.4 * nz
    return fade(out, 4, 300)


def hat(seed=17, dur=0.16, decay=0.035):
    n = int(dur * SR)
    rnd = random.Random(seed)
    hp = Biquad("hp", 7200, 0.9)
    fr = [2071.0, 3089.0, 4153.0, 5399.0, 6551.0, 8233.0]
    out = [0.0] * n
    for i in range(n):
        t = i / SR
        s = sum(1.0 if math.sin(TAU * f * t) > 0 else -1.0 for f in fr) / 6.0
        out[i] = hp.tick(s + 0.6 * (rnd.random() * 2 - 1)) * math.exp(-t / decay)
    return fade(out, 4, 200)


def drum_break():
    """One bar at 92 BPM with a little swing: built from the kick, snare and hat above, with a short room."""
    bpm = 92.0
    beat = 60.0 / bpm
    n = int(4 * beat * SR)
    out = [0.0] * n
    k, s, h, oh = kick(0.4), snare(21, 0.3), hat(23), hat(29, 0.3, 0.09)

    def put(src, when, gain):
        o = int(when * SR)
        for i, v in enumerate(src):
            if o + i >= n:
                break
            out[o + i] += v * gain
    sw = 0.035
    for b, g in ((0.0, 1.0), (1.5 + sw / beat, 0.75), (2.25, 0.55), (2.5, 0.95)):
        put(k, b * beat, g)
    for b, g in ((1.0, 1.0), (3.0, 1.0), (3.75 + sw / beat, 0.35), (1.75 + sw / beat, 0.22)):
        put(s, b * beat, g)
    for e in range(8):
        on = e * 0.5
        put(h, on * beat, 0.5 if e % 2 == 0 else 0.3)
        if e != 3:
            put(h, (on + 0.25) * beat + sw, 0.2)
    put(oh, 3.5 * beat, 0.45)
    # a short room: three taps, darkened
    lp = 0.0
    for i in range(n):
        tap = 0.0
        for d, g in ((0.011, 0.22), (0.019, 0.16), (0.031, 0.1)):
            j = i - int(d * SR)
            if j >= 0:
                tap += out[j] * g
        lp += 0.35 * (tap - lp)
        out[i] += lp
    return fade(out, 4, 64)


def noise_texture():
    n = int(3.0 * SR)
    rnd = random.Random(31)
    bp1, bp2 = Biquad("bp", 900, 1.2), Biquad("bp", 4200, 1.5)
    out = [0.0] * n
    crack = 0.0
    for i in range(n):
        t = i / SR
        w = rnd.random() * 2 - 1
        if rnd.random() < 0.0006:
            crack = (rnd.random() * 2 - 1) * 2.5
        crack *= 0.93
        out[i] = bp1.tick(w) * (0.7 + 0.3 * math.sin(TAU * 0.4 * t)) + 0.5 * bp2.tick(w) * (0.6 + 0.4 * math.sin(TAU * 0.27 * t + 1)) + crack
    return fade(out, 600, 4000)


def sub_808():
    n = int(1.6 * SR)
    out = [0.0] * n
    ph = 0.0
    f0 = C3 / 4.0                                        # C1
    for i in range(n):
        t = i / SR
        f = f0 * (1.0 + 2.2 * math.exp(-t / 0.018))
        ph += f / SR
        s = math.sin(TAU * ph)
        out[i] = math.tanh(1.6 * s) * math.exp(-t / 0.55)
    return fade(out, 4, 1200)


SAMPLES = [("01 Dusty Keys", dusty_keys), ("02 Jazz Chord", jazz_chord), ("03 Warm Strings", warm_strings),
           ("04 Choir Aah", choir_aah), ("05 Brass Stab", brass_stab), ("06 Upright Bass C2", upright_bass),
           ("07 Kalimba", kalimba), ("08 Flute", flute), ("09 Glass Pad", glass_pad), ("10 Organ", organ),
           ("11 Kick", kick), ("12 Snare", snare), ("13 Hat", hat), ("14 Drum Break 92", drum_break),
           ("15 Noise Texture", noise_texture), ("16 Sub 808 C1", sub_808)]


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "Content", "Samples")
    os.makedirs(out, exist_ok=True)
    with open(os.path.abspath(__file__), "rb") as f:
        digest = hashlib.sha1(f.read()).hexdigest()
    stamp = os.path.join(out, ".made")
    want = [n + ".wav" for n, _ in SAMPLES]
    if os.path.exists(stamp) and open(stamp).read().strip() == digest and all(os.path.exists(os.path.join(out, w)) for w in want):
        print("make_content: %d samples up to date" % len(want))
        return
    for f in os.listdir(out):
        if f.lower().endswith(".wav"):
            os.remove(os.path.join(out, f))
    total = 0
    for name, fn in SAMPLES:
        x = fn()
        write_wav(os.path.join(out, name + ".wav"), x)
        total += len(x)
    with open(stamp, "w", newline="\n") as f:
        f.write(digest + "\n")
    print("make_content: %d samples, %.1f s, %.1f MB -> %s" % (len(SAMPLES), total / SR, total * 2 / 1e6, os.path.relpath(out)))


if __name__ == "__main__":
    main()

// gr_morph.h - Morph: the sample and the oscillator (or the wavetable) made into one sound.
// SPDX-License-Identifier: MIT
//
// Morph 0 is the sample, 100 is the oscillator; what lies between depends on the mode:
//
//   Mix       an equal-power crossfade. Both are heard side by side.
//   Splice    every cycle of the oscillator is cut in two: the first part (as long as Morph says) is the
//             oscillator's own wave, the rest is whatever the sample is doing at that moment. On a scope the two
//             waveforms are literally joined cycle by cycle; to the ear the sample takes on the oscillator's pitch
//             and edge, more so as the oscillator's part grows.
//   Spectral  both are taken to the frequency domain (512-point frames, half overlapped) and a new spectrum is made
//             line by line: the level of each line moves from the sample's to the oscillator's on a decibel scale
//             (a geometric mean half way: only what both have in common is strong), and its phase comes from
//             whichever is stronger there. Half way it is neither one nor the other: the oscillator's harmonics
//             shaped by the sample's spectrum, moving the way the sample moves. Costs two FFTs per 256 samples and
//             voice, and delays the voice by 512 samples (11.6 ms).
//
// Both ends of every mode are exact: 0 gives the sample untouched (Spectral: delayed), 100 the oscillator.
#pragma once
#include "gr_lossy.h"
#include "gr_math.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace gr {

enum MorphMode { kMphOff = 0, kMphMix, kMphSplice, kMphSpectral, kNumMorphModes };
enum MorphWith { kMphOsc = 0, kMphWave, kNumMorphWith };

constexpr int kMphN = 512, kMphH = 256;

// log2 for x > 0, within 0.01 (exponent from the bits, a parabola for the mantissa)
inline float fastLog2(float x)
{
    uint32_t b;
    std::memcpy(&b, &x, 4);
    const float e = (float)((int)((b >> 23) & 255u) - 128);
    b = (b & 0x007FFFFFu) | 0x3F800000u;
    float m;
    std::memcpy(&m, &b, 4);                                   // 1 .. 2
    return ((-1.0f / 3.0f) * m + 2.0f) * m - (2.0f / 3.0f) + e;
}

// one per synth: the transform and its window (a sine window: squared and half overlapped it sums to one)
struct MorphShared
{
    Fft fft;
    float win[kMphN];
    MorphShared()
    {
        for (int n = 0; n < kMphN; ++n) win[n] = (float)std::sin(3.14159265358979323846 * ((double)n + 0.5) / (double)kMphN);
    }
};

// Splice: how much of the oscillator is heard at phase `ph` of its cycle when its part is `m` of the cycle long.
// The joins are `w` of a cycle wide (a hard cut would alias); they close completely at both ends of Morph.
inline float spliceGate(float ph, float m, float w)
{
    float d = ph < m - ph ? ph : m - ph;                      // distance into the oscillator's part [0, m]
    const float p2 = ph - 1.0f;                               // the same cycle seen from its end
    const float d2 = p2 < m - p2 ? p2 : m - p2;
    if (d2 > d) d = d2;
    float g = clampv(0.5f + d / w, 0.0f, 1.0f);
    g *= clampv(m / w, 0.0f, 1.0f);
    return 1.0f - (1.0f - g) * clampv((1.0f - m) / w, 0.0f, 1.0f);
}

struct Morph
{
    float a[kMphN], b[kMphN];          // the last 512 samples of each
    float ready[kMphH], tail[kMphH];   // output of the current hop, second half of the last frame
    int fill = 0, lastMode = kMphOff;
    bool primed = false;

    void reset()
    {
        std::memset(a, 0, sizeof(a)); std::memset(b, 0, sizeof(b));
        std::memset(ready, 0, sizeof(ready)); std::memset(tail, 0, sizeof(tail));
        fill = 0; primed = true;
    }

    // x: the sample (replaced by the result), y: the oscillator, ph: the oscillator's phase per sample (Splice),
    // m0 -> m1: Morph across the block (0..1), inc: the oscillator's frequency / sample rate
    void process(const MorphShared& sh, int mode, float* x, const float* y, const float* ph, int n, float m0, float m1, float inc)
    {
        if (mode != lastMode) { if (mode == kMphSpectral) reset(); lastMode = mode; }
        const float dm = n > 0 ? (m1 - m0) / (float)n : 0.0f;
        float m = m0;
        if (mode == kMphMix)
        {
            // equal power: cos / sin of a quarter turn, worked out at the ends of the block
            const float a0 = fastSin01(0.25f * (1.0f - m0)), a1 = fastSin01(0.25f * (1.0f - m1));
            const float b0 = fastSin01(0.25f * m0), b1 = fastSin01(0.25f * m1);
            const float inv = n > 0 ? 1.0f / (float)n : 0.0f;
            float ga = a0, gb = b0;
            const float da = (a1 - a0) * inv, db = (b1 - b0) * inv;
            for (int i = 0; i < n; ++i) { ga += da; gb += db; x[i] = x[i] * ga + y[i] * gb; }
        }
        else if (mode == kMphSplice)
        {
            const float w = clampv(inc * 6.0f, 0.02f, 0.25f);
            for (int i = 0; i < n; ++i)
            {
                m += dm;
                const float g = spliceGate(ph[i], m, w);
                x[i] += (y[i] - x[i]) * g;
            }
        }
        else if (mode == kMphSpectral)
        {
            if (!primed) reset();
            for (int i = 0; i < n; ++i)
            {
                a[kMphH + fill] = x[i];
                b[kMphH + fill] = y[i];
                x[i] = ready[fill];
                if (++fill == kMphH) { frame(sh, m0 + dm * (float)(i + 1)); fill = 0; }
            }
        }
    }

private:
    void frame(const MorphShared& sh, float m)
    {
        m = clampv(m, 0.0f, 1.0f);
        float re[kMphN], im[kMphN];
        for (int n = 0; n < kMphN; ++n) { re[n] = a[n] * sh.win[n]; im[n] = b[n] * sh.win[n]; }
        sh.fft.run(re, im, kMphN, false);                    // one transform of (sample + i oscillator)
        float yr[kMphN / 2 + 1], yi[kMphN / 2 + 1];
        float eA = 0.0f, eB = 0.0f, eY = 0.0f;
        const float u = 1.0f - m;
        for (int k = 0; k <= kMphN / 2; ++k)
        {
            const int km = (kMphN - k) & (kMphN - 1);
            const float zr = re[k], zi = im[k], cr = re[km], ci = im[km];
            const float ar = 0.5f * (zr + cr), ai = 0.5f * (zi - ci);          // the sample's line
            const float br = 0.5f * (zi + ci), bi = -0.5f * (zr - cr);         // the oscillator's line
            const float pa = ar * ar + ai * ai, pb = br * br + bi * bi;
            const float ma = std::sqrt(pa), mb = std::sqrt(pb);
            // level: a straight line in decibels from one to the other (exact at both ends)
            const float d = fastLog2(mb + 1e-5f) - fastLog2(ma + 1e-5f);
            const float mag = m <= 0.5f ? ma * fastExp2(m * d) : mb * fastExp2(-u * d);
            // phase: of the weighted sum, i.e. of whichever is stronger at this line
            const float lr = u * ar + m * br, li = u * ai + m * bi;
            const float pl = lr * lr + li * li;
            float sr = 0.0f, si = 0.0f;
            if (pl > 1e-20f) { const float s = mag / std::sqrt(pl); sr = lr * s; si = li * s; }
            yr[k] = sr; yi[k] = si;
            const float wgt = (k == 0 || k == kMphN / 2) ? 1.0f : 2.0f;
            eA += wgt * pa; eB += wgt * pb; eY += wgt * (sr * sr + si * si);
        }
        // the geometric mean is quiet where the two have little in common: bring the frame back to the level a
        // crossfade would have had (at most +12 dB, so that the noise floor is not dragged up)
        float gain = 1.0f;
        const float want = u * eA + m * eB;
        if (eY > 1e-12f) gain = std::sqrt(want / eY);
        if (gain > 4.0f) gain = 4.0f;
        if (m <= 0.0f || m >= 1.0f) gain = 1.0f;
        for (int k = 0; k <= kMphN / 2; ++k)
        {
            const int km = (kMphN - k) & (kMphN - 1);
            re[k] = yr[k] * gain; im[k] = yi[k] * gain;
            if (km != k) { re[km] = re[k]; im[km] = -im[k]; }
        }
        im[0] = 0.0f; im[kMphN / 2] = 0.0f;
        sh.fft.run(re, im, kMphN, true);
        const float sc = 1.0f / (float)kMphN;
        for (int n = 0; n < kMphH; ++n)
        {
            ready[n] = tail[n] + re[n] * sc * sh.win[n];
            tail[n] = re[kMphH + n] * sc * sh.win[kMphH + n];
        }
        std::memmove(a, a + kMphH, sizeof(float) * kMphH);
        std::memmove(b, b + kMphH, sizeof(float) * kMphH);
    }
};

} // namespace gr

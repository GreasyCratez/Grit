// gr_engines.h - Grit's synthesis engines beside the sampler: the oscillator, the wavetable oscillator, the
// additive oscillator and the resonator.
// SPDX-License-Identifier: MIT
//
// Nothing here is copied from another project. The modal resonator follows the well-known recipe of a bank of
// band-pass state-variable filters on stretched partials (as popularised by Mutable Instruments Rings, whose MIT
// code is the reference for the idea of a "structure" control that stretches the partial series and a "brightness"
// control that shortens the upper modes); the string is a Karplus-Strong loop.
#pragma once
#include "gr_math.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace gr {

// ---------------------------------------------------------------------------------------------------------------
// Oscillator: saw, square, triangle, sine, noise with a Shape control each, plus a square sub one octave down.
// ---------------------------------------------------------------------------------------------------------------
enum OscWave { kOscSaw = 0, kOscSquare, kOscTri, kOscSine, kOscNoise, kNumOscWaves };

struct Osc
{
    float ph = 0.0f, ph2 = 0.0f, sub = 0.0f, fb = 0.0f, hold = 0.0f, np = 0.0f, tri = 0.0f;
    Rng rng;

    void reset(uint32_t seed) { ph = ph2 = sub = fb = hold = np = tri = 0.0f; rng.seed(seed); ph = rng.uni(); ph2 = rng.uni(); }

    // inc = frequency / sample rate (0.00001 .. 0.45), inv = 1 / inc, shape 0..1, subLevel 0..1
    inline float tick(int wave, float inc, float inv, float shape, float subLevel)
    {
        float out = 0.0f;
        ph += inc;
        if (ph >= 1.0f) ph -= 1.0f;
        switch (wave)
        {
            default:
            case kOscSaw:
            {
                // Shape adds a second saw, detuned up to 35 cents
                float s = 2.0f * ph - 1.0f;
                s -= 2.0f * polyBlep(ph * inv) + 2.0f * polyBlep((ph - 1.0f) * inv);
                if (shape > 0.001f)
                {
                    const float det = 1.0f + 0.0204f * shape;
                    const float inc2 = inc * det, inv2 = inv * (1.0f / det);
                    ph2 += inc2;
                    if (ph2 >= 1.0f) ph2 -= 1.0f;
                    float s2 = 2.0f * ph2 - 1.0f;
                    s2 -= 2.0f * polyBlep(ph2 * inv2) + 2.0f * polyBlep((ph2 - 1.0f) * inv2);
                    const float m = shape < 0.5f ? shape * 2.0f : 1.0f;
                    s = (s + m * s2) * (1.0f / (1.0f + 0.6f * m));
                }
                out = s;
                break;
            }
            case kOscSquare:
            {
                const float pw = 0.5f + 0.47f * shape;
                float s = ph < pw ? 1.0f : -1.0f;
                s += 2.0f * polyBlep(ph * inv) + 2.0f * polyBlep((ph - 1.0f) * inv);            // rising edge at 0
                float d = ph - pw;
                if (d < 0.0f) d += 1.0f;
                s -= 2.0f * polyBlep(d * inv) + 2.0f * polyBlep((d - 1.0f) * inv);              // falling edge at pw
                out = s - (2.0f * pw - 1.0f);                                                  // no DC
                break;
            }
            case kOscTri:
            {
                // integrate a band-limited square (leaky), then Shape folds it through a sine
                float s = ph < 0.5f ? 1.0f : -1.0f;
                s += 2.0f * polyBlep(ph * inv) + 2.0f * polyBlep((ph - 1.0f) * inv);
                float d = ph - 0.5f;
                if (d < 0.0f) d += 1.0f;
                s -= 2.0f * polyBlep(d * inv) + 2.0f * polyBlep((d - 1.0f) * inv);
                tri += 4.0f * inc * s - tri * 0.0005f;
                float t = tri;
                if (shape > 0.001f) t = fastSin01(0.25f * t * (1.0f + 5.0f * shape));
                out = t;
                break;
            }
            case kOscSine:
            {
                // Shape feeds the sine back into its own phase (towards a saw-like tone)
                const float s = fastSin01(ph + fb * shape * 0.22f);
                fb = 0.5f * (fb + s);
                out = s;
                break;
            }
            case kOscNoise:
            {
                // Shape lowers the clock of the noise: white at 0, pitched "8-bit" noise fully up (16 steps per cycle)
                if (shape < 0.001f) out = rng.bip();
                else
                {
                    const float rate = lerp(1.0f, clampv(inc * 16.0f, 0.0005f, 1.0f), shape);
                    np += rate;
                    if (np >= 1.0f) { np -= 1.0f; hold = rng.bip(); }
                    out = hold;
                }
                break;
            }
        }
        if (subLevel > 0.0f) out += subLevel * subTick(inc, inv);
        return out;
    }

    // the square one octave down
    inline float subTick(float inc, float inv)
    {
        sub += 0.5f * inc;
        if (sub >= 1.0f) sub -= 1.0f;
        const float si = 2.0f * inv;
        float s = sub < 0.5f ? 1.0f : -1.0f;
        s += 2.0f * polyBlep(sub * si) + 2.0f * polyBlep((sub - 1.0f) * si);
        float d = sub - 0.5f;
        if (d < 0.0f) d += 1.0f;
        s -= 2.0f * polyBlep(d * si) + 2.0f * polyBlep((d - 1.0f) * si);
        return s;
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Wavetables: 16 frames, each stored band-limited at 8 octave levels (128, 64, ... 1 harmonics), 1024 points.
// A set is built off the audio thread (buildWaveSet) and handed over whole.
// ---------------------------------------------------------------------------------------------------------------
constexpr int kWtSize = 1024, kWtFrames = 16, kWtLevels = 8, kWtHarm = 128;
enum WtTable { kWtClassic = 0, kWtPwm, kWtVowels, kWtReso, kWtSpectral, kWtFmBell, kWtOrgan, kWtSync, kWtFold, kWtLoBit,
               kWtSample, kNumWtTables };

struct WaveSet
{
    float data[kWtFrames][kWtLevels][kWtSize + 1];
};

struct SampleView          // a mono sample for the builders that analyse the loaded sample
{
    const float* data = nullptr;
    int frames = 0;
    float rate = 44100.0f;
    float rootHz = 261.63f;
    int start = 0, end = 0;       // the region in use
};

namespace detail {

// one frame from its harmonics (a = sine parts, b = cosine parts, 1..128) into all levels; equal loudness per frame
inline void renderFrame(const float* a, const float* b, float (*levels)[kWtSize + 1])
{
    const SinTable& st = sinTable();
    double e = 0.0;
    for (int h = 1; h <= kWtHarm; ++h) e += (double)a[h] * a[h] + (double)b[h] * b[h];
    const float norm = e > 1e-12 ? (float)(0.5 / std::sqrt(e * 0.5)) : 0.0f;       // RMS 0.5 with every harmonic
    for (int L = 0; L < kWtLevels; ++L)
    {
        const int H = kWtHarm >> L;
        float* out = levels[L];
        for (int i = 0; i < kWtSize; ++i) out[i] = 0.0f;
        for (int h = 1; h <= H; ++h)
        {
            const float ah = a[h] * norm, bh = b[h] * norm;
            if (ah == 0.0f && bh == 0.0f) continue;
            for (int i = 0; i < kWtSize; ++i)
            {
                const int k = (h * i) & (kWtSize - 1);
                out[i] += ah * st.s[k] + bh * st.s[(k + kWtSize / 4) & (kWtSize - 1)];
            }
        }
        // a frame with one tall peak is pulled back so nothing leaves +-1.6
        float pk = 0.0f;
        for (int i = 0; i < kWtSize; ++i) pk = std::fmax(pk, std::fabs(out[i]));
        if (pk > 1.6f) { const float g = 1.6f / pk; for (int i = 0; i < kWtSize; ++i) out[i] *= g; }
        out[kWtSize] = out[0];
    }
}

// harmonics of one cycle given in the time domain (n points)
inline void analyseCycle(const float* x, int n, float* a, float* b)
{
    for (int h = 1; h <= kWtHarm; ++h)
    {
        if (h * 2 >= n) { a[h] = b[h] = 0.0f; continue; }
        double sa = 0.0, sb = 0.0;
        const double w = 2.0 * 3.14159265358979323846 * h / n;
        // Goertzel-free plain sum; n is at most a few thousand and this runs on the worker thread
        const double cw = std::cos(w), sw = std::sin(w);
        double c = 1.0, s = 0.0;
        for (int i = 0; i < n; ++i)
        {
            sa += x[i] * s; sb += x[i] * c;
            const double nc = c * cw - s * sw; s = s * cw + c * sw; c = nc;
        }
        a[h] = (float)(2.0 * sa / n); b[h] = (float)(2.0 * sb / n);
    }
}

inline float hash01(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return (float)(x >> 8) * (1.0f / 16777216.0f);
}

inline float vowelGain(float hz, const float* f, const float* bw, const float* amp)
{
    float g = 0.0f;
    for (int i = 0; i < 3; ++i)
    {
        const float d = (hz - f[i]) / bw[i];
        g += amp[i] / (1.0f + d * d);
    }
    return g;
}

} // namespace detail

// Build one table. `sv` is used by kWtSample only (may be null: the table is then the classic one).
inline void buildWaveSet(int table, WaveSet& ws, const SampleView* sv)
{
    using namespace detail;
    static const float vf[5][3] = {{730, 1090, 2440}, {530, 1840, 2480}, {270, 2290, 3010}, {570, 840, 2410}, {300, 870, 2240}};
    static const float vb[3] = {90, 110, 170};
    static const float va[3] = {1.0f, 0.55f, 0.3f};
    float a[kWtHarm + 1], b[kWtHarm + 1];
    float cyc[4096];
    if (table == kWtSample && !(sv && sv->data && sv->end - sv->start > 256)) table = kWtClassic;
    for (int f = 0; f < kWtFrames; ++f)
    {
        const float t = (float)f / (float)(kWtFrames - 1);
        for (int h = 0; h <= kWtHarm; ++h) a[h] = b[h] = 0.0f;
        switch (table)
        {
            default:
            case kWtClassic:
            {
                // sine > triangle > saw > square > narrow pulse
                const float seg = t * 4.0f;
                const int s0 = (int)seg >= 4 ? 3 : (int)seg;
                const float x = seg - (float)s0;
                for (int h = 1; h <= kWtHarm; ++h)
                {
                    const float odd = (h & 1) ? 1.0f : 0.0f;
                    const float sgn = ((h / 2) & 1) ? -1.0f : 1.0f;
                    const float sp[5] = {h == 1 ? 1.0f : 0.0f, odd * sgn / (float)(h * h) * 0.9f, 0.6f / (float)h, odd * 0.75f / (float)h,
                                         0.35f * std::sin(kPi * (float)h * 0.06f) / (float)h * 6.0f};
                    a[h] = lerp(sp[s0], sp[s0 + 1], x);
                }
                break;
            }
            case kWtPwm:
            {
                const float d = 0.5f - 0.47f * t;
                for (int h = 1; h <= kWtHarm; ++h) b[h] = std::sin(kPi * (float)h * d) / (float)h;
                break;
            }
            case kWtVowels:
            {
                const float seg = t * 4.0f;
                const int s0 = (int)seg >= 4 ? 3 : (int)seg;
                const float x = seg - (float)s0;
                float ff[3];
                for (int i = 0; i < 3; ++i) ff[i] = lerp(vf[s0][i], vf[s0 + 1][i], x);
                for (int h = 1; h <= kWtHarm; ++h) a[h] = vowelGain(110.0f * (float)h, ff, vb, va) / (float)h * (h == 1 ? 3.0f : 1.0f);
                break;
            }
            case kWtReso:
            {
                const float peak = 1.5f * std::pow(48.0f, t);                 // harmonic 1.5 .. 72
                for (int h = 1; h <= kWtHarm; ++h)
                {
                    const float r = (float)h / peak;
                    const float q = 6.0f;
                    const float mag = 1.0f / std::sqrt((1.0f - r * r) * (1.0f - r * r) + (r / q) * (r / q));
                    a[h] = mag / (float)h;
                }
                break;
            }
            case kWtSpectral:
            {
                // sparse digital spectra that drift from frame to frame
                for (int h = 1; h <= 96; ++h)
                {
                    const float n0 = hash01((uint32_t)(h * 7919 + (f / 2) * 104729));
                    const float n1 = hash01((uint32_t)(h * 7919 + (f / 2 + 1) * 104729));
                    float v = lerp(n0, n1, (f & 1) ? 0.5f : 0.0f);
                    v = v > 0.72f ? (v - 0.72f) / 0.28f : 0.0f;
                    a[h] = v / std::sqrt((float)h);
                }
                a[1] += 0.5f;
                break;
            }
            case kWtFmBell:
            {
                const float idx = 0.2f + 7.0f * t;
                for (int i = 0; i < kWtSize; ++i)
                {
                    const float x = (float)i / kWtSize;
                    cyc[i] = std::sin(kTwoPi * x + idx * std::sin(kTwoPi * 3.0f * x) + 0.4f * idx * std::sin(kTwoPi * 7.0f * x));
                }
                analyseCycle(cyc, kWtSize, a, b);
                break;
            }
            case kWtOrgan:
            {
                static const int bar[9] = {1, 3, 2, 4, 6, 8, 10, 12, 16};
                static const float reg[4][9] = {{8, 0, 8, 0, 0, 0, 0, 0, 0}, {8, 8, 8, 4, 0, 0, 0, 0, 0}, {8, 6, 8, 8, 4, 6, 2, 4, 6}, {4, 8, 8, 8, 8, 8, 8, 8, 8}};
                const float seg = t * 3.0f;
                const int s0 = (int)seg >= 3 ? 2 : (int)seg;
                const float x = seg - (float)s0;
                for (int k = 0; k < 9; ++k) a[bar[k]] += lerp(reg[s0][k], reg[s0 + 1][k], x) / 8.0f;
                break;
            }
            case kWtSync:
            {
                const float ratio = 1.0f + 7.0f * t;
                for (int i = 0; i < kWtSize; ++i)
                {
                    const float x = (float)i / kWtSize;
                    float p = x * ratio;
                    p -= std::floor(p);
                    cyc[i] = (2.0f * p - 1.0f) * (1.0f - x * 0.6f);
                }
                analyseCycle(cyc, kWtSize, a, b);
                break;
            }
            case kWtFold:
            {
                const float g = 1.0f + 11.0f * t;
                for (int i = 0; i < kWtSize; ++i) cyc[i] = std::sin(g * std::sin(kTwoPi * (float)i / kWtSize));
                analyseCycle(cyc, kWtSize, a, b);
                break;
            }
            case kWtLoBit:
            {
                // coarse staircase waves: a sine and a ramp held on 32 .. 4 steps per cycle and 5 .. 2 bits
                const int steps = f < 8 ? 32 >> (f / 2) : 32 >> ((f - 8) / 2);
                const float q = (float)(1 << (5 - (f % 8) / 2 > 1 ? 5 - (f % 8) / 2 : 1));
                for (int i = 0; i < kWtSize; ++i)
                {
                    const int k = (i * steps / kWtSize);
                    const float x = ((float)k + 0.5f) / (float)steps;
                    const float v = f < 8 ? std::sin(kTwoPi * x) : 2.0f * x - 1.0f;
                    cyc[i] = std::round(v * q) / q;
                }
                analyseCycle(cyc, kWtSize, a, b);
                break;
            }
            case kWtSample:
            {
                // sixteen places across the sample: the harmonics of four cycles at the root pitch
                int cl = (int)std::lround(sv->rate / clampv(sv->rootHz, 20.0f, 4000.0f));
                cl = clampv(cl, 16, 1024);
                const int n = cl * 4;
                const int span = sv->end - sv->start - n;
                const int p0 = sv->start + (span > 0 ? (int)((float)span * t) : 0);
                for (int i = 0; i < n; ++i)
                {
                    const int idx = p0 + i;
                    const float w = 0.5f - 0.5f * std::cos(kTwoPi * ((float)i + 0.5f) / (float)n);
                    cyc[i] = (idx >= 0 && idx < sv->frames) ? sv->data[idx] * w : 0.0f;
                }
                // harmonic h of the root is bin 4h of the 4-cycle window
                for (int h = 1; h <= kWtHarm; ++h)
                {
                    if (h * 8 >= n) break;
                    double sa = 0.0, sb = 0.0;
                    const double w = 2.0 * 3.14159265358979323846 * (h * 4) / n;
                    const double cw = std::cos(w), sw = std::sin(w);
                    double c = 1.0, s = 0.0;
                    for (int i = 0; i < n; ++i)
                    {
                        sa += cyc[i] * s; sb += cyc[i] * c;
                        const double nc = c * cw - s * sw; s = s * cw + c * sw; c = nc;
                    }
                    a[h] = (float)sa; b[h] = (float)sb;
                }
                break;
            }
        }
        renderFrame(a, b, ws.data[f]);
    }
}

struct WtOsc
{
    float ph = 0.0f;
    void reset(float startPhase) { ph = startPhase; }
    // level index for a frequency: the top harmonic stays under ~20 kHz
    static inline int levelFor(float hz)
    {
        int L = 0;
        float top = hz * (float)kWtHarm;
        while (top > 20000.0f && L < kWtLevels - 1) { top *= 0.5f; ++L; }
        return L;
    }
    inline float tick(const WaveSet& ws, float inc, float pos01, int level)
    {
        ph += inc;
        if (ph >= 1.0f) ph -= 1.0f;
        const float fp = clampv(pos01, 0.0f, 1.0f) * (float)(kWtFrames - 1);
        int f0 = (int)fp;
        if (f0 > kWtFrames - 2) f0 = kWtFrames - 2;
        const float fx = fp - (float)f0;
        const float x = ph * (float)kWtSize;
        int i = (int)x;
        if (i > kWtSize - 1) i = kWtSize - 1;
        const float t = x - (float)i;
        const float* w0 = ws.data[f0][level];
        const float* w1 = ws.data[f0 + 1][level];
        const float s0 = w0[i] + (w0[i + 1] - w0[i]) * t;
        const float s1 = w1[i] + (w1[i + 1] - w1[i]) * t;
        return s0 + (s1 - s0) * fx;
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Additive oscillator: up to 32 sine partials. A spectrum gives the starting amplitudes; Tilt, Odd/Even, Stretch
// (inharmonic partials) and Decay (upper partials die away first) shape it. The FZ-1 built its "sine synthesis"
// waves from 48 harmonics; here the partials are live oscillators so they can be stretched and decay on their own.
// ---------------------------------------------------------------------------------------------------------------
constexpr int kAddParts = 32;
enum AddSpectrum { kAddSaw = 0, kAddSquare, kAddOrgan, kAddBell, kAddVocal, kAddGlass, kAddHollow, kAddSample, kNumAddSpectra };

struct AddSpectra
{
    float amp[kNumAddSpectra][kAddParts];
};

inline void buildAddSpectra(AddSpectra& s, const SampleView* sv)
{
    static const float vf[3] = {650, 1080, 2650};
    static const float vb[3] = {80, 100, 160};
    static const float va[3] = {1.0f, 0.5f, 0.3f};
    for (int k = 0; k < kAddParts; ++k)
    {
        const int h = k + 1;
        const float odd = (h & 1) ? 1.0f : 0.0f;
        s.amp[kAddSaw][k] = 1.0f / (float)h;
        s.amp[kAddSquare][k] = odd / (float)h;
        static const float org[16] = {1, 1, 0.8f, 0.7f, 0, 0.5f, 0, 0.45f, 0, 0.2f, 0, 0.3f, 0, 0, 0, 0.25f};
        s.amp[kAddOrgan][k] = k < 16 ? org[k] : 0.0f;
        s.amp[kAddBell][k] = (h == 1 || h == 2 || h == 3 || h == 5 || h == 7 || h == 10 || h == 13 || h == 17 || h == 23 || h == 29)
                             ? 1.0f / std::sqrt((float)h) : 0.04f / (float)h;
        s.amp[kAddVocal][k] = detail::vowelGain(130.0f * (float)h, vf, vb, va) / std::sqrt((float)h) + (h == 1 ? 0.6f : 0.0f);
        s.amp[kAddGlass][k] = (h == 1 ? 1.0f : ((h & 1) ? 0.05f : 0.9f / std::sqrt((float)h)));
        s.amp[kAddHollow][k] = odd / (float)(h * h) * 1.4f + ((h % 4) == 0 ? 0.35f / (float)h : 0.0f);
        s.amp[kAddSample][k] = 1.0f / (float)h;
    }
    if (sv && sv->data && sv->end - sv->start > 512)
    {
        // magnitude of each harmonic of the root pitch, a little way into the sample
        int cl = (int)std::lround(sv->rate / clampv(sv->rootHz, 20.0f, 4000.0f));
        cl = clampv(cl, 16, 1024);
        const int cycles = clampv(4096 / cl, 4, 16);
        const int n = cl * cycles;
        int p0 = sv->start + (sv->end - sv->start) / 8;
        if (p0 + n > sv->end) p0 = sv->end - n;
        if (p0 < sv->start) p0 = sv->start;
        float mx = 0.0f;
        for (int k = 0; k < kAddParts; ++k)
        {
            const int h = k + 1;
            float mag = 0.0f;
            if (h * cycles * 2 < n)
            {
                double sa = 0.0, sb = 0.0;
                const double w = 2.0 * 3.14159265358979323846 * (h * cycles) / n;
                for (int i = 0; i < n; ++i)
                {
                    const int idx = p0 + i;
                    if (idx < 0 || idx >= sv->frames) continue;
                    const double win = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * (i + 0.5) / n);
                    sa += sv->data[idx] * win * std::sin(w * i);
                    sb += sv->data[idx] * win * std::cos(w * i);
                }
                mag = (float)std::sqrt(sa * sa + sb * sb);
            }
            s.amp[kAddSample][k] = mag;
            mx = std::fmax(mx, mag);
        }
        if (mx > 1e-9f) for (int k = 0; k < kAddParts; ++k) s.amp[kAddSample][k] /= mx;
        else for (int k = 0; k < kAddParts; ++k) s.amp[kAddSample][k] = 1.0f / (float)(k + 1);
    }
}

struct AddOsc
{
    // coupled-form ("magic circle") oscillators: stable amplitude, frequency can move every block
    float x[kAddParts], y[kAddParts], e[kAddParts], amp[kAddParts], damp[kAddParts], tmp[kAddParts];
    float age = 0.0f;
    int n = 0;

    void reset(Rng& rng)
    {
        for (int k = 0; k < kAddParts; ++k)
        {
            const float p = rng.uni() * kTwoPi * 0.15f;          // nearly in phase: a clear attack, not a click
            x[k] = std::sin(p); y[k] = std::cos(p); e[k] = 0.0f; amp[k] = 0.0f; damp[k] = 0.0f; tmp[k] = 0.0f;
        }
        age = 0.0f; n = 0;
    }

    // once per control block of `block` samples. tilt -1..1, oddEven -1..1, stretch -1..1, decay 0..1
    void control(const float* spectrum, float hz, float sr, int parts, float tilt, float oddEven, float stretch, float decay, int block)
    {
        static const float* lg = [] {
            static float t[kAddParts];
            for (int k = 0; k < kAddParts; ++k) t[k] = std::log2((float)(k + 1));
            return t;
        }();
        const float invBlock = 1.0f / (float)block;
        n = clampv(parts, 1, kAddParts);
        const float expo = 1.0f + 0.22f * stretch;                         // partial k at f0 * k^expo
        const float tiltExp = tilt * 1.5f;
        const float oddG = oddEven > 0.0f ? 1.0f : 1.0f + oddEven;         // +1 = odd only, -1 = even only (above the first)
        const float evenG = oddEven > 0.0f ? 1.0f - oddEven : 1.0f;
        const float rate = decay * decay * 6.0f;                            // per-second loss per partial number
        float norm = 0.0f;
        float tgt[kAddParts];
        for (int k = 0; k < n; ++k)
        {
            const float h = (float)(k + 1);
            const float fk = hz * (expo == 1.0f ? h : fastExp2(expo * lg[k]));
            float a = spectrum[k] * (tiltExp == 0.0f ? 1.0f : fastExp2(tiltExp * lg[k]));
            if (k > 0) a *= (k & 1) ? evenG : oddG;
            if (fk > 0.45f * sr) a = 0.0f;
            else if (fk > 0.36f * sr) a *= (0.45f * sr - fk) / (0.09f * sr);
            norm += a * a;
            if (rate > 0.0f && k > 0) a *= fastExp2(-rate * (h - 1.0f) * age * 1.4427f);   // e^(-rate (h-1) t)
            tgt[k] = a;
            e[k] = 2.0f * fastSin01(0.5f * clampv(fk / sr, 0.0f, 0.5f));
        }
        const float g = norm > 1e-9f ? 0.7f / std::sqrt(norm) : 0.0f;
        for (int k = 0; k < n; ++k) damp[k] = (tgt[k] * g - amp[k]) * invBlock;
        for (int k = n; k < kAddParts; ++k) { damp[k] = -amp[k] * invBlock; e[k] = 0.0f; }
        age += (float)block / sr;
    }

    inline float tick()
    {
        // written so the compiler can vectorise across the partials
        for (int k = 0; k < kAddParts; ++k)
        {
            x[k] += e[k] * y[k];
            y[k] -= e[k] * x[k];
            amp[k] += damp[k];
            tmp[k] = x[k] * amp[k];
        }
        float s = 0.0f;
        for (int k = 0; k < kAddParts; k += 4) s += (tmp[k] + tmp[k + 1]) + (tmp[k + 2] + tmp[k + 3]);
        return s;
    }

    // the coupled form drifts in amplitude when its frequency is swept a long way: pull it back now and then
    void renormalise()
    {
        for (int k = 0; k < kAddParts; ++k)
        {
            const float m = x[k] * x[k] + y[k] * y[k];
            if (m > 1.3f || m < 0.7f) { const float g = 1.0f / std::sqrt(m > 1e-12f ? m : 1.0f); x[k] *= g; y[k] *= g; }
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Resonator: the voice's sources excite either a string (Karplus-Strong loop) or a modal body (ten band-pass
// resonators on a partial series that Structure stretches from harmonic towards bars and bells).
// ---------------------------------------------------------------------------------------------------------------
constexpr int kResModes = 10;
constexpr int kResBuf = 4096;
enum ResModel { kResString = 0, kResModal, kNumResModels };

struct Resonator
{
    // modal
    float ic1[kResModes], ic2[kResModes], a1[kResModes], a2[kResModes], a3[kResModes], gn[kResModes];
    int modes = 0;
    // string
    float buf[kResBuf];
    int w = 0;
    float delay = 100.0f, lp = 0.0f, lpc = 0.5f, fbk = 0.9f, combDelay = 0.0f, combAmt = 0.0f, dc = 0.0f;
    float outGain = 1.0f;
    int model = kResString;

    void reset()
    {
        std::memset(ic1, 0, sizeof(ic1)); std::memset(ic2, 0, sizeof(ic2));
        std::memset(buf, 0, sizeof(buf));
        w = 0; lp = 0.0f; dc = 0.0f;
    }

    // once per control block; structure, bright, decay 0..1
    void control(int mdl, float hz, float sr, float structure, float bright, float decay)
    {
        model = mdl;
        hz = clampv(hz, 16.0f, 0.3f * sr);
        if (mdl == kResModal)
        {
            // partial series: below 0.25 squeezed, 0.25 harmonic, above it stretched (bars, plates, bells)
            float stiff = structure < 0.25f ? -(0.25f - structure) * 0.16f
                                            : (structure - 0.25f) * (structure - 0.25f) * 1.6f + (structure - 0.25f) * 0.12f;
            const float q0 = 12.0f * fastExp2(decay * 8.2f);                // 12 .. ~3500
            const float loss = 0.35f + 0.6f * bright * (2.0f - bright);     // Q of each mode relative to the one below
            float stretch = 1.0f, q = q0, tilt = 1.0f;
            modes = 0;
            float sum = 0.0f;
            for (int m = 0; m < kResModes; ++m)
            {
                const float f = hz * (float)(m + 1) * stretch;
                if (f > 0.42f * sr || f < 5.0f) { a1[m] = a2[m] = a3[m] = 0.0f; gn[m] = 0.0f; }
                else
                {
                    const float g = tptG(f, sr);
                    const float k = 1.0f / std::fmax(q, 0.6f);
                    a1[m] = 1.0f / (1.0f + g * (g + k));
                    a2[m] = g * a1[m];
                    a3[m] = g * a2[m];
                    gn[m] = tilt * k * std::sqrt(std::fmax(q, 1.0f)) * 0.5f;   // band-pass peak 1/k: level tracks sqrt(Q)
                    sum += tilt;
                    modes = m + 1;
                }
                stretch += stiff;
                if (stretch < 0.1f) stretch = 0.1f;
                stiff *= stiff < 0.0f ? 0.93f : 0.98f;
                q *= loss;
                tilt *= 0.55f + 0.45f * bright;
            }
            outGain = sum > 0.0f ? 1.6f / std::sqrt(sum) : 0.0f;
        }
        else
        {
            const float period = sr / hz;
            lpc = clampv(0.08f + 0.92f * bright * bright, 0.02f, 1.0f);
            // phase delay of the loop's one-pole at the fundamental, so the string stays in tune as it darkens
            const float wn = kTwoPi * hz / sr;
            const float pd = std::atan2((1.0f - lpc) * std::sin(wn), 1.0f - (1.0f - lpc) * std::cos(wn)) / wn;
            delay = clampv(period - pd, 2.0f, (float)kResBuf - 4.0f);
            const float t60 = 0.05f * fastExp2(decay * 8.0f);                // 50 ms .. 12.8 s
            fbk = clampv(fastExp2(-9.966f * period / (t60 * sr)), 0.0f, 0.9995f);   // 10^(-3 period / t60)
            // Structure: where the string is "picked up" (a comb across the output)
            combAmt = clampv(structure * 3.0f, 0.0f, 0.95f);
            combDelay = clampv(period * (0.5f - 0.44f * structure), 1.0f, (float)kResBuf - 4.0f);
            outGain = 0.5f * (1.0f - 0.75f * fbk * fbk) + 0.12f;
        }
    }

    inline float readAt(float d) const
    {
        const float rp = (float)w - d + (float)kResBuf;
        const int i = (int)rp;
        const float t = rp - (float)i;
        const int m = kResBuf - 1;
        return hermite(buf[(i - 1) & m], buf[i & m], buf[(i + 1) & m], buf[(i + 2) & m], t);
    }

    inline float tick(float in)
    {
        if (model == kResModal)
        {
            // every mode is on its own, so the loop can be vectorised; the sum is taken afterwards
            float t[kResModes];
            for (int m = 0; m < kResModes; ++m)
            {
                const float v3 = in - ic2[m];
                const float v1 = a1[m] * ic1[m] + a2[m] * v3;
                const float v2 = ic2[m] + a2[m] * ic1[m] + a3[m] * v3;
                ic1[m] = 2.0f * v1 - ic1[m];
                ic2[m] = 2.0f * v2 - ic2[m];
                t[m] = gn[m] * v1;
            }
            // a struck body is quiet next to a driven one: lift it, and let a driven one round off instead of clipping
            return softSat(((t[0] + t[1]) + (t[2] + t[3]) + (t[4] + t[5]) + (t[6] + t[7]) + (t[8] + t[9])) * outGain * 5.0f);
        }
        const float s = readAt(delay);
        lp += lpc * (s - lp);
        float fb = lp * fbk;
        dc += 0.0008f * (fb - dc);                       // keep DC out of the loop
        fb -= dc;
        buf[w] = softSat(in * 1.6f + fb);
        float out = s;
        if (combAmt > 0.0f) out -= combAmt * readAt(combDelay);
        w = (w + 1) & (kResBuf - 1);
        return softSat(out * outGain * 2.4f);
    }
};

} // namespace gr

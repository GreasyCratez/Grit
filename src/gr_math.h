// gr_math.h - small maths for Grit: fast approximations, tables, random numbers, smoothing.
// SPDX-License-Identifier: MIT
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

namespace gr {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr int kCtl = 32;                 // control block: modulation is worked out every 32 samples

template <typename T> inline T clampv(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }

// tanh, good to about 0.0005 over +-4, clamped beyond (Pade 5/4 would cost a divide more)
inline float fastTanh(float x)
{
    if (x < -4.0f) return -1.0f;
    if (x > 4.0f) return 1.0f;
    const float x2 = x * x;
    return x * (10395.0f + x2 * (1260.0f + x2 * 21.0f)) / (10395.0f + x2 * (4725.0f + x2 * (210.0f + x2)));
}

// A cheaper soft clipper for inner loops: x / (1 + |x|) family, unity slope at 0, limit +-1
inline float softSat(float x)
{
    const float a = x < 0.0f ? -x : x;
    return x * (1.0f + 0.5f * a) / (1.0f + a + 0.5f * a * a);
}

// 2^x for x in about -16..16 (table for the fraction, exact shift for the integer part)
struct Exp2Table
{
    float frac[1025];
    Exp2Table() { for (int i = 0; i <= 1024; ++i) frac[i] = std::pow(2.0f, (float)i / 1024.0f); }
};
inline const Exp2Table& exp2Table() { static const Exp2Table* t = new Exp2Table(); return *t; }   // never destroyed
inline float fastExp2(float x)
{
    x = clampv(x, -60.0f, 60.0f);
    int xi = (int)x;
    if ((float)xi > x) --xi;                // floor, without a library call
    const float f = (x - (float)xi) * 1024.0f;
    int i = (int)f;
    if (i > 1023) i = 1023;
    const Exp2Table& t = exp2Table();
    const float m = t.frac[i] + (t.frac[i + 1] - t.frac[i]) * (f - (float)i);
    const uint32_t bits = (uint32_t)(xi + 127) << 23;      // 2^xi as a float
    float p;
    std::memcpy(&p, &bits, 4);
    return m * p;
}
inline float semiToRatio(float semis) { return fastExp2(semis * (1.0f / 12.0f)); }
inline float midiToHz(float note) { return 440.0f * fastExp2((note - 69.0f) * (1.0f / 12.0f)); }
inline float dbToLin(float db) { return fastExp2(db * 0.16609640474f); }

// sine table, 1024 points + guard, phase 0..1
struct SinTable
{
    float s[1025];
    SinTable() { for (int i = 0; i <= 1024; ++i) s[i] = std::sin(kTwoPi * (float)i / 1024.0f); }
};
inline const SinTable& sinTable() { static const SinTable* t = new SinTable(); return *t; }
inline float fastSin01(float ph)          // ph in turns, any value
{
    int k = (int)ph;
    if ((float)k > ph) --k;                 // floor, without a library call
    ph -= (float)k;
    const float f = ph * 1024.0f;
    int i = (int)f;
    if (i > 1023) i = 1023;                 // the fraction can round up to 1
    const SinTable& t = sinTable();
    return t.s[i] + (t.s[i + 1] - t.s[i]) * (f - (float)i);
}

struct Rng
{
    uint32_t s = 0x1234567u;
    void seed(uint32_t v) { s = v ? v : 0x9E3779B9u; }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }       // 0..1
    float bip() { return uni() * 2.0f - 1.0f; }                              // -1..1
};

// one-pole smoother with a time constant
struct Smooth
{
    float y = 0.0f, a = 1.0f;
    void setTime(float seconds, float rate) { a = seconds <= 0.0f ? 1.0f : 1.0f - std::exp(-1.0f / (seconds * rate)); }
    void snap(float v) { y = v; }
    float tick(float target) { y += a * (target - y); return y; }
};

// first-order DC blocker
struct DcBlock
{
    float x1 = 0.0f, y1 = 0.0f, r = 0.999f;
    void setHz(float hz, float sr) { r = 1.0f - kTwoPi * hz / sr; }
    float tick(float x) { const float y = x - x1 + r * y1; x1 = x; y1 = y; return y; }
    void reset() { x1 = y1 = 0.0f; }
};

// polyBLEP residual for a unit step: t = phase after the step / phase increment (0..1) for the sample after the
// step, or (phase - 1) / increment (-1..0) for the sample before it
inline float polyBlep(float t)
{
    if (t >= 0.0f && t < 1.0f) return -0.5f * (1.0f - t) * (1.0f - t);
    if (t > -1.0f && t < 0.0f) return 0.5f * (1.0f + t) * (1.0f + t);
    return 0.0f;
}

// 4-point Hermite interpolation (y at -1, 0, 1, 2; t 0..1 between y0 and y1)
inline float hermite(float ym1, float y0, float y1, float y2, float t)
{
    const float c0 = y0;
    const float c1 = 0.5f * (y1 - ym1);
    const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
    return ((c3 * t + c2) * t + c1) * t + c0;
}

// 0..100 -> seconds, the usual synth envelope curve: 1 ms .. ~20 s
inline float envSeconds(float v) { return 0.001f * fastExp2(v * 0.1429f); }      // 2^(14.29) = 20000

// TPT (zero-delay) integrator gain for a cutoff in Hz: g = tan(pi f / fs)
inline float tptG(float hz, float sr)
{
    const float x = clampv(hz / sr, 0.00002f, 0.49f) * kPi;
    // tan(x) by its [5/4] Pade approximant, within 0.1 % up to 0.49 pi
    const float x2 = x * x;
    return x * (1.0f - x2 * (1.0f / 9.0f) + x2 * x2 * (1.0f / 945.0f)) / (1.0f - x2 * (4.0f / 9.0f) + x2 * x2 * (1.0f / 63.0f));
}

} // namespace gr

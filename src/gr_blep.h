// gr_blep.h - the converter's staircase and the sampling instant, done the way an analog path would show them.
// SPDX-License-Identifier: MIT
//
// Both tables come from one idea, a Kaiser-windowed sinc:
//
//   StepTable   a converter that holds a value and then jumps to the next one makes a step at a moment that lies
//               between two host samples. Put in as a plain jump (or with the usual two-sample polyBLEP) that step
//               folds everything above 22 kHz back into the sound as false tones at -17 .. -35 dB, and dulls the top
//               octave by several dB. No sampler did that: what its converter makes above 22 kHz just goes up, out of
//               hearing. Here every step is a 16-tap band-limited one, so what is left below 22 kHz is what the real
//               output carried: the images, at their real level, and the gentle sin(x)/x droop of the hold.
//   SincTable   the value of a signal between its samples: 8 points for the machines that interpolate well (and
//               Clean), more for taking a sample in (an ADC looks at the continuous signal, not at an interpolation).
//
// The tables are built once, off the audio thread (Synth::prepare touches them).
#pragma once
#include "gr_math.h"

#include <cmath>
#include <cstring>

namespace gr {

inline double besselI0(double x)
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 40; ++k) { term *= (x * 0.5 / k) * (x * 0.5 / k); sum += term; if (term < 1e-14 * sum) break; }
    return sum;
}
// windowed sinc at t samples from its middle, `half` samples to each side, `cut` = 1 for a cutoff at half the rate
inline double kaiserSinc(double t, double half, double beta, double cut)
{
    const double u = t / half;
    if (u <= -1.0 || u >= 1.0) return 0.0;
    const double x = (double)kPi * t * cut;
    const double s = std::fabs(x) < 1e-9 ? 1.0 : std::sin(x) / x;
    return s * cut * besselI0(beta * std::sqrt(1.0 - u * u)) / besselI0(beta);
}

constexpr int kStepTaps = 16, kStepPhases = 64;
struct StepTable
{
    // the step's distance from its final value, -1 .. 0 (c), and the way to the next phase (d)
    float c[kStepPhases][kStepTaps], d[kStepPhases][kStepTaps];
    StepTable()
    {
        constexpr int sub = 4;                                     // integration points per phase
        constexpr int n = kStepTaps * kStepPhases * sub;
        static double s[(size_t)n + 1];
        const double half = 0.5 * kStepTaps, dt = (double)kStepTaps / n;
        s[0] = 0.0;
        double prev = 0.0;
        for (int i = 1; i <= n; ++i)
        {
            const double v = kaiserSinc((double)i * dt - half, half, 6.5, 0.96);
            s[i] = s[i - 1] + 0.5 * (v + prev) * dt;
            prev = v;
        }
        auto at = [&](int phase, int tap) { const int k = (tap * kStepPhases + phase) * sub; return s[k > n ? n : k] / s[n] - 1.0; };
        for (int p = 0; p < kStepPhases; ++p)
            for (int j = 0; j < kStepTaps; ++j) { c[p][j] = (float)at(p, j); d[p][j] = (float)(at(p + 1, j) - at(p, j)); }
    }
};
inline const StepTable& stepTable() { static const StepTable* t = new StepTable(); return *t; }     // never destroyed

constexpr int kSincTaps = 8, kSincPhases = 128;
struct SincTable
{
    float c[kSincPhases][kSincTaps], d[kSincPhases][kSincTaps];
    SincTable()
    {
        for (int p = 0; p < kSincPhases; ++p)
        {
            double a[kSincTaps], b[kSincTaps], sa = 0.0, sb = 0.0;
            for (int j = 0; j < kSincTaps; ++j)
            {
                a[j] = kaiserSinc((double)p / kSincPhases + 3.0 - j, 4.0, 5.0, 1.0); sa += a[j];
                b[j] = kaiserSinc((double)(p + 1) / kSincPhases + 3.0 - j, 4.0, 5.0, 1.0); sb += b[j];
            }
            for (int j = 0; j < kSincTaps; ++j) { c[p][j] = (float)(a[j] / sa); d[p][j] = (float)(b[j] / sb - a[j] / sa); }
        }
    }
};
inline const SincTable& sincTable() { static const SincTable* t = new SincTable(); return *t; }

// The output of a hold converter, one control block at a time. The steps come out half a table (8 samples) late.
struct StepBuf
{
    float r[kCtl + kStepTaps];
    float held = 0.0f;
    int tail = 0;                                                  // samples until everything put in has come out
    StepBuf() { reset(); }
    void reset() { std::memset(r, 0, sizeof(r)); held = 0.0f; tail = 0; }
    bool quiet() const { return held == 0.0f && tail <= 0; }
    // the converter jumped to `v`, `t` (0..1) of a sample before output sample i
    inline void step(const StepTable& tb, int i, float t, float v)
    {
        const float h = v - held;
        if (h == 0.0f) return;
        held = v;
        const float x = t * (float)kStepPhases;
        int p = (int)x;
        if (p > kStepPhases - 1) p = kStepPhases - 1;
        const float a = x - (float)p;
        const float* c = tb.c[p];
        const float* d = tb.d[p];
        float* o = r + i;
        for (int j = 0; j < kStepTaps; ++j) o[j] += h * (c[j] + a * d[j]);
        tail = i + kStepTaps;
    }
    inline float out(int i) const { return held + r[i]; }
    void end(int m)
    {
        std::memmove(r, r + m, sizeof(float) * (size_t)(kCtl + kStepTaps - m));
        std::memset(r + kCtl + kStepTaps - m, 0, sizeof(float) * (size_t)m);
        tail = tail > m ? tail - m : 0;
    }
};

} // namespace gr

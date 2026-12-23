// gr_filters.h - the voice filter: one model per classic sampler, each with low-pass, band-pass and high-pass.
// SPDX-License-Identifier: MIT (the Ensoniq pole chain follows MAME es5506.cpp, BSD-3-Clause, see below)
//
// What each model is, and where the facts come from (docs/FILTERS.md has the sources and what is a guess):
//
//   Mirage   Curtis CEM3328, one per voice: four gm-C low-pass stages in a row with voltage-controlled feedback.
//            The Mirage grounds the resonance-compensation pin of the chip, so the passband drops as Q rises (up to
//            12 dB); the stages take a very small signal (1 % THD at full level) and the feedback path has its own
//            limiter, which is why it sweeps so smoothly and never barks. Resonance follows the "reverse audio
//            taper" of the chip and stops just short of oscillation, like the 0-40 of the front panel. A 16 kHz RC
//            sits in front of it. Built as a zero-delay (Zavalishin TPT) ladder with a tanh at every stage;
//            constants from the CEM3328 datasheet and the Mirage schematic as worked out in MAME cem3328.cpp /
//            va_vcf.cpp / enmirage.cpp (BSD-3-Clause; no code copied).
//   SP-1200  SSM2044 (the Rossum "improved ladder") on the first two outputs of the SP-1200: four real poles, each
//            dy/dt = wc (tanh(x) - tanh(y)) as the ladder of the patent reduces to (the machine feeds it only
//            +-15 mV, so it is nearly clean until Drive pushes it), no passband make-up, a 22.6 kHz pole after it. The SP-1200 leaves the Q pin of the chip on a test point; here
//            Resonance drives it, up to oscillation as the datasheet describes.
//   S950     MF6CN-50 switched-capacitor sixth-order Butterworth low-pass, 36 dB/octave: the voice filter of the
//            S950 and S900 and the FILTER knob of the S612 (same chip). The cutoff is the clock / 49.27 and the
//            clock is 4 MHz / N, so the top of the sweep moves in steps (20.3, 16.2, 13.5, 11.6, 10.1 kHz...). A
//            trace of the clock leaks through when it falls into the audio band. No resonance on the original
//            (Resonance here raises the Q of its last section: an addition of Grit).
//   MPC3000  the per-voice digital 12 dB/octave resonant low-pass: a state-variable filter whose resonance has 16
//            steps (Q 1 .. 16).
//   ASR-10   the Ensoniq DOC II / OTIS / OTTO filter of the EPS, EPS-16+ and ASR-10: four one-pole stages in
//            integer arithmetic with 12-bit coefficients, no resonance. Low-pass = 2LP+2LP, band-pass = 2LP+2HP,
//            high-pass = the two high-pass poles alone. Resonance has no meaning on the original; here it moves
//            the second filter (F2) relative to the first.
//   TX16W    a 32-tap FIR whose 12-bit coefficient table is swapped as the cutoff moves, without smoothing: weak,
//            stepped, and unlike anything else.
//   FZ-1     MB87186 switched-capacitor two-pole, Q 0.71 - 10.9 in 32 steps, with the soft overload of the chip.
//   S-10     the S-10 has no playback filter; this is its offline "Digital Filter" (sharp, 24 dB), whose result is
//            stored back at 12 bits.
//   SP-303   "Filter + Drive": a digital four-pole resonant low-pass after an overdrive.
#pragma once
#include "gr_math.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace gr {

enum FilterType { kFltOff = 0, kFltMirage, kFltSP1200, kFltS950, kFltMPC3000, kFltASR, kFltTX16W, kFltFZ1, kFltS10,
                  kFltSP303, kNumFilterTypes };
enum FilterMode { kFmLP = 0, kFmBP, kFmHP, kNumFilterModes };

struct FilterInfo { float minHz, maxHz; bool resonance; };
inline const FilterInfo& filterInfo(int type)
{
    static const FilterInfo info[kNumFilterTypes] = {
        {20.0f, 20000.0f, false},      // off
        {20.0f, 15000.0f, true},       // Mirage: manual "50 Hz to 15 kHz"; the DAC reaches lower
        {20.0f, 18000.0f, true},       // SP-1200 SSM2044
        {20.0f, 20296.0f, false},      // S950 / S612 MF6: 4 MHz / (49.27 * 4) at the top
        {70.0f, 20000.0f, true},       // MPC3000: "about 70 Hz" to open
        {18.0f, 16000.0f, false},      // ASR-10
        {300.0f, 14000.0f, true},      // TX16W
        {20.0f, 20000.0f, true},       // FZ-1
        {100.0f, 10000.0f, true},      // S-10: 0.1 - 10 kHz
        {50.0f, 18000.0f, true},       // SP-303
    };
    return info[clampv(type, 0, kNumFilterTypes - 1)];
}

struct FilterSetup
{
    int type = kFltOff, mode = kFmLP;
    float hz = 20000.0f;     // after envelope, key follow and modulation
    float res = 0.0f;        // 0..1
    float drive = 0.0f;      // 0..1
    float sr = 44100.0f;
};

// tanh for small signals without a divide: x - x^3/3 (the first two terms of tanh), flat beyond +-1.
// Exact to 1 % up to |x| = 0.5, which is where a gm cell fed at its rated level works.
inline float tanhSmall(float x)
{
    x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
    return x - x * x * x * (1.0f / 3.0f);
}

// tanh for the stages of a ladder that is driven hard: within 2.5 % everywhere, exactly +-1 from +-3 on
inline float tanhStage(float x)
{
    x = x > 3.0f ? 3.0f : (x < -3.0f ? -3.0f : x);
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

struct VoiceFilter
{
    // ---- state
    float s[4];                  // ladder stages
    float th[4], yp[4];          // Curtis: tanh of each stage output and that output, one sample ago
    float rc;                    // Mirage input RC / SP-1200 output pole
    float clkPh;                 // MF6 clock feedthrough
    float ic[6];                 // three state-variable sections
    int32_t ep[4], epp[4];       // Ensoniq poles and their previous values
    float bz[8];                 // two biquads, transposed direct form II
    float firBuf[32];
    int firPos;
    // ---- coefficients
    int type, mode;
    float alpha, alpha0, g4, k, beta[4], mix[5], pre, post, comp, rcA, clkInc;
    float a1[3], a2[3], a3[3], kq[3];
    int32_t k1, k2;
    float bq[2][5];
    float fir[32];
    int firStep, firMode, firRes;
    float lastHz, lastRes;
    Rng rng;

    void reset()
    {
        clearState();
        firStep = -1; firMode = -1; firRes = -1;
        type = kFltOff; mode = kFmLP;
        alpha = alpha0 = g4 = 0.0f; k = 0.0f; pre = post = 1.0f; comp = 1.0f; rcA = 1.0f; clkInc = 0.0f;
        std::memset(beta, 0, sizeof(beta)); std::memset(mix, 0, sizeof(mix));
        std::memset(a1, 0, sizeof(a1)); std::memset(a2, 0, sizeof(a2)); std::memset(a3, 0, sizeof(a3));
        std::memset(kq, 0, sizeof(kq));
        k1 = k2 = 0;
        std::memset(bq, 0, sizeof(bq));
        std::memset(fir, 0, sizeof(fir));
        lastHz = -1.0f; lastRes = -1.0f;
        rng.seed(0x51F7u);
    }

    void clearState()
    {
        std::memset(s, 0, sizeof(s)); std::memset(th, 0, sizeof(th)); std::memset(yp, 0, sizeof(yp));
        rc = 0.0f; clkPh = 0.0f;
        std::memset(ic, 0, sizeof(ic));
        std::memset(ep, 0, sizeof(ep)); std::memset(epp, 0, sizeof(epp));
        std::memset(bz, 0, sizeof(bz));
        std::memset(firBuf, 0, sizeof(firBuf)); firPos = 0;
    }

    // ------------------------------------------------------------------------------------------------------
    // control rate
    // ------------------------------------------------------------------------------------------------------
    void control(const FilterSetup& f)
    {
        if (f.type != type || f.mode != mode)
        {
            // a new model starts from rest (its state means nothing to the next one)
            clearState();
            firStep = -1; lastHz = -1.0f;
            type = f.type; mode = f.mode;
        }
        const FilterInfo& fi = filterInfo(type);
        float hz = clampv(f.hz, fi.minHz, std::fmin(fi.maxHz, 0.46f * f.sr));
        const float res = clampv(f.res, 0.0f, 1.0f);
        const float drv = clampv(f.drive, 0.0f, 1.0f);
        switch (type)
        {
            case kFltMirage:
                // 1 % THD at full level: full scale sits at ~0.31 of the tanh; no bass compensation; the taper is
                // k = 4 (1 - (1 - v)^2), and the panel stops just short of oscillation
                ladder(hz, f.sr, 3.85f * (1.0f - (1.0f - res) * (1.0f - res)), 0.0f, 0.31f * (1.0f + 7.0f * drv * drv));
                rcA = 1.0f - std::exp(-kTwoPi * 16000.0f / f.sr);
                break;
            case kFltSP1200:
                // +-15 mV at a pair that clips at +-50 mV: full scale at ~0.29 of the tanh; oscillation at k = 4
                ladder(hz, f.sr, 4.08f * res, 0.0f, 0.29f * (1.0f + 9.0f * drv * drv));
                rcA = 1.0f - std::exp(-kTwoPi * 22600.0f / f.sr);
                break;
            case kFltSP303:
                ladder(hz, f.sr, 3.95f * res, 1.0f, 0.4f * (1.0f + 31.0f * drv * drv));
                break;
            case kFltS950:
            {
                // Butterworth: Q = 1 / (2 cos(pi/12)), 1 / (2 cos(3 pi/12)), 1 / (2 cos(5 pi/12))
                static const float q6[3] = {0.5176f, 0.7071f, 1.9319f};
                // the clock is 4 MHz / N (whole N), the corner is the clock / 49.27
                const float nDiv = std::floor(4.0e6f / (49.27f * hz) + 0.5f);
                hz = 4.0e6f / (49.27f * std::fmax(nDiv, 4.0f));
                const float clk = 49.27f * hz;
                clkInc = clk < 0.45f * f.sr ? clk / f.sr : 0.0f;                    // audible only with the filter nearly shut
                const float g = tptG(std::fmin(hz, 0.46f * f.sr), f.sr);
                for (int i = 0; i < 3; ++i)
                {
                    float q = q6[i];
                    if (mode == kFmBP) q = 1.0f + 5.0f * res;
                    else if (i == 2) q *= 1.0f + 5.0f * res * res;                  // an addition: the original has none
                    kq[i] = 1.0f / q;
                    a1[i] = 1.0f / (1.0f + g * (g + kq[i]));
                    a2[i] = g * a1[i];
                    a3[i] = g * a2[i];
                }
                pre = 0.7f * (1.0f + 5.0f * drv * drv);
                post = 1.0f / pre;
                break;
            }
            case kFltMPC3000:
            case kFltFZ1:
            {
                const float g = tptG(hz, f.sr);
                // FZ-1: Q 0.71 .. 10.9 in 32 steps (5-bit); MPC3000: 4-bit register, damping 1 - R/16
                float q;
                if (type == kFltFZ1) q = 0.71f + std::floor(res * 31.0f + 0.5f) * (10.9f - 0.71f) / 31.0f;
                else q = 1.0f / (1.0f - std::floor(res * 15.0f + 0.5f) / 16.0f);
                kq[0] = 1.0f / q;
                a1[0] = 1.0f / (1.0f + g * (g + kq[0]));
                a2[0] = g * a1[0];
                a3[0] = g * a2[0];
                pre = type == kFltFZ1 ? 0.6f * (1.0f + 9.0f * drv * drv) : 1.0f + 3.0f * drv;
                post = 1.0f / pre;
                break;
            }
            case kFltASR:
            {
                // K = 1 - exp(-2 pi fc / fs), 12 bits; the high-pass pole is (1 + K2) / 2, so it cannot go above
                // about a ninth of the sample rate (as on the chip)
                const float sr = f.sr;
                auto kOf = [sr](float fc) { return clampv((int)((1.0f - std::exp(-kTwoPi * fc / sr)) * 4096.0f), 1, 4095); };
                auto k2Hp = [sr](float fc) {
                    const float p = clampv(std::exp(-kTwoPi * fc / sr), 0.5f, 0.99976f);
                    return clampv((int)((2.0f * p - 1.0f) * 4096.0f), 0, 4095);
                };
                if (mode == kFmLP) { k1 = kOf(hz); k2 = kOf(std::fmin(hz * fastExp2(3.0f * res), 0.45f * sr)); }
                else if (mode == kFmBP) { k1 = kOf(hz); k2 = k2Hp(hz * fastExp2(-4.0f * (1.0f - res))); }
                else { k1 = 4095; k2 = k2Hp(hz); }
                k1 <<= 4; k2 <<= 4;                           // the registers are 16 bits, the top 12 used
                pre = 1.0f + 3.0f * drv;
                break;
            }
            case kFltTX16W:
            {
                // 100 cutoff steps per table, 8 peak levels; a new table replaces the old one at once
                const float span = std::log2(fi.maxHz / fi.minHz);
                const int step = clampv((int)(std::log2(hz / fi.minHz) / span * 99.0f + 0.5f), 0, 99);
                const int rs = (int)(res * 7.0f + 0.5f);
                if (step != firStep || mode != firMode || rs != firRes)
                {
                    firStep = step; firMode = mode; firRes = rs;
                    designFir(fi.minHz * fastExp2(span * (float)step / 99.0f), f.sr, (float)rs / 7.0f);
                }
                pre = 1.0f + 3.0f * drv;
                break;
            }
            case kFltS10:
            {
                if (hz != lastHz || res != lastRes)
                {
                    const float q = 0.7071f * fastExp2(res * 3.8f);
                    const float w = hz / f.sr;
                    const float sn = fastSin01(w), cs = fastSin01(w + 0.25f);
                    for (int sec = 0; sec < 2; ++sec)
                    {
                        const float qs = mode == kFmBP ? q : (sec == 0 ? 0.5412f : 1.3066f * (q / 0.7071f));
                        const float al = sn / (2.0f * qs);
                        const float a0 = 1.0f + al;
                        float b0, b1, b2;
                        if (mode == kFmLP) { b1 = 1.0f - cs; b0 = b2 = 0.5f * b1; }
                        else if (mode == kFmHP) { b1 = -(1.0f + cs); b0 = b2 = 0.5f * (1.0f + cs); }
                        else { b0 = al; b1 = 0.0f; b2 = -al; }
                        bq[sec][0] = b0 / a0; bq[sec][1] = b1 / a0; bq[sec][2] = b2 / a0;
                        bq[sec][3] = -2.0f * cs / a0; bq[sec][4] = (1.0f - al) / a0;
                    }
                }
                pre = 1.0f + 3.0f * drv;
                break;
            }
            default:
                break;
        }
        lastHz = hz; lastRes = res;
    }

    // ------------------------------------------------------------------------------------------------------
    // audio rate, in place
    // ------------------------------------------------------------------------------------------------------
    void process(float* x, int n)
    {
        switch (type)
        {
            case kFltMirage:
                for (int i = 0; i < n; ++i)
                {
                    rc += rcA * (x[i] - rc);
                    x[i] = curtisTick(rc);
                }
                break;
            case kFltSP1200:
                for (int i = 0; i < n; ++i)
                {
                    rc += rcA * (ssmTick(x[i]) - rc);
                    x[i] = rc;
                }
                break;
            case kFltSP303:
                for (int i = 0; i < n; ++i) x[i] = ladderTick(x[i]);
                break;
            case kFltS950:
                for (int i = 0; i < n; ++i)
                {
                    float v = softSat(x[i] * pre * 0.5f) * 2.0f;
                    for (int sct = 0; sct < 3; ++sct) v = svfTick(sct, v);
                    if (clkInc > 0.0f)
                    {
                        // clock feedthrough: 30 mV p-p on a few volts of signal, about -50 dB
                        clkPh += clkInc;
                        if (clkPh >= 1.0f) clkPh -= 1.0f;
                        v += 0.003f * pre * (clkPh < 0.5f ? 1.0f : -1.0f);
                    }
                    x[i] = v * post;
                }
                break;
            case kFltMPC3000:
                for (int i = 0; i < n; ++i) x[i] = svfTick(0, clampv(x[i] * pre, -2.0f, 2.0f)) * post;
                break;
            case kFltFZ1:
                for (int i = 0; i < n; ++i) x[i] = fastTanh(svfTick(0, fastTanh(x[i] * pre)) * 0.8f) * 1.25f * post;
                break;
            case kFltASR:
                for (int i = 0; i < n; ++i) x[i] = ensoniqTick(x[i]);
                break;
            case kFltTX16W:
                for (int i = 0; i < n; ++i)
                {
                    firBuf[firPos] = clampv(x[i] * pre, -2.0f, 2.0f);
                    float acc = 0.0f;
                    int p = firPos;
                    for (int t = 0; t < 32; ++t) { acc += fir[t] * firBuf[p]; p = (p - 1) & 31; }
                    firPos = (firPos + 1) & 31;
                    x[i] = acc / pre;
                }
                break;
            case kFltS10:
                for (int i = 0; i < n; ++i)
                {
                    float v = clampv(x[i] * pre, -2.0f, 2.0f);
                    for (int sec = 0; sec < (mode == kFmBP ? 1 : 2); ++sec)
                    {
                        const float* c = bq[sec];
                        float* z = bz + sec * 2;
                        const float y = c[0] * v + z[0];
                        z[0] = c[1] * v - c[3] * y + z[1];
                        z[1] = c[2] * v - c[4] * y;
                        v = y;
                    }
                    // written back to 12-bit memory, with the noise a real converter would add
                    v = std::floor(v * 2048.0f + 0.5f + 0.4f * rng.bip()) * (1.0f / 2048.0f);
                    x[i] = v / pre;
                }
                break;
            default:
                break;
        }
    }

private:
    // four-pole zero-delay ladder. kk = feedback (4 = oscillation), cmp = how much of the passband loss is made up
    // (0 none .. 1 all), drv = signal level at the nonlinearity
    void ladder(float hz, float sr, float kk, float cmp, float drv)
    {
        const float g = tptG(hz, sr);
        alpha = g / (1.0f + g);
        const float gp = 1.0f / (1.0f + g);
        beta[0] = alpha * alpha * alpha * gp;
        beta[1] = alpha * alpha * gp;
        beta[2] = alpha * gp;
        beta[3] = gp;
        k = kk;
        g4 = alpha * alpha * alpha * alpha;
        alpha0 = 1.0f / (1.0f + k * g4);
        comp = 1.0f + cmp * k;
        pre = drv; post = 1.0f / drv;
        // outputs by mixing the stages (the Xpander trick): u, y1, y2, y3, y4
        static const float mixes[3][5] = {{0, 0, 0, 0, 1}, {0, 0, 4, -8, 4}, {1, -4, 6, -4, 1}};
        for (int i = 0; i < 5; ++i) mix[i] = mixes[mode][i];
    }

    // The SSM2044: the feedback meets the signal at the input pair, then four stages that each compare the tanh of what
    // comes in with the tanh of what they hold. Quiet signals see a plain four-pole ladder; pushed, every stage bends.
    inline float ssmTick(float x)
    {
        const float sigma = beta[0] * s[0] + beta[1] * s[1] + beta[2] * s[2] + beta[3] * s[3];
        float t = tanhStage((x * pre - k * sigma) * alpha0);
        float out = mix[0] * t;
        for (int i = 0; i < 4; ++i)
        {
            const float ts = th[i] + (s[i] - yp[i]) * (1.0f - th[i] * th[i]);
            const float v = (t - ts) * alpha;
            const float y = v + s[i];
            s[i] = v + y;
            t = tanhStage(y);
            th[i] = t; yp[i] = y;
            out += mix[i + 1] * y;
        }
        return out * post;
    }

    // one nonlinearity where the signal meets the feedback (a digital overdrive: the SP-303)
    inline float ladderTick(float x)
    {
        const float sigma = beta[0] * s[0] + beta[1] * s[1] + beta[2] * s[2] + beta[3] * s[3];
        float u = fastTanh((x * pre * comp - k * sigma) * alpha0);
        float out = mix[0] * u;
        for (int i = 0; i < 4; ++i)
        {
            const float v = (u - s[i]) * alpha;
            u = v + s[i];
            s[i] = v + u;
            out += mix[i + 1] * u;
        }
        return out * post;
    }

    // The CEM3328 as the Mirage wires it. Each gm-C stage is dy/dt = wc (tanh(x) - tanh(y)), so every stage bends
    // a little and none of them alone; the resonance path goes through the limiter of the chip, so a loud peak
    // rounds off instead of taking over. The delay-free loop is solved as a linear ladder first, then the limited
    // feedback is put in its place.
    inline float curtisTick(float x)
    {
        const float sigma = beta[0] * s[0] + beta[1] * s[1] + beta[2] * s[2] + beta[3] * s[3];
        const float in = x * pre;
        const float u0 = (in - k * sigma) * alpha0;
        const float y4 = g4 * u0 + sigma;                          // what the last stage is about to put out
        const float u = in - 0.6f * tanhSmall(k * y4 * (1.0f / 0.6f));
        float out = mix[0] * u;
        float t = tanhSmall(u);
        for (int i = 0; i < 4; ++i)
        {
            // tanh of this stage's state: last sample's tanh(output), moved along its slope to the state
            const float ts = th[i] + (s[i] - yp[i]) * (1.0f - th[i] * th[i]);
            const float v = (t - ts) * alpha;
            const float y = v + s[i];
            s[i] = v + y;
            t = tanhSmall(y);
            th[i] = t; yp[i] = y;
            out += mix[i + 1] * y;
        }
        return out * post;
    }

    inline float svfTick(int i, float x)
    {
        float* c = ic + i * 2;
        const float v3 = x - c[1];
        const float v1 = a1[i] * c[0] + a2[i] * v3;
        const float v2 = c[1] + a2[i] * c[0] + a3[i] * v3;
        c[0] = 2.0f * v1 - c[0];
        c[1] = 2.0f * v2 - c[1];
        if (mode == kFmLP) return v2;
        if (mode == kFmBP) return v1 * kq[i];
        return x - kq[i] * v1 - v2;
    }

    // The ES5505 / ES5506 voice filter, after MAME src/devices/sound/es5506.cpp (BSD-3-Clause, Aaron Giles):
    //   low-pass:  out = K * (in - pole) / 4096 + pole           (truncating integer divide)
    //   high-pass: out = in - prev_in + K * pole / 8192 + pole / 2
    // Poles 1 and 2 are low-pass on K1; poles 3 and 4 are low-pass or high-pass on K2 by mode.
    static inline int32_t lpStage(int32_t in, int32_t kk, int32_t pole) { return ((kk >> 4) * (in - pole)) / 4096 + pole; }
    static inline int32_t hpStage(int32_t in, int32_t kk, int32_t pole, int32_t prev) { return in - prev + ((kk >> 4) * pole) / 8192 + pole / 2; }

    inline float ensoniqTick(float x)
    {
        int32_t smp = (int32_t)(clampv(x * pre, -1.99f, 1.99f) * 65536.0f);         // 18 bits for full scale, as the OTTO keeps
        if (mode != kFmHP)
        {
            smp = lpStage(smp, k1, ep[0]); ep[0] = smp;
            smp = lpStage(smp, k1, ep[1]); epp[1] = ep[1]; ep[1] = smp;
        }
        else { epp[1] = ep[1]; ep[1] = smp; }
        if (mode == kFmLP)
        {
            smp = lpStage(smp, k2, ep[2]); ep[2] = smp;
            smp = lpStage(smp, k2, ep[3]); ep[3] = smp;
        }
        else
        {
            smp = hpStage(smp, k2, ep[2], epp[1]); epp[2] = ep[2]; ep[2] = smp;
            smp = hpStage(smp, k2, ep[3], epp[2]); ep[3] = smp;
            smp = clampv(smp, -(1 << 18), (1 << 18));
        }
        return (float)smp * (1.0f / 65536.0f) / pre;
    }

    static inline float winSinc(int i, int taps, float fc)
    {
        const float t = (float)i - 0.5f * (float)(taps - 1);
        const float w = 0.54f - 0.46f * fastSin01((float)i / (float)(taps - 1) + 0.25f);     // Hamming
        return (std::fabs(t) < 1e-6f ? 2.0f * fc : fastSin01(fc * t) / (kPi * t)) * w;
    }

    // windowed-sinc table for the TX16W model; 12-bit coefficients
    void designFir(float hz, float sr, float peak)
    {
        const float fc = clampv(hz / sr, 0.005f, 0.48f);
        const int taps = mode == kFmHP ? 31 : 32;                 // an even-length high-pass cannot pass the top octave
        const float mid = 0.5f * (float)(taps - 1);
        float sum = 0.0f, h[32], b[32];
        for (int i = 0; i < 32; ++i) h[i] = b[i] = 0.0f;
        for (int i = 0; i < taps; ++i) { h[i] = winSinc(i, taps, fc); sum += h[i]; }
        for (int i = 0; i < taps; ++i) h[i] /= sum;                 // unity at DC
        if (mode == kFmHP)
        {
            for (int i = 0; i < taps; ++i) h[i] = -h[i];
            h[(taps - 1) / 2] += 1.0f;                             // spectral inversion
        }
        const bool bp = mode == kFmBP;
        if (bp || peak > 0.0f)
        {
            // a narrow low-pass moved up to the cutoff: the band-pass tables, and the bump of the "PEAK" ones
            const float bw = clampv(fc * (bp ? 0.35f : 0.2f), 0.008f, 0.2f);
            float bs = 0.0f;
            for (int i = 0; i < taps; ++i) { b[i] = winSinc(i, taps, bw); bs += b[i]; }
            const float amt = bp ? 1.0f + 2.0f * peak : 2.5f * peak;
            for (int i = 0; i < taps; ++i)
            {
                const float m = 2.0f * b[i] / bs * fastSin01(fc * ((float)i - mid) + 0.25f);
                h[i] = bp ? amt * m : h[i] + amt * m;
            }
        }
        for (int i = 0; i < 32; ++i) fir[i] = std::floor(h[i] * 2048.0f + 0.5f) * (1.0f / 2048.0f);
    }
};

} // namespace gr

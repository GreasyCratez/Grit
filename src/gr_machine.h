// gr_machine.h - the "machine": what each classic sampler did to a sound on the way in and on the way out.
// SPDX-License-Identifier: MIT
//
// Three things make an old sampler sound like itself before any filter is touched:
//
//   1. the way in: a preamp, an anti-alias filter (the SP-1200's from its schematic, the others Butterworth), a
//      sample rate, a word length (and for the MPC60 a treble pre-emphasis in front of its 12 bits). renderMachine()
//      does this once, off the audio thread, whenever the sample, the machine, Rate, Bits, Record Gain or Record
//      Speed change: the sample is kept the way that machine would hold it in memory. The ADC looks at the signal
//      between the samples of the file (band-limited interpolation), as a real one does.
//   2. the way it changes pitch:
//        variable clock  the converter of the voice itself runs faster or slower (S612, S950, TX16W): no
//                        interpolation error, and the images of the staircase move with the note;
//        drop sample     a fixed output rate and a phase counter that just picks the nearest stored sample (Mirage,
//                        SP-1200, MPC60): notes off the root get inharmonic grit;
//        linear          a fixed output rate with two-point interpolation (EPS, EPS-16+, ASR-10, FZ-1, S-10);
//        clean           8-point sinc interpolation at the host rate (Clean, MPC3000).
//   3. the way out: a converter that holds each value until the next one. That staircase carries images above half
//      its rate; here each step is put into the output band-limited (16 taps, gr_blep.h), so what is heard is the
//      staircase an analog path would pass, with no false tones from the 44.1 kHz host rate. Fixed output filters
//      (the SP-1200's five-pole outputs, the MPC60's 18 kHz LC modules, the S-10's 13.7 kHz) come after the voices.
//      The SP-1200's outputs 1-2 (SpSweep) and the level converters of the Mirage and the SP-1200 (LevelLaw) work
//      per voice.
//
// Facts and sources per machine are in docs/MACHINES.md; guesses are marked there.
#pragma once
#include "gr_blep.h"
#include "gr_math.h"
#include "gr_store.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace gr {

enum Machine { kMacClean = 0, kMacMirage, kMacEPS, kMacEPS16, kMacASR10, kMacS612, kMacS950, kMacMPC60, kMacMPC3000,
               kMacSP1200, kMacTX16W, kMacFZ1, kMacS10, kMacSP303, kNumMachines };
enum PitchMode { kPmClean = 0, kPmVarClock, kPmDrop, kPmLinear };
enum Quirk : unsigned { kQTrackAa = 1, kQMirageCodes = 2, kQPreEmph = 4, kQFrac7 = 8, kQInterp8 = 16, kQGrid400k = 32,
                      kQSteepAa = 64 };

struct MachineDef
{
    const char* name;
    float storeRate;      // Hz the sample is held at (0 = the rate of the file)
    float frameRate;      // Hz of the output converter for the fixed-rate machines (0 = storeRate)
    int bits;
    int pitch;
    float adcCut;         // input filter corner as a fraction of storeRate (0 = none)
    int adcSections;      // second-order sections of that filter
    unsigned quirks;
    float outReal;        // output filter: a real pole (Hz, 0 = none) ...
    float outF0[3];       // ... and up to three second-order sections (0 = unused)
    float outQ[3];
};

inline const MachineDef& machineDef(int m)
{
    static const MachineDef defs[kNumMachines] = {
        {"Clean",    0.0f,      0.0f,      16, kPmClean,    0.0f,   0, 0, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // ES5503 "DOC": 8-bit, no interpolation, 29.4 kHz frame rate with 32 oscillators; sampled through a voice filter
        {"Mirage",   29411.76f, 0.0f,      8,  kPmDrop,     0.42f,  2, kQMirageCodes, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 13-bit, 31.25 kHz at 20 voices, linear interpolation. Way out: a fit (0.15 dB) to the schematic's three-pole
        // filter and its notch at 32 kHz: -1.1 dB at 16 kHz, -4.6 at 20 kHz
        {"EPS",      31250.0f,  0.0f,      13, kPmLinear,   0.45f,  3, kQSteepAa, 10794.0f, {16461, 0, 0}, {1.602f, 0, 0}},
        // 16-bit, 29.76 kHz at 20 voices. Way out: the schematic's three-pole filter, which lifts the treble (+2.9 dB at 20 kHz)
        {"EPS-16+",  29761.9f,  0.0f,      16, kPmLinear,   0.45f,  3, kQSteepAa, 18989.0f, {21900, 0, 0}, {2.0415f, 0, 0}},
        // 16-bit, sampled at 44.1 kHz, played at the 29.76 kHz frame rate of 31 voices
        {"ASR-10",   44100.0f,  29761.9f,  16, kPmLinear,   0.0f,   0, 0, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 12-bit, 32 kHz at the top of its range, a variable clock per voice, MF6 on the way in (12.5 kHz)
        {"S612",     32000.0f,  0.0f,      12, kPmVarClock, 0.39f,  3, kQTrackAa, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 12-bit, 40 kHz (bandwidth 16 kHz), a variable clock per voice, MF6 on the way in
        {"S950",     40000.0f,  0.0f,      12, kPmVarClock, 0.40f,  3, kQTrackAa, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 12-bit behind a treble pre-emphasis, 40 kHz, nearest-sample playback, 18 kHz LC filters
        {"MPC60",    40000.0f,  0.0f,      12, kPmDrop,     0.45f,  3, kQPreEmph, 0.0f, {18000, 18000, 18000}, {0.5176f, 0.7071f, 1.9319f}},
        // 16-bit, 44.1 kHz, windowed-sinc interpolation
        {"MPC3000",  44100.0f,  0.0f,      16, kPmClean,    0.0f,   0, 0, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 12-bit, 26.04 kHz, drop-sample with a 7-bit step, output 6 (five poles, 13.1 kHz). Its converter truncates,
        // but the service manual trims its offset to 4.5 steps: that is rounding, with silence four steps up
        {"SP-1200",  26041.67f, 0.0f,      12, kPmDrop,     0.503f, 4, kQFrac7, 15270.0f, {12900, 12340, 0}, {1.58f, 0.64f, 0}},
        // 12-bit, 33.3 kHz, hold lengths counted on a 400 kHz grid
        {"TX16W",    33333.3f,  0.0f,      12, kPmVarClock, 0.45f,  4, kQGrid400k | kQSteepAa, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 16-bit, 36 kHz, linear interpolation in eighths, a gentle 14 kHz filter on the way in, one pole per voice on the way out
        {"FZ-1",     36000.0f,  0.0f,      16, kPmLinear,   0.39f,  3, kQInterp8, 21900.0f, {0, 0, 0}, {0, 0, 0}},
        // 12-bit, 30 kHz, interpolating, 13.7 kHz LC filters in and out
        {"S-10",     30000.0f,  0.0f,      12, kPmLinear,   0.457f, 3, kQSteepAa, 0.0f, {13700, 13700, 13700}, {0.5176f, 0.7071f, 1.9319f}},
        // 16-bit, 44.1 kHz
        {"SP-303",   44100.0f,  0.0f,      16, kPmLinear,   0.0f,   0, 0, 0.0f, {0, 0, 0}, {0, 0, 0}},
    };
    return defs[clampv(m, 0, kNumMachines - 1)];
}

// A sample as a machine holds it. `data` has 4 guard frames before index 0 and 4 after the end.
struct MachineSample
{
    const int16_t* data = nullptr;
    int frames = 0;
    float storeRate = 44100.0f, frameRate = 44100.0f;
    int pitch = kPmClean, bits = 16, machine = kMacClean;
    unsigned quirks = 0;
    float speed = 1.0f;          // how much faster than life it was recorded (played back slower by the same)
    float gain = 1.0f;           // playback level that makes up for the recording level
};

constexpr int kGuard = 4;
constexpr float kGridPer = 400000.0f / 44100.0f;                  // TX16W: grid ticks per host sample

// How the sample is recorded: the level into the converter, and the record-player trick. A sampler with little memory
// was fed from a 33 rpm record running at 45 or 78 and the pad tuned down again: the pitch is back where it was, but
// the converter saw everything higher up, so the treble is gone and the staircase is coarser.
constexpr int kNumRecSpeeds = 4;
inline float recSpeed(int i) { static const float s[kNumRecSpeeds] = {1.0f, 1.35f, 2.0f, 2.34f}; return s[clampv(i, 0, kNumRecSpeeds - 1)]; }
struct Intake
{
    float gainDb = 0.0f, speed = 1.0f;
};

// one section of an analog filter: a pole pair (f0, q), with a zero pair on the axis at fz if fz > 0; q = 0: one pole
struct AaSection { float f0, q, fz; };

// The SP-1200's sampling input: the preamp's pole and the seven-pole anti-alias filter with its three notches, from the
// service manual's schematic SK103 as worked out in libmd12 (MIT; tools/spice/aa.cir and preamp.cir).
inline const AaSection* spInputFilter(int& n)
{
    static const AaSection s[5] = {{5036.6f, 0.0f, 0.0f}, {8332.8f, 1.0995f, 16528.6f}, {11966.6f, 3.2481f, 19334.5f},
                                   {13153.4f, 13.389f, 22481.2f}, {30885.0f, 0.0f, 0.0f}};
    n = 5;
    return s;
}

// Sample Rate knob: 100 = the machine's own rate (returns 0), below that the rate falls an octave every 22 steps,
// down to 1/22.6 of it at 0 (Mirage: 29.4 kHz .. 1.3 kHz). Going above the machine's own rate changed nothing that
// could be heard, so the knob only goes down.
inline float machineOwnRate(int machine, float fileRate)
{
    const float r = machineDef(machine).storeRate;
    return r > 0.0f ? r : fileRate;
}
inline float rateKnobHz(int v, float ownHz) { return v >= 100 ? 0.0f : ownHz * fastExp2(-(float)(100 - v) * 0.045f); }

// Take `src` in the way `machine` would. `buf` holds kGuard + cap + kGuard frames. Worker thread.
inline void renderMachine(const SampleSrc& src, int machine, float rateHz, int bitsOverride, int16_t* buf, int cap, MachineSample& ms,
                          const Intake& intake = Intake())
{
    const MachineDef& d = machineDef(machine);
    const int n0 = (int)src.mono.size();
    const float speed = clampv(intake.speed, 1.0f, 4.0f);
    float store = d.storeRate > 0.0f ? d.storeRate : src.rate;
    float frame = d.frameRate > 0.0f ? d.frameRate : store;
    int pitch = d.pitch;
    const bool lowered = rateHz > 0.0f && rateHz < store * 0.98f;
    if (rateHz > 0.0f)
    {
        frame = frame * (rateHz / store);
        store = rateHz;
        if (pitch == kPmClean) pitch = kPmLinear;            // a clean machine at a low rate still has a converter
    }
    const int bits = clampv(bitsOverride > 0 ? bitsOverride : d.bits, 2, 16);

    // the anti-alias filter of the way in
    AaSection sec[6];
    int sections = 0;
    auto butter = [&](float hz, int pairs) {
        for (int i = 0; i < pairs; ++i) sec[sections++] = {hz, 1.0f / (2.0f * std::cos(kPi * (2.0f * (float)i + 1.0f) / (4.0f * (float)pairs))), 0.0f};
    };
    if (d.adcCut > 0.0f && lowered && (d.quirks & kQTrackAa) == 0)
    {
        // Sample Rate turned down on a machine with a converter of its own: its input filter was built for the full
        // rate and only loosely follows (one two-pole section at half the new rate), so what lies above folds back
        // into the sample. That aliasing is most of what a low rate sounded like on these machines.
        // (S612 and S950: their switched-capacitor filter was clocked with the rate, so it follows properly.)
        butter(0.5f * store, 1);
    }
    else if (machine == kMacSP1200 || (d.quirks & kQSteepAa) != 0)
    {
        // The machines with a steep input filter of unknown shape get the one of the period that is documented, moved
        // to their own corner (and without the preamp's pole): an inference, but far closer than a gentle Butterworth.
        int n = 0;
        const AaSection* sp = spInputFilter(n);
        const float by = machine == kMacSP1200 ? 1.0f : d.adcCut * store / 13100.0f;
        for (int i = 0; i < (machine == kMacSP1200 ? n : n - 1); ++i) sec[sections++] = {sp[i].f0 * by, sp[i].q, sp[i].fz * by};
    }
    else if (d.adcCut > 0.0f) butter(d.adcCut * store, d.adcSections);
    else if (store < src.rate * speed * 0.98f) butter(0.45f * store, 4);                  // a clean decimation

    // The preamp: level, and the rails of its op-amps well above the converter's full scale (+6 dB: where it starts to
    // bend, +12 dB: where it ends; a guess, the converter clips long before).
    const float level = dbToLin(clampv(intake.gainDb, -24.0f, 36.0f));
    std::vector<float> x((size_t)n0);
    double in2 = 0.0, railed2 = 0.0;                                             // energy before and after the rails
    for (int i = 0; i < n0; ++i)
    {
        float v = src.mono[(size_t)i] * level;
        const float av = std::fabs(v);
        if (av > 2.0f) v = (v < 0.0f ? -1.0f : 1.0f) * (2.0f + 2.0f * fastTanh((av - 2.0f) * 0.5f));
        x[(size_t)i] = v;
        in2 += (double)av * (double)av;
        railed2 += (double)v * (double)v;
    }

    // Recorded faster than life: in the time of the file the filter sits lower by that factor, and the converter
    // takes fewer samples.
    const double step = (double)src.rate * (double)speed / (double)store;
    int n = (int)std::floor((double)(n0 - 1) / step) + 1;
    if (n > cap) n = cap;
    if (n < 1) n = 1;
    std::vector<float> y((size_t)n);
    const bool asIs = sections == 0 && std::fabs(step - 1.0) < 1e-9;
    if (asIs) { for (int j = 0; j < n; ++j) y[(size_t)j] = x[(size_t)j]; }
    else
    {
        // the filter runs at twice the rate of the file, where its shape is right up to the top of the audio band
        constexpr int taps = 32, half = taps / 2;
        const float fs2 = 2.0f * src.rate;
        std::vector<float> up((size_t)(2 * n0));
        double hb[taps], hs = 0.0;
        for (int k = 0; k < taps; ++k) { hb[k] = kaiserSinc((double)(k - half) + 0.5, (double)half, 8.0, 1.0); hs += hb[k]; }
        float hf[taps];
        for (int k = 0; k < taps; ++k) hf[k] = (float)(hb[k] / hs);
        for (int i = 0; i < n0; ++i)
        {
            up[(size_t)(2 * i)] = x[(size_t)i];
            float acc = 0.0f;
            if (i >= half - 1 && i + half < n0) { const float* q = x.data() + i - half + 1; for (int k = 0; k < taps; ++k) acc += hf[k] * q[k]; }
            else for (int k = 0; k < taps; ++k) { const int at = i - half + 1 + k; if (at >= 0 && at < n0) acc += hf[k] * x[(size_t)at]; }
            up[(size_t)(2 * i + 1)] = acc;
        }
        for (int sct = 0; sct < sections; ++sct)
        {
            const float f0 = sec[sct].f0 / speed;
            if (f0 > 0.45f * fs2) continue;
            const float g = tptG(f0, fs2);
            float c1 = 0.0f, c2 = 0.0f;
            if (sec[sct].q <= 0.0f)
            {
                const float ga = g / (1.0f + g);
                for (auto& v : up) { const float w = (v - c1) * ga; v = w + c1; c1 = v + w; }
                continue;
            }
            const float k = 1.0f / sec[sct].q;
            const float fz = sec[sct].fz / speed;
            float nz = 0.0f;                                                    // the notch: low-pass + nz * high-pass
            if (fz > 0.0f && fz < 0.45f * fs2) { const float gz = g / tptG(fz, fs2); nz = gz * gz; }
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            for (auto& v : up)
            {
                const float in = v, v3 = in - c2;
                const float v1 = a1 * c1 + a2 * v3;
                const float v2 = c2 + a2 * c1 + a3 * v3;
                c1 = 2.0f * v1 - c1; c2 = 2.0f * v2 - c2;
                v = v2 + nz * (in - k * v1 - v2);
            }
        }
        // MPC60: the treble boost in front of the converter, up to 20 dB (service manual schematic: a zero at 2.4 kHz and
        // a pole at 24 kHz). The player takes it out again, and the converter's noise goes down with it.
        if ((d.quirks & kQPreEmph) != 0)
        {
            // one zero, one pole; exact at DC and at 7 kHz
            const double fz = 2400.0 / speed, fp = 24000.0 / speed, f1 = 7000.0 / speed, w = 2.0 * (double)kPi * f1 / fs2;
            const double pp = std::exp(-2.0 * (double)kPi * fp / fs2), s = 1.0 - pp;
            const double want = (1.0 + (f1 / fz) * (f1 / fz)) / (1.0 + (f1 / fp) * (f1 / fp)) * (1.0 + pp * pp - 2.0 * pp * std::cos(w));
            const double k = (want - s * s) / (2.0 * (1.0 - std::cos(w)));
            const double q0 = 0.5 * (s + std::sqrt(s * s + 4.0 * k));
            const float b0 = (float)q0, b1 = (float)(s - q0), pf = (float)pp;
            float x1 = 0.0f, y1 = 0.0f;
            for (auto& v : up) { const float in = v; y1 = b0 * in + b1 * x1 + pf * y1; x1 = in; v = y1; }
        }
        // the sampling instants
        constexpr int rt = 16, rh = rt / 2, rp = 64;
        std::vector<float> tab((size_t)((rp + 1) * rt));
        for (int p = 0; p <= rp; ++p)
        {
            double w[rt], sum = 0.0;
            for (int k = 0; k < rt; ++k) { w[k] = kaiserSinc((double)p / rp + (double)(rh - 1) - k, (double)rh, 7.0, 0.8); sum += w[k]; }
            for (int k = 0; k < rt; ++k) tab[(size_t)(p * rt + k)] = (float)(w[k] / sum);
        }
        const int n2 = 2 * n0;
        for (int j = 0; j < n; ++j)
        {
            const double t = 2.0 * (double)j * step;
            const int i = (int)t;
            const float ph = (float)(t - (double)i) * (float)rp;
            const int p = clampv((int)ph, 0, rp - 1);
            const float a = ph - (float)p;
            const float* w0 = tab.data() + p * rt;
            const float* w1 = w0 + rt;
            float acc = 0.0f;
            for (int k = 0; k < rt; ++k)
            {
                const int at = i - rh + 1 + k;
                if (at >= 0 && at < n2) acc += up[(size_t)at] * (w0[k] + a * (w1[k] - w0[k]));
            }
            y[(size_t)j] = acc;
        }
    }

    // Record Gain at 0 is a level set with care: a sample whose peaks would not fit (the filter rings over, the
    // MPC60's treble boost adds up to 20 dB) goes in just low enough. Turned up it clips the converter, turned down it
    // uses fewer of the bits. Playback makes up for the level either way, so the knob changes the grit, not the volume.
    float trim = 1.0f;
    {
        float pk = 0.0f;
        for (int j = 0; j < n; ++j) pk = std::fmax(pk, std::fabs(y[(size_t)j]));
        const float pk0 = pk / level;
        if (pk0 > 0.999f) trim = 0.999f / pk0;
    }

    // the converter
    const float levels = (float)(1 << (bits - 1));
    const int shift = 16 - bits;
    const bool mirage = (d.quirks & kQMirageCodes) != 0 && bits == 8;
    int16_t* out = buf + kGuard;
    double e0 = 0.0, e1 = 0.0;
    for (int j = 0; j < n; ++j)
    {
        const float v = y[(size_t)j] * trim * levels;
        int q = (int)std::floor(clampv(v, -levels, levels) + 0.5f);
        q = clampv(q, -(int)levels, (int)levels - 1);
        if (mirage && q == -128) q = -127;                    // code 0 is the "stop" marker of the DOC
        out[j] = (int16_t)(q * (1 << shift));
        e0 += (double)y[(size_t)j] * (double)y[(size_t)j];
        e1 += (double)out[j] * (double)out[j];
    }
    for (int g = 1; g <= kGuard; ++g) { out[-g] = 0; out[n - 1 + g] = 0; }

    ms.data = out;
    ms.frames = n;
    ms.storeRate = store;
    ms.frameRate = frame;
    ms.pitch = pitch;
    ms.bits = bits;
    ms.quirks = d.quirks;
    ms.machine = machine;
    ms.speed = speed;
    ms.gain = 1.0f / trim;
    if (std::fabs(level - 1.0f) > 1e-4f && e1 > 0.0)
        ms.gain = clampv((float)(std::sqrt(e0 / e1 * (railed2 > 0.0 ? in2 / railed2 : 1.0)) * 32768.0) / level, 0.02f, 64.0f);
}

// ---------------------------------------------------------------------------------------------------------------
// Playback
// ---------------------------------------------------------------------------------------------------------------
enum LoopMode { kLoopOff = 0, kLoopFwd, kLoopPingPong, kNumLoopModes };

struct PlayRegion                 // in frames of the machine sample; start < end
{
    int start = 0, end = 1, loopStart = 0, xfade = 0;
    int loopMode = kLoopOff;
    bool reverse = false;
};

// how a voice's converter runs for the next block: clocks per output sample and stored frames per clock
struct PlayRate
{
    float inc = 1.0f, invInc = 1.0f;
    double step = 1.0;
    void set(const MachineSample& ms, float ratio, float outSr)
    {
        ratio /= ms.speed;
        if (ms.pitch == kPmClean) { step = (double)(ratio * ms.storeRate / outSr); inc = invInc = 1.0f; return; }
        float fc, st;
        if (ms.pitch == kPmVarClock) { fc = ms.storeRate * ratio; st = 1.0f; }
        else
        {
            fc = ms.frameRate;
            st = ratio * ms.storeRate / ms.frameRate;
            if (ms.quirks & kQFrac7) st = std::fmax(1.0f, std::floor(st * 128.0f + 0.5f)) * (1.0f / 128.0f);
        }
        inc = clampv(fc / outSr, 0.0005f, 16.0f);
        invInc = 1.0f / inc;
        step = (double)st;
    }
};

struct SamplePlayer
{
    double pos = 0.0;
    float clk = 0.0f, gridPh = 0.0f, deX = 0.0f, deY = 0.0f;
    int dir = 1;
    bool done = true, first = false;
    StepBuf st;

    bool quiet() const { return done && st.quiet(); }
    void stop() { done = true; first = false; st.reset(); }
    void start(const MachineSample& ms, const PlayRegion& r, float startFrame)
    {
        dir = r.reverse ? -1 : 1;
        pos = clampv((double)startFrame, (double)r.start, (double)(r.end - 1));
        if (r.reverse) pos = (double)(r.end - 1) - (pos - (double)r.start);
        clk = 0.0f; gridPh = 0.0f; deX = deY = 0.0f;
        st.reset();
        done = ms.frames <= 0 || ms.data == nullptr;
        first = !done;
    }

    inline float raw(const MachineSample& ms, double p) const
    {
        const int i = (int)p;
        const int16_t* d = ms.data;
        const float sc = ms.gain * (1.0f / 32768.0f);
        if (ms.pitch == kPmLinear)
        {
            float f = (float)(p - (double)i);
            if (ms.quirks & kQInterp8) f = std::floor(f * 8.0f) * 0.125f;
            return ((float)d[i] + ((float)d[i + 1] - (float)d[i]) * f) * sc;
        }
        if (ms.pitch == kPmClean)
        {
            const float x = (float)(p - (double)i) * (float)kSincPhases;
            const int k = clampv((int)x, 0, kSincPhases - 1);
            const float a = x - (float)k;
            const SincTable& t = sincTable();
            const float* c = t.c[k];
            const float* e = t.d[k];
            float acc = 0.0f;
            for (int j = 0; j < kSincTaps; ++j) acc += (float)d[i - 3 + j] * (c[j] + a * e[j]);
            return acc * sc;
        }
        return (float)d[i] * sc;
    }

    // the value at the current position, with the loop crossfade
    inline float value(const MachineSample& ms, const PlayRegion& r, bool looping) const
    {
        float v = raw(ms, pos);
        if (looping && r.loopMode == kLoopFwd && r.xfade > 0 && dir > 0)
        {
            const double from = (double)(r.end - r.xfade);
            if (pos >= from)
            {
                const float a = (float)((pos - from) / (double)r.xfade);
                const double p2 = pos - (double)(r.end - r.loopStart);
                if (p2 >= 0.0) v += (raw(ms, p2) - v) * clampv(a, 0.0f, 1.0f);
            }
        }
        return v;
    }

    inline void advance(const PlayRegion& r, double stepFrames, bool looping)
    {
        pos += stepFrames * (double)dir;
        const int loopLen = r.end - r.loopStart;
        const bool loop = looping && r.loopMode != kLoopOff && loopLen > 1;
        if (!r.reverse)
        {
            if (dir > 0 && pos >= (double)r.end)
            {
                if (loop && r.loopMode == kLoopFwd) { pos -= (double)loopLen; if (pos >= (double)r.end || pos < (double)r.loopStart) pos = (double)r.loopStart; }
                else if (loop) { dir = -1; pos = (double)(r.end - 1) - (pos - (double)r.end); if (pos < (double)r.loopStart) pos = (double)r.loopStart; }
                else { done = true; pos = (double)(r.end - 1); }
            }
            else if (dir < 0 && pos < (double)r.loopStart) { dir = 1; pos = (double)r.loopStart + ((double)r.loopStart - pos); if (pos >= (double)r.end) pos = (double)r.loopStart; }
        }
        else
        {
            // played backwards: the loop is the mirror image, at the low end of the region
            const double hi = (double)(r.start + loopLen);
            if (dir < 0 && pos < (double)r.start)
            {
                if (loop && r.loopMode == kLoopFwd) { pos += (double)loopLen; if (pos < (double)r.start || pos >= hi) pos = hi - 1.0; }
                else if (loop) { dir = 1; pos = (double)r.start + ((double)r.start - pos); if (pos >= hi) pos = hi - 1.0; }
                else { done = true; pos = (double)r.start; }
            }
            else if (dir > 0 && pos >= hi) { dir = -1; pos = hi - 1.0 - (pos - hi); if (pos < (double)r.start) pos = (double)r.start; }
        }
    }

    // One control block (m <= kCtl) at the rate set up in `pr`.
    inline void block(const MachineSample& ms, const PlayRegion& r, const PlayRate& pr, bool looping, float* out, int m)
    {
        if (ms.pitch == kPmClean)
        {
            if (!st.quiet()) st.reset();                          // the machine was changed under a held note
            for (int i = 0; i < m; ++i)
            {
                out[i] = done ? 0.0f : value(ms, r, looping);
                if (!done) advance(r, pr.step, looping);
            }
            first = false;
            return;
        }
        if (quiet()) { for (int i = 0; i < m; ++i) out[i] = 0.0f; return; }
        const StepTable& tb = stepTable();
        const bool grid = (ms.quirks & kQGrid400k) != 0;
        if (first) { first = false; st.step(tb, 0, 0.0f, value(ms, r, false)); }
        // a converter: each clock moves `step` stored frames on
        for (int i = 0; i < m; ++i)
        {
            clk += pr.inc;
            while (clk >= 1.0f)
            {
                clk -= 1.0f;
                float t = clk * pr.invInc;                        // how long before this output sample the clock fell (0..1)
                if (t > 1.0f) t = 1.0f;
                if (grid)
                {
                    // the TX16W can only change its output on a 400 kHz grid, which runs on by itself
                    const float g = std::floor(t * kGridPer - gridPh) + gridPh;
                    t = clampv(g * (1.0f / kGridPer), 0.0f, 1.0f);
                }
                float v = 0.0f;
                if (!done)
                {
                    advance(r, pr.step, looping);
                    if (!done) v = value(ms, r, looping);
                }
                st.step(tb, i, t, v);
            }
            if (grid) { gridPh += kGridPer; gridPh -= std::floor(gridPh); }
            out[i] = st.out(i);
        }
        st.end(m);
    }

    // MPC60 playback de-emphasis, per voice so only the sample gets it
    inline float deEmph(float x, float b0, float b1, float p)
    {
        const float y = b0 * x + b1 * deX + p * deY;
        deX = x; deY = y;
        return y;
    }
};

// The MPC60's mix outputs (service manual schematic): -18 dB of treble, a pole at 2.5 kHz and a zero at 19.5 kHz. Exact at
// DC and at half the host rate.
struct DeEmphCoef
{
    float b0 = 1.0f, b1 = 0.0f, p = 0.0f;
    void set(float sr)
    {
        p = std::exp(-kTwoPi * 2500.0f / sr);
        const float ny = 0.5f * sr, a = ny / 19500.0f, b = ny / 2500.0f;
        const float sum = 1.0f - p, diff = (1.0f + p) * std::sqrt((1.0f + a * a) / (1.0f + b * b));
        b0 = 0.5f * (sum + diff); b1 = 0.5f * (sum - diff);
    }
};

// A converter in the path of a live signal ("Machine > All Engines"): hold at a clock, quantise, band-limited steps.
struct LiveHold
{
    float clk = 0.0f;
    StepBuf st;
    void reset() { clk = 0.0f; st.reset(); }
    // adds the result to `out`
    inline void block(const float* x, float inc, float invInc, float levels, float* out, int m)
    {
        const StepTable& tb = stepTable();
        const float inv = 1.0f / levels;
        for (int i = 0; i < m; ++i)
        {
            clk += inc;
            while (clk >= 1.0f)
            {
                clk -= 1.0f;
                float t = clk * invInc;
                if (t > 1.0f) t = 1.0f;
                st.step(tb, i, t, clampv(std::floor(x[i] * levels + 0.5f), -levels, levels - 1.0f) * inv);
            }
            out[i] += st.out(i);
        }
        st.end(m);
    }
};

// The level converter of a voice, for the two machines whose loudness is a hardware register in front of the filter:
//   Mirage    the volume register of the ES5503. The multiply is analog: nothing gets through below about 22 of 255,
//             then the level rises a little faster than the register (measured on an Apple IIgs, MAME es5503.cpp 3.1).
//   SP-1200   32 levels from a PROM (IC88, as dumped by Lytrix/EMU-SP1200), about 1.3 dB apart near the top.
// Returns the gain for a wanted gain of 0..1.
struct LevelLaw
{
    float t[2][257];
    LevelLaw()
    {
        auto conduct = [](double v) { return std::pow(2.77 * std::log1p(std::exp((v - 22.1) / 2.77)), 1.104); };
        static const int prom[32] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 13, 15, 17, 20, 23, 27, 31, 36, 42, 49, 57, 66, 77, 90, 104, 121, 140,
                                     163, 189, 220, 255};
        for (int v = 0; v < 256; ++v)
        {
            const double g = v == 0 ? 0.0 : conduct(v) * 1.0042 / conduct(255.0) - 0.0042;
            t[0][v] = (float)(g > 0.0 ? g : 0.0);
            int best = 0;
            for (int k = 0; k < 32; ++k) if (std::abs(prom[k] - v) <= std::abs(prom[best] - v)) best = k;
            t[1][v] = (float)prom[best] / 255.0f;
        }
        t[0][256] = t[1][256] = 1.0f;
    }
};
inline const LevelLaw& levelLaw() { static const LevelLaw* t = new LevelLaw(); return *t; }

// The control voltage of the SP-1200's outputs 1 and 2. Every note pulls a 10 uF capacitor down through a diode for
// about 9.5 ms, which opens the SSM2044; then it charges back with a time constant of 101 ms and the filter closes to
// its rest at 1 kHz. Values from the schematic (SK103 page 16) with the extra load that fits the one measured machine,
// as worked out in libmd12: 4.3 octaves of travel, so it opens to about 20 kHz.
struct SpSweep
{
    float oct = 0.0f, age = 0.0f;
    void start() { oct = 0.0f; age = 0.0f; }
    float hz(float dt)
    {
        age += dt;
        if (age < 0.0095f) oct += (4.31f - oct) * (1.0f - fastExp2(-dt * 1442.7f));        // 1 ms: 100 ohm x 10 uF
        else oct *= fastExp2(-dt * 14.255f);                                              // 101.2 ms
        return 1000.0f * fastExp2(oct);
    }
};

// The SP-1200's output jacks: 6, 5, 4 and 3 have fixed five-pole filters (schematic values), 1-2 the sweep above.
enum SpOut { kSpOut6 = 0, kSpOut5, kSpOut4, kSpOut3, kSpOut12, kNumSpOuts };
struct SpOutDef { float real, f0[2], q[2]; };
inline const SpOutDef& spOutDef(int o)
{
    static const SpOutDef d[4] = {{15271.4f, {12904.9f, 12338.6f}, {1.5811f, 0.6389f}}, {11648.6f, {11704.4f, 11828.1f}, {1.5811f, 0.6087f}},
                                  {8812.9f, {9868.5f, 10129.4f}, {1.5811f, 0.6191f}}, {7408.6f, {8117.6f, 8316.5f}, {1.5811f, 0.6160f}}};
    return d[clampv(o, 0, 3)];
}

// The fixed filters after the voices (stereo). Second-order sections matched to the analog response at DC and at the
// corner (Vicanek, "Matched second order digital filters", 2016), so the treble above the corner falls as it does in
// the machine, not faster as with a bilinear filter near half the host rate.
struct MachineOut
{
    float b0[3], b1[3], a1[3], a2[3], rb0 = 1.0f, rb1 = 0.0f, ra1 = 0.0f;
    float z[2][6], rz[2];
    int sections = 0, machine = -1, spOut = -1;
    bool on = false, real = false;

    void reset() { std::memset(z, 0, sizeof(z)); rz[0] = rz[1] = 0.0f; }

    static void matchedLp(float hz, float q, float sr, float& o0, float& o1, float& p1, float& p2)
    {
        const float w = kTwoPi * hz / sr, e = 0.5f / q, r = std::exp(-e * w);
        p1 = -2.0f * r * (e <= 1.0f ? std::cos(std::sqrt(1.0f - e * e) * w) : std::cosh(std::sqrt(e * e - 1.0f) * w));
        p2 = r * r;
        const float s1 = std::sin(0.5f * w), f1 = s1 * s1, f0 = 1.0f - f1, f2 = 4.0f * f0 * f1;
        const float c0 = (1.0f + p1 + p2) * (1.0f + p1 + p2), c1 = (1.0f - p1 + p2) * (1.0f - p1 + p2), c2 = -4.0f * p2;
        const float r1 = (c0 * f0 + c1 * f1 + c2 * f2) * q * q;
        const float g1 = std::fmax((r1 - c0 * f0) / f1, 0.0f);
        o0 = 0.5f * (std::sqrt(c0) + std::sqrt(g1));
        o1 = std::sqrt(c0) - o0;
    }
    static void matchedPole(float hz, float sr, float& o0, float& o1, float& p1)
    {
        const float fc = hz / (0.5f * sr), fm = 0.9f, pm = 1.0f - std::cos(kPi * fm), k = 2.0f / (kPi * kPi);
        const float al = k * (1.0f / (fm * fm) + 1.0f / (fc * fc)) - 1.0f / pm, be = k / (fm * fm) - 1.0f / pm;
        p1 = -al / (1.0f + al + std::sqrt(1.0f + 2.0f * al));
        const float b = -be / (1.0f + be + std::sqrt(1.0f + 2.0f * be));
        o0 = (1.0f + p1) / (1.0f + b);
        o1 = b * o0;
    }

    void setup(int m, bool enabled, int sp, float sr)
    {
        if (m == machine && enabled == on && sp == spOut) return;
        machine = m; on = enabled; spOut = sp;
        reset();
        const MachineDef& d = machineDef(m);
        sections = 0;
        real = false;
        if (!enabled || (m == kMacSP1200 && sp == kSpOut12)) return;
        float realHz = d.outReal, f0[3] = {d.outF0[0], d.outF0[1], d.outF0[2]}, q[3] = {d.outQ[0], d.outQ[1], d.outQ[2]};
        if (m == kMacSP1200)
        {
            const SpOutDef& o = spOutDef(sp);
            realHz = o.real; f0[0] = o.f0[0]; f0[1] = o.f0[1]; q[0] = o.q[0]; q[1] = o.q[1]; f0[2] = 0.0f;
        }
        if (realHz > 0.0f) { real = true; matchedPole(realHz, sr, rb0, rb1, ra1); }
        for (int i = 0; i < 3; ++i)
        {
            if (f0[i] <= 0.0f) break;
            matchedLp(std::fmin(f0[i], 0.497f * sr), q[i], sr, b0[i], b1[i], a1[i], a2[i]);
            sections = i + 1;
        }
    }

    static float still(float x) { return std::fabs(x) < 1e-15f ? 0.0f : x; }    // a filter that has rung out stops

    void process(float* L, float* R, int n)
    {
        if (sections == 0 && !real) return;
        float* ch[2] = {L, R};
        for (int c = 0; c < 2; ++c)
        {
            float* x = ch[c];
            if (real)
            {
                float s1 = rz[c];
                for (int i = 0; i < n; ++i) { const float y = rb0 * x[i] + s1; s1 = rb1 * x[i] - ra1 * y; x[i] = y; }
                rz[c] = still(s1);
            }
            for (int sct = 0; sct < sections; ++sct)
            {
                float s1 = z[c][sct * 2], s2 = z[c][sct * 2 + 1];
                const float B0 = b0[sct], B1 = b1[sct], A1 = a1[sct], A2 = a2[sct];
                for (int i = 0; i < n; ++i)
                {
                    const float in = x[i], y = B0 * in + s1;
                    s1 = B1 * in - A1 * y + s2;
                    s2 = -A2 * y;
                    x[i] = y;
                }
                z[c][sct * 2] = still(s1); z[c][sct * 2 + 1] = still(s2);
            }
        }
    }
};

} // namespace gr

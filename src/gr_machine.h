// gr_machine.h - the "machine": what each classic sampler did to a sound on the way in and on the way out.
// SPDX-License-Identifier: MIT
//
// Three things make an old sampler sound like itself before any filter is touched:
//
//   1. the way in: an anti-alias filter of some order, a sample rate, a word length (and for the MPC60 a treble
//      pre-emphasis in front of its 12 bits). renderMachine() does this once, off the audio thread, whenever the
//      sample, the machine, Rate or Bits change: the sample is kept the way that machine would hold it in memory.
//   2. the way it changes pitch:
//        variable clock  the converter of the voice itself runs faster or slower (S612, S950, TX16W): no
//                        interpolation error, and the images of the staircase move with the note;
//        drop sample     a fixed output rate and a phase counter that just picks the nearest stored sample (Mirage,
//                        SP-1200, MPC60): notes off the root get inharmonic grit;
//        linear          a fixed output rate with two-point interpolation (EPS, EPS-16+, ASR-10, FZ-1, S-10);
//        clean           4-point interpolation at the host rate (Clean, MPC3000).
//   3. the way out: a converter that holds each value until the next one. That staircase carries images above half
//      its rate; here each step is put into the output band-limited (polyBLEP), so what is heard is the staircase a
//      perfect analog path would pass, without extra aliasing from the 44.1 kHz host rate. Fixed output filters
//      (the SP-1200's five-pole outputs, the MPC60's 18 kHz LC modules, the S-10's 13.7 kHz) come after the voices.
//
// Facts and sources per machine are in docs/MACHINES.md; guesses are marked there.
#pragma once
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
enum Quirk : unsigned { kQTruncAdc = 1, kQMirageCodes = 2, kQPreEmph = 4, kQFrac7 = 8, kQInterp8 = 16, kQGrid400k = 32 };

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
        // 13-bit, 31.25 kHz at 20 voices, linear interpolation
        {"EPS",      31250.0f,  0.0f,      13, kPmLinear,   0.45f,  3, 0, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 16-bit, 29.76 kHz at 20 voices
        {"EPS-16+",  29761.9f,  0.0f,      16, kPmLinear,   0.45f,  3, 0, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 16-bit, sampled at 44.1 kHz, played at the 29.76 kHz frame rate of 31 voices
        {"ASR-10",   44100.0f,  29761.9f,  16, kPmLinear,   0.0f,   0, 0, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 12-bit, 32 kHz at the top of its range, a variable clock per voice, MF6 on the way in (12.5 kHz)
        {"S612",     32000.0f,  0.0f,      12, kPmVarClock, 0.39f,  3, 0, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 12-bit, 40 kHz (bandwidth 16 kHz), a variable clock per voice, MF6 on the way in
        {"S950",     40000.0f,  0.0f,      12, kPmVarClock, 0.40f,  3, 0, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 12-bit behind a treble pre-emphasis, 40 kHz, nearest-sample playback, 18 kHz LC filters
        {"MPC60",    40000.0f,  0.0f,      12, kPmDrop,     0.45f,  4, kQPreEmph, 0.0f, {18000, 18000, 18000}, {0.5176f, 0.7071f, 1.9319f}},
        // 16-bit, 44.1 kHz, windowed-sinc interpolation
        {"MPC3000",  44100.0f,  0.0f,      16, kPmClean,    0.0f,   0, 0, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 12-bit truncating converter, 26.04 kHz, drop-sample with a 7-bit step, output 6 (five poles, 13.1 kHz)
        {"SP-1200",  26041.67f, 0.0f,      12, kPmDrop,     0.503f, 4, kQTruncAdc | kQFrac7, 15270.0f, {12900, 12340, 0}, {1.58f, 0.64f, 0}},
        // 12-bit, 33.3 kHz, hold lengths counted on a 400 kHz grid
        {"TX16W",    33333.3f,  0.0f,      12, kPmVarClock, 0.45f,  4, kQGrid400k, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 16-bit, 36 kHz, linear interpolation in eighths, 14 kHz on the way in
        {"FZ-1",     36000.0f,  0.0f,      16, kPmLinear,   0.39f,  3, kQInterp8, 0.0f, {0, 0, 0}, {0, 0, 0}},
        // 12-bit, 30 kHz, interpolating, 13.7 kHz LC filters in and out
        {"S-10",     30000.0f,  0.0f,      12, kPmLinear,   0.457f, 3, 0, 0.0f, {13700, 13700, 13700}, {0.5176f, 0.7071f, 1.9319f}},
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
};

constexpr int kGuard = 4;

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
inline void renderMachine(const SampleSrc& src, int machine, float rateHz, int bitsOverride, int16_t* buf, int cap, MachineSample& ms)
{
    const MachineDef& d = machineDef(machine);
    const int n0 = (int)src.mono.size();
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

    // way in: the anti-alias filter (Butterworth sections), at the rate of the file
    std::vector<float> x(src.mono);
    float cutHz = 0.0f;
    int sections = d.adcSections;
    if (d.adcCut > 0.0f && lowered)
    {
        // Sample Rate turned down on a machine with a converter of its own: its input filter was built for the full
        // rate and only loosely follows (one two-pole section at half the new rate), so what lies above folds back
        // into the sample. That aliasing is most of what a low rate sounded like on these machines.
        cutHz = 0.5f * store; sections = 1;
    }
    else if (d.adcCut > 0.0f) cutHz = d.adcCut * store;
    else if (store < src.rate * 0.98f) { cutHz = 0.45f * store; sections = 4; }          // a clean decimation
    if (cutHz > 0.0f && cutHz < 0.45f * src.rate && sections > 0)
    {
        const float g = tptG(cutHz, src.rate);
        for (int sct = 0; sct < sections; ++sct)
        {
            const float q = 1.0f / (2.0f * std::cos(kPi * (2.0f * (float)sct + 1.0f) / (4.0f * (float)sections)));
            const float k = 1.0f / q;
            const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
            float c1 = 0.0f, c2 = 0.0f;
            for (int i = 0; i < n0; ++i)
            {
                const float v3 = x[(size_t)i] - c2;
                const float v1 = a1 * c1 + a2 * v3;
                const float v2 = c2 + a2 * c1 + a3 * v3;
                c1 = 2.0f * v1 - c1; c2 = 2.0f * v2 - c2;
                x[(size_t)i] = v2;
            }
        }
    }

    // to the rate it is held at
    const double step = (double)src.rate / (double)store;
    int n = (int)std::floor((double)(n0 - 1) / step) + 1;
    if (n > cap) n = cap;
    if (n < 1) n = 1;
    std::vector<float> y((size_t)n);
    for (int j = 0; j < n; ++j)
    {
        const double t = (double)j * step;
        const int i = (int)t;
        const float f = (float)(t - (double)i);
        auto at = [&](int k) { return x[(size_t)clampv(k, 0, n0 - 1)]; };
        y[(size_t)j] = hermite(at(i - 1), at(i), at(i + 1), at(i + 2), f);
    }

    // MPC60: treble pre-emphasis in front of the converter (the exact inverse of the de-emphasis in the player)
    if ((d.quirks & kQPreEmph) != 0)
    {
        float y1 = 0.0f, x1 = 0.0f;
        for (int j = 0; j < n; ++j)
        {
            const float in = y[(size_t)j];
            const float o = ((16.0f / 19.0f) * (in - 0.617713f * y1) - 0.024503f * x1) / 0.357185f;
            y1 = in; x1 = o;
            y[(size_t)j] = o;
        }
    }

    // the converter
    const float levels = (float)(1 << (bits - 1));
    const int shift = 16 - bits;
    const bool trunc = (d.quirks & kQTruncAdc) != 0;
    const bool mirage = (d.quirks & kQMirageCodes) != 0 && bits == 8;
    int16_t* out = buf + kGuard;
    for (int j = 0; j < n; ++j)
    {
        const float v = y[(size_t)j] * levels;
        int q = (int)(trunc ? std::floor(v) : std::floor(v + 0.5f));
        q = clampv(q, -(int)levels, (int)levels - 1);
        if (mirage && q == -128) q = -127;                    // code 0 is the "stop" marker of the DOC
        out[j] = (int16_t)(q * (1 << shift));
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
    float clk = 0.0f, held = 0.0f, carry = 0.0f, deX = 0.0f, deY = 0.0f;
    int dir = 1;
    bool done = true;

    void start(const MachineSample& ms, const PlayRegion& r, float startFrame)
    {
        dir = r.reverse ? -1 : 1;
        pos = clampv((double)startFrame, (double)r.start, (double)(r.end - 1));
        if (r.reverse) pos = (double)(r.end - 1) - (pos - (double)r.start);
        clk = 0.0f; carry = 0.0f; deX = deY = 0.0f;
        done = ms.frames <= 0 || ms.data == nullptr;
        held = done ? 0.0f : value(ms, r, false);
    }

    inline float raw(const MachineSample& ms, double p) const
    {
        const int i = (int)p;
        const int16_t* d = ms.data;
        const float sc = 1.0f / 32768.0f;
        if (ms.pitch == kPmLinear)
        {
            float f = (float)(p - (double)i);
            if (ms.quirks & kQInterp8) f = std::floor(f * 8.0f) * 0.125f;
            return ((float)d[i] + ((float)d[i + 1] - (float)d[i]) * f) * sc;
        }
        if (ms.pitch == kPmClean)
        {
            const float f = (float)(p - (double)i);
            return hermite((float)d[i - 1], (float)d[i], (float)d[i + 1], (float)d[i + 2], f) * sc;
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

    // One output sample at the rate set up in `pr`.
    inline float tick(const MachineSample& ms, const PlayRegion& r, const PlayRate& pr, bool looping)
    {
        if (done && held == 0.0f && carry == 0.0f) return 0.0f;
        float out;
        if (ms.pitch == kPmClean)
        {
            out = done ? 0.0f : value(ms, r, looping);
            if (!done) advance(r, pr.step, looping);
            held = done ? 0.0f : held;
            return out;
        }
        // a converter: each clock moves `step` stored frames on
        out = held + carry;
        carry = 0.0f;
        clk += pr.inc;
        while (clk >= 1.0f)
        {
            clk -= 1.0f;
            float t = 1.0f - clk * pr.invInc;                 // when in this output sample the clock fell (0..1)
            if (t < 0.0f) t = 0.0f;
            if (ms.quirks & kQGrid400k) t = std::floor(t * 9.07f) * (1.0f / 9.07f);
            float v = 0.0f;
            if (!done)
            {
                advance(r, pr.step, looping);
                if (!done) v = value(ms, r, looping);
            }
            const float h = v - held;
            out += h * 0.5f * (1.0f - t) * (1.0f - t);
            carry -= h * 0.5f * t * t;
            held = v;
        }
        return out;
    }

    // MPC60 playback de-emphasis (a 3.07 kHz pole and a 13.7 dB shelf), per voice so only the sample gets it
    inline float deEmph(float x, float b0, float b1, float p)
    {
        const float y = b0 * x + b1 * deX + p * deY;
        deX = x; deY = y;
        return y;
    }
};

struct DeEmphCoef
{
    float b0 = 1.0f, b1 = 0.0f, p = 0.0f;
    void set(float sr)
    {
        p = std::exp(-kTwoPi * 3067.0f / sr);
        const float sum = 1.1856f * (1.0f - p), diff = 0.2442f * (1.0f + p);
        b0 = 0.5f * (sum + diff); b1 = 0.5f * (sum - diff);
    }
};

// A converter in the path of a live signal ("Machine > All Engines"): hold at a clock, quantise, band-limited steps.
struct LiveHold
{
    float clk = 0.0f, held = 0.0f, carry = 0.0f;
    void reset() { clk = held = carry = 0.0f; }
    inline float tick(float x, float inc, float invInc, float levels)
    {
        float out = held + carry;
        carry = 0.0f;
        clk += inc;
        while (clk >= 1.0f)
        {
            clk -= 1.0f;
            float t = 1.0f - clk * invInc;
            if (t < 0.0f) t = 0.0f;
            const float v = clampv(std::floor(x * levels + 0.5f), -levels, levels - 1.0f) / levels;
            const float h = v - held;
            out += h * 0.5f * (1.0f - t) * (1.0f - t);
            carry -= h * 0.5f * t * t;
            held = v;
        }
        return out;
    }
};

// The fixed filters after the voices (stereo).
struct MachineOut
{
    float a1[3], a2[3], a3[3], kq[3], rcA = 0.0f;
    float ic[2][6], rc[2];
    int sections = 0, machine = -1;
    bool on = false;

    void reset() { std::memset(ic, 0, sizeof(ic)); rc[0] = rc[1] = 0.0f; }

    void setup(int m, bool enabled, float sr)
    {
        if (m == machine && enabled == on) return;
        machine = m; on = enabled;
        reset();
        const MachineDef& d = machineDef(m);
        sections = 0;
        rcA = 0.0f;
        if (!enabled) return;
        if (d.outReal > 0.0f) rcA = 1.0f - std::exp(-kTwoPi * std::fmin(d.outReal, 0.45f * sr) / sr);
        for (int i = 0; i < 3; ++i)
        {
            if (d.outF0[i] <= 0.0f) break;
            const float g = tptG(std::fmin(d.outF0[i], 0.455f * sr), sr);
            kq[i] = 1.0f / d.outQ[i];
            a1[i] = 1.0f / (1.0f + g * (g + kq[i]));
            a2[i] = g * a1[i];
            a3[i] = g * a2[i];
            sections = i + 1;
        }
    }

    void process(float* L, float* R, int n)
    {
        if (sections == 0 && rcA == 0.0f) return;
        float* ch[2] = {L, R};
        for (int c = 0; c < 2; ++c)
        {
            float* x = ch[c];
            if (rcA > 0.0f) for (int i = 0; i < n; ++i) { rc[c] += rcA * (x[i] - rc[c]); x[i] = rc[c]; }
            for (int sct = 0; sct < sections; ++sct)
            {
                float c1 = ic[c][sct * 2], c2 = ic[c][sct * 2 + 1];
                for (int i = 0; i < n; ++i)
                {
                    const float v3 = x[i] - c2;
                    const float v1 = a1[sct] * c1 + a2[sct] * v3;
                    const float v2 = c2 + a2[sct] * c1 + a3[sct] * v3;
                    c1 = 2.0f * v1 - c1; c2 = 2.0f * v2 - c2;
                    x[i] = v2;
                }
                ic[c][sct * 2] = c1; ic[c][sct * 2 + 1] = c2;
            }
        }
    }
};

} // namespace gr

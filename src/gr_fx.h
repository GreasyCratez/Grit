// gr_fx.h - the discoloration chain after the voices: drive, crusher, vinyl sim, and the small reverb in front of
// the lossy stage.
// SPDX-License-Identifier: MIT
//
// Vinyl Sim is after the effect of that name on the SP-303 (three controls: compressor, noise, wow/flutter). Nobody
// has published measurements of the original; the numbers here are the usual estimates (a fast 8:1 compressor that
// pumps, a little presence, hiss and crackle, wow at the 33 1/3 rpm rate) and are marked as such in docs/EFFECTS.md.
#pragma once
#include "gr_math.h"

#include <cmath>
#include <cstring>

namespace gr {

// ---------------------------------------------------------------------------------------------------------------
// Drive
// ---------------------------------------------------------------------------------------------------------------
enum DriveType { kDrvTape = 0, kDrvTube, kDrvClip, kDrvFold, kNumDriveTypes };

struct Drive
{
    float lp[2] = {0.0f, 0.0f};
    DcBlock dc[2];
    void prepare(float sr) { for (auto& d : dc) { d.setHz(12.0f, sr); d.reset(); } lp[0] = lp[1] = 0.0f; }

    static inline float shape(int type, float x, float bias)
    {
        switch (type)
        {
            default:
            case kDrvTape: return fastTanh(x);
            case kDrvTube: return fastTanh(x + bias) - fastTanh(bias) + 0.1f * bias * x * x / (1.0f + x * x);
            case kDrvClip:
            {
                const float a = x < 0.0f ? -x : x;
                if (a >= 1.5f) return x < 0.0f ? -1.0f : 1.0f;
                return x - (4.0f / 27.0f) * x * x * x;
            }
            case kDrvFold: return fastSin01(x * 0.25f);
        }
    }

    // amt 0..1 (0 = out of circuit), tone 0..1 (1 = open)
    void process(float* L, float* R, int n, int type, float amt, float tone, float sr)
    {
        if (amt <= 0.0f) return;
        const float g = fastExp2(amt * 5.0f);                               // up to +30 dB into the shaper
        const float makeup = 1.0f / (1.0f + 0.55f * (g - 1.0f) / (1.0f + 0.06f * g));
        const float bias = 0.45f * amt;
        const float a = 1.0f - std::exp(-kTwoPi * (700.0f * fastExp2(tone * 4.84f)) / sr);   // 700 Hz .. 20 kHz
        float* ch[2] = {L, R};
        for (int c = 0; c < 2; ++c)
        {
            float* x = ch[c];
            float z = lp[c];
            for (int i = 0; i < n; ++i)
            {
                float y = shape(type, x[i] * g, bias) * makeup;
                y = dc[c].tick(y);
                z += a * (y - z);
                x[i] = tone >= 0.999f ? y : z;
            }
            lp[c] = z;
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Crusher: word length and a sample-and-hold clock, with nothing to hide the aliasing (that is the point).
// ---------------------------------------------------------------------------------------------------------------
struct Crusher
{
    float ph = 1.0f, held[2] = {0.0f, 0.0f}, period = 1.0f;
    Rng rng;
    void prepare() { ph = 1.0f; held[0] = held[1] = 0.0f; period = 1.0f; rng.seed(0xB17C);}

    // bits 1..16 (16 = off), rateHz (>= sr = off), jitter 0..1, mix 0..1
    void process(float* L, float* R, int n, int bits, float rateHz, float jitter, float mix, float sr)
    {
        const bool noBits = bits >= 16, noRate = rateHz >= sr * 0.999f;
        if (mix <= 0.0f || (noBits && noRate)) return;
        const float lv = (float)(1 << (clampv(bits, 1, 16) - 1));
        const float inc = clampv(rateHz / sr, 0.002f, 1.0f);
        for (int i = 0; i < n; ++i)
        {
            ph += inc * period;
            if (ph >= 1.0f || noRate)
            {
                ph -= std::floor(ph);
                period = 1.0f + jitter * 0.9f * rng.bip();                     // each hold a little longer or shorter
                float l = L[i], r = R[i];
                if (!noBits)
                {
                    l = clampv(std::floor(l * lv + 0.5f), -lv, lv) / lv;
                    r = clampv(std::floor(r * lv + 0.5f), -lv, lv) / lv;
                }
                held[0] = l; held[1] = r;
            }
            L[i] += (held[0] - L[i]) * mix;
            R[i] += (held[1] - R[i]) * mix;
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Vinyl Sim
// ---------------------------------------------------------------------------------------------------------------
struct VinylSim
{
    static constexpr int kBuf = 1024;
    float buf[2][kBuf];
    int w = 0;
    float sr = 44100.0f;
    float wowPh = 0.0f, flPh = 0.0f, flPh2 = 0.0f, drift = 0.0f, driftTarget = 0.0f;
    float env = 0.0f, gr = 0.0f, grSlow = 0.0f, gain = 1.0f;
    float hiss[2] = {0.0f, 0.0f}, click = 0.0f, clickLp = 0.0f, clickPan = 0.5f;
    float pkZ1[2] = {0.0f, 0.0f}, pkZ2[2] = {0.0f, 0.0f}, lpZ[2] = {0.0f, 0.0f};
    float pkB0 = 1.0f, pkB1 = 0.0f, pkB2 = 0.0f, pkA1 = 0.0f, pkA2 = 0.0f, lpA = 1.0f;
    float delaySm = 2.0f;
    int ctl = 0;
    bool active = false;
    Rng rng;

    void prepare(float sampleRate)
    {
        sr = sampleRate;
        std::memset(buf, 0, sizeof(buf));
        w = 0; env = gr = grSlow = 0.0f; gain = 1.0f; click = clickLp = 0.0f; delaySm = 2.0f; ctl = 0; active = false;
        rng.seed(0x33A3u);
        // +3 dB peak at 1.4 kHz, Q 0.9 (RBJ peaking), and a 9 kHz one-pole: the "record" tone
        const float A = std::pow(10.0f, 3.0f / 40.0f);
        const float w0 = kTwoPi * 1400.0f / sr, al = std::sin(w0) / (2.0f * 0.9f), cs = std::cos(w0);
        const float a0 = 1.0f + al / A;
        pkB0 = (1.0f + al * A) / a0; pkB1 = -2.0f * cs / a0; pkB2 = (1.0f - al * A) / a0;
        pkA1 = -2.0f * cs / a0; pkA2 = (1.0f - al / A) / a0;
        lpA = 1.0f - std::exp(-kTwoPi * 9000.0f / sr);
    }

    inline float readAt(int c, float d) const
    {
        const float rp = (float)w - d + (float)kBuf;
        const int i = (int)rp;
        const float t = rp - (float)i;
        const int m = kBuf - 1;
        return hermite(buf[c][(i - 1) & m], buf[c][i & m], buf[c][(i + 1) & m], buf[c][(i + 2) & m], t);
    }

    // all 0..1; everything at 0 = out of circuit
    void process(float* L, float* R, int n, float comp, float noise, float wow, float flutter)
    {
        const bool want = comp > 0.0f || noise > 0.0f || wow > 0.0f || flutter > 0.0f;
        if (!want && !active) return;
        if (want && !active) { std::memset(buf, 0, sizeof(buf)); delaySm = 2.0f; gain = 1.0f; env = 0.0f; gr = grSlow = 0.0f; }
        active = want;
        // wow: 0.56 Hz (33 1/3 rpm), up to +-1.2 % at full (the usual setting is around a third of that);
        // flutter: ~7 Hz and ~11 Hz mixed, up to +-0.35 %
        const float wowAmp = wow * wow * 0.012f / (kTwoPi * 0.56f) * sr;        // peak delay swing in samples
        const float flAmp = flutter * flutter * 0.0035f / (kTwoPi * 7.3f) * sr;
        const float base = wowAmp + flAmp + 2.0f;
        // compressor: threshold 0 .. -30 dB, 8:1, 6 dB knee, 1 ms attack, release 120 .. 360 ms (slower the harder
        // it has been working), make-up up to +8 dB, then a soft clip
        const float thrDb = -30.0f * comp;
        const float atk = 1.0f - std::exp(-1.0f / (0.001f * sr));
        const float envRel = 1.0f - std::exp(-1.0f / (0.010f * sr));
        const float makeup = dbToLin(8.0f * comp);
        const float hissLevel = noise * noise * 0.012f;                           // about -38 dB at full, -48 dB at half
        const float hissA = 1.0f - std::exp(-kTwoPi * 6000.0f / sr);
        const float clickRate = noise * noise * 25.0f / sr;                       // up to 25 a second
        const float clickDecay = std::exp(-1.0f / (0.0008f * sr));
        const float tone = comp > 0.0f || noise > 0.0f ? 1.0f : 0.0f;
        const int m = kBuf - 1;
        for (int i = 0; i < n; ++i)
        {
            // ---- wow / flutter
            buf[0][w] = L[i]; buf[1][w] = R[i];
            wowPh += (0.56f + drift) / sr; if (wowPh >= 1.0f) wowPh -= 1.0f;
            flPh += 7.3f / sr; if (flPh >= 1.0f) flPh -= 1.0f;
            flPh2 += 11.9f / sr; if (flPh2 >= 1.0f) flPh2 -= 1.0f;
            float l = L[i], r = R[i];
            if (wow > 0.0f || flutter > 0.0f || delaySm > 2.01f)
            {
                const float d = base + wowAmp * fastSin01(wowPh) + flAmp * (0.7f * fastSin01(flPh) + 0.3f * fastSin01(flPh2));
                delaySm += 0.0015f * (d - delaySm);
                l = readAt(0, delaySm); r = readAt(1, delaySm);
            }
            w = (w + 1) & m;
            // ---- compressor (gain worked out every 16 samples)
            if (comp > 0.0f)
            {
                const float pk = std::fmax(std::fabs(l), std::fabs(r));
                env += (pk > env ? atk : envRel) * (pk - env);
                if (--ctl <= 0)
                {
                    ctl = 16;
                    const float db = 6.0206f * std::log2(env + 1e-9f);
                    const float over = db - thrDb;
                    float red = 0.0f;                                             // dB of gain reduction wanted
                    if (over > 3.0f) red = over * (1.0f - 1.0f / 8.0f);
                    else if (over > -3.0f) red = (over + 3.0f) * (over + 3.0f) / 12.0f * (1.0f - 1.0f / 8.0f);
                    grSlow += 0.0012f * 16.0f * (gr - grSlow);                    // ~300 ms average
                    const float relS = 0.12f + 0.24f * clampv(grSlow / 12.0f, 0.0f, 1.0f);
                    const float relC = 1.0f - std::exp(-16.0f / (relS * sr));
                    gr += (red > gr ? 0.9f : relC) * (red - gr);
                }
                gain += 0.02f * (dbToLin(-gr) * makeup - gain);
                l = fastTanh(l * gain * 1.5f) * (1.0f / 1.5f);
                r = fastTanh(r * gain * 1.5f) * (1.0f / 1.5f);
            }
            // ---- tone
            if (tone > 0.0f)
            {
                float y = pkB0 * l + pkZ1[0];
                pkZ1[0] = pkB1 * l - pkA1 * y + pkZ2[0]; pkZ2[0] = pkB2 * l - pkA2 * y; l = y;
                y = pkB0 * r + pkZ1[1];
                pkZ1[1] = pkB1 * r - pkA1 * y + pkZ2[1]; pkZ2[1] = pkB2 * r - pkA2 * y; r = y;
                lpZ[0] += lpA * (l - lpZ[0]); l = lpZ[0];
                lpZ[1] += lpA * (r - lpZ[1]); r = lpZ[1];
            }
            // ---- surface noise
            if (noise > 0.0f)
            {
                hiss[0] += hissA * (rng.bip() - hiss[0]);
                hiss[1] += hissA * (rng.bip() - hiss[1]);
                if (rng.uni() < clickRate) { click = (0.25f + 0.75f * rng.uni()) * (rng.uni() < 0.5f ? -1.0f : 1.0f) * 0.18f * noise; clickPan = rng.uni(); }
                clickLp += 0.45f * (click - clickLp);
                click *= clickDecay;
                l += hiss[0] * hissLevel + clickLp * (1.0f - 0.6f * clickPan);
                r += hiss[1] * hissLevel + clickLp * (0.4f + 0.6f * clickPan);
            }
            L[i] = l; R[i] = r;
        }
        // the motor never runs at quite the same speed twice
        driftTarget += 0.02f * (rng.bip() * 0.08f - driftTarget);
        drift += 0.05f * (driftTarget - drift);
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Verb: a small four-line feedback delay network, in front of the lossy stage (so the codec chews the tail too).
// ---------------------------------------------------------------------------------------------------------------
struct Verb
{
    static constexpr int kLen = 4096;
    float line[4][kLen];
    float ap[2][512];
    float damp[4] = {0, 0, 0, 0};
    int w = 0, apw = 0;
    float mixNow = 0.0f;
    bool active = false;

    void prepare() { std::memset(line, 0, sizeof(line)); std::memset(ap, 0, sizeof(ap)); w = apw = 0; mixNow = 0.0f; active = false; for (auto& d : damp) d = 0.0f; }

    // amount 0..1 (0 = out), decay 0..1
    void process(float* L, float* R, int n, float amount, float decay)
    {
        if (amount <= 0.0f && !active) return;
        if (amount > 0.0f && !active) { std::memset(line, 0, sizeof(line)); std::memset(ap, 0, sizeof(ap)); for (auto& d : damp) d = 0.0f; }
        static const int len[4] = {1553, 1871, 2311, 2843};
        static const int apl[2] = {241, 389};
        const float fb = 0.60f + 0.385f * decay;
        const float dc = 0.25f + 0.25f * decay;
        float tail = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            mixNow += 0.002f * (amount - mixNow);
            float in = 0.5f * (L[i] + R[i]);
            // two allpasses to blur the input
            for (int a = 0; a < 2; ++a)
            {
                const int rp = (apw - apl[a]) & 511;
                const float d = ap[a][rp];
                const float v = in + 0.6f * d;
                ap[a][apw & 511] = v;
                in = d - 0.6f * v;
            }
            float o[4];
            for (int k = 0; k < 4; ++k) o[k] = line[k][(w - len[k]) & (kLen - 1)];
            const float s = 0.5f * (o[0] + o[1] + o[2] + o[3]);                  // Householder: x - (2/N) sum
            for (int k = 0; k < 4; ++k)
            {
                float v = (o[k] - s) * fb;
                damp[k] += dc * (v - damp[k]);
                v = damp[k] + in * 0.5f;
                line[k][w & (kLen - 1)] = v;
            }
            w = (w + 1) & (kLen - 1);
            apw = (apw + 1) & 511;
            const float wl = (o[0] - o[2]) * 0.7f + o[1] * 0.3f, wr = (o[1] - o[3]) * 0.7f + o[0] * 0.3f;
            tail += wl * wl + wr * wr;
            L[i] += wl * mixNow * 0.9f;
            R[i] += wr * mixNow * 0.9f;
        }
        active = amount > 0.0f || mixNow > 0.0005f || tail > 1e-9f * (float)n;
    }
};

} // namespace gr

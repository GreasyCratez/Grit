// gr_lossy.h - "Lossy": what a low-bitrate perceptual codec does to sound, as an effect.
// SPDX-License-Identifier: MIT
//
// Written for Grit from the published descriptions of how MPEG-1 Layer III decides what to keep (ISO 11172-3:
// scalefactor bands, a spreading masking threshold, a power-law quantiser, a bitrate-dependent lowpass); no codec
// source is used. The controls follow the two effects that made this a musical tool, Goodhertz Lossy and the Chase
// Bliss Lossy pedal (their manuals describe the behaviour: Loss, Speed, the Standard / Inverse / Phase Jitter loss
// modes, Packet Loss and Packet Repeat, Freeze):
//
//   * the sound is cut into overlapping frames (Speed = frame length), each frame goes to the frequency domain;
//   * Standard: spectral lines under a masking threshold are thrown away and the rest are quantised coarsely, more
//     of both as Loss goes up, and the top of the spectrum is cut like an encoder at a low bitrate does;
//   * Inverse: only what Standard would throw away is kept;
//   * Phase Jitter: every line is kept but its phase is scattered;
//   * Packet Loss drops whole frames, Packet Repeat plays the last good frame again, at random;
//   * Freeze holds the current frame's spectrum.
//
// Stereo is handled with one complex FFT of (left + i right); a line and its mirror are always treated alike, which
// keeps both channels real. Latency is one frame (the dry path is delayed to match while the effect is in).
#pragma once
#include "gr_math.h"

#include <cmath>
#include <cstring>

namespace gr {

constexpr int kFftMax = 4096;

// in-place complex radix-2 FFT, sizes 64..4096; tables built once per instance
struct Fft
{
    float cs[kFftMax / 2], sn[kFftMax / 2];
    Fft()
    {
        for (int i = 0; i < kFftMax / 2; ++i)
        {
            cs[i] = (float)std::cos(2.0 * 3.14159265358979323846 * i / kFftMax);
            sn[i] = (float)std::sin(2.0 * 3.14159265358979323846 * i / kFftMax);
        }
    }
    // inverse = true gives the unscaled inverse (divide by n yourself)
    void run(float* re, float* im, int n, bool inverse) const
    {
        for (int i = 1, j = 0; i < n; ++i)
        {
            int bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
        }
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1, step = kFftMax / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < half; ++k)
                {
                    const float wr = cs[k * step], wi = inverse ? sn[k * step] : -sn[k * step];
                    const float xr = re[i + k + half] * wr - im[i + k + half] * wi;
                    const float xi = re[i + k + half] * wi + im[i + k + half] * wr;
                    re[i + k + half] = re[i + k] - xr; im[i + k + half] = im[i + k] - xi;
                    re[i + k] += xr; im[i + k] += xi;
                }
        }
    }
};

enum LossMode { kLossStandard = 0, kLossInverse, kLossJitter, kNumLossModes };
enum PacketMode { kPktOff = 0, kPktLoss, kPktRepeat, kNumPacketModes };

enum FreezeMode { kFrzOff = 0, kFrzSlushy, kFrzSolid, kNumFreezeModes };

struct LossyParams
{
    float loss = 0.0f;       // 0..1: depth of the loss mode and of the packet effect
    int mode = kLossStandard;
    int packet = kPktOff;
    int frame = 1024;        // 256, 512, 1024, 2048 or 4096 (Speed)
    int freeze = kFrzOff;    // slushy keeps taking in a little of the input, solid does not
    float mix = 0.0f;        // 0 = out of circuit (no latency), 1 = all wet ("Global")
    float freqHz = 1000.0f;  // band-pass centre
    float width = 0.0f;      // 0 = no filtering .. 1 = narrow
    int slope = 1;           // 0 = 6, 1 = 24, 2 = 96 dB/octave
    float gate = 0.0f;       // 0 = off .. 1 = everything under about -20 dB is silenced
};

class Lossy
{
public:
    void prepare(float sampleRate)
    {
        sr_ = sampleRate;
        rng_.seed(0xC0DEC5u);
        setFrame(1024);
        mixNow_ = 0.0f;
    }

    void reset() { setFrame(n_); mixNow_ = 0.0f; }

    int latency() const { return n_; }

    void process(float* L, float* R, int frames, const LossyParams& p)
    {
        const float target = clampv(p.mix, 0.0f, 1.0f);
        if (target <= 0.0f && mixNow_ <= 0.0005f) { mixNow_ = 0.0f; idle_ = true; return; }
        if (idle_) { setFrame(validFrame(p.frame)); idle_ = false; }
        else if (validFrame(p.frame) != n_) setFrame(validFrame(p.frame));
        if (p.freqHz != bpHz_ || p.width != bpWidth_ || p.slope != bpSlope_) setBand(p.freqHz, p.width, p.slope);
        const float a = 1.0f - std::exp(-1.0f / (0.02f * sr_));
        const int m = n_ - 1;
        for (int i = 0; i < frames; ++i)
        {
            inL_[pos_] = L[i]; inR_[pos_] = R[i];
            const int rd = (pos_ + 1) & m;                       // oldest sample: n-1 samples ago
            const float dryL = inL_[rd], dryR = inR_[rd];
            const float wetL = outL_[pos_], wetR = outR_[pos_];
            outL_[pos_] = 0.0f; outR_[pos_] = 0.0f;
            pos_ = (pos_ + 1) & m;
            if (++count_ >= hop_) { count_ = 0; frame(p); }
            mixNow_ += a * (target - mixNow_);
            // into the effect: fade from the undelayed input to the delayed pair, so switching it in does not click
            const float in = mixNow_ < 0.05f ? mixNow_ * 20.0f : 1.0f;
            const float dL = lerp(L[i], dryL, in), dR = lerp(R[i], dryR, in);
            L[i] = lerp(dL, wetL, mixNow_);
            R[i] = lerp(dR, wetR, mixNow_);
        }
    }

private:
    static int validFrame(int n)
    {
        int v = 256;
        while (v < n && v < kFftMax) v <<= 1;
        return v;
    }

    void setFrame(int n)
    {
        n_ = n; hop_ = n / 2; pos_ = 0; count_ = 0;
        std::memset(inL_, 0, sizeof(inL_)); std::memset(inR_, 0, sizeof(inR_));
        std::memset(outL_, 0, sizeof(outL_)); std::memset(outR_, 0, sizeof(outR_));
        std::memset(holdRe_, 0, sizeof(holdRe_)); std::memset(holdIm_, 0, sizeof(holdIm_));
        haveHold_ = false; repeatLeft_ = 0; lostLeft_ = 0;
        bpHz_ = -1.0f;
        for (int i = 0; i <= n / 2; ++i) bp_[i] = 1.0f;
        for (int i = 0; i < n; ++i) win_[i] = std::sin(kPi * ((float)i + 0.5f) / (float)n);
        // MPEG-1 Layer III long-block scalefactor band edges at 44.1 kHz (lines of 576), as bins of this frame
        static const int sfb[23] = {0, 4, 8, 12, 16, 20, 24, 30, 36, 44, 52, 62, 74, 90, 110, 134, 162, 196, 238, 288, 342, 418, 576};
        const float binsPerLine = (22050.0f / 576.0f) / (sr_ / (float)n);
        nb_ = 0;
        int last = 1;
        for (int b = 1; b < 23; ++b)
        {
            int e = (int)std::lround((float)sfb[b] * binsPerLine);
            if (e > n / 2) e = n / 2;
            if (e <= last) continue;
            band0_[nb_] = last; band1_[nb_] = e; ++nb_;
            last = e;
        }
    }

    void frame(const LossyParams& p)
    {
        const int n = n_, m = n - 1, half = n / 2;
        // the last n input samples, windowed: left in the real part, right in the imaginary part
        for (int i = 0; i < n; ++i)
        {
            const int k = (pos_ + i) & m;
            re_[i] = inL_[k] * win_[i];
            im_[i] = inR_[k] * win_[i];
        }
        fft_.run(re_, im_, n, false);

        const float loss = clampv(p.loss, 0.0f, 1.0f);
        bool replaced = false;
        if (p.freeze != kFrzOff && haveHold_)
        {
            // Hold the spectrum with fresh phases every frame, so it shimmers instead of buzzing. Slushy lets a
            // little of the input in each frame, so the held sound drifts after what is played.
            if (p.freeze == kFrzSlushy)
                for (int i = 0; i < n; ++i) { holdRe_[i] = 0.88f * holdRe_[i] + 0.12f * re_[i]; holdIm_[i] = 0.88f * holdIm_[i] + 0.12f * im_[i]; }
            for (int k = 1; k < half; ++k) rotatePair(holdRe_, holdIm_, k, n - k, rng_.uni());
            std::memcpy(re_, holdRe_, sizeof(float) * (size_t)n);
            std::memcpy(im_, holdIm_, sizeof(float) * (size_t)n);
            replaced = true;
            if (p.mode == kLossJitter) jitter(loss);
            else codec(loss, p.mode == kLossInverse);
        }
        else
        {
            // gate: a frame quieter than the threshold is silence
            if (p.gate > 0.0f)
            {
                double e = 0.0;
                for (int i = 0; i < n; ++i) e += (double)re_[i] * re_[i] + (double)im_[i] * im_[i];
                const float rms = (float)std::sqrt(e / ((double)n * (double)n * 0.5));       // of the windowed frame
                const float thr = fastExp2((-96.0f + 76.0f * p.gate) * 0.16609640474f);
                if (rms < thr) { std::memset(re_, 0, sizeof(float) * (size_t)n); std::memset(im_, 0, sizeof(float) * (size_t)n); }
            }
            if (p.mode == kLossJitter) jitter(loss);
            else codec(loss, p.mode == kLossInverse);
            // packets: Loss sets how often, and how long a run lasts
            const float prob = loss * loss * 0.7f;
            if (p.packet == kPktLoss)
            {
                if (lostLeft_ > 0 || rng_.uni() < prob)
                {
                    if (lostLeft_ > 0) --lostLeft_;
                    else lostLeft_ = (int)(rng_.uni() * rng_.uni() * 4.0f * (1.0f + 3.0f * loss));
                    std::memset(re_, 0, sizeof(float) * (size_t)n);
                    std::memset(im_, 0, sizeof(float) * (size_t)n);
                    replaced = true;
                }
            }
            else if (p.packet == kPktRepeat && haveHold_)
            {
                if (repeatLeft_ > 0 || rng_.uni() < prob)
                {
                    if (repeatLeft_ > 0) --repeatLeft_;
                    else repeatLeft_ = (int)(rng_.uni() * 6.0f * (1.0f + 3.0f * loss));
                    // the last good frame again, as a smear: same magnitudes, new phases
                    for (int k = 1; k < half; ++k) rotatePair(holdRe_, holdIm_, k, n - k, rng_.bip() * 0.2f);
                    std::memcpy(re_, holdRe_, sizeof(float) * (size_t)n);
                    std::memcpy(im_, holdIm_, sizeof(float) * (size_t)n);
                    replaced = true;
                }
            }
        }
        if (!replaced)
        {
            std::memcpy(holdRe_, re_, sizeof(float) * (size_t)n);
            std::memcpy(holdIm_, im_, sizeof(float) * (size_t)n);
            haveHold_ = true;
        }
        // the band-pass (Freq, Filter, Slope), done on the spectrum
        if (bpWidth_ > 0.0f)
        {
            re_[0] *= bp_[0]; im_[0] *= bp_[0];
            for (int k = 1; k < half; ++k) { const float g = bp_[k]; re_[k] *= g; im_[k] *= g; re_[n - k] *= g; im_[n - k] *= g; }
            re_[half] *= bp_[half]; im_[half] *= bp_[half];
        }

        fft_.run(re_, im_, n, true);
        const float sc = 1.0f / (float)n;
        for (int i = 0; i < n; ++i)
        {
            const int k = (pos_ + i) & m;
            const float w = win_[i] * sc;
            outL_[k] += re_[i] * w;
            outR_[k] += im_[i] * w;
        }
    }

    // gain of every bin for the band-pass: Butterworth-shaped skirts of 6, 24 or 96 dB/octave either side, with the
    // edge lifted a little on the two steeper slopes ("mildly resonant", "highly emphasized")
    void setBand(float hz, float width, int slope)
    {
        bpHz_ = hz; bpWidth_ = width; bpSlope_ = slope;
        const int half = n_ / 2;
        if (width <= 0.0f) { for (int i = 0; i <= half; ++i) bp_[i] = 1.0f; return; }
        const float octs = 9.0f * (1.0f - width) * (1.0f - width) + 0.35f;       // band width in octaves
        const float lo = hz * fastExp2(-0.5f * octs), hi = hz * fastExp2(0.5f * octs);
        const int sq = slope == 0 ? 0 : (slope == 1 ? 2 : 4);                    // x^2 squared this many times: order 1, 4, 16
        const float emph = slope == 0 ? 0.0f : (slope == 1 ? 0.35f : 0.9f);
        const float binHz = sr_ / (float)n_;
        for (int i = 0; i <= half; ++i)
        {
            const float f = std::fmax((float)i * binHz, 1.0f);
            const float a = f / hi, b = lo / f;
            float a2 = a * a, b2 = b * b;
            for (int k = 0; k < sq; ++k) { a2 = std::fmin(a2 * a2, 1e12f); b2 = std::fmin(b2 * b2, 1e12f); }
            float g = 1.0f / std::sqrt((1.0f + a2) * (1.0f + b2));
            if (emph > 0.0f)
            {
                const float da = std::log2(a), db = std::log2(b);
                g *= 1.0f + emph * (fastExp2(-18.0f * da * da) + fastExp2(-18.0f * db * db));
            }
            bp_[i] = g;
        }
    }

    // rotate the left/right pair at bin k by a random angle (turns 0..1): Z[k] e^(ia), Z[n-k] e^(-ia)
    inline void rotatePair(float* re, float* im, int k, int k2, float turns)
    {
        const float c = fastSin01(turns + 0.25f), s = fastSin01(turns);
        float r = re[k] * c - im[k] * s, i = re[k] * s + im[k] * c;
        re[k] = r; im[k] = i;
        r = re[k2] * c + im[k2] * s; i = -re[k2] * s + im[k2] * c;
        re[k2] = r; im[k2] = i;
    }

    void jitter(float loss)
    {
        const int n = n_, half = n / 2;
        const float amt = loss * loss;
        for (int k = 1; k < half; ++k)
        {
            // low lines keep more of their phase, so pitch survives longer than detail
            const float depth = amt * clampv(0.15f + (float)k / (0.08f * (float)half), 0.0f, 1.0f);
            rotatePair(re_, im_, k, n - k, rng_.bip() * 0.5f * depth);
        }
    }

    void codec(float loss, bool inverse)
    {
        const int n = n_, half = n / 2;
        // energy of each band (both channels)
        float eb[24], thr[24];
        for (int b = 0; b < nb_; ++b)
        {
            float e = 0.0f;
            for (int k = band0_[b]; k < band1_[b]; ++k)
            {
                const int k2 = n - k;
                e += re_[k] * re_[k] + im_[k] * im_[k] + re_[k2] * re_[k2] + im_[k2] * im_[k2];
            }
            eb[b] = e / (float)(band1_[b] - band0_[b]);
        }
        // masking: a band is masked by its own level and, less, by its neighbours (more upwards than downwards)
        for (int b = 0; b < nb_; ++b)
        {
            float t = eb[b];
            float up = 0.3f, dn = 0.05f;
            for (int d = 1; d <= 3; ++d)
            {
                if (b - d >= 0) t = std::fmax(t, eb[b - d] * up);
                if (b + d < nb_) t = std::fmax(t, eb[b + d] * dn);
                up *= 0.3f; dn *= 0.05f;
            }
            thr[b] = t;
        }
        const float ratio = fastExp2((-6.0f + 6.6f * loss) * 3.3219f);        // 10^(-6 .. 0.6): kept if above thr * ratio
        const float qstep = 0.02f + 1.3f * loss * loss;                        // quantiser step, in units of sqrt(thr)
        const float cutHz = 19000.0f * fastExp2(-2.0f * loss * loss);          // 19 kHz .. 4.75 kHz
        const int cutBin = clampv((int)(cutHz / (sr_ / (float)n)), 2, half);
        double ein = 0.0, eout = 0.0;
        for (int b = 0; b < nb_; ++b)
        {
            const float t = thr[b] * ratio;
            const float step = std::sqrt(thr[b] + 1e-20f) * qstep;
            const float inv = 1.0f / step;
            for (int k = band0_[b]; k < band1_[b]; ++k)
            {
                const int k2 = n - k;
                const float e = re_[k] * re_[k] + im_[k] * im_[k] + re_[k2] * re_[k2] + im_[k2] * im_[k2];
                ein += e;
                float g = 0.0f;
                if (k < cutBin && e > t)
                {
                    // power-law quantiser on the magnitude (x^0.75, as the codec does), mid-tread
                    const float mag = std::sqrt(e);
                    const float c = std::sqrt(mag * inv * std::sqrt(mag * inv));          // (mag/step)^0.75
                    const float q = std::floor(c + 0.4054f);
                    if (q > 0.0f)
                    {
                        const float qm = step * q * std::cbrt(q);                          // step * q^(4/3)
                        g = qm / mag;
                    }
                }
                if (inverse) g = 1.0f - g;
                re_[k] *= g; im_[k] *= g; re_[k2] *= g; im_[k2] *= g;
                eout += e * g * g;
            }
        }
        // DC and Nyquist lines
        if (inverse) { re_[0] = im_[0] = 0.0f; }
        // make up part of the level that was thrown away (a codec keeps the loudness about right)
        if (eout > 1e-18 && ein > eout)
        {
            const float g = std::fmin(inverse ? 4.0f : 2.0f, (float)std::sqrt(std::sqrt(ein / eout)));
            for (int i = 0; i < n; ++i) { re_[i] *= g; im_[i] *= g; }
        }
    }

    float sr_ = 44100.0f;
    int n_ = 1024, hop_ = 512, pos_ = 0, count_ = 0, nb_ = 0;
    int band0_[24], band1_[24];
    bool idle_ = true, haveHold_ = false;
    int repeatLeft_ = 0, lostLeft_ = 0;
    float mixNow_ = 0.0f;
    float bpHz_ = -1.0f, bpWidth_ = 0.0f;
    int bpSlope_ = 1;
    float bp_[kFftMax / 2 + 1];
    Rng rng_;
    Fft fft_;
    float inL_[kFftMax], inR_[kFftMax], outL_[kFftMax], outR_[kFftMax];
    float win_[kFftMax], re_[kFftMax], im_[kFftMax], holdRe_[kFftMax], holdIm_[kFftMax];
};

} // namespace gr

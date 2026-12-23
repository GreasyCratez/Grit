// dsp_test.cpp - offline checks of Grit's DSP (no plugin, no host): build with -Icommon.
// SPDX-License-Identifier: MIT
#include "gr_edit.h"
#include "gr_synth.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

using namespace gr;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond, ...) do { if (cond) ++g_pass; else { ++g_fail; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static void defaults(int* pv) { for (int i = 0; i < kNumParams; ++i) pv[i] = kParams[i].def; }

static float rms(const std::vector<float>& x, size_t a, size_t b)
{
    double e = 0.0;
    for (size_t i = a; i < b && i < x.size(); ++i) e += (double)x[i] * x[i];
    return (float)std::sqrt(e / (double)(b > a ? b - a : 1));
}
static bool finite(const std::vector<float>& x) { for (float v : x) if (!(v == v) || std::fabs(v) > 100.0f) return false; return true; }
static float peak(const std::vector<float>& x) { float p = 0; for (float v : x) p = std::fmax(p, std::fabs(v)); return p; }

// magnitude of one frequency in a signal (Goertzel-ish plain sum)
static float tone(const std::vector<float>& x, size_t a, size_t b, float hz, float sr)
{
    double s = 0, c = 0;
    for (size_t i = a; i < b; ++i) { s += x[i] * std::sin(2 * M_PI * hz * (double)i / sr); c += x[i] * std::cos(2 * M_PI * hz * (double)i / sr); }
    return (float)(2.0 * std::sqrt(s * s + c * c) / (double)(b - a));
}

static SampleSrc makeSaw(float hz, float seconds, float rate = 44100.0f)
{
    SampleSrc s;
    s.rate = rate;
    const int n = (int)(seconds * rate);
    s.mono.resize((size_t)n);
    // band-limited saw from its harmonics
    const int H = (int)(0.45f * rate / hz);
    for (int i = 0; i < n; ++i)
    {
        double v = 0;
        for (int h = 1; h <= H; ++h) v += std::sin(2 * M_PI * hz * h * i / rate) / h;
        s.mono[(size_t)i] = (float)(0.55 * v);
    }
    s.name = "saw";
    return s;
}

static SampleSrc makeSine(float hz, float seconds, float amp = 0.8f, float rate = 44100.0f)
{
    SampleSrc s;
    s.rate = rate;
    const int n = (int)(seconds * rate);
    s.mono.resize((size_t)n);
    for (int i = 0; i < n; ++i) s.mono[(size_t)i] = amp * (float)std::sin(2 * M_PI * hz * i / rate);
    return s;
}

static void load(Synth& sy, const SampleSrc& src, int machine, float rateHz = 0.0f, int bits = 0)
{
    const int sp = sy.bank.h.spare();
    renderMachine(src, machine, rateHz, bits, sy.bank.buf[sp].get(), kMaxSampleFrames, sy.bank.ms[sp]);
    sy.bank.h.publish(sp);
}

// play one note for `seconds`, return the left channel
static std::vector<float> play(Synth& sy, const int* pv, int note, float seconds, float holdSeconds = -1.0f, std::vector<float>* right = nullptr, int vel = 100)
{
    const int total = (int)(seconds * 44100.0f);
    const int hold = holdSeconds < 0 ? total : (int)(holdSeconds * 44100.0f);
    std::vector<float> L((size_t)total), R((size_t)total);
    sy.noteOn(pv, note, vel);
    int done = 0;
    bool off = false;
    while (done < total)
    {
        int n = std::min(64, total - done);
        if (!off && done >= hold) { sy.noteOff(pv, note); off = true; }
        sy.render(pv, L.data() + done, R.data() + done, n, nullptr, nullptr);
        done += n;
    }
    if (!off) sy.noteOff(pv, note);
    if (right) *right = R;
    return L;
}

static void settle(Synth& sy, const int* pv)
{
    sy.allNotesOff();
    std::vector<float> L(4096), R(4096);
    for (int k = 0; k < 6; ++k) sy.render(pv, L.data(), R.data(), 4096, nullptr, nullptr);
    sy.reset();
}

int main()
{
    std::unique_ptr<Synth> syp(new Synth());
    Synth& sy = *syp;
    sy.prepare(44100.0f);
    int pv[kNumParams];
    const float sr = 44100.0f;

    // ---------------------------------------------------------------------------------------------------------
    // 1. every machine plays the sample in tune and stays finite
    // ---------------------------------------------------------------------------------------------------------
    {
        const SampleSrc sine = makeSine(261.626f, 1.0f);
        for (int mac = 0; mac < kNumMachines; ++mac)
        {
            defaults(pv);
            pv[P_MACHINE] = mac; pv[P_FTYPE] = kFltOff; pv[P_MOUT] = 0; pv[P_M1SRC] = 0;
            load(sy, sine, mac);
            settle(sy, pv);
            for (int note : {60, 72, 48, 67})
            {
                std::vector<float> y = play(sy, pv, note, 0.5f);
                CHECK(finite(y), "%s note %d not finite", machineDef(mac).name, note);
                const float f = 261.626f * std::pow(2.0f, (float)(note - 60) / 12.0f);
                const float a = tone(y, 4410, 22050, f, sr);
                // the SP-1200's 7-bit pitch step puts some notes a few cents off: look at the exact step it uses
                float fa = f;
                if (mac == kMacSP1200) fa = 261.626f * std::floor(std::pow(2.0f, (float)(note - 60) / 12.0f) * 128.0f + 0.5f) / 128.0f;
                const float a2 = tone(y, 4410, 22050, fa, sr);
                CHECK(std::fmax(a, a2) > 0.12f, "%s note %d: fundamental %.4f (%.4f) too low", machineDef(mac).name, note, a, a2);
                CHECK(peak(y) < 1.2f, "%s note %d: peak %.3f", machineDef(mac).name, note, peak(y));
                settle(sy, pv);
            }
        }
    }

    // ---------------------------------------------------------------------------------------------------------
    // 1b. the parts that make a machine sound like the machine
    // ---------------------------------------------------------------------------------------------------------
    {
        auto db = [](float x) { return 20.0f * std::log10(x + 1e-9f); };
        auto machinePv = [&](int mac) { defaults(pv); pv[P_MACHINE] = mac; pv[P_FTYPE] = kFltOff; pv[P_MOUT] = 0; pv[P_M1SRC] = 0; };
        auto loadIn = [&](const SampleSrc& src, int mac, float gainDb, float speed) {
            Intake in; in.gainDb = gainDb; in.speed = speed;
            const int sp = sy.bank.h.spare();
            renderMachine(src, mac, 0.0f, 0, sy.bank.buf[sp].get(), kMaxSampleFrames, sy.bank.ms[sp], in);
            sy.bank.h.publish(sp);
        };

        // the staircase must not alias at the host's rate: a 5 kHz sine leaves only the images the machine itself makes
        struct { int mac; float fc; } al[] = {{kMacS950, 40000.0f}, {kMacMPC60, 40000.0f}, {kMacSP1200, 26041.67f}, {kMacSP303, 44100.0f}};
        for (auto& c : al)
        {
            machinePv(c.mac); load(sy, makeSine(5000.0f, 1.0f), c.mac); settle(sy, pv);
            const std::vector<float> y = play(sy, pv, 60, 0.6f);
            const float fund = tone(y, 4410, 17640, 5000.0f, sr);
            float worst = 0.0f, at = 0.0f;
            for (float f = 300.0f; f < 18000.0f; f += 100.0f)
            {
                bool own = std::fabs(f - 5000.0f) < 200.0f;
                for (int k = 1; k < 8; ++k) for (float sg : {-1.0f, 1.0f}) if (std::fabs(std::fabs(k * c.fc + sg * 5000.0f) - f) < 200.0f) own = true;
                if (own) continue;
                const float t = tone(y, 4410, 17640, f, sr);
                if (t > worst) { worst = t; at = f; }
            }
            CHECK(db(worst / fund) < -58.0f, "%s: false tone at %.0f Hz, %.1f dB", machineDef(c.mac).name, at, db(worst / fund));
        }

        // the treble at the root is what the hold alone leaves: sin(x)/x at the converter's rate
        struct { int mac; float fc; } tr[] = {{kMacS950, 40000.0f}, {kMacMPC60, 40000.0f}, {kMacSP303, 44100.0f}};
        for (auto& c : tr)
        {
            float lv[2]; int k = 0;
            for (float hz : {500.0f, 10000.0f})
            {
                machinePv(c.mac); load(sy, makeSine(hz, 1.0f, 0.5f), c.mac); settle(sy, pv);
                lv[k++] = tone(play(sy, pv, 60, 0.6f), 4410, 17640, hz, sr);
            }
            const float x = (float)M_PI * 10000.0f / c.fc, want = db(std::sin(x) / x);
            CHECK(std::fabs(db(lv[1] / lv[0]) - want) < 0.7f, "%s: %.2f dB at 10 kHz, the hold gives %.2f", machineDef(c.mac).name, db(lv[1] / lv[0]), want);
        }

        // Record Gain changes the grit, not the volume; Record Speed leaves the pitch and the length alone
        for (int mac : {(int)kMacSP1200, (int)kMacS950, (int)kMacMPC60, (int)kMacMirage})
        {
            const SampleSrc sine = makeSine(441.0f, 1.0f, 0.7f);
            machinePv(mac); loadIn(sine, mac, 0.0f, 1.0f); settle(sy, pv);
            const std::vector<float> y0 = play(sy, pv, 60, 0.6f);
            for (float g : {-24.0f, 12.0f, 24.0f})
            {
                loadIn(sine, mac, g, 1.0f); settle(sy, pv);
                const std::vector<float> y = play(sy, pv, 60, 0.6f);
                CHECK(std::fabs(db(rms(y, 4410, 22050) / rms(y0, 4410, 22050))) < 1.5f, "%s Record Gain %.0f: level %.2f dB off", machineDef(mac).name, g, db(rms(y, 4410, 22050) / rms(y0, 4410, 22050)));
                const float h3 = db(tone(y, 4410, 17640, 1323.0f, sr) / tone(y, 4410, 17640, 441.0f, sr));
                CHECK(g < 0.0f || h3 > -26.0f, "%s Record Gain %.0f does not clip (3rd harmonic %.1f dB)", machineDef(mac).name, g, h3);
                CHECK(peak(y) < 1.6f, "%s Record Gain %.0f: peak %.2f", machineDef(mac).name, g, peak(y));
            }
            for (int i = 1; i < kNumRecSpeeds; ++i)
            {
                loadIn(sine, mac, 0.0f, recSpeed(i)); settle(sy, pv);
                const MachineSample& ms = sy.bank.ms[1 - sy.bank.h.spare()];
                CHECK(std::fabs(ms.frames * ms.speed / ms.storeRate - 1.0f) < 0.01f, "%s speed %d: %d frames", machineDef(mac).name, i, ms.frames);
                const std::vector<float> y = play(sy, pv, 60, 0.6f);
                float best = 0.0f, bf = 0.0f;
                for (float f = 425.0f; f < 457.0f; f += 0.5f) { const float t = tone(y, 4410, 17640, f, sr); if (t > best) { best = t; bf = f; } }
                CHECK(std::fabs(bf - 441.0f) < 3.5f, "%s Record Speed %d plays 441 Hz at %.1f", machineDef(mac).name, i, bf);
            }
        }

        // SP-1200 outputs: 6 > 5 > 4 > 3 at 10 kHz, and 1-2 opens on the note and closes again
        {
            float last = 1e9f;
            for (int o = kSpOut6; o <= kSpOut3; ++o)
            {
                machinePv(kMacSP1200); pv[P_MOUT] = 1; pv[P_SPOUT] = o;
                load(sy, makeSine(10000.0f, 1.0f, 0.5f), kMacSP1200); settle(sy, pv);
                const float t = tone(play(sy, pv, 60, 0.6f), 4410, 17640, 10000.0f, sr);
                CHECK(t < last * 0.95f, "SP-1200 output %d is not darker than the one before", o);
                last = t;
            }
            machinePv(kMacSP1200); pv[P_MOUT] = 1; pv[P_SPOUT] = kSpOut12;
            load(sy, makeSine(6000.0f, 1.0f, 0.5f), kMacSP1200); settle(sy, pv);
            const std::vector<float> y = play(sy, pv, 60, 0.8f);
            const float early = rms(y, 400, 900), late = rms(y, 26460, 34460);
            CHECK(early > 8.0f * late && finite(y) && peak(y) < 1.3f, "SP-1200 out 1-2: early %.4f late %.4f peak %.2f", early, late, peak(y));
        }

        // the level registers rise steadily from nothing to full
        for (int l = 0; l < 2; ++l)
        {
            const float* t = levelLaw().t[l];
            bool up = t[0] == 0.0f && std::fabs(t[255] - 1.0f) < 0.002f;
            for (int i = 1; i <= 256; ++i) if (t[i] < t[i - 1]) up = false;
            CHECK(up, "level law %d", l);
        }
    }

    // ---------------------------------------------------------------------------------------------------------
    // 2. converters: word length gives the expected noise floor; images are where the rate says
    // ---------------------------------------------------------------------------------------------------------
    {
        const SampleSrc sine = makeSine(441.0f, 1.0f, 0.9f);
        SampleBank& b = sy.bank;
        struct { int mac; int bits; } cases[] = {{kMacMirage, 8}, {kMacS950, 12}, {kMacSP1200, 12}, {kMacEPS, 13}, {kMacFZ1, 16}};
        for (auto& c : cases)
        {
            MachineSample ms;
            std::vector<int16_t> buf((size_t)(kMaxSampleFrames + 2 * kGuard));
            renderMachine(sine, c.mac, 0.0f, 0, buf.data(), kMaxSampleFrames, ms);
            CHECK(ms.bits == c.bits, "%s bits %d", machineDef(c.mac).name, ms.bits);
            // every stored value is a multiple of the step
            const int step = 1 << (16 - c.bits);
            bool ok = true;
            for (int i = 0; i < ms.frames; ++i) if (ms.data[i] % step != 0) ok = false;
            CHECK(ok, "%s: values off the %d-bit grid", machineDef(c.mac).name, c.bits);
            CHECK(std::fabs((float)ms.frames - sine.mono.size() * ms.storeRate / 44100.0f) < 3.0f, "%s: %d frames at %.0f Hz", machineDef(c.mac).name, ms.frames, ms.storeRate);
            // quantisation error against the best-fitting sine (the input filter shifts its phase): ~6 dB per bit
            double ss = 0, sc = 0, cc = 0, ys = 0, yc = 0;
            for (int i = 100; i < ms.frames - 100; ++i)
            {
                const double w = 2 * M_PI * 441.0 * i / ms.storeRate, sn = std::sin(w), cs = std::cos(w), yv = ms.data[i] / 32768.0;
                ss += sn * sn; sc += sn * cs; cc += cs * cs; ys += yv * sn; yc += yv * cs;
            }
            const double det = ss * cc - sc * sc, ka = (ys * cc - yc * sc) / det, kb = (yc * ss - ys * sc) / det;
            double err = 0;
            for (int i = 100; i < ms.frames - 100; ++i)
            {
                const double w = 2 * M_PI * 441.0 * i / ms.storeRate;
                const double dd = ms.data[i] / 32768.0 - (ka * std::sin(w) + kb * std::cos(w));
                err += dd * dd;
            }
            const float snr = 20.0f * std::log10(0.9f / std::sqrt(2.0f) / (float)std::sqrt(err / (ms.frames - 200)));
            const float want = 6.02f * c.bits + 1.76f - 0.9f;
            CHECK(std::fabs(snr - want) < (c.bits >= 16 ? 12.0f : 5.0f), "%s: SNR %.1f dB, a %d-bit converter gives about %.1f", machineDef(c.mac).name, snr, c.bits, want);
        }
        (void)b;
        // the staircase of a 26.04 kHz converter playing 5 kHz carries an image at 26.04 - 5 = 21.04 kHz
        defaults(pv);
        pv[P_MACHINE] = kMacSP1200; pv[P_FTYPE] = kFltOff; pv[P_MOUT] = 0; pv[P_M1SRC] = 0;
        load(sy, makeSine(5000.0f, 1.0f, 0.8f), kMacSP1200);
        settle(sy, pv);
        std::vector<float> y = play(sy, pv, 60, 0.5f);
        const float f0 = tone(y, 4410, 22050, 5000.0f, sr), im = tone(y, 4410, 22050, 26041.67f - 5000.0f, sr);
        CHECK(f0 > 0.2f && im > 0.02f * f0 && im < 0.5f * f0, "SP-1200 image: fundamental %.4f image %.4f", f0, im);
        // with the output filter on it is reduced
        pv[P_MOUT] = 1;
        settle(sy, pv);
        y = play(sy, pv, 60, 0.5f);
        const float im2 = tone(y, 4410, 22050, 26041.67f - 5000.0f, sr);
        CHECK(im2 < 0.25f * im, "SP-1200 output filter: image %.4f -> %.4f", im, im2);
        // the clean machine has none
        pv[P_MACHINE] = kMacClean; pv[P_MOUT] = 0;
        load(sy, makeSine(5000.0f, 1.0f, 0.8f), kMacClean);
        settle(sy, pv);
        y = play(sy, pv, 60, 0.5f);
        CHECK(tone(y, 4410, 22050, 21041.67f, sr) < 0.002f, "clean machine has an image %.5f", tone(y, 4410, 22050, 21041.67f, sr));
        // MPC60: pre-emphasis and de-emphasis cancel (level of a 1 kHz and a 8 kHz sine both come back)
        for (float hz : {1000.0f, 8000.0f})
        {
            pv[P_MACHINE] = kMacMPC60; pv[P_MOUT] = 0;
            load(sy, makeSine(hz, 1.0f, 0.15f), kMacMPC60);
            settle(sy, pv);
            y = play(sy, pv, 60, 0.5f);
            pv[P_MACHINE] = kMacClean;
            load(sy, makeSine(hz, 1.0f, 0.15f), kMacClean);
            settle(sy, pv);
            std::vector<float> z = play(sy, pv, 60, 0.5f);
            const float a = tone(y, 4410, 22050, hz, sr), bq = tone(z, 4410, 22050, hz, sr);
            CHECK(std::fabs(20.0f * std::log10(a / bq)) < 2.5f, "MPC60 emphasis at %.0f Hz: %.2f dB off", hz, 20.0f * std::log10(a / bq));
        }
    }

    // ---------------------------------------------------------------------------------------------------------
    // 3. filters: slopes and behaviour of each model, measured with sines through one VoiceFilter
    // ---------------------------------------------------------------------------------------------------------
    {
        auto gainAt = [&](int type, int mode, float cut, float res, float hz, float level = 0.05f) {
            VoiceFilter f;
            f.reset();
            FilterSetup fs;
            fs.type = type; fs.mode = mode; fs.hz = cut; fs.res = res; fs.drive = 0.0f; fs.sr = sr;
            std::vector<float> x(22050);
            for (size_t i = 0; i < x.size(); ++i) x[i] = level * (float)std::sin(2 * M_PI * hz * (double)i / sr);
            for (size_t i = 0; i < x.size(); i += 32) { f.control(fs); f.process(x.data() + i, (int)std::min<size_t>(32, x.size() - i)); }
            return 20.0f * std::log10(tone(x, 11025, 22050, hz, sr) / level + 1e-9f);
        };
        // Mirage: four poles = 24 dB/octave; passband drops ~12 dB at full resonance (no compensation)
        const float m1 = gainAt(kFltMirage, kFmLP, 1000.0f, 0.0f, 100.0f), m4 = gainAt(kFltMirage, kFmLP, 1000.0f, 0.0f, 4000.0f),
                    m8 = gainAt(kFltMirage, kFmLP, 1000.0f, 0.0f, 8000.0f);
        CHECK(std::fabs(m1) < 0.5f, "Mirage passband %.2f dB", m1);
        CHECK(m4 - m8 > 20.0f && m4 - m8 < 28.0f, "Mirage slope %.1f dB/oct", m4 - m8);
        const float mr = gainAt(kFltMirage, kFmLP, 1000.0f, 1.0f, 100.0f);
        CHECK(mr < -11.0f && mr > -15.5f, "Mirage passband at full resonance %.2f dB", mr);
        const float mpk = gainAt(kFltMirage, kFmLP, 1000.0f, 1.0f, 1000.0f, 0.005f);
        CHECK(mpk > mr + 12.0f, "Mirage resonance peak %.1f dB vs passband %.1f", mpk, mr);
        // Mirage at its rated level: about 1 % distortion when the signal is within a few octaves of the cutoff (the
        // CEM3328 datasheet figure; a gm-C stage only bends while its output lags its input), less with the filter
        // wide open, and next to nothing for a quiet signal: the "smooth" part
        {
            auto thdAt = [&](float level, float cut) {
                VoiceFilter f;
                f.reset();
                FilterSetup fs;
                fs.type = kFltMirage; fs.mode = kFmLP; fs.hz = cut; fs.res = 0.0f; fs.drive = 0.0f; fs.sr = sr;
                std::vector<float> x(44100);
                for (size_t i = 0; i < x.size(); ++i) x[i] = level * (float)std::sin(2 * M_PI * 200.0 * (double)i / sr);
                for (size_t i = 0; i < x.size(); i += 32) { f.control(fs); f.process(x.data() + i, (int)std::min<size_t>(32, x.size() - i)); }
                const float h1 = tone(x, 22050, 44100, 200.0f, sr);
                float hs = 0.0f;
                for (int h = 2; h <= 9; ++h) { const float a = tone(x, 22050, 44100, 200.0f * (float)h, sr); hs += a * a; }
                return std::sqrt(hs) / h1;
            };
            const float atCut = thdAt(1.0f, 2000.0f), open = thdAt(1.0f, 12000.0f), quiet = thdAt(0.3f, 2000.0f);
            CHECK(atCut > 0.004f && atCut < 0.025f, "Mirage THD at full level near the cutoff %.4f (about 0.01 expected)", atCut);
            CHECK(open < 0.006f, "Mirage THD at full level, filter open %.4f", open);
            CHECK(quiet < 0.0015f, "Mirage THD at -10 dB %.5f", quiet);
        }
        // S950: six poles = 36 dB/octave, flat passband
        const float s1 = gainAt(kFltS950, kFmLP, 1000.0f, 0.0f, 200.0f), s4 = gainAt(kFltS950, kFmLP, 1000.0f, 0.0f, 3000.0f),
                    s8 = gainAt(kFltS950, kFmLP, 1000.0f, 0.0f, 6000.0f), sc = gainAt(kFltS950, kFmLP, 1000.0f, 0.0f, 1002.0f);
        CHECK(std::fabs(s1) < 0.5f, "S950 passband %.2f dB", s1);
        CHECK(s4 - s8 > 32.0f && s4 - s8 < 40.0f, "S950 slope %.1f dB/oct", s4 - s8);
        CHECK(std::fabs(sc + 3.0f) < 1.0f, "S950 corner %.2f dB", sc);
        // FZ-1 and MPC3000: two poles = 12 dB/octave
        for (int t : {kFltFZ1, kFltMPC3000})
        {
            const float a = gainAt(t, kFmLP, 500.0f, 0.0f, 4000.0f), b = gainAt(t, kFmLP, 500.0f, 0.0f, 8000.0f);
            CHECK(a - b > 10.0f && a - b < 14.5f, "type %d slope %.1f dB/oct", t, a - b);
        }
        // FZ-1 peak at full Q: about 20.7 dB (Q 10.9)
        const float fq = gainAt(kFltFZ1, kFmLP, 1000.0f, 1.0f, 1000.0f, 0.002f);
        CHECK(fq > 17.0f && fq < 22.5f, "FZ-1 peak %.1f dB", fq);
        // ASR: four one-pole stages, no peak anywhere
        const float e2 = gainAt(kFltASR, kFmLP, 500.0f, 0.0f, 1500.0f, 0.3f), e4 = gainAt(kFltASR, kFmLP, 500.0f, 0.0f, 3000.0f, 0.3f);
        CHECK(e2 - e4 > 19.0f && e2 - e4 < 28.0f, "ASR slope %.1f dB/oct", e2 - e4);
        float mx = -100.0f;
        for (float hz = 50.0f; hz < 8000.0f; hz *= 1.3f) mx = std::fmax(mx, gainAt(kFltASR, kFmLP, 800.0f, 0.0f, hz, 0.3f));
        CHECK(mx < 0.3f, "ASR has a peak of %.2f dB", mx);
        // every model, every mode: low-pass passes lows and cuts highs, high-pass the opposite, band-pass peaks near the cutoff
        for (int t = 1; t < kNumFilterTypes; ++t)
        {
            const float cut = t == kFltASR ? 1500.0f : 2000.0f;
            const float lo = gainAt(t, kFmLP, cut, 0.2f, cut / 8, 0.2f), hi = gainAt(t, kFmLP, cut, 0.2f, cut * 4.5f, 0.2f);
            CHECK(lo > hi + 6.0f, "type %d LP: low %.1f high %.1f", t, lo, hi);
            const float hlo = gainAt(t, kFmHP, cut, 0.2f, cut / 8, 0.2f), hhi = gainAt(t, kFmHP, cut, 0.2f, cut * 4.5f, 0.2f);
            CHECK(hhi > hlo + 6.0f, "type %d HP: low %.1f high %.1f", t, hlo, hhi);
            const float bl = gainAt(t, kFmBP, cut, 0.5f, cut / 12, 0.2f), bc = gainAt(t, kFmBP, cut, 0.5f, cut, 0.2f), bh = gainAt(t, kFmBP, cut, 0.5f, std::fmin(cut * 8, 20000.0f), 0.2f);
            CHECK(bc > bl + 4.0f && bc > bh + 4.0f, "type %d BP: %.1f / %.1f / %.1f", t, bl, bc, bh);
        }
        // stability: full resonance, full drive, cutoff swept quickly, loud input
        for (int t = 1; t < kNumFilterTypes; ++t)
            for (int mode = 0; mode < 3; ++mode)
            {
                VoiceFilter f;
                f.reset();
                FilterSetup fs;
                fs.type = t; fs.mode = mode; fs.res = 1.0f; fs.drive = 1.0f; fs.sr = sr;
                Rng rng;
                std::vector<float> x(44100);
                for (size_t i = 0; i < x.size(); ++i) x[i] = rng.bip();
                for (size_t i = 0; i < x.size(); i += 32)
                {
                    fs.hz = 20.0f * std::pow(1000.0f, 0.5f + 0.5f * std::sin((float)i * 0.003f));
                    f.control(fs);
                    f.process(x.data() + i, (int)std::min<size_t>(32, x.size() - i));
                }
                CHECK(finite(x) && peak(x) < 40.0f, "type %d mode %d unstable: peak %.2f", t, mode, peak(x));
            }
        // SP-1200 at full resonance oscillates on its own (the datasheet's sine), the Mirage does not
        for (int t : {kFltSP1200, kFltMirage})
        {
            VoiceFilter f;
            f.reset();
            FilterSetup fs;
            fs.type = t; fs.mode = kFmLP; fs.res = 1.0f; fs.hz = 1000.0f; fs.sr = sr;
            std::vector<float> x(44100, 0.0f);
            x[0] = 0.5f;
            for (size_t i = 0; i < x.size(); i += 32) { f.control(fs); f.process(x.data() + i, 32 > (int)(x.size() - i) ? (int)(x.size() - i) : 32); }
            const float late = rms(x, 30000, 44000);
            if (t == kFltSP1200) CHECK(late > 0.01f, "SP-1200 does not self-oscillate (%.5f)", late);
            else CHECK(late < 0.002f, "Mirage self-oscillates (%.5f)", late);
        }
    }

    // ---------------------------------------------------------------------------------------------------------
    // 4. engines
    // ---------------------------------------------------------------------------------------------------------
    {
        defaults(pv);
        pv[P_SMPLEVEL] = 0; pv[P_FTYPE] = kFltOff; pv[P_MACHINE] = kMacClean; pv[P_M1SRC] = 0;
        load(sy, makeSine(261.626f, 0.5f), kMacClean);
        struct { int level, extra, val; const char* name; } eng[] = {{P_OSCLEVEL, P_OSCWAVE, 0, "osc saw"}, {P_OSCLEVEL, P_OSCWAVE, 1, "osc square"},
            {P_OSCLEVEL, P_OSCWAVE, 2, "osc tri"}, {P_OSCLEVEL, P_OSCWAVE, 3, "osc sine"}, {P_WTLEVEL, P_WTTABLE, 0, "wavetable"}, {P_ADDLEVEL, P_ADDSPEC, 0, "additive"}};
        for (auto& e : eng)
        {
            int q[kNumParams];
            for (int i = 0; i < kNumParams; ++i) q[i] = pv[i];
            q[e.level] = 100; q[e.extra] = e.val;
            settle(sy, q);
            for (int note : {36, 60, 84})
            {
                std::vector<float> y = play(sy, q, note, 0.5f);
                const float f = 440.0f * std::pow(2.0f, (float)(note - 69) / 12.0f);
                CHECK(finite(y), "%s not finite", e.name);
                CHECK(tone(y, 8820, 22050, f, sr) > 0.03f, "%s note %d: fundamental %.4f", e.name, note, tone(y, 8820, 22050, f, sr));
                CHECK(rms(y, 8820, 22050) > 0.02f && peak(y) < 1.0f, "%s note %d: rms %.3f peak %.3f", e.name, note, rms(y, 8820, 22050), peak(y));
                settle(sy, q);
            }
        }
        // all wavetables and spectra make sound and stay bounded
        for (int t = 0; t < kNumWtTables; ++t)
        {
            WaveSet* ws = sy.sets.ws[sy.sets.hw.spare()].get();
            SampleSrc saw = makeSaw(261.626f, 0.5f);
            SampleView sv; sv.data = saw.mono.data(); sv.frames = (int)saw.mono.size(); sv.rate = saw.rate; sv.rootHz = 261.626f; sv.start = 0; sv.end = sv.frames;
            buildWaveSet(t, *ws, &sv);
            float pk = 0.0f; double e = 0.0;
            for (int f = 0; f < kWtFrames; ++f) for (int i = 0; i < kWtSize; ++i) { pk = std::fmax(pk, std::fabs(ws->data[f][0][i])); e += ws->data[f][0][i] * ws->data[f][0][i]; }
            CHECK(pk <= 1.61f && e > 1.0, "wavetable %d: peak %.2f energy %.1f", t, pk, e);
            if (t == kWtSample)
            {
                // a saw at the root pitch comes back as a saw: harmonic h about 1/h
                AddSpectra sp;
                buildAddSpectra(sp, &sv);
                CHECK(std::fabs(sp.amp[kAddSample][1] - 0.5f) < 0.08f && std::fabs(sp.amp[kAddSample][3] - 0.25f) < 0.06f, "sample spectrum: %.3f %.3f", sp.amp[kAddSample][1], sp.amp[kAddSample][3]);
            }
        }
        // additive: Stretch moves the partials off the harmonic series
        {
            int q[kNumParams];
            for (int i = 0; i < kNumParams; ++i) q[i] = pv[i];
            q[P_ADDLEVEL] = 100; q[P_ADDSTRETCH] = 100;
            settle(sy, q);
            std::vector<float> y = play(sy, q, 57, 0.6f);
            const float h2 = tone(y, 8820, 26000, 440.0f, sr), s2 = tone(y, 8820, 26000, 220.0f * std::pow(2.0f, 1.22f), sr);
            CHECK(s2 > 4.0f * h2, "additive stretch: harmonic %.4f stretched %.4f", h2, s2);
            settle(sy, q);
        }
        // resonator: both models ring on at their pitch after a short burst
        for (int model = 0; model < kNumResModels; ++model)
        {
            Resonator r;
            r.reset();
            Rng rng;
            std::vector<float> y(44100);
            for (size_t i = 0; i < y.size(); ++i)
            {
                if ((i & 31) == 0) r.control(model, 220.0f, sr, 0.25f, 0.6f, 0.7f);
                y[i] = r.tick(i < 200 ? rng.bip() * 0.5f : 0.0f);
            }
            CHECK(finite(y), "resonator %d not finite", model);
            const float a = tone(y, 6000, 20000, 220.0f, sr), off = tone(y, 6000, 20000, 233.08f, sr);
            CHECK(a > 0.002f && a > 6.0f * off, "resonator %d: at pitch %.5f, a semitone off %.5f", model, a, off);
            CHECK(peak(y) < 4.0f, "resonator %d peak %.2f", model, peak(y));
        }
    }

    // ---------------------------------------------------------------------------------------------------------
    // 5. the chain: each stage does what it says, and nothing when it is off
    // ---------------------------------------------------------------------------------------------------------
    {
        defaults(pv);
        pv[P_FTYPE] = kFltOff; pv[P_MACHINE] = kMacClean; pv[P_M1SRC] = 0; pv[P_MOUT] = 0;
        load(sy, makeSine(441.0f, 2.0f, 0.7f), kMacClean);
        settle(sy, pv);
        const std::vector<float> dry = play(sy, pv, 60, 1.0f);
        const float dryTone = tone(dry, 8820, 40000, 441.0f, sr);
        CHECK(dryTone > 0.1f, "dry tone %.4f", dryTone);
        auto thd = [&](const std::vector<float>& y) {
            const float f = tone(y, 8820, 40000, 441.0f, sr);
            const float r = rms(y, 8820, 40000);
            const float rest = std::sqrt(std::fmax(0.0f, r * r - 0.5f * f * f));
            return rest / (r + 1e-9f);
        };
        CHECK(thd(dry) < 0.01f, "dry path distorts: %.4f", thd(dry));
        int q[kNumParams];
        auto with = [&](int a, int av, int b = -1, int bv = 0, int c = -1, int cv = 0) {
            for (int i = 0; i < kNumParams; ++i) q[i] = pv[i];
            q[a] = av; if (b >= 0) q[b] = bv; if (c >= 0) q[c] = cv;
            settle(sy, q);
            std::vector<float> y = play(sy, q, 60, 1.0f);
            settle(sy, q);
            return y;
        };
        for (int t = 0; t < kNumDriveTypes; ++t)
        {
            std::vector<float> y = with(P_DRVAMT, 70, P_DRVTYPE, t);
            CHECK(finite(y) && thd(y) > 0.05f && peak(y) <= 1.0f, "drive %d: thd %.3f peak %.2f", t, thd(y), peak(y));
        }
        {
            std::vector<float> y = with(P_CRBITS, 4);
            CHECK(thd(y) > 0.03f, "crusher bits: thd %.3f", thd(y));
            y = with(P_CRRATE, 30);
            CHECK(thd(y) > 0.05f, "crusher rate: thd %.3f", thd(y));
            y = with(P_CRBITS, 4, P_CRMIX, 0);
            CHECK(thd(y) < 0.01f, "crusher mix 0 still crushes: %.3f", thd(y));
        }
        {
            // lossy: delayed by one frame, tone survives in Standard, mostly gone in Inverse
            std::vector<float> y = with(P_LSMIX, 100, P_LSLOSS, 60);
            CHECK(finite(y), "lossy not finite");
            const float t1 = tone(y, 12000, 40000, 441.0f, sr);
            CHECK(t1 > 0.4f * dryTone && t1 < 2.5f * dryTone, "lossy standard: tone %.4f vs %.4f", t1, dryTone);
            y = with(P_LSMIX, 100, P_LSLOSS, 60, P_LSMODE, kLossInverse);
            const float t2 = tone(y, 12000, 40000, 441.0f, sr);
            CHECK(t2 < 0.5f * t1, "lossy inverse keeps the tone: %.4f vs %.4f", t2, t1);
            y = with(P_LSMIX, 100, P_LSLOSS, 100, P_LSMODE, kLossJitter);
            CHECK(finite(y) && rms(y, 12000, 40000) > 0.05f, "lossy jitter: rms %.4f", rms(y, 12000, 40000));
            // loss 0 is (nearly) transparent apart from the delay
            y = with(P_LSMIX, 100, P_LSLOSS, 0);
            const float t0 = tone(y, 12000, 40000, 441.0f, sr);
            CHECK(std::fabs(t0 / dryTone - 1.0f) < 0.05f && thd(y) < 0.02f, "lossy at loss 0: tone ratio %.3f thd %.4f", t0 / dryTone, thd(y));
            // packets drop level
            y = with(P_LSMIX, 100, P_LSLOSS, 90, P_LSPKT, kPktLoss);
            CHECK(rms(y, 12000, 40000) < 0.85f * rms(dry, 12000, 40000), "packet loss: rms %.4f vs %.4f", rms(y, 12000, 40000), rms(dry, 12000, 40000));
            // band-pass well away from the tone removes it
            for (int i = 0; i < kNumParams; ++i) q[i] = pv[i];
            q[P_LSMIX] = 100; q[P_LSLOSS] = 0; q[P_LSFILT] = 90; q[P_LSFREQ] = 85; q[P_LSSLOPE] = 2;
            settle(sy, q);
            y = play(sy, q, 60, 1.0f);
            settle(sy, q);
            CHECK(tone(y, 12000, 40000, 441.0f, sr) < 0.02f * dryTone, "lossy band-pass: %.5f", tone(y, 12000, 40000, 441.0f, sr));
            // every frame size
            for (int sp : {0, 25, 45, 65, 90})
            {
                y = with(P_LSMIX, 100, P_LSLOSS, 40, P_LSSPEED, sp);
                CHECK(finite(y) && rms(y, 20000, 40000) > 0.05f, "lossy speed %d: rms %.4f", sp, rms(y, 20000, 40000));
            }
            // freeze keeps sounding after the note has gone
            for (int i = 0; i < kNumParams; ++i) q[i] = pv[i];
            q[P_LSMIX] = 100; q[P_LSLOSS] = 20; q[P_LSFREEZE] = kFrzSolid;
            settle(sy, q);
            y = play(sy, q, 60, 2.0f, 0.3f);
            CHECK(rms(y, 60000, 88000) > 0.01f, "freeze: rms after the note %.5f", rms(y, 60000, 88000));
            settle(sy, q);
        }
        {
            std::vector<float> y = with(P_VNCOMP, 80);
            CHECK(finite(y) && rms(y, 20000, 40000) > 0.05f, "vinyl comp rms %.4f", rms(y, 20000, 40000));
            y = with(P_VNWOW, 100, P_VNFLUT, 100);
            // wow smears the line of a steady tone
            CHECK(tone(y, 8820, 40000, 441.0f, sr) < 0.9f * dryTone, "wow/flutter: tone %.4f vs %.4f", tone(y, 8820, 40000, 441.0f, sr), dryTone);
            // noise is there with no note at all
            for (int i = 0; i < kNumParams; ++i) q[i] = pv[i];
            q[P_VNNOISE] = 100;
            settle(sy, q);
            std::vector<float> L(22050), R(22050);
            sy.render(q, L.data(), R.data(), 22050, nullptr, nullptr);
            CHECK(rms(L, 2000, 22050) > 0.001f && rms(L, 2000, 22050) < 0.08f, "vinyl noise floor %.5f", rms(L, 2000, 22050));
            settle(sy, pv);
        }
        // nothing on: silence stays silence
        {
            settle(sy, pv);
            std::vector<float> L(8192, 1.0f), R(8192, 1.0f);
            sy.render(pv, L.data(), R.data(), 8192, nullptr, nullptr);
            CHECK(peak(L) == 0.0f && peak(R) == 0.0f, "idle output %.6f", peak(L));
        }
    }

    // ---------------------------------------------------------------------------------------------------------
    // 6. voices: polyphony, stealing without clicks, release, loop, one shot, input
    // ---------------------------------------------------------------------------------------------------------
    {
        defaults(pv);
        pv[P_FTYPE] = kFltMirage; pv[P_MACHINE] = kMacMirage; pv[P_M1SRC] = 0;
        load(sy, makeSaw(130.81f, 0.4f), kMacMirage);
        settle(sy, pv);
        // sample without loop ends by itself and the voice is freed
        sy.noteOn(pv, 60, 100);
        std::vector<float> L(44100), R(44100);
        sy.render(pv, L.data(), R.data(), 44100, nullptr, nullptr);
        CHECK(rms(L, 1000, 10000) > 0.02f && rms(L, 30000, 44100) < 0.0005f, "one sample: early %.4f late %.5f", rms(L, 1000, 10000), rms(L, 30000, 44100));
        CHECK(sy.activeVoices() == 0, "voice not freed after the sample ended (%d)", sy.activeVoices());
        sy.noteOff(pv, 60);
        // with a loop it holds, and stops after release
        pv[P_SMPLOOP] = kLoopFwd; pv[P_SMPLSTART] = 500; pv[P_SMPXFADE] = 50;
        sy.noteOn(pv, 60, 100);
        sy.render(pv, L.data(), R.data(), 44100, nullptr, nullptr);
        CHECK(rms(L, 30000, 44100) > 0.02f, "looped sample stopped: %.5f", rms(L, 30000, 44100));
        sy.noteOff(pv, 60);
        sy.render(pv, L.data(), R.data(), 44100, nullptr, nullptr);
        sy.render(pv, L.data(), R.data(), 44100, nullptr, nullptr);
        CHECK(sy.activeVoices() == 0 && rms(L, 30000, 44100) < 0.0005f, "voice still sounding after release (%d, %.5f)", sy.activeVoices(), rms(L, 30000, 44100));
        // ping-pong and reverse stay inside the sample
        for (int mode : {kLoopPingPong, kLoopFwd})
            for (int rev = 0; rev < 2; ++rev)
            {
                pv[P_SMPLOOP] = mode; pv[P_SMPREV] = rev;
                settle(sy, pv);
                std::vector<float> y = play(sy, pv, 72, 1.0f);
                CHECK(finite(y) && rms(y, 30000, 44100) > 0.01f, "loop %d reverse %d: %.4f", mode, rev, rms(y, 30000, 44100));
            }
        pv[P_SMPREV] = 0; pv[P_SMPLOOP] = kLoopFwd;
        // 20 notes on 8 voices: bounded, never more than the pool, no large jumps (clicks) from stealing
        settle(sy, pv);
        std::vector<float> all;
        for (int k = 0; k < 20; ++k)
        {
            sy.noteOn(pv, 48 + k, 110);
            std::vector<float> a(1500), b(1500);
            sy.render(pv, a.data(), b.data(), 1500, nullptr, nullptr);
            all.insert(all.end(), a.begin(), a.end());
            CHECK(sy.activeVoices() <= kSlots, "pool overflow %d", sy.activeVoices());
        }
        CHECK(finite(all) && peak(all) <= 1.0f, "chord peak %.3f", peak(all));
        int sounding = 0;
        (void)sounding;
        for (int k = 0; k < 20; ++k) sy.noteOff(pv, 48 + k);
        settle(sy, pv);
        // one shot ignores the key coming up
        pv[P_SMPLOOP] = kLoopOff; pv[P_SMPONESHOT] = 1;
        std::vector<float> y = play(sy, pv, 60, 0.6f, 0.02f);
        CHECK(rms(y, 8000, 15000) > 0.02f, "one shot stopped at note off: %.5f", rms(y, 8000, 15000));
        pv[P_SMPONESHOT] = 0;
        y = play(sy, pv, 60, 0.6f, 0.02f);
        CHECK(rms(y, 12000, 15000) < 0.02f, "gated sample kept playing: %.5f", rms(y, 12000, 15000));
        settle(sy, pv);
        // mono and legato: one voice
        for (int mode : {1, 2})
        {
            pv[P_VMODE] = mode;
            sy.noteOn(pv, 60, 100); sy.noteOn(pv, 64, 100); sy.noteOn(pv, 67, 100);
            std::vector<float> a(4410), b(4410);
            sy.render(pv, a.data(), b.data(), 4410, nullptr, nullptr);
            int live = sy.activeVoices();
            CHECK(live == 1, "mode %d: %d voices", mode, live);
            sy.noteOff(pv, 67); sy.noteOff(pv, 64); sy.noteOff(pv, 60);
            settle(sy, pv);
        }
        pv[P_VMODE] = 0;
        // input through the voices: silent with no note, heard with one
        pv[P_SMPLEVEL] = 0; pv[P_INLEVEL] = 100; pv[P_FTYPE] = kFltOff;
        std::vector<float> in(22050), oL(22050), oR(22050);
        for (size_t i = 0; i < in.size(); ++i) in[i] = 0.5f * (float)std::sin(2 * M_PI * 1000.0 * i / sr);
        sy.render(pv, oL.data(), oR.data(), 22050, in.data(), in.data());
        CHECK(peak(oL) < 1e-6f, "input leaks with no note: %.6f", peak(oL));
        sy.noteOn(pv, 60, 100);
        sy.render(pv, oL.data(), oR.data(), 22050, in.data(), in.data());
        CHECK(tone(oL, 4000, 22050, 1000.0f, sr) > 0.05f, "input not heard through a voice: %.5f", tone(oL, 4000, 22050, 1000.0f, sr));
        sy.noteOff(pv, 60);
        settle(sy, pv);
        pv[P_INROUTE] = 1;
        sy.render(pv, oL.data(), oR.data(), 22050, in.data(), in.data());
        CHECK(tone(oL, 4000, 22050, 1000.0f, sr) > 0.1f, "direct input not heard: %.5f", tone(oL, 4000, 22050, 1000.0f, sr));
        settle(sy, pv);
    }

    // ---------------------------------------------------------------------------------------------------------
    // 7. everything at once, random parameters: finite and bounded
    // ---------------------------------------------------------------------------------------------------------
    {
        Rng rng;
        rng.seed(77);
        load(sy, makeSaw(196.0f, 0.6f), kMacClean);
        for (int round = 0; round < 60; ++round)
        {
            for (int i = 0; i < kNumParams; ++i) pv[i] = kParams[i].lo + (int)(rng.uni() * (float)(kParams[i].hi - kParams[i].lo + 1));
            for (int i = 0; i < kNumParams; ++i) pv[i] = clampv(pv[i], kParams[i].lo, kParams[i].hi);
            pv[P_VOLUME] = 80; pv[P_REC] = 0;
            SampleSrc src = makeSaw(196.0f, 0.3f);
            load(sy, src, pv[P_MACHINE], rateKnobHz(pv[P_MRATE], machineOwnRate(pv[P_MACHINE], src.rate)), pv[P_MBITS] ? pv[P_MBITS] + 3 : 0);
            std::vector<float> L(22050), R(22050);
            int done = 0, k = 0;
            while (done < 22050)
            {
                const int n = std::min(1 + (int)(rng.uni() * 300.0f), 22050 - done);
                if ((k++ % 5) == 0) sy.noteOn(pv, 30 + (int)(rng.uni() * 70.0f), 1 + (int)(rng.uni() * 126.0f));
                if ((k % 7) == 0) sy.allNotesOff();
                sy.render(pv, L.data() + done, R.data() + done, n, nullptr, nullptr);
                done += n;
            }
            CHECK(finite(L) && finite(R) && peak(L) <= 1.0f && peak(R) <= 1.0f, "random round %d: peak %.3f %.3f (machine %d filter %d)", round, peak(L), peak(R), pv[P_MACHINE], pv[P_FTYPE]);
            settle(sy, pv);
        }
    }

    // ---------------------------------------------------------------------------------------------------------
    // 9. the sample editor and the waveform display
    // ---------------------------------------------------------------------------------------------------------
    {
        auto ramp = [](int n) { SampleSrc s; s.rate = 44100.0f; s.mono.resize((size_t)n); for (int i = 0; i < n; ++i) s.mono[(size_t)i] = 0.5f * (float)std::sin(2 * M_PI * 441.0 * i / 44100.0); return s; };
        bool ch = false;
        // trim keeps the selection
        SampleSrc s = ramp(44100);
        Selection sel = selectionOf(44100, 250, 750);
        CHECK(sel.start == 11025 && sel.end == 33075, "selection %d %d", sel.start, sel.end);
        std::string msg = applyEdit(s, kEdTrim, sel, false, 25, 0.0f, ch);
        CHECK(ch && s.mono.size() == 22050 && msg == "Trimmed to 0.50 s", "trim: %d frames, '%s'", (int)s.mono.size(), msg.c_str());
        CHECK(std::fabs(s.mono[0]) < 1e-6f && std::fabs(s.mono[22049]) < 1e-6f, "trim ends not faded: %f %f", s.mono[0], s.mono[22049]);
        // with zero snap the cut lands on a crossing and needs no fade
        s = ramp(44100);
        sel = selectionOf(44100, 251, 749);
        applyEdit(s, kEdTrim, sel, true, 25, 0.0f, ch);
        CHECK(ch && std::fabs(s.mono[0]) < 0.04f && std::fabs((int)s.mono.size() - 21962) < 120, "zero-snapped trim: first %.4f, %d frames", s.mono[0], (int)s.mono.size());
        // trimming the whole sample does nothing
        s = ramp(44100);
        msg = applyEdit(s, kEdTrim, selectionOf(44100, 0, 1000), false, 25, 0.0f, ch);
        CHECK(!ch && s.mono.size() == 44100, "full trim changed something ('%s')", msg.c_str());
        // cut removes it and joins without a jump
        s = ramp(44100);
        applyEdit(s, kEdCut, selectionOf(44100, 250, 750), false, 25, 0.0f, ch);
        CHECK(ch && s.mono.size() == 22050, "cut: %d frames", (int)s.mono.size());
        float jump = 0.0f;
        for (size_t i = 10900; i < 11100; ++i) jump = std::fmax(jump, std::fabs(s.mono[i] - s.mono[i - 1]));
        CHECK(jump < 0.06f, "cut leaves a jump of %.3f", jump);
        // silence
        s = ramp(44100);
        applyEdit(s, kEdSilence, selectionOf(44100, 250, 750), false, 25, 0.0f, ch);
        float mid = 0.0f, out = 0.0f;
        for (size_t i = 12000; i < 32000; ++i) mid = std::fmax(mid, std::fabs(s.mono[i]));
        for (size_t i = 0; i < 10000; ++i) out = std::fmax(out, std::fabs(s.mono[i]));
        CHECK(ch && mid == 0.0f && out > 0.49f && s.mono.size() == 44100, "silence: inside %.4f outside %.4f", mid, out);
        // normalize: peak to -1 dB, DC removed
        s = ramp(44100);
        for (auto& v : s.mono) v = v * 0.5f + 0.1f;
        msg = applyEdit(s, kEdNormalize, selectionOf(44100, 250, 750), true, 25, 0.0f, ch);
        float pk = 0.0f; double dc = 0.0;
        for (float v : s.mono) { pk = std::fmax(pk, std::fabs(v)); dc += v; }
        CHECK(ch && std::fabs(pk - 0.89f) < 0.002f && std::fabs(dc / 44100.0) < 0.002, "normalize: peak %.4f dc %.5f ('%s')", pk, dc / 44100.0, msg.c_str());
        // reverse the selection only
        s = ramp(44100);
        const float a0 = s.mono[100], b0 = s.mono[11025 + 5], c0 = s.mono[33075 - 1 - 5];
        applyEdit(s, kEdReverse, selectionOf(44100, 250, 750), false, 25, 0.0f, ch);
        CHECK(ch && s.mono[100] == a0 && s.mono[11025 + 5] == c0 && s.mono[33075 - 1 - 5] == b0, "reverse");
        // fades: 25 % of the selection, starting / ending at nothing
        s = ramp(44100);
        applyEdit(s, kEdFadeIn, selectionOf(44100, 0, 1000), false, 25, 0.0f, ch);
        float early = 0.0f, late = 0.0f;
        for (size_t i = 0; i < 400; ++i) early = std::fmax(early, std::fabs(s.mono[i]));
        for (size_t i = 12000; i < 13000; ++i) late = std::fmax(late, std::fabs(s.mono[i]));
        CHECK(ch && early < 0.002f && late > 0.49f, "fade in: early %.4f late %.4f", early, late);
        s = ramp(44100);
        applyEdit(s, kEdFadeOut, selectionOf(44100, 0, 1000), false, 25, 0.0f, ch);
        early = late = 0.0f;
        for (size_t i = 43700; i < 44100; ++i) late = std::fmax(late, std::fabs(s.mono[i]));
        for (size_t i = 30000; i < 31000; ++i) early = std::fmax(early, std::fabs(s.mono[i]));
        CHECK(ch && late < 0.002f && early > 0.49f, "fade out: before %.4f end %.4f", early, late);
        // gain, with the clip reported
        s = ramp(44100);
        msg = applyEdit(s, kEdGain, selectionOf(44100, 0, 1000), false, 25, -6.0f, ch);
        pk = 0.0f;
        for (float v : s.mono) pk = std::fmax(pk, std::fabs(v));
        CHECK(ch && std::fabs(pk - 0.2506f) < 0.002f && msg == "Gain -6 dB", "gain: peak %.4f '%s'", pk, msg.c_str());
        msg = applyEdit(s, kEdGain, selectionOf(44100, 0, 1000), false, 25, 24.0f, ch);
        pk = 0.0f;
        for (float v : s.mono) pk = std::fmax(pk, std::fabs(v));
        CHECK(pk <= 1.0f && msg == "Gain +24 dB (clipped)", "gain clip: peak %.4f '%s'", pk, msg.c_str());
        msg = applyEdit(s, kEdGain, selectionOf(44100, 0, 1000), false, 25, 0.0f, ch);
        CHECK(!ch, "gain 0 changed something");
        // which files the editor may overwrite
        CHECK(isEditFile("Rec 001") && isEditFile("My Tone E1") && isEditFile("01 Dusty Keys E12") && !isEditFile("My Tone") && !isEditFile("Rec") &&
              !isEditFile("Tone E") && !isEditFile("E1x") && !isEditFile("Record 2"), "edit file names");
        // the waveform display: level follows the sound, the selection is marked, the loop start is marked, zoom narrows the view
        s.mono.assign(44100, 0.0f);
        for (int i = 22050; i < 44100; ++i) s.mono[(size_t)i] = 0.8f;
        int cols[kWaveCols];
        WaveView wv;
        wv.start = 11025; wv.end = 33075; wv.loopStart = 30000;
        waveColumns(s.mono, wv, kWaveCols, kWaveLevels, cols);
        CHECK(cols[10] == kWaveLevels && cols[60] == 0 && cols[100] % kWaveLevels > 20 && cols[100] / kWaveLevels == 0 && cols[150] / kWaveLevels == 1,
              "wave columns: %d %d %d %d", cols[10], cols[60], cols[100], cols[150]);
        CHECK(cols[30000 * kWaveCols / 44100] / kWaveLevels == 2, "loop start column %d", cols[30000 * kWaveCols / 44100]);
        wv.zoom = 3; wv.focus = 22050;
        waveColumns(s.mono, wv, kWaveCols, kWaveLevels, cols);
        CHECK(cols[10] % kWaveLevels == 0 && cols[150] % kWaveLevels > 20 && cols[10] / kWaveLevels == 0, "zoomed columns: %d %d", cols[10], cols[150]);
        CHECK(fitText("A very long sample name that will not fit.wav", 31).size() == 31 && fitText("Short.wav", 31) == "Short.wav", "fitText");
    }

    // ---------------------------------------------------------------------------------------------------------
    // 10. Morph: the sample on its way to the oscillator / wavetable
    // ---------------------------------------------------------------------------------------------------------
    {
        // a 441 Hz sine as the sample (Key Track off: it stays at 441 Hz), the oscillator a saw on C3 (261.63 Hz)
        const float fS = 441.0f, fO = 261.6256f;
        auto setup = [&](int mode, int amt, int with) {
            defaults(pv);
            pv[P_MACHINE] = kMacClean; pv[P_FTYPE] = kFltOff; pv[P_SMPKEY] = 0; pv[P_SMPLOOP] = kLoopFwd; pv[P_AVEL] = 0;
            pv[P_M1SRC] = 0; pv[P_M1DEST] = 0; pv[P_M1AMT] = 0;
            pv[P_OSCWAVE] = kOscSaw; pv[P_MPHMODE] = mode; pv[P_MPHAMT] = amt; pv[P_MPHSRC] = with;
        };
        load(sy, makeSine(fS, 1.0f, 0.5f), kMacClean);
        setup(kMphOff, 0, kMphOsc);
        settle(sy, pv);
        const std::vector<float> ref = play(sy, pv, 60, 0.5f);
        const float refS = tone(ref, 8820, 17640, fS, sr);
        CHECK(refS > 0.05f && tone(ref, 8820, 17640, fO, sr) < 0.002f, "sample alone: %.4f at 441, %.4f at C3", refS, tone(ref, 8820, 17640, fO, sr));
        // Mode Off ignores the amount
        setup(kMphOff, 80, kMphOsc); settle(sy, pv);
        std::vector<float> o = play(sy, pv, 60, 0.5f);
        float dmax = 0.0f;
        for (size_t i = 2000; i < o.size(); ++i) dmax = std::fmax(dmax, std::fabs(o[i] - ref[i]));
        CHECK(dmax < 1e-6f, "Morph Mode Off still changes the sound (%.6f)", dmax);
        // Mix and Splice at 0 are the sample exactly; at 100 they are the oscillator
        float oscLevel = 0.0f;
        for (int mode : {kMphMix, kMphSplice})
        {
            setup(mode, 0, kMphOsc); settle(sy, pv);
            o = play(sy, pv, 60, 0.5f);
            dmax = 0.0f;
            for (size_t i = 2000; i < o.size(); ++i) dmax = std::fmax(dmax, std::fabs(o[i] - ref[i]));
            CHECK(dmax < 1e-6f, "mode %d at 0 is not the sample (%.6f)", mode, dmax);
            setup(mode, 100, kMphOsc); settle(sy, pv);
            o = play(sy, pv, 60, 0.5f);
            const float tS = tone(o, 8820, 17640, fS, sr), tO = tone(o, 8820, 17640, fO, sr);
            CHECK(tS < 0.004f && tO > 0.05f && finite(o), "mode %d at 100: %.4f at 441, %.4f at C3", mode, tS, tO);
            if (mode == kMphMix) oscLevel = tO;
            else CHECK(std::fabs(tO - oscLevel) < 0.05f * oscLevel, "Splice at 100 (%.4f) is not the oscillator (%.4f)", tO, oscLevel);
            setup(mode, 50, kMphOsc); settle(sy, pv);
            o = play(sy, pv, 60, 0.5f);
            const float hS = tone(o, 8820, 17640, fS, sr), hO = tone(o, 8820, 17640, fO, sr);
            CHECK(hS > 0.3f * refS && hS < 0.9f * refS && hO > 0.3f * oscLevel && hO < 0.9f * oscLevel && finite(o),
                  "mode %d half way: sample %.4f of %.4f, oscillator %.4f of %.4f", mode, hS, refS, hO, oscLevel);
        }
        // Splice really joins the two cycle by cycle: half way, each oscillator cycle holds a stretch of each
        {
            setup(kMphSplice, 50, kMphOsc); pv[P_OSCWAVE] = kOscSquare; settle(sy, pv);
            o = play(sy, pv, 60, 0.5f);
            // the square's half of each cycle is a flat stretch, the sample's half keeps moving
            const float pk = peak(o);
            int flat = 0, moving = 0;
            for (size_t i = 8820; i < 17640; ++i) { if (std::fabs(o[i] - o[i - 1]) < 0.003f * pk) ++flat; else ++moving; }
            CHECK(flat > 2600 && flat < 5500 && moving > 2600, "splice half way: %d flat samples (the square), %d moving (the sample)", flat, moving);
        }
        // the wavetable as the partner
        setup(kMphMix, 100, kMphWave); settle(sy, pv);
        o = play(sy, pv, 60, 0.5f);
        CHECK(tone(o, 8820, 17640, fS, sr) < 0.004f && tone(o, 8820, 17640, fO, sr) > 0.03f, "wavetable partner: %.4f at 441, %.4f at C3",
              tone(o, 8820, 17640, fS, sr), tone(o, 8820, 17640, fO, sr));
        // the partner is heard through the morph with its own Level at 0, and Sample Level is the level of the result
        setup(kMphMix, 100, kMphOsc); pv[P_SMPLEVEL] = 50; settle(sy, pv);
        o = play(sy, pv, 60, 0.5f);
        CHECK(std::fabs(tone(o, 8820, 17640, fO, sr) - 0.5f * oscLevel) < 0.05f * oscLevel, "Sample Level 50: %.4f of %.4f", tone(o, 8820, 17640, fO, sr), oscLevel);
        // a mod slot reaches Morph
        setup(kMphMix, 0, kMphOsc); pv[P_M2SRC] = kMsVelocity; pv[P_M2DEST] = kMdMorph; pv[P_M2AMT] = 100; settle(sy, pv);
        o = play(sy, pv, 60, 0.5f, -1.0f, nullptr, 127);
        CHECK(tone(o, 8820, 17640, fS, sr) < 0.01f && tone(o, 8820, 17640, fO, sr) > 0.8f * oscLevel, "Velocity > Morph: %.4f at 441, %.4f at C3",
              tone(o, 8820, 17640, fS, sr), tone(o, 8820, 17640, fO, sr));

        // Spectral at 0: the sample, 512 samples late, otherwise untouched
        setup(kMphSpectral, 0, kMphOsc); settle(sy, pv);
        o = play(sy, pv, 60, 0.5f);
        dmax = 0.0f;
        for (size_t i = 4000; i + kMphN < o.size(); ++i) dmax = std::fmax(dmax, std::fabs(o[i + kMphN] - ref[i]));
        CHECK(dmax < 2e-4f, "Spectral at 0 is not the delayed sample (max difference %.6f)", dmax);
        // Spectral at 100: the oscillator at its own level
        setup(kMphSpectral, 100, kMphOsc); settle(sy, pv);
        o = play(sy, pv, 60, 0.5f);
        CHECK(tone(o, 8820, 17640, fS, sr) < 0.004f && std::fabs(tone(o, 8820, 17640, fO, sr) - oscLevel) < 0.06f * oscLevel && finite(o),
              "Spectral at 100: %.4f at 441, %.4f at C3 (oscillator %.4f)", tone(o, 8820, 17640, fS, sr), tone(o, 8820, 17640, fO, sr), oscLevel);
        // Spectral half way, a saw sample against a square oscillator on the same note: the odd harmonics (in both)
        // stay, the even ones (only in the sample) are pulled down, and the level stays close to the two ends
        load(sy, makeSaw(fO, 1.0f), kMacClean);
        setup(kMphOff, 0, kMphOsc); settle(sy, pv);
        const std::vector<float> sawRef = play(sy, pv, 60, 0.5f);
        setup(kMphSpectral, 50, kMphOsc); pv[P_OSCWAVE] = kOscSquare; settle(sy, pv);
        o = play(sy, pv, 60, 0.5f);
        const float odd = tone(o, 8820, 17640, 3.0f * fO, sr) / tone(sawRef, 8820, 17640, 3.0f * fO, sr);
        const float even = tone(o, 8820, 17640, 2.0f * fO, sr) / tone(sawRef, 8820, 17640, 2.0f * fO, sr);
        const float lv = rms(o, 8820, 17640) / rms(sawRef, 8820, 17640);
        CHECK(odd > 2.5f * even && lv > 0.5f && lv < 2.0f && finite(o), "spectral half way: 3rd x%.3f, 2nd x%.3f, level x%.3f", odd, even, lv);
        // sweeping Morph while a note is held never clicks louder than the signal itself
        for (int mode : {kMphMix, kMphSplice, kMphSpectral})
        {
            setup(mode, 0, kMphOsc); settle(sy, pv);
            sy.noteOn(pv, 60, 100);
            std::vector<float> L(64), R(64);
            float pk = 0.0f;
            bool ok = true;
            for (int b = 0; b < 600; ++b)
            {
                pv[P_MPHAMT] = b < 300 ? b / 3 : (600 - b) / 3;
                sy.render(pv, L.data(), R.data(), 64, nullptr, nullptr);
                for (float v : L) { pk = std::fmax(pk, std::fabs(v)); if (!(v == v)) ok = false; }
            }
            sy.noteOff(pv, 60);
            CHECK(ok && pk < 0.7f, "sweep in mode %d: peak %.3f", mode, pk);
        }
        settle(sy, pv);
        // spliceGate: shut at 0, open at 1, continuous around the cycle
        float gmax0 = 0.0f, gmin1 = 1.0f, step = 0.0f, prev = spliceGate(0.999f, 0.4f, 0.05f);
        for (int i = 0; i < 1000; ++i)
        {
            const float ph = (float)i * 0.001f;
            gmax0 = std::fmax(gmax0, spliceGate(ph, 0.0f, 0.05f));
            gmin1 = std::fmin(gmin1, spliceGate(ph, 1.0f, 0.05f));
            const float g = spliceGate(ph, 0.4f, 0.05f);
            step = std::fmax(step, std::fabs(g - prev));
            prev = g;
        }
        CHECK(gmax0 == 0.0f && gmin1 == 1.0f && step < 0.03f, "spliceGate: max at 0 %.3f, min at 1 %.3f, largest step %.3f", gmax0, gmin1, step);
        CHECK(std::fabs(fastLog2(1.0f)) < 0.01f && std::fabs(fastLog2(8.0f) - 3.0f) < 0.01f && std::fabs(fastLog2(0.3f) - std::log2(0.3f)) < 0.012f, "fastLog2");
    }

    // ---------------------------------------------------------------------------------------------------------
    // 11. Sample Rate: 100 = the machine's own, every step below is lower, and it is heard
    // ---------------------------------------------------------------------------------------------------------
    {
        CHECK(rateKnobHz(100, 29411.76f) == 0.0f && std::fabs(rateKnobHz(78, 29411.76f) - 14810.0f) < 60.0f &&
              std::fabs(rateKnobHz(0, 29411.76f) - 1299.7f) < 10.0f, "rate knob: %.0f %.0f %.0f", rateKnobHz(100, 29411.76f), rateKnobHz(78, 29411.76f), rateKnobHz(0, 29411.76f));
        CHECK(machineOwnRate(kMacMirage, 48000.0f) == 29411.76f && machineOwnRate(kMacClean, 48000.0f) == 48000.0f, "own rates");
        const SampleSrc src = makeSaw(220.0f, 1.0f);
        defaults(pv);
        pv[P_MACHINE] = kMacMirage; pv[P_FTYPE] = kFltOff; pv[P_SMPLOOP] = kLoopFwd; pv[P_M1AMT] = 0;
        std::vector<float> at[5];
        const int knob[5] = {100, 89, 78, 56, 20};
        float prevRate = 1e9f;
        for (int k = 0; k < 5; ++k)
        {
            load(sy, src, kMacMirage, rateKnobHz(knob[k], machineOwnRate(kMacMirage, src.rate)));
            const MachineSample& ms = sy.bank.ms[sy.bank.h.pub.load()];
            CHECK(ms.storeRate < prevRate, "rate at %d (%.0f) is not below the step before (%.0f)", knob[k], ms.storeRate, prevRate);
            prevRate = ms.storeRate;
            settle(sy, pv);
            at[k] = play(sy, pv, 60, 0.4f);
            CHECK(finite(at[k]) && rms(at[k], 4410, 13230) > 0.02f, "rate %d: rms %.4f", knob[k], rms(at[k], 4410, 13230));
        }
        // the further down, the further from the sound at the machine's own rate (spectrum against spectrum, over the
        // harmonics of the sample and the gaps between them, where the aliases land)
        double last = 0.0;
        const double least[5] = {0.0, 0.0015, 0.008, 0.04, 0.15};
        for (int k = 1; k < 5; ++k)
        {
            double dd = 0.0, ee = 0.0;
            for (int h = 1; h <= 120; ++h)
            {
                const float f = 110.0f * (float)h;
                const float a = tone(at[0], 4410, 13230, f, sr), b = tone(at[k], 4410, 13230, f, sr);
                dd += (double)(a - b) * (a - b); ee += (double)a * a;
            }
            const double rel = std::sqrt(dd / ee);
            std::printf("Sample Rate %3d: spectrum differs from the machine's own rate by %.4f\n", knob[k], rel);
            CHECK(rel > least[k] && rel > last, "Sample Rate %d: differs by %.4f (the step before: %.4f)", knob[k], rel, last);
            last = rel;
        }
        const float alias = tone(at[3], 4410, 13230, 330.0f, sr) + tone(at[3], 4410, 13230, 550.0f, sr) + tone(at[3], 4410, 13230, 770.0f, sr);
        const float clean = tone(at[0], 4410, 13230, 330.0f, sr) + tone(at[0], 4410, 13230, 550.0f, sr) + tone(at[0], 4410, 13230, 770.0f, sr);
        std::printf("Sample Rate: between-harmonic energy %.5f at the Mirage's own rate, %.5f at 7.4 kHz\n", clean, alias);
        // a held note carries on when the sample is taken in again
        load(sy, src, kMacMirage, 0.0f);
        settle(sy, pv);
        sy.noteOn(pv, 60, 100);
        std::vector<float> L(8820), R(8820);
        sy.render(pv, L.data(), R.data(), 8820, nullptr, nullptr);
        const float before = rms(L, 4410, 8820);
        load(sy, src, kMacMirage, 7000.0f);
        sy.render(pv, L.data(), R.data(), 8820, nullptr, nullptr);
        const float after = rms(L, 4410, 8820);
        sy.noteOff(pv, 60);
        CHECK(after > 0.5f * before && after < 2.0f * before && finite(L), "held note across a rate change: %.4f -> %.4f", before, after);
        settle(sy, pv);
    }

    // ---------------------------------------------------------------------------------------------------------
    // 8. CPU (optimised builds): 8 voices, everything running
    // ---------------------------------------------------------------------------------------------------------
#ifndef GR_ASAN
    {
        struct Case { const char* name; int machine, filter; bool engines, fx; int morph = kMphOff; };
        const Case cases[] = {{"8 voices, sample only, Mirage", kMacMirage, kFltMirage, false, false},
                              {"8 voices, sample only, S950", kMacS950, kFltS950, false, false},
                              {"8 voices, all engines + resonator", kMacSP1200, kFltMirage, true, false},
                              {"8 voices, all engines + all effects", kMacSP1200, kFltMirage, true, true},
                              {"8 voices, TX16W FIR filter", kMacTX16W, kFltTX16W, false, false},
                              {"8 voices, sample + Splice morph", kMacMirage, kFltMirage, false, false, kMphSplice},
                              {"8 voices, sample + Spectral morph", kMacMirage, kFltMirage, false, false, kMphSpectral}};
        for (const Case& c : cases)
        {
            defaults(pv);
            pv[P_MACHINE] = c.machine; pv[P_FTYPE] = c.filter; pv[P_FCUT] = 90; pv[P_FRES] = 50; pv[P_SMPLOOP] = kLoopFwd;
            pv[P_MPHMODE] = c.morph; pv[P_MPHAMT] = 50;
            if (c.engines) { pv[P_OSCLEVEL] = 60; pv[P_WTLEVEL] = 60; pv[P_ADDLEVEL] = 60; pv[P_ADDPARTS] = 32; pv[P_RESMIX] = 50; pv[P_RESMODEL] = kResModal; }
            if (c.fx) { pv[P_DRVAMT] = 40; pv[P_CRBITS] = 10; pv[P_CRRATE] = 80; pv[P_LSMIX] = 100; pv[P_LSVERB] = 40; pv[P_VNCOMP] = 50; pv[P_VNNOISE] = 30; pv[P_VNWOW] = 40; pv[P_VNFLUT] = 30; }
            load(sy, makeSaw(130.81f, 1.0f), c.machine);
            settle(sy, pv);
            for (int k = 0; k < 8; ++k) sy.noteOn(pv, 48 + k * 3, 100);
            std::vector<float> L(128), R(128);
            const int blocks = 44100 * 4 / 128;
            const auto t0 = std::chrono::steady_clock::now();
            for (int b = 0; b < blocks; ++b) sy.render(pv, L.data(), R.data(), 128, nullptr, nullptr);
            const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("CPU %-40s %.2f %% of real time on this machine\n", c.name, 100.0 * sec / 4.0);
            for (int k = 0; k < 8; ++k) sy.noteOff(pv, 48 + k * 3);
            settle(sy, pv);
        }
    }
#endif

    std::printf("%d checks passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}

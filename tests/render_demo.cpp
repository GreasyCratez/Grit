// render_demo.cpp - plays every built-in program offline (a short phrase), prints peak / RMS, and writes one WAV per
// program so they can be auditioned on a computer. Build with -O2 -Icommon; run from the project folder:
//   ./render_demo [out dir]
// SPDX-License-Identifier: MIT
#include "gr_factory.h"
#include "gr_synth.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using namespace gr;

static void writeStereo(const std::string& path, const std::vector<float>& L, const std::vector<float>& R)
{
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    const uint32_t n = (uint32_t)L.size(), bytes = n * 4;
    auto p32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto p16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); p32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    p32(16); p16(1); p16(2); p32(44100); p32(44100 * 4); p16(4); p16(16);
    std::fwrite("data", 1, 4, f); p32(bytes);
    for (uint32_t i = 0; i < n; ++i)
    {
        const int16_t s[2] = {(int16_t)std::lround(clampv(L[i], -1.0f, 1.0f) * 32767.0f), (int16_t)std::lround(clampv(R[i], -1.0f, 1.0f) * 32767.0f)};
        std::fwrite(s, 2, 2, f);
    }
    std::fclose(f);
}

int main(int argc, char** argv)
{
    const std::string out = argc > 1 ? argv[1] : "";
    std::unique_ptr<Synth> syp(new Synth());
    Synth& sy = *syp;
    sy.prepare(44100.0f);
    const std::vector<SampleEntry> list = scanSamples(".");
    if (list.size() < 16) { std::printf("run from the project folder (found %d samples)\n", (int)list.size()); return 2; }
    int bad = 0;
    for (int pr = 0; pr < kFactoryCount; ++pr)
    {
        int pv[kNumParams];
        for (int i = 0; i < kNumParams; ++i) pv[i] = kParams[i].def;
        for (const FactoryValue* fv = kFactory[pr].values; fv->param >= 0; ++fv) pv[fv->param] = fv->value;
        SampleSrc src;
        if (!loadWavMono(list[(size_t)pv[P_SAMPLE]].path, src)) { std::printf("cannot load %s\n", list[(size_t)pv[P_SAMPLE]].path.c_str()); return 2; }
        const int sp = sy.bank.h.spare();
        renderMachine(src, pv[P_MACHINE], rateKnobHz(pv[P_MRATE], machineOwnRate(pv[P_MACHINE], src.rate)), pv[P_MBITS] ? pv[P_MBITS] + 3 : 0, sy.bank.buf[sp].get(), kMaxSampleFrames, sy.bank.ms[sp]);
        sy.bank.h.publish(sp);
        SampleView sv;
        sv.data = src.mono.data(); sv.frames = (int)src.mono.size(); sv.rate = src.rate; sv.rootHz = midiToHz((float)pv[P_SMPROOT]);
        sv.start = 0; sv.end = sv.frames;
        buildWaveSet(pv[P_WTTABLE], *sy.sets.ws[sy.sets.hw.spare()], &sv);
        sy.sets.hw.publish(sy.sets.hw.spare());
        buildAddSpectra(sy.sets.spec[sy.sets.hs.spare()], &sv);
        sy.sets.hs.publish(sy.sets.hs.spare());
        sy.reset();
        // a phrase: three single notes, then a chord, 6 seconds in all (mono programs get the notes one by one too)
        const int total = 44100 * 6;
        std::vector<float> L((size_t)total), R((size_t)total), in((size_t)total);
        for (int i = 0; i < total; ++i) in[(size_t)i] = 0.3f * (float)std::sin(2 * M_PI * 220.0 * i / 44100.0) * (0.5f + 0.5f * (float)std::sin(2 * M_PI * 3.0 * i / 44100.0));
        struct Ev { int at, note, vel; };
        const int base = pv[P_SMPROOT] <= 48 ? 36 : 48;
        const Ev evs[] = {{0, base + 12, 100}, {22050, -(base + 12), 0}, {22050, base + 19, 80}, {44100, -(base + 19), 0}, {44100, base + 7, 120}, {66150, -(base + 7), 0},
                          {88200, base, 100}, {88200, base + 12, 90}, {88300, base + 15, 90}, {88400, base + 19, 90}, {176400, -base, 0}, {176400, -(base + 12), 0},
                          {176400, -(base + 15), 0}, {176400, -(base + 19), 0}};
        size_t ei = 0;
        for (int done = 0; done < total; done += 64)
        {
            while (ei < sizeof(evs) / sizeof(evs[0]) && evs[ei].at <= done)
            {
                if (evs[ei].note > 0) sy.noteOn(pv, evs[ei].note, evs[ei].vel); else sy.noteOff(pv, -evs[ei].note);
                ++ei;
            }
            const int n = std::min(64, total - done);
            sy.render(pv, L.data() + done, R.data() + done, n, in.data() + done, in.data() + done);
        }
        float pk = 0.0f;
        double e = 0.0;
        bool fin = true;
        for (int i = 0; i < total; ++i)
        {
            if (!(L[(size_t)i] == L[(size_t)i])) fin = false;
            pk = std::fmax(pk, std::fmax(std::fabs(L[(size_t)i]), std::fabs(R[(size_t)i])));
            if (i < 176400) e += 0.5 * ((double)L[(size_t)i] * L[(size_t)i] + (double)R[(size_t)i] * R[(size_t)i]);
        }
        const float rmsDb = 10.0f * (float)std::log10(e / 176400.0 + 1e-12);
        const float pkDb = 20.0f * std::log10(pk + 1e-9f);
        const bool ok = fin && pkDb < -0.1f && rmsDb > -36.0f && rmsDb < -8.0f;
        if (!ok) ++bad;
        std::printf("%-18s peak %6.1f dB  rms %6.1f dB  %s\n", kFactory[pr].name, pkDb, rmsDb, ok ? "" : "<-- check");
        if (!out.empty())
        {
            char nm[96];
            std::snprintf(nm, sizeof(nm), "%s/%02d %s.wav", out.c_str(), pr + 1, kFactory[pr].name);
            writeStereo(nm, L, R);
        }
        sy.allNotesOff();
        std::vector<float> a(4096), b(4096);
        for (int k = 0; k < 40; ++k) sy.render(pv, a.data(), b.data(), 4096, nullptr, nullptr);
    }
    std::printf("%d programs, %d to check\n", kFactoryCount, bad);
    return 0;
}

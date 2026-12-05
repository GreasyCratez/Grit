// bench.cpp - where the CPU goes: 8 held voices, one thing switched on at a time. Build with -O2 -Icommon.
// SPDX-License-Identifier: MIT
#include "gr_synth.h"

#include <chrono>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>

using namespace gr;

int main()
{
    std::unique_ptr<Synth> syp(new Synth());
    Synth& sy = *syp;
    sy.prepare(44100.0f);
    SampleSrc src;
    src.rate = 44100.0f;
    src.mono.resize(44100);
    for (int i = 0; i < 44100; ++i)
    {
        double v = 0;
        for (int h = 1; h <= 40; ++h) v += std::sin(2 * M_PI * 130.81 * h * i / 44100.0) / h;
        src.mono[(size_t)i] = (float)(0.5 * v);
    }
    struct Case { const char* name; std::function<void(int*)> set; };
    const std::vector<Case> cases = {
        {"sample, Clean, no filter", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; }},
        {"sample, Mirage (drop), no filter", [](int* p) { p[P_MACHINE] = kMacMirage; p[P_FTYPE] = kFltOff; }},
        {"sample, S950 (var clock), no filter", [](int* p) { p[P_MACHINE] = kMacS950; p[P_FTYPE] = kFltOff; }},
        {"sample, ASR-10 (linear), no filter", [](int* p) { p[P_MACHINE] = kMacASR10; p[P_FTYPE] = kFltOff; }},
        {"  + filter Mirage", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltMirage; }},
        {"  + filter SP-1200", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltSP1200; }},
        {"  + filter S950", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltS950; }},
        {"  + filter MPC3000", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltMPC3000; }},
        {"  + filter ASR", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltASR; }},
        {"  + filter TX16W", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltTX16W; }},
        {"  + filter FZ-1", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltFZ1; }},
        {"  + filter S-10", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltS10; }},
        {"  + filter SP-303", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltSP303; }},
        {"osc saw only", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_SMPLEVEL] = 0; p[P_OSCLEVEL] = 100; }},
        {"osc square + sub only", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_SMPLEVEL] = 0; p[P_OSCLEVEL] = 100; p[P_OSCWAVE] = 1; p[P_OSCSUB] = 50; }},
        {"wavetable only", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_SMPLEVEL] = 0; p[P_WTLEVEL] = 100; }},
        {"additive 16 only", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_SMPLEVEL] = 0; p[P_ADDLEVEL] = 100; }},
        {"additive 32 only", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_SMPLEVEL] = 0; p[P_ADDLEVEL] = 100; p[P_ADDPARTS] = 32; }},
        {"sample + resonator string", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_RESMIX] = 50; p[P_RESMODEL] = kResString; }},
        {"sample + resonator modal", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_RESMIX] = 50; p[P_RESMODEL] = kResModal; }},
        {"sample + 8 mod slots", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; for (int k = 0; k < 8; ++k) { p[P_M1SRC + 3 * k] = 1 + k; p[P_M1DEST + 3 * k] = 16; p[P_M1AMT + 3 * k] = 5; } }},
        {"sample + drive", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_DRVAMT] = 50; }},
        {"sample + crusher", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_CRBITS] = 8; p[P_CRRATE] = 70; }},
        {"sample + lossy 1024", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_LSMIX] = 100; p[P_LSSPEED] = 50; }},
        {"sample + lossy 256", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_LSMIX] = 100; p[P_LSSPEED] = 90; }},
        {"sample + lossy + verb", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_LSMIX] = 100; p[P_LSVERB] = 50; }},
        {"sample + vinyl (all)", [](int* p) { p[P_MACHINE] = kMacClean; p[P_FTYPE] = kFltOff; p[P_VNCOMP] = 50; p[P_VNNOISE] = 50; p[P_VNWOW] = 50; p[P_VNFLUT] = 50; }},
        {"typical: Mirage + Mirage filter", [](int* p) { p[P_MACHINE] = kMacMirage; p[P_FTYPE] = kFltMirage; }},
        {"typical: SP-1200 + SP filter + vinyl", [](int* p) { p[P_MACHINE] = kMacSP1200; p[P_FTYPE] = kFltSP1200; p[P_VNCOMP] = 50; p[P_VNNOISE] = 30; }},
        {"everything", [](int* p) { p[P_MACHINE] = kMacSP1200; p[P_FTYPE] = kFltMirage; p[P_OSCLEVEL] = 60; p[P_WTLEVEL] = 60; p[P_ADDLEVEL] = 60; p[P_ADDPARTS] = 32;
                                    p[P_RESMIX] = 50; p[P_RESMODEL] = kResModal; p[P_DRVAMT] = 40; p[P_CRBITS] = 10; p[P_CRRATE] = 80; p[P_LSMIX] = 100; p[P_LSVERB] = 40;
                                    p[P_VNCOMP] = 50; p[P_VNNOISE] = 30; p[P_VNWOW] = 40; p[P_VNFLUT] = 30; }},
    };
    for (const Case& c : cases)
    {
        int pv[kNumParams];
        for (int i = 0; i < kNumParams; ++i) pv[i] = kParams[i].def;
        pv[P_SMPLOOP] = kLoopFwd; pv[P_FCUT] = 90; pv[P_FRES] = 50; pv[P_M1SRC] = 0;
        c.set(pv);
        const int sp = sy.bank.h.spare();
        renderMachine(src, pv[P_MACHINE], 0.0f, 0, sy.bank.buf[sp].get(), kMaxSampleFrames, sy.bank.ms[sp]);
        sy.bank.h.publish(sp);
        sy.reset();
        for (int k = 0; k < 8; ++k) sy.noteOn(pv, 48 + k * 3, 100);
        std::vector<float> L(128), R(128);
        const int blocks = 44100 * 6 / 128;
        double best = 1e9;
        for (int rep = 0; rep < 3; ++rep)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int b = 0; b < blocks; ++b) sy.render(pv, L.data(), R.data(), 128, nullptr, nullptr);
            const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (sec < best) best = sec;
        }
        std::printf("%-40s %5.2f %%   (%d voices)\n", c.name, 100.0 * best / 6.0, sy.activeVoices());
        for (int k = 0; k < 8; ++k) sy.noteOff(pv, 48 + k * 3);
        sy.allNotesOff();
        for (int b = 0; b < 400; ++b) sy.render(pv, L.data(), R.data(), 128, nullptr, nullptr);
    }
    return 0;
}

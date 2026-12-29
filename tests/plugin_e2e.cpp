// End-to-end check of the REAL Grit and Grit In libraries, driven through the VST2 interface the way the MPC drives
// them (two separate libraries in one process):
//   * parameter layout and value texts, the built-in programs, every program sounding,
//   * the sample list (built in + "Grit Samples" on the drive), the - / + keys and Rescan,
//   * Machine / Rate / Bits taking the sample in again,
//   * Grit In -> Grit: the input heard direct and through a voice, recording to a sample that is saved and played,
//   * a saved project restored into a fresh instance finds its sample again,
//   * host notifications never come from the audio thread.
//   g++ -std=c++17 -O2 -I<sdk>/framework -Icommon tests/plugin_e2e.cpp -ldl -lpthread -o plugin_e2e
//   ./plugin_e2e <grit.so> <grit-in.so>        (run from the project folder)
#include "mpc_vst2_abi.h"
#include "gr_factory.h"
#include "gr_params.h"
#include <dlfcn.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace gr;

static std::atomic<int> automates{0}, automatesOnAudio{0};
// src/gc_preset_report.h reports every parameter from process() after a preset pick, then asks for one display update:
// the only notifications the audio thread may send
static std::atomic<bool> reportDue{false};
static std::thread::id audioThread;

static VstIntPtr host(AEffect*, VstInt32 op, VstInt32 index, VstIntPtr, void*, float)
{
    if (op == audioMasterUpdateDisplay) reportDue.store(false);
    if (op == audioMasterAutomate && index >= 0 && index < kNumParams)
    {
        ++automates;
        if (std::this_thread::get_id() == audioThread && !reportDue.load()) ++automatesOnAudio;
    }
    return op == 1 ? 2400 : 0;
}

static int fails = 0, passes = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } else ++passes; } while (0)
static void settle(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

typedef AEffect* (*Main)(audioMasterCallback);
static AEffect* e = nullptr;       // Grit
static AEffect* fx = nullptr;      // Grit In
static const int kBlock = 256;
static std::vector<float> bufL(kBlock), bufR(kBlock), fxL(kBlock), fxR(kBlock);
static double inPhase = 0.0;
static float inAmp = 0.0f;         // level of the 1 kHz tone fed into Grit In (0 = silence)
static std::vector<float> capture;

// one block: Grit In first (as a track before the instrument's), then Grit
static float block(const std::vector<std::vector<uint8_t>>& midi = {})
{
    if (fx)
    {
        for (int i = 0; i < kBlock; ++i)
        {
            fxL[i] = fxR[i] = inAmp * (float)std::sin(inPhase);
            inPhase += 2.0 * M_PI * 1000.0 / 44100.0;
        }
        float* io[2] = {fxL.data(), fxR.data()};
        fx->processReplacing(fx, io, io, kBlock);
    }
    static VstMidiEvent ev[16];
    static struct { VstInt32 numEvents; VstIntPtr reserved; VstEvent* events[16]; } list;
    list.numEvents = (VstInt32)midi.size();
    for (size_t i = 0; i < midi.size() && i < 16; ++i)
    {
        std::memset(&ev[i], 0, sizeof(ev[i]));
        ev[i].type = kVstMidiType; ev[i].byteSize = sizeof(VstMidiEvent);
        for (size_t k = 0; k < 3 && k < midi[i].size(); ++k) ev[i].midiData[k] = (char)midi[i][k];
        list.events[i] = (VstEvent*)&ev[i];
    }
    e->dispatcher(e, effProcessEvents, 0, 0, &list, 0);
    float* io[2] = {bufL.data(), bufR.data()};
    e->processReplacing(e, io, io, kBlock);
    float pk = 0.0f;
    for (int i = 0; i < kBlock; ++i)
    {
        if (!(bufL[i] == bufL[i]) || !(bufR[i] == bufR[i])) return 1e9f;
        pk = std::max(pk, std::max(std::fabs(bufL[i]), std::fabs(bufR[i])));
    }
    capture.insert(capture.end(), bufL.begin(), bufL.end());
    return pk;
}

static float peakOf(int blocks, const std::vector<std::vector<uint8_t>>& midi = {})
{
    float pk = 0.0f;
    for (int b = 0; b < blocks; ++b) pk = std::max(pk, block(b == 0 ? midi : std::vector<std::vector<uint8_t>>()));
    return pk;
}

static float toneIn(const std::vector<float>& x, size_t a, size_t b, float hz)
{
    double s = 0, c = 0;
    if (b > x.size()) b = x.size();
    for (size_t i = a; i < b; ++i) { s += x[i] * std::sin(2 * M_PI * hz * (double)i / 44100.0); c += x[i] * std::cos(2 * M_PI * hz * (double)i / 44100.0); }
    return b > a ? (float)(2.0 * std::sqrt(s * s + c * c) / (double)(b - a)) : 0.0f;
}

static std::string display(int i) { char buf[256] = {}; e->dispatcher(e, effGetParamDisplay, i, 0, buf, 0); return buf; }
static std::string pname(int i) { char buf[256] = {}; e->dispatcher(e, effGetParamName, i, 0, buf, 0); return buf; }
static float normOf(int i, int v) { const ParamDef& d = kParams[i]; return d.hi == d.lo ? 0.0f : (float)(v - d.lo) / (float)(d.hi - d.lo); }
static int plainOf(AEffect* a, int i) { const ParamDef& d = kParams[i]; return (int)std::lround(d.lo + a->getParameter(a, i) * (d.hi - d.lo)); }
static int plainOf(int i) { return plainOf(e, i); }
static void setp(int i, int v) { e->setParameter(e, i, normOf(i, v)); }

static AEffect* openOne(Main entryFn)
{
    AEffect* a = entryFn(host);
    a->dispatcher(a, effOpen, 0, 0, nullptr, 0);
    a->dispatcher(a, effSetSampleRate, 0, 0, nullptr, 44100.0f);
    a->dispatcher(a, effSetBlockSize, 0, kBlock, nullptr, 0);
    a->dispatcher(a, effMainsChanged, 0, 1, nullptr, 0);
    return a;
}
static void closeOne(AEffect* a) { a->dispatcher(a, effMainsChanged, 0, 0, nullptr, 0); a->dispatcher(a, effClose, 0, 0, nullptr, 0); }

// wait for a condition while audio keeps running (the plugin's worker hands data to the audio thread)
template <class F> static bool waitFor(int ms, F cond)
{
    for (int t = 0; t < ms; t += 20) { if (cond()) return true; block(); settle(20); }
    return cond();
}
static void run(int ms) { for (int t = 0; t < ms; t += 20) { block(); settle(20); } }

static bool startsWith(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }

int main(int argc, char** argv)
{
    if (argc < 3) { std::printf("usage: plugin_e2e <grit.so> <grit-in.so>\n"); return 2; }
    audioThread = std::this_thread::get_id();
    const std::string root = "/tmp/grit_e2e", drive = root + "/drive";
    const std::string folder = drive + "/VST2 Plugins/GreasyCratez - VST - Grit";
    const std::string user = drive + "/Grit Samples";
    if (std::system(("rm -rf '" + root + "' && mkdir -p '" + folder + "/Content' && cp -r Content/Samples '" + folder + "/Content/'").c_str()))
    { std::printf("cannot set up %s (run from the project folder)\n", root.c_str()); return 2; }
    if (std::system("rm -f /dev/shm/grit-inbus-v1 /tmp/grit-inbus-v1")) {}
    setenv("MPC_PLUGIN_FOLDER", folder.c_str(), 1);

    void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    void* libIn = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
    if (!lib || !libIn) { std::printf("dlopen: %s\n", dlerror()); return 2; }
    Main entryFn = (Main)dlsym(lib, "VSTPluginMain");
    Main entryIn = (Main)dlsym(libIn, "VSTPluginMain");
    e = openOne(entryFn);

    // ----- layout
    CHECK(e->numParams == kNumParams, "parameter count %d", e->numParams);
    for (int i = 0; i < kNumParams; ++i) CHECK(pname(i) == kParams[i].name, "param %d name %s", i, pname(i).c_str());
    CHECK(e->numPrograms == kFactoryCount, "built-in programs listed (%d)", e->numPrograms);
    CHECK((e->flags & effFlagsIsSynth) != 0 && e->numInputs == 0 && e->numOutputs == 2, "an instrument with 0 in / 2 out");
    {
        char nm[64] = {};
        e->dispatcher(e, effGetProgramNameIndexed, 0, 0, nm, 0);
        CHECK(std::string(nm) == kFactory[0].name, "program 0 name '%s'", nm);
    }
    CHECK(display(P_SAMPLE) == "01 Dusty Keys", "sample text '%s'", display(P_SAMPLE).c_str());
    CHECK(display(P_STATUS) == "Mirage 29.4k 8 bit 3.00 s", "status '%s'", display(P_STATUS).c_str());
    CHECK(display(P_FCUT) == "15.0 kHz" && display(P_SMPROOT) == "C 3" && display(P_MRATE) == "(29.4k)" && display(P_MBITS) == "(8 bit)"
          && display(P_CRBITS) == "Off" && display(P_CRRATE) == "Off" && display(P_AA) == "1 ms" && display(P_SMPEND) == "100.0 %"
          && display(P_PAN) == "Centre" && display(P_GLIDE) == "Off" && display(P_ADDODD) == "Both" && display(P_LSGATE) == "Off",
          "value texts: '%s' '%s' '%s' '%s' '%s' '%s' '%s' '%s' '%s' '%s' '%s' '%s'", display(P_FCUT).c_str(), display(P_SMPROOT).c_str(),
          display(P_MRATE).c_str(), display(P_MBITS).c_str(), display(P_CRBITS).c_str(), display(P_CRRATE).c_str(), display(P_AA).c_str(),
          display(P_SMPEND).c_str(), display(P_PAN).c_str(), display(P_GLIDE).c_str(), display(P_ADDODD).c_str(), display(P_LSGATE).c_str());
    for (int i = 0; i < kNumParams; ++i) CHECK(display(i).size() <= 31, "text of %s too long: '%s'", kParams[i].id, display(i).c_str());

    // ----- sound
    float pk = peakOf(60, {{0x90, 60, 100}, {0x90, 64, 100}, {0x90, 67, 100}});
    CHECK(pk > 0.02f && pk <= 1.0f, "notes sound and stay under full scale (peak %.3f)", pk);
    peakOf(40, {{0x80, 60, 0}, {0x80, 64, 0}, {0x80, 67, 0}});
    peakOf(1, {{0xB0, 74, 64}, {0xB0, 71, 127}});
    CHECK(plainOf(P_FCUT) == 64 && plainOf(P_FRES) == 100, "CC74/71 -> %d %d", plainOf(P_FCUT), plainOf(P_FRES));
    settle(150);
    CHECK(automates.load() > 0, "CC changes announced to the host");

    // ----- every built-in program loads its sample and sounds
    for (int pr = 0; pr < kFactoryCount; ++pr)
    {
        reportDue.store(true);
        e->dispatcher(e, effSetProgram, 0, pr, nullptr, 0);
        int want = kParams[P_SAMPLE].def, machine = kParams[P_MACHINE].def, inlevel = 0;
        for (const FactoryValue* fv = kFactory[pr].values; fv->param >= 0; ++fv)
        {
            if (fv->param == P_SAMPLE) want = fv->value;
            if (fv->param == P_MACHINE) machine = fv->value;
            if (fv->param == P_INLEVEL) inlevel = fv->value;
            CHECK(plainOf(fv->param) == fv->value, "%s: %s is %d, want %d", kFactory[pr].name, kParams[fv->param].id, plainOf(fv->param), fv->value);
        }
        const bool ok = waitFor(3000, [&] { return startsWith(display(P_STATUS), kCh_machine[machine]) && plainOf(P_SAMPLE) == want; });
        CHECK(ok, "%s: status '%s' (machine %s)", kFactory[pr].name, display(P_STATUS).c_str(), kCh_machine[machine]);
        run(250);
        pk = peakOf(80, {{0x90, 55, 105}});
        if (inlevel == 0) CHECK(pk > 0.01f && pk <= 1.0f, "%s sounds (peak %.4f)", kFactory[pr].name, pk);
        else CHECK(pk <= 1.0f, "%s stays bounded (peak %.4f)", kFactory[pr].name, pk);
        peakOf(60, {{0x80, 55, 0}});
        peakOf(1, {{0xB0, 123, 0}});
        run(200);
    }

    // ----- the sample list: built in, then "Grit Samples" on the drive
    int initProg = 0;
    for (int pr = 0; pr < kFactoryCount; ++pr) if (std::string(kFactory[pr].name) == "Init Grit") initProg = pr;
    reportDue.store(true);
    e->dispatcher(e, effSetProgram, 0, initProg, nullptr, 0);                  // Init Grit: Clean machine, no filter
    CHECK(waitFor(3000, [] { return startsWith(display(P_STATUS), "Clean"); }), "Init Grit: status '%s'", display(P_STATUS).c_str());
    setp(P_SMPNEXT, 1);
    CHECK(waitFor(2000, [] { return plainOf(P_SAMPLE) == 1 && plainOf(P_SMPNEXT) == 0; }), "Sample + -> %d, key released %d", plainOf(P_SAMPLE), plainOf(P_SMPNEXT));
    CHECK(display(P_SAMPLE) == "02 Jazz Chord", "sample text '%s'", display(P_SAMPLE).c_str());
    setp(P_SMPPREV, 1);
    CHECK(waitFor(2000, [] { return plainOf(P_SAMPLE) == 0; }), "Sample - -> %d", plainOf(P_SAMPLE));
    setp(P_SMPPREV, 1);
    CHECK(waitFor(2000, [] { return plainOf(P_SAMPLE) == 15; }), "Sample - wraps to the last (%d)", plainOf(P_SAMPLE));
    {
        // a user sample: a 2 s, 500 Hz tone, 24-bit stereo at 48 kHz (not the plugin's own format)
        if (std::system(("mkdir -p '" + user + "'").c_str())) {}
        std::FILE* f = std::fopen((user + "/My Tone.wav").c_str(), "wb");
        const uint32_t frames = 96000, bytes = frames * 6;
        auto p32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
        auto p16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
        std::fwrite("RIFF", 1, 4, f); p32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
        p32(16); p16(1); p16(2); p32(48000); p32(48000 * 6); p16(6); p16(24);
        std::fwrite("data", 1, 4, f); p32(bytes);
        for (uint32_t i = 0; i < frames; ++i)
        {
            const int32_t v = (int32_t)(0.7 * 8388607.0 * std::sin(2 * M_PI * 500.0 * i / 48000.0));
            for (int c = 0; c < 2; ++c) { const uint8_t b3[3] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16)}; std::fwrite(b3, 1, 3, f); }
        }
        std::fclose(f);
    }
    setp(P_RESCAN, 1);
    CHECK(waitFor(3000, [] { return display(P_STATUS) == "17 samples found" && plainOf(P_RESCAN) == 0; }), "rescan: '%s'", display(P_STATUS).c_str());
    setp(P_SAMPLE, 16);
    CHECK(waitFor(3000, [] { return startsWith(display(P_STATUS), "Clean 48.0k 16 bit 2.00 s"); }), "user sample loaded: '%s'", display(P_STATUS).c_str());
    CHECK(display(P_SAMPLE) == "17 My Tone", "sample text '%s'", display(P_SAMPLE).c_str());
    run(200);
    capture.clear();
    peakOf(100, {{0x90, 60, 100}});
    CHECK(toneIn(capture, 4000, 24000, 500.0f) > 0.05f, "user sample plays at its pitch on the root key (%.4f)", toneIn(capture, 4000, 24000, 500.0f));
    peakOf(40, {{0x80, 60, 0}});
    capture.clear();
    peakOf(100, {{0x90, 72, 100}});
    CHECK(toneIn(capture, 4000, 24000, 1000.0f) > 0.05f, "an octave up plays 1 kHz (%.4f)", toneIn(capture, 4000, 24000, 1000.0f));
    peakOf(40, {{0x80, 72, 0}});

    // ----- the waveform display follows the sample and the selection
    {
        auto col = [](int c) { return plainOf(P_WV001 + c); };
        CHECK(waitFor(2000, [&] { return col(40) % kWaveLevels > 20 && col(120) % kWaveLevels > 20; }), "waveform columns %d %d", col(40), col(120));
        CHECK(col(40) / kWaveLevels == 0, "whole sample selected: column shade %d", col(40) / kWaveLevels);
        CHECK(display(P_EDINFO) == "2.00 s  sel 0.00 - 2.00 s", "edit info '%s'", display(P_EDINFO).c_str());
        setp(P_SMPSTART, 250); setp(P_SMPEND, 750);
        CHECK(waitFor(2000, [&] { return col(10) / kWaveLevels == 1 && col(80) / kWaveLevels == 0 && col(150) / kWaveLevels == 1; }),
              "selection shading %d %d %d", col(10), col(80), col(150));
        CHECK(display(P_EDINFO) == "2.00 s  sel 0.50 - 1.50 s", "edit info '%s'", display(P_EDINFO).c_str());
        // a program or the host writing over a display value does not stick
        setp(P_WV001 + 80, 95);
        CHECK(waitFor(2000, [&] { return col(80) / kWaveLevels == 0; }), "display value put back (%d)", col(80));

        // ----- the editor: trim keeps the selection, in a copy; the user's file is not touched
        setp(P_EDZERO, 0);
        setp(P_EDTRIM, 1);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Trimmed to 1.00 s"; }), "trim: '%s'", display(P_STATUS).c_str());
        CHECK(plainOf(P_EDTRIM) == 0 && plainOf(P_SMPSTART) == 0 && plainOf(P_SMPEND) == 1000, "trim: key %d, region %d..%d", plainOf(P_EDTRIM), plainOf(P_SMPSTART), plainOf(P_SMPEND));
        CHECK(display(P_SAMPLE) == "18 My Tone E1", "edited copy selected: '%s'", display(P_SAMPLE).c_str());
        CHECK(std::system(("test -s '" + user + "/My Tone E1.wav' && test $(stat -c %s '" + user + "/My Tone.wav') -eq 576044").c_str()) == 0, "copy written, original untouched");
        CHECK(waitFor(2000, [] { return display(P_EDINFO) == "1.00 s  sel 0.00 - 1.00 s"; }), "edit info '%s'", display(P_EDINFO).c_str());
        run(200);
        capture.clear();
        peakOf(100, {{0x90, 60, 100}});
        CHECK(toneIn(capture, 4000, 24000, 500.0f) > 0.05f, "the trimmed sample plays (%.4f)", toneIn(capture, 4000, 24000, 500.0f));
        peakOf(40, {{0x80, 60, 0}});
        // further edits go on in that copy
        setp(P_EDNORM, 1);
        CHECK(waitFor(4000, [] { return startsWith(display(P_STATUS), "Normalized (+2.1 dB)"); }), "normalize: '%s'", display(P_STATUS).c_str());
        CHECK(display(P_SAMPLE) == "18 My Tone E1" && std::system(("test ! -e '" + user + "/My Tone E2.wav'").c_str()) == 0, "still the same copy: '%s'", display(P_SAMPLE).c_str());
        setp(P_SMPSTART, 500);
        setp(P_EDSIL, 1);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Silenced 0.50 s"; }), "silence: '%s'", display(P_STATUS).c_str());
        setp(P_EDCUT, 1);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Cut 0.50 s, 0.50 s left"; }), "cut: '%s'", display(P_STATUS).c_str());
        setp(P_EDUNDO, 1);
        CHECK(waitFor(4000, [] { return startsWith(display(P_STATUS), "Undone") && display(P_EDINFO) == "1.00 s  sel 0.00 - 1.00 s"; }),
              "undo: '%s' '%s'", display(P_STATUS).c_str(), display(P_EDINFO).c_str());
        setp(P_EDFADE, 50); setp(P_EDFIN, 1);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Fade in 0.50 s"; }), "fade in: '%s'", display(P_STATUS).c_str());
        setp(P_EDFOUT, 1);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Fade out 0.50 s"; }), "fade out: '%s'", display(P_STATUS).c_str());
        setp(P_EDREV, 1);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Reversed 1.00 s"; }), "reverse: '%s'", display(P_STATUS).c_str());
        setp(P_EDGAIN, -6); setp(P_EDGAINAP, 1);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Gain -6 dB"; }), "gain: '%s'", display(P_STATUS).c_str());
        CHECK(display(P_EDGAIN) == "-6 dB" && display(P_EDZOOM) == "1x", "texts '%s' '%s'", display(P_EDGAIN).c_str(), display(P_EDZOOM).c_str());
        pk = peakOf(200, {{0x90, 60, 100}});                                   // (its first half is the silenced part, reversed)
        CHECK(pk > 0.01f && pk <= 1.0f, "edited sample sounds (%.3f)", pk);
        peakOf(40, {{0x80, 60, 0}});
        // a built-in sample: the edit lands in Grit Samples, the built-in stays
        setp(P_SAMPLE, 12);
        CHECK(waitFor(3000, [] { return startsWith(display(P_STATUS), "Clean 44.1k 16 bit 0.16 s"); }), "hat loaded: '%s'", display(P_STATUS).c_str());
        setp(P_EDREV, 1);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Reversed 0.16 s"; }), "reverse hat: '%s'", display(P_STATUS).c_str());
        CHECK(display(P_SAMPLE) == "13 Hat E1" && std::system(("test -s '" + user + "/13 Hat E1.wav' && test -s '" + folder + "/Content/Samples/13 Hat.wav'").c_str()) == 0,
              "built-in edit: '%s'", display(P_SAMPLE).c_str());
        setp(P_EDZERO, 1);
    }

    // ----- the browser: places > drive > folders > a WAV, copied into Grit Samples and loaded
    {
        if (std::system(("mkdir -p '" + drive + "/Packs/Kit A' '" + drive + "/Packs/Kit B' && cp '" + folder + "/Content/Samples/12 Snare.wav' '" + drive +
                         "/Packs/Kit A/Snare X.wav' && cp '" + folder + "/Content/Samples/11 Kick.wav' '" + drive + "/Packs/Kit A/Kick X.wav' && echo hi > '" +
                         drive + "/Packs/Kit A/readme.txt'").c_str())) {}
        const int mid = P_BRL1 + kBrowseLines / 2;
        // "Grit Samples" did not exist when the plugin started: Rescan lists the places again, the cursor stays on its entry
        // (a saved edit put the browser on it, in Grit Samples)
        CHECK(display(P_BRPATH) == "..p/grit_e2e/drive/Grit Samples" && display(mid) == "13 Hat E1.wav", "the edit copy is shown: '%s' '%s'", display(P_BRPATH).c_str(), display(mid).c_str());
        setp(P_BRBACK, 1); run(100); setp(P_BRDOWN, 1); run(100);
        setp(P_RESCAN, 1);
        CHECK(waitFor(3000, [&] { return display(P_BRPATH) == "Places" && display(mid) == "[drive]" && display(mid - 1) == "[Grit Samples]"; }),
              "places: '%s' '%s' '%s'", display(P_BRPATH).c_str(), display(mid - 1).c_str(), display(mid).c_str());
        setp(P_BRUP, 1);
        CHECK(waitFor(2000, [&] { return display(mid) == "[Grit Samples]" && display(mid - 1).empty(); }), "up: '%s' (nothing above the first entry: '%s')",
              display(mid).c_str(), display(mid - 1).c_str());
        setp(P_BRDOWN, 1);
        CHECK(waitFor(2000, [&] { return display(mid) == "[drive]" && plainOf(P_BRDOWN) == 0; }), "down: '%s'", display(mid).c_str());
        setp(P_BROPEN, 1);
        CHECK(waitFor(2000, [&] { return display(P_BRPATH) == "/tmp/grit_e2e/drive" && display(mid) == "[Grit Samples]" && display(mid + 1) == "[Packs]"; }),
              "drive: '%s' '%s' '%s'", display(P_BRPATH).c_str(), display(mid).c_str(), display(mid + 1).c_str());
        setp(P_BRPK1 + kBrowseLines / 2 + 1, 1);                               // touch the line under the cursor
        CHECK(waitFor(2000, [&] { return display(mid) == "[Packs]"; }), "pick: '%s'", display(mid).c_str());
        setp(P_BRPK1 + kBrowseLines / 2, 1);                                   // touch the cursor line: open
        CHECK(waitFor(2000, [&] { return display(P_BRPATH) == "/tmp/grit_e2e/drive/Packs" && display(mid) == "[Kit A]"; }), "packs: '%s' '%s'", display(P_BRPATH).c_str(), display(mid).c_str());
        setp(P_BRPOS, 999);                                                    // the knob: the end of the list
        CHECK(waitFor(2000, [&] { return display(mid) == "[Kit B]" && display(mid + 1).empty(); }), "knob: '%s'", display(mid).c_str());
        CHECK(display(P_BRPOS) == "2/2 Kit B", "browse text '%s'", display(P_BRPOS).c_str());
        setp(P_BRUP, 1);
        CHECK(waitFor(2000, [&] { return display(mid) == "[Kit A]" && plainOf(P_BRPOS) == 0; }), "up: '%s' pos %d", display(mid).c_str(), plainOf(P_BRPOS));
        setp(P_BROPEN, 1);
        CHECK(waitFor(2000, [&] { return display(mid) == "Kick X.wav" && display(mid + 1) == "Snare X.wav" && display(mid + 2).empty(); }),
              "kit: '%s' '%s' '%s' (only WAV files are listed)", display(mid).c_str(), display(mid + 1).c_str(), display(mid + 2).c_str());
        setp(P_BRDOWN, 1);
        CHECK(waitFor(2000, [&] { return display(mid) == "Snare X.wav"; }), "down: '%s'", display(mid).c_str());
        setp(P_BROPEN, 1);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Snare X 0.36 s"; }), "load: '%s'", display(P_STATUS).c_str());
        CHECK(std::system(("test -s '" + user + "/Snare X.wav'").c_str()) == 0, "copied into Grit Samples");
        CHECK(display(P_SAMPLE).find("Snare X") != std::string::npos, "selected: '%s'", display(P_SAMPLE).c_str());
        run(200);
        pk = peakOf(40, {{0x90, 60, 100}});
        CHECK(pk > 0.02f && pk <= 1.0f, "the loaded file sounds (%.3f)", pk);
        peakOf(40, {{0x80, 60, 0}});
        // loading the same file again does not make a second copy
        setp(P_SAMPLE, 0);
        CHECK(waitFor(3000, [] { return startsWith(display(P_STATUS), "Clean 44.1k 16 bit 3.00 s"); }), "back to keys: '%s'", display(P_STATUS).c_str());
        setp(P_BROPEN, 1);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Snare X 0.36 s"; }), "load again: '%s'", display(P_STATUS).c_str());
        CHECK(std::system(("test ! -e '" + user + "/Snare X 2.wav'").c_str()) == 0, "no second copy");
        setp(P_BRBACK, 1);
        CHECK(waitFor(2000, [&] { return display(P_BRPATH) == "/tmp/grit_e2e/drive/Packs" && display(mid) == "[Kit A]"; }), "back: '%s' '%s'", display(P_BRPATH).c_str(), display(mid).c_str());
        setp(P_BRBACK, 1); run(100); setp(P_BRBACK, 1);
        CHECK(waitFor(2000, [&] { return display(P_BRPATH) == "Places" && display(mid) == "[drive]"; }), "back to places: '%s' '%s'", display(P_BRPATH).c_str(), display(mid).c_str());
        setp(P_BRBACK, 1); run(100);
        CHECK(display(P_BRPATH) == "Places", "back at the top stays there");

        // ----- DELETE FILE: asks first, only files of Grit Samples itself, and lets go of what it erases
        {
            auto there = [&](const char* n) { return std::system(("test -e '" + drive + "/" + n + "'").c_str()) == 0; };
            auto del = [&] { setp(P_BRDEL, 1); run(350); };
            auto to = [&](const std::string& n) { for (int k = 0; k < 30 && display(mid) != n; ++k) { setp(P_BRDOWN, 1); run(80); } return display(mid) == n; };
            if (std::system(("mkdir -p '" + user + "/Sub' && cp '" + user + "/My Tone.wav' '" + user + "/Sub/Deep.wav' && cp '" + user + "/My Tone.wav' '" + user + "/AA Spare.wav'").c_str())) {}
            setp(P_RESCAN, 1); run(300);
            del(); del();
            CHECK(display(P_STATUS) == "Pick the file to delete first" && plainOf(P_BRDEL) == 0, "a drive is no file: '%s'", display(P_STATUS).c_str());
            setp(P_BRUP, 1); run(100); del(); del();
            CHECK(display(mid) == "[Grit Samples]" && there("Grit Samples"), "a folder is no file: '%s'", display(P_STATUS).c_str());
            setp(P_BROPEN, 1); run(150);
            CHECK(display(mid) == "[Sub]", "sub folder first: '%s'", display(mid).c_str());
            setp(P_BROPEN, 1); run(150); del(); del();
            CHECK(display(P_STATUS) == "Only files in Grit Samples" && there("Grit Samples/Sub/Deep.wav"), "a deeper file is safe: '%s'", display(P_STATUS).c_str());
            setp(P_BRBACK, 1); run(150);
            CHECK(to("Snare X.wav"), "found: '%s'", display(mid).c_str());
            const std::string playing = display(P_SAMPLE);
            CHECK(playing.find("Snare X") != std::string::npos, "Snare X plays: '%s'", playing.c_str());
            del();
            CHECK(display(P_STATUS) == "Delete Snare X? Press again" && there("Grit Samples/Snare X.wav"), "asks: '%s'", display(P_STATUS).c_str());
            setp(P_BRUP, 1); run(100); setp(P_BRDOWN, 1); run(100);
            CHECK(!startsWith(display(P_STATUS), "Delete"), "another key: the question is off: '%s'", display(P_STATUS).c_str());
            del();
            CHECK(there("Grit Samples/Snare X.wav") && startsWith(display(P_STATUS), "Delete Snare X?"), "asks again: '%s'", display(P_STATUS).c_str());
            run(6500);
            CHECK(!startsWith(display(P_STATUS), "Delete"), "six seconds: the question is off: '%s'", display(P_STATUS).c_str());
            del();
            CHECK(there("Grit Samples/Snare X.wav"), "too late is a new question");
            // a project load in between is no answer
            {
                void* c = nullptr; const VstIntPtr n = e->dispatcher(e, effGetChunk, 0, 0, &c, 0);
                std::vector<uint8_t> st((uint8_t*)c, (uint8_t*)c + n);
                e->dispatcher(e, effSetChunk, 0, (VstIntPtr)st.size(), st.data(), 0); run(300);
                del();
                CHECK(there("Grit Samples/Snare X.wav") && startsWith(display(P_STATUS), "Delete Snare X?"), "after a load it asks again: '%s'", display(P_STATUS).c_str());
            }
            setp(P_BRDEL, 1);
            CHECK(waitFor(3000, [] { return display(P_STATUS) == "Deleted: Snare X"; }), "deleted: '%s'", display(P_STATUS).c_str());
            CHECK(!there("Grit Samples/Snare X.wav") && there("Packs/Kit A/Snare X.wav"), "the copy is gone, the original stays");
            for (int k = 0; k < kBrowseLines; ++k) CHECK(display(P_BRL1 + k) != "Snare X.wav", "still listed");
            CHECK(display(P_SAMPLE).find("Snare X") == std::string::npos && plainOf(P_SAMPLE) == 0, "back to the sample before it: '%s'", display(P_SAMPLE).c_str());
            pk = peakOf(60, {{0x90, 60, 100}});
            CHECK(pk > 0.01f && pk <= 1.0f, "it sounds (%.3f)", pk);
            peakOf(40, {{0x80, 60, 0}});
            // a file that is not playing, before the playing one in the list: Sample moves along with it
            setp(P_SAMPLE, 18); run(500);
            CHECK(display(P_SAMPLE) == "19 My Tone", "my tone plays: '%s'", display(P_SAMPLE).c_str());
            for (int k = 0; k < 30; ++k) { setp(P_BRUP, 1); run(60); }
            CHECK(to("AA Spare.wav"), "spare: '%s'", display(mid).c_str());
            del(); setp(P_BRDEL, 1);
            CHECK(waitFor(3000, [] { return display(P_STATUS) == "Deleted: AA Spare"; }) && !there("Grit Samples/AA Spare.wav"), "spare deleted: '%s'", display(P_STATUS).c_str());
            run(400);
            CHECK(display(P_SAMPLE) == "18 My Tone" && there("Grit Samples/My Tone.wav"), "still my tone: '%s'", display(P_SAMPLE).c_str());
            setp(P_SAMPLE, 0); run(400);
        }
        // put the user's tone back for the tests that follow
        setp(P_SAMPLE, 17);                                                    // after "13 Hat E1" in the list now
        CHECK(waitFor(3000, [] { return display(P_SAMPLE) == "18 My Tone" && startsWith(display(P_STATUS), "Clean 48.0k"); }), "my tone again: '%s' '%s'", display(P_SAMPLE).c_str(), display(P_STATUS).c_str());
    }

    // ----- Machine / Rate / Bits take the sample in again
    setp(P_MACHINE, 9);          // SP-1200
    CHECK(waitFor(3000, [] { return startsWith(display(P_STATUS), "SP-1200 26.0k 12 bit"); }), "machine: '%s'", display(P_STATUS).c_str());
    CHECK(display(P_MRATE) == "(26.0k)" && display(P_MBITS) == "(12 bit)", "machine's own rate / bits '%s' '%s'", display(P_MRATE).c_str(), display(P_MBITS).c_str());
    setp(P_MRATE, 58); setp(P_MBITS, 3);                                       // 42 steps down: 2^-1.89 of 26.04 kHz
    CHECK(waitFor(3000, [] { return startsWith(display(P_STATUS), "SP-1200 7.0k 6 bit"); }), "rate / bits: '%s'", display(P_STATUS).c_str());
    CHECK(display(P_MRATE) == "7.0 kHz", "rate text '%s'", display(P_MRATE).c_str());
    pk = peakOf(60, {{0x90, 60, 100}});
    CHECK(pk > 0.02f && pk <= 1.0f, "crunched sample sounds (%.3f)", pk);
    peakOf(40, {{0x80, 60, 0}});
    // Sample Rate is heard: the same held note, the rate taken from the machine's own to an eighth of it. The note
    // carries on (it is not cut off), and it gets rougher: more of its energy is in the sample-to-sample movement.
    {
        setp(P_MBITS, 0); setp(P_MRATE, 100);
        CHECK(waitFor(3000, [] { return startsWith(display(P_STATUS), "SP-1200 26.0k 12 bit"); }), "own rate again: '%s'", display(P_STATUS).c_str());
        auto rough = [](size_t a, size_t b) {
            double e0 = 0, e1 = 0;
            for (size_t i = a + 1; i < b && i < capture.size(); ++i) { e0 += capture[i] * capture[i]; const double dd = capture[i] - capture[i - 1]; e1 += dd * dd; }
            return std::pair<double, double>(std::sqrt(e0 / (double)(b - a)), e0 > 0 ? std::sqrt(e1 / e0) : 0.0);
        };
        setp(P_SMPLOOP, 1);
        run(100);
        capture.clear();
        peakOf(60, {{0x90, 60, 100}});
        const auto own = rough(4000, capture.size());
        setp(P_MRATE, 34);                                                     // 66 steps down: 3.3 kHz
        CHECK(waitFor(3000, [] { return startsWith(display(P_STATUS), "SP-1200 3.3k"); }), "low rate: '%s'", display(P_STATUS).c_str());
        capture.clear();
        peakOf(60);
        const auto low = rough(4000, capture.size());
        CHECK(low.first > 0.4 * own.first, "the held note stopped when the rate changed (rms %.4f -> %.4f)", own.first, low.first);
        CHECK(low.second > 1.3 * own.second || low.second < 0.7 * own.second, "Sample Rate is not heard: roughness %.4f -> %.4f", own.second, low.second);
        peakOf(40, {{0x80, 60, 0}});
        setp(P_SMPLOOP, 0);
    }
    setp(P_MRATE, 100); setp(P_MBITS, 0); setp(P_MACHINE, 0);
    CHECK(waitFor(3000, [] { return startsWith(display(P_STATUS), "Clean"); }), "back to Clean: '%s'", display(P_STATUS).c_str());

    // ----- pick-lists: Open List says which is showing; choosing closes it, and so does loading a project
    {
        CHECK(plainOf(P_UIOPEN) == 0, "a list is open at the start (%d)", plainOf(P_UIOPEN));
        setp(P_UIOPEN, 2);                                                     // the Filter Type list
        run(150);
        CHECK(plainOf(P_UIOPEN) == 2, "the list closed by itself (%d)", plainOf(P_UIOPEN));
        setp(P_MACHINE, 3);                                                    // another menu's parameter moves: stays open
        run(150);
        CHECK(plainOf(P_UIOPEN) == 2, "the Filter list closed on a Machine change (%d)", plainOf(P_UIOPEN));
        const int before = automates.load();
        setp(P_FTYPE, 4);                                                      // a name in the list was touched
        CHECK(waitFor(1000, [] { return plainOf(P_UIOPEN) == 0; }), "the list stays open after a choice (%d)", plainOf(P_UIOPEN));
        CHECK(automates.load() > before, "the host was not told that the list closed");
        CHECK(plainOf(P_FTYPE) == 4 && display(P_FTYPE) == "MPC3000", "the choice itself: %d '%s'", plainOf(P_FTYPE), display(P_FTYPE).c_str());
        // straight from one list to another
        setp(P_UIOPEN, 1); run(100);
        setp(P_UIOPEN, 5); run(100);
        setp(P_MACHINE, 0);
        run(200);
        CHECK(plainOf(P_UIOPEN) == 5, "LFO list closed on a Machine change (%d)", plainOf(P_UIOPEN));
        setp(P_L1SHAPE, 2);
        CHECK(waitFor(1000, [] { return plainOf(P_UIOPEN) == 0; }), "LFO list stays open (%d)", plainOf(P_UIOPEN));
        setp(P_L1SHAPE, 0); setp(P_FTYPE, 0);
        // every list has its parameter
        for (int k = 0; k < kNumMenus; ++k) CHECK(kParams[kMenuParam[k]].kind == Kind::Choice && kParams[P_UIOPEN].nchoices == kNumMenus + 1, "menu %d", k);
    }

    // ----- Morph: the three modes sound, the partner is heard with its own Level at 0, Off is the sample alone
    {
        setp(P_SMPLOOP, 1); setp(P_OSCLEVEL, 0); setp(P_OSCWAVE, 0);
        run(150);
        float level[4] = {0, 0, 0, 0};
        for (int mode = 0; mode < 4; ++mode)
        {
            setp(P_MPHMODE, mode); setp(P_MPHAMT, 100); setp(P_MPHSRC, 0);
            run(100);
            capture.clear();
            pk = peakOf(60, {{0x90, 57, 100}});                                // A2 = 220 Hz: the saw's fundamental
            level[mode] = toneIn(capture, 4000, 13000, 220.0f);
            CHECK(pk > 0.01f && pk <= 1.0f, "morph mode %d sounds (%.4f)", mode, pk);
            peakOf(40, {{0x80, 57, 0}});
            run(100);
        }
        // the sample is the user's 1 kHz tone: with Morph at 100 the oscillator's 220 Hz is there, with Mode Off it is not
        CHECK(level[0] < 0.003f && level[1] > 0.02f && level[2] > 0.02f && level[3] > 0.02f, "220 Hz per mode: %.4f %.4f %.4f %.4f", level[0], level[1], level[2], level[3]);
        setp(P_MPHMODE, 0); setp(P_MPHAMT, 0); setp(P_SMPLOOP, 0);
    }

    // ----- Grit In -> Grit
    fx = openOne(entryIn);
    CHECK(fx->numParams == 3 && (fx->flags & effFlagsIsSynth) == 0 && fx->numInputs == 2 && fx->numOutputs == 2, "Grit In is a 2 in / 2 out effect");
    inAmp = 0.5f;
    setp(P_SMPLEVEL, 0);
    run(200);
    pk = peakOf(40);
    CHECK(pk < 1e-5f, "input is silent until it is turned up (%.6f)", pk);
    CHECK(std::fabs(fxL[10]) > 1e-4f || std::fabs(fxL[100]) > 1e-4f, "Grit In passes its track through (Thru on)");
    setp(P_INLEVEL, 100); setp(P_INROUTE, 1);
    capture.clear();
    peakOf(60);
    CHECK(toneIn(capture, 3000, 14000, 1000.0f) > 0.1f, "Direct: the input is heard (%.4f)", toneIn(capture, 3000, 14000, 1000.0f));
    setp(P_INROUTE, 0);
    pk = peakOf(60);
    capture.clear();
    pk = peakOf(40);
    CHECK(pk < 1e-4f, "Voices: silent with no key down (%.6f)", pk);
    capture.clear();
    peakOf(60, {{0x90, 60, 100}});
    CHECK(toneIn(capture, 3000, 14000, 1000.0f) > 0.03f, "Voices: a key lets the input through (%.4f)", toneIn(capture, 3000, 14000, 1000.0f));
    peakOf(60, {{0x80, 60, 0}});
    setp(P_INLEVEL, 0); setp(P_SMPLEVEL, 100);

    // ----- record the input, play it back
    setp(P_RECTHR, 20);
    inAmp = 0.0f;
    setp(P_REC, 1);
    CHECK(waitFor(2000, [] { return startsWith(display(P_STATUS), "Armed: waiting"); }), "armed: '%s'", display(P_STATUS).c_str());
    inAmp = 0.5f;
    CHECK(waitFor(2000, [] { return startsWith(display(P_STATUS), "Recording"); }), "recording: '%s'", display(P_STATUS).c_str());
    for (int b = 0; b < 44100 / kBlock; ++b) block();                          // one second of it
    setp(P_REC, 0);
    CHECK(waitFor(4000, [] { return startsWith(display(P_STATUS), "Saved Rec 001"); }), "saved: '%s'", display(P_STATUS).c_str());
    CHECK(std::system(("test -s '" + user + "/Rec 001.wav'").c_str()) == 0, "Rec 001.wav is in Grit Samples");
    CHECK(display(P_SAMPLE) == "20 Rec 001", "the recording is the selected sample: '%s'", display(P_SAMPLE).c_str());
    inAmp = 0.0f;
    run(300);
    capture.clear();
    peakOf(100, {{0x90, 60, 100}});
    CHECK(toneIn(capture, 3000, 20000, 1000.0f) > 0.1f, "the recording plays back (1 kHz %.4f)", toneIn(capture, 3000, 20000, 1000.0f));
    peakOf(40, {{0x80, 60, 0}});
    // a second recording with no threshold, cut short by the key
    setp(P_RECTHR, 0);
    inAmp = 0.4f;
    setp(P_REC, 1);
    for (int b = 0; b < 60; ++b) block();
    setp(P_REC, 0);
    CHECK(waitFor(4000, [] { return startsWith(display(P_STATUS), "Saved Rec 002"); }), "second recording: '%s'", display(P_STATUS).c_str());
    inAmp = 0.0f;

    // ----- a saved project restored into a new instance finds its sample again
    {
        void* chunk = nullptr;
        setp(P_FCUT, 77);
        setp(P_UIOPEN, 3);                                                     // saved with a list open
        run(100);
        const VstIntPtr n = e->dispatcher(e, effGetChunk, 0, 0, &chunk, 0);
        std::vector<uint8_t> saved((uint8_t*)chunk, (uint8_t*)chunk + n);
        CHECK(n > 100 && n < 200000, "state size %d bytes", (int)n);
        AEffect* b = openOne(entryFn);
        AEffect* keep = e;
        e = b;
        e->dispatcher(e, effSetChunk, 0, (VstIntPtr)saved.size(), saved.data(), 0);
        CHECK(waitFor(4000, [] { return display(P_SAMPLE) == "21 Rec 002" && startsWith(display(P_STATUS), "Clean 44.1k"); }),
              "restored: sample '%s' status '%s'", display(P_SAMPLE).c_str(), display(P_STATUS).c_str());
        CHECK(plainOf(P_FCUT) == 77, "restored cutoff %d", plainOf(P_FCUT));
        CHECK(waitFor(1000, [] { return plainOf(P_UIOPEN) == 0; }), "a project opened with a pick-list showing (%d)", plainOf(P_UIOPEN));
        CHECK(plainOf(P_MRATE) == 100, "a 0.3 state keeps its Sample Rate (%d)", plainOf(P_MRATE));
        run(200);
        capture.clear();
        peakOf(40, {{0x90, 60, 100}});
        CHECK(toneIn(capture, 2000, 9000, 1000.0f) > 0.05f, "restored instance plays the recording (%.4f)", toneIn(capture, 2000, 9000, 1000.0f));
        peakOf(20, {{0x80, 60, 0}});
        // Record Gain travels with a 0.5 state; one from before it existed resets it instead of keeping what this instance had
        {
            setp(P_RECGAIN, 7); setp(P_SPOUT, 2);
            run(20);
            void* ch = nullptr;
            const VstIntPtr cn = e->dispatcher(e, effGetChunk, 0, 0, &ch, 0);
            std::vector<uint8_t> st((uint8_t*)ch, (uint8_t*)ch + cn);
            auto u32 = [&](size_t at) { return (uint32_t)st[at] | (uint32_t)st[at + 1] << 8 | (uint32_t)st[at + 2] << 16 | (uint32_t)st[at + 3] << 24; };
            size_t pos = 12;
            for (uint32_t k = 0, np = u32(8); k < np && pos < st.size(); ++k) pos += 1u + st[pos] + 8u;
            CHECK(pos + 4 < st.size() && st[pos + 4] == 3, "state layout");
            setp(P_RECGAIN, -12);
            e->dispatcher(e, effSetChunk, 0, (VstIntPtr)st.size(), st.data(), 0);
            CHECK(plainOf(P_RECGAIN) == 7 && plainOf(P_SPOUT) == 2, "Record Gain restored as %d", plainOf(P_RECGAIN));
            if (pos + 4 < st.size()) st[pos + 4] = 2;
            e->dispatcher(e, effSetChunk, 0, (VstIntPtr)st.size(), st.data(), 0);
            CHECK(plainOf(P_RECGAIN) == 0 && plainOf(P_SPOUT) == 0, "an older state leaves Record Gain at %d", plainOf(P_RECGAIN));
        }
        // the sample has gone missing: say so, keep running
        if (std::system(("rm -f '" + user + "/Rec 002.wav'").c_str())) {}
        AEffect* c = openOne(entryFn);
        e = c;
        e->dispatcher(e, effSetChunk, 0, (VstIntPtr)saved.size(), saved.data(), 0);
        CHECK(waitFor(4000, [] { return display(P_STATUS) == "Missing: Rec 002"; }), "missing sample: '%s'", display(P_STATUS).c_str());
        pk = peakOf(20, {{0x90, 60, 100}});
        CHECK(pk <= 1.0f, "still runs (%.3f)", pk);
        // a state written by 0.1 / 0.2: Rate was 0 = the machine's own, 1..100 = 2 .. 48 kHz. The same rate comes back.
        {
            std::vector<uint8_t> old = saved;
            size_t pos = 12;
            uint32_t count = 0;
            std::memcpy(&count, old.data() + 8, 4);
            auto putF = [&](size_t at, float f) { std::memcpy(old.data() + at, &f, 4); };
            for (uint32_t k = 0; k < count; ++k)
            {
                const size_t len = old[pos];
                const std::string id((const char*)old.data() + pos + 1, len);
                const size_t val = pos + 1 + len;
                if (id == "mrate") { putF(val, 40.0f); putF(val + 4, 0.40f); }                 // 7.0 kHz on the old scale
                if (id == "machine") { putF(val, 9.0f); putF(val + 4, 9.0f / 13.0f); }         // SP-1200
                pos = val + 8;
            }
            CHECK(old[pos + 4] == 3, "extra state version byte %d", old[pos + 4]);
            old[pos + 4] = 1;
            AEffect* d = openOne(entryFn);
            e = d;
            e->dispatcher(e, effSetChunk, 0, (VstIntPtr)old.size(), old.data(), 0);
            CHECK(plainOf(P_MRATE) == 58 && plainOf(P_MACHINE) == 9, "old Rate 40 on the SP-1200 became %d (machine %d)", plainOf(P_MRATE), plainOf(P_MACHINE));
            CHECK(display(P_MRATE) == "7.0 kHz", "converted rate text '%s'", display(P_MRATE).c_str());
            // and the old "machine's own" (0) is the new one (100)
            for (pos = 12, count = count; pos < old.size();)
            {
                const size_t len = old[pos];
                const std::string id((const char*)old.data() + pos + 1, len);
                const size_t val = pos + 1 + len;
                if (id == "mrate") { putF(val, 0.0f); putF(val + 4, 0.0f); break; }
                pos = val + 8;
            }
            e->dispatcher(e, effSetChunk, 0, (VstIntPtr)old.size(), old.data(), 0);
            CHECK(plainOf(P_MRATE) == 100 && display(P_MRATE) == "(26.0k)", "old Rate 0 became %d '%s'", plainOf(P_MRATE), display(P_MRATE).c_str());
            closeOne(d);
        }
        e = keep;
        closeOne(c);
        closeOne(b);
    }

    CHECK(automatesOnAudio.load() == 0, "%d host notifications came from the audio thread outside a preset pick", automatesOnAudio.load());
    closeOne(fx);
    closeOne(e);
    dlclose(libIn);
    dlclose(lib);
    if (std::system(("rm -rf '" + root + "'").c_str())) {}
    std::printf("plugin_e2e: %d checks passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}

// Grit.cpp - Grit: a discoloration sampler instrument for standalone MPCs.
//
// SPDX-License-Identifier: MIT
//
// One sample (built in, from "Grit Samples" on a drive, or recorded through the "Grit In" insert effect) is taken in
// and played back the way a classic sampler would do it (Machine: Mirage, EPS, EPS-16+, ASR-10, S612, S950, MPC60,
// MPC3000, SP-1200, TX16W, FZ-1, S-10, SP-303), beside an oscillator, a wavetable oscillator, an additive oscillator
// and a resonator, through a voice filter modelled on those samplers, into drive, crusher, lossy (codec) and vinyl
// sim. The engine and its signal flow are in src/gr_synth.h; parameters come from tools/spec.py (generated into
// src/gr_params.h).
//
// The EDIT page cuts and shapes the loaded sample (trim, cut, silence, normalize, reverse, fades, gain, undo) and
// shows it as a waveform; the LOAD page browses the drives for WAV files (src/gr_edit.h). Both run on the worker.
//
// Threads: process() reads parameters, plays notes, reads the input bus and renders; it never allocates, locks or
// touches files. A low-priority worker thread does everything else: scanning and loading samples, taking a sample
// in the way the chosen machine would, building the wavetable and the additive spectrum, saving a recording, and
// telling the host about values it changed.

#include "mpc_plugin.h"
#include "gc_preset_report.h"   // the MPC's knobs follow a preset pick
#include "gr_bus.h"
#include "gr_edit.h"
#include "gr_factory.h"
#include "gr_params.h"
#include "gr_store.h"
#include "gr_synth.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#if defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

using namespace gr;

class Grit : public mpc::Plugin
{
public:
    Grit() : mpc::Plugin(makeInfo())
    {
        for (int i = 0; i < kNumParams; ++i)
        {
            const ParamDef& d = kParams[i];
            mpc::Param p;
            if (d.kind == Kind::Choice)
            {
                std::vector<std::string> ch;
                for (int c = 0; c < d.nchoices; ++c) ch.push_back(d.choices[c]);
                p = mpc::choiceParam(d.id, d.name, ch, d.def);
            }
            else if (d.kind == Kind::Bool) p = mpc::boolParam(d.id, d.name, d.def != 0);
            else p = mpc::intParam(d.id, d.name, d.lo, d.hi, d.def);
            p.automatable = d.automatable;
            addParam(p);
        }
        // built-in programs: the defaults with each program's own values on top
        for (int pr = 0; pr < kFactoryCount; ++pr)
        {
            std::vector<float> vals((size_t)kNumParams);
            for (int i = 0; i < kNumParams; ++i) vals[(size_t)i] = (float)kParams[i].def;
            for (const FactoryValue* fv = kFactory[pr].values; fv->param >= 0; ++fv) vals[(size_t)fv->param] = (float)fv->value;
            addProgram(kFactory[pr].name, vals);
        }
        // not mpc::pluginFolder(): its function-local static outlives a dlclose with the zig build (HyperNova lesson)
        pluginDir_ = mpc::detail::computePluginFolder();
        userDir_ = driveOf(pluginDir_) + "/Grit Samples";
        synth_.reset(new Synth());
        recBuf_.reset(new float[(size_t)kRecMax]);
        samples_ = scanSamples(pluginDir_);
        shelf_.look(pluginDir_);                                    // the Bank knob's names
        quietUntil_.store(now() + 2000);
        // the first sample is loaded here, before any audio runs, so the first note already sounds
        loadIndex(getInt(P_SAMPLE), true);
        openFolder("", "", false);
        waveTick(false);
        lastSampleParam_ = getInt(P_SAMPLE);
        machineKey_ = machineKeyNow();
        startedAt_ = now();
        worker_ = std::thread([this] { workerLoop(); });
    }

    ~Grit() override
    {
        { std::lock_guard<std::mutex> lk(wm_); quit_ = true; }
        wcv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        (void)maxBlockSize;
        sr_ = (float)sampleRate;
        synth_->prepare(sr_);
    }

    void reset() override { synth_->reset(); }

    void process(mpc::ProcessContext& ctx) override
    {
        int pv[kNumParams];
        for (int i = 0; i < kSynthParams; ++i) pv[i] = getInt(i);         // the rest belong to the editor / browser,
        for (int i = P_MPHAMT; i <= P_MPHSRC; ++i) pv[i] = getInt(i);     // except Morph (0.3.0, appended)
        pv[P_SPOUT] = getInt(P_SPOUT);                                    // and the SP-1200's output (0.5.0)
        float* L = ctx.outputs[0];
        float* R = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        const int total = ctx.numFrames;
        int ev = 0;
        for (int done = 0; done < total;)
        {
            const int n = std::min(kChunk, total - done);
            float inL[kChunk], inR[kChunk], tmpR[kChunk];
            reader_.read(bus_.bus(), inL, inR, n);
            const bool live = reader_.active();
            busActive_.store(live, std::memory_order_relaxed);
            record(pv, inL, inR, n);
            // notes in this chunk, at 32-sample resolution
            for (int start = 0; start < n; start += kCtl)
            {
                const int m = std::min(kCtl, n - start);
                while (ev < ctx.numMidiEvents && ctx.midi[ev].sampleOffset < done + start + m) handleMidi(pv, ctx.midi[ev++]);
                synth_->render(pv, L + done + start, R != L ? R + done + start : tmpR, m, live ? inL + start : nullptr, live ? inR + start : nullptr);
                if (R == L) for (int i = 0; i < m; ++i) L[done + start + i] = 0.5f * (L[done + start + i] + tmpR[i]);
            }
            done += n;
        }
        while (ev < ctx.numMidiEvents) handleMidi(pv, ctx.midi[ev++]);
        inMeter_.store(synth_->inputLevel, std::memory_order_relaxed);
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        const ParamDef& d = kParams[index];
        const int v = (int)std::lround(plain);
        char buf[64];
        static const char* nn[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        switch (d.disp)
        {
            case Disp::Bipolar:
                if (v == 0) out = "0"; else { std::snprintf(buf, sizeof(buf), "%+d", v); out = buf; }
                return true;
            case Disp::Note:
                std::snprintf(buf, sizeof(buf), "%s %d", nn[v % 12], v / 12 - 2); out = buf; return true;
            case Disp::Cents:
                if (v == 0) out = "0 ct"; else { std::snprintf(buf, sizeof(buf), "%+d ct", v); out = buf; }
                return true;
            case Disp::Semi:
                std::snprintf(buf, sizeof(buf), "%d st", v); out = buf; return true;
            case Disp::Permille:
                std::snprintf(buf, sizeof(buf), "%.1f %%", (double)v * 0.1); out = buf; return true;
            case Disp::Percent:
                std::snprintf(buf, sizeof(buf), "%d %%", v); out = buf; return true;
            case Disp::Pan:
                if (v == 0) out = "Centre"; else { std::snprintf(buf, sizeof(buf), "%s %d", v < 0 ? "L" : "R", v < 0 ? -v : v); out = buf; }
                return true;
            case Disp::Cutoff:
            {
                const FilterInfo& fi = filterInfo(getInt(P_FTYPE));
                const float hz = clampv(Synth::cutoffHz((float)v), fi.minHz, fi.maxHz);
                if (hz >= 10000.0f) std::snprintf(buf, sizeof(buf), "%.1f kHz", (double)hz * 0.001);
                else if (hz >= 1000.0f) std::snprintf(buf, sizeof(buf), "%.2f kHz", (double)hz * 0.001);
                else std::snprintf(buf, sizeof(buf), "%.0f Hz", (double)hz);
                out = buf;
                return true;
            }
            case Disp::Time:
            {
                if (v == 0 && (index == P_L1FADE || index == P_L2FADE)) { out = "Off"; return true; }
                const float s = envSeconds((float)v);
                if (s >= 1.0f) std::snprintf(buf, sizeof(buf), "%.1f s", (double)s);
                else std::snprintf(buf, sizeof(buf), "%.0f ms", (double)s * 1000.0);
                out = buf;
                return true;
            }
            case Disp::Lfo:
            {
                const float hz = Synth::lfoHz((float)v);
                std::snprintf(buf, sizeof(buf), hz < 1.0f ? "%.2f Hz" : "%.1f Hz", (double)hz);
                out = buf;
                return true;
            }
            case Disp::Glide:
                if (v == 0) out = "Off";
                else { const float gs = (float)v * 0.01f; std::snprintf(buf, sizeof(buf), "%.0f ms", (double)(gs * gs * 0.6f + 0.002f) * 1000.0); out = buf; }
                return true;
            case Disp::MRate:
            {
                // 100 = the machine's own rate (in brackets), below that what the sample is really held at
                const float own = machineOwnRate(getInt(P_MACHINE), fileRate_.load(std::memory_order_relaxed));
                if (v >= 100) std::snprintf(buf, sizeof(buf), "(%.1fk)", (double)own * 0.001);
                else std::snprintf(buf, sizeof(buf), "%.1f kHz", (double)rateKnobHz(v, own) * 0.001);
                out = buf;
                return true;
            }
            case Disp::MBits:
                if (v == 0) std::snprintf(buf, sizeof(buf), "(%d bit)", machineDef(getInt(P_MACHINE)).bits);
                else std::snprintf(buf, sizeof(buf), "%d bit", v + 3);
                out = buf;
                return true;
            case Disp::CBits:
                if (v >= 16) out = "Off"; else { std::snprintf(buf, sizeof(buf), "%d bit", v); out = buf; }
                return true;
            case Disp::CRate:
                if (v >= 100) out = "Off";
                else
                {
                    const float hz = Synth::crushHz(v, 44100.0f);
                    std::snprintf(buf, sizeof(buf), hz >= 1000.0f ? "%.1f kHz" : "%.0f Hz", hz >= 1000.0f ? (double)hz * 0.001 : (double)hz);
                    out = buf;
                }
                return true;
            case Disp::Speed:
            {
                const int n = Synth::speedFrame(v);
                std::snprintf(buf, sizeof(buf), "%d  %.0f ms", v, (double)n * 1000.0 / 44100.0);
                out = buf;
                return true;
            }
            case Disp::LFreq:
            {
                const float hz = Synth::lossyHz(v);
                std::snprintf(buf, sizeof(buf), hz >= 1000.0f ? "%.1f kHz" : "%.0f Hz", hz >= 1000.0f ? (double)hz * 0.001 : (double)hz);
                out = buf;
                return true;
            }
            case Disp::Gate:
                if (v == 0) out = "Off"; else { std::snprintf(buf, sizeof(buf), "%.0f dB", -96.0 + 0.76 * (double)v); out = buf; }
                return true;
            case Disp::RecThr:
                if (v == 0) out = "At once"; else { std::snprintf(buf, sizeof(buf), "%.0f dB", -60.0 + 0.6 * (double)v); out = buf; }
                return true;
            case Disp::OddEven:
                if (v == 0) out = "Both";
                else { std::snprintf(buf, sizeof(buf), v > 0 ? "Odd %d" : "Even %d", v > 0 ? v : -v); out = buf; }
                return true;
            case Disp::Db:
                if (v == 0) out = "0 dB"; else { std::snprintf(buf, sizeof(buf), "%+d dB", v); out = buf; }
                return true;
            case Disp::EdInfo:
            {
                std::lock_guard<std::mutex> lk(txt_);
                out = edInfo_;
                return true;
            }
            case Disp::Browse:
            {
                std::lock_guard<std::mutex> lk(txt_);
                out = brPosText_;
                return true;
            }
            case Disp::BrPath:
            {
                std::lock_guard<std::mutex> lk(txt_);
                out = brPathText_;
                return true;
            }
            case Disp::BLine:
            {
                std::lock_guard<std::mutex> lk(txt_);
                out = brLines_[clampv(index - P_BRL1, 0, kBrowseLines - 1)];
                return true;
            }
            case Disp::Sample:
            {
                std::lock_guard<std::mutex> lk(txt_);
                // the built-in samples carry their number in the name ("02 Jazz Chord")
                if (v < (int)samples_.size() && !samples_[(size_t)v].name.empty() && samples_[(size_t)v].name[0] >= '0' && samples_[(size_t)v].name[0] <= '9')
                    std::snprintf(buf, sizeof(buf), "%s", samples_[(size_t)v].name.c_str());
                else if (v < (int)samples_.size()) std::snprintf(buf, sizeof(buf), "%d %s", v + 1, samples_[(size_t)v].name.c_str());
                else std::snprintf(buf, sizeof(buf), "%d (empty)", v + 1);
                out = buf;
                if (out.size() > 31) out.resize(31);
                return true;
            }
            case Disp::Bank:
                out = shelf_.text(v);
                return true;
            case Disp::Status:
            {
                std::lock_guard<std::mutex> lk(txt_);
                out = status_;
                return true;
            }
            default:
                return false;
        }
    }

    void saveExtraState(std::vector<uint8_t>& out) override
    {
        std::string path, name;
        { std::lock_guard<std::mutex> lk(txt_); path = curPath_; name = curName_; }
        out.push_back(3);                                  // 2 = 0.3.0: Sample Rate counts down from the machine's own; 3 = 0.5.0
        auto put = [&](const std::string& s) {
            const size_t n = std::min<size_t>(s.size(), 1000);
            out.push_back((uint8_t)(n & 255)); out.push_back((uint8_t)(n >> 8));
            out.insert(out.end(), s.begin(), s.begin() + (long)n);
        };
        put(path);
        put(name);
    }

    void loadExtraState(const uint8_t* data, size_t size) override
    {
        quietUntil_.store(now() + 2000);
        if (size < 5 || data[0] < 1 || data[0] > 3) return;
        closeLists_.store(true);                           // a project never opens with a pick-list showing
        if (data[0] == 1)
        {
            // saved by 0.1 / 0.2: Rate was 0 = the machine's own, 1..100 = 2 .. 48 kHz. Keep what was heard.
            const int old = getInt(P_MRATE);
            int nv = 100;
            if (old > 0)
            {
                const double hz = 2000.0 * std::pow(2.0, (double)(old - 1) / 99.0 * 4.585);
                const double own = (double)machineOwnRate(getInt(P_MACHINE), 44100.0f);
                nv = clampv((int)std::lround(100.0 + std::log2(hz / own) / 0.045), 0, 100);
            }
            set(P_MRATE, (float)nv);
        }
        if (data[0] < 3)                                   // saved before these existed: not what this instance had set
            for (int p : {(int)P_RECGAIN, (int)P_RECSPEED, (int)P_SPOUT}) set(p, (float)kParams[p].def);
        size_t pos = 1;
        auto get = [&](std::string& s) {
            if (pos + 2 > size) return false;
            const size_t n = (size_t)data[pos] | ((size_t)data[pos + 1] << 8);
            pos += 2;
            if (pos + n > size) return false;
            s.assign(reinterpret_cast<const char*>(data + pos), n);
            pos += n;
            return true;
        };
        std::string path, name;
        if (!get(path) || !get(name)) return;
        std::lock_guard<std::mutex> lk(txt_);
        wantPath_ = path; wantName_ = name;
        haveWant_.store(true);
    }

private:
    static constexpr int kSynthParams = P_EDZOOM;          // parameters the audio thread reads
    static constexpr int kChunk = 512;
    static constexpr int kRecMax = kMaxSampleFrames;       // 23.8 s at 44.1 kHz
    static constexpr int kAskMs = 6000;                    // how long DELETE FILE waits for its second press
    static constexpr int kPre = 256;                       // samples kept from before the threshold was crossed

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "Grit";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('G', 'r', 'i', 't');
        i.version = 6010;
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        i.tailSamples = 0;
        return i;
    }

    static int64_t now()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    // ----- audio thread ------------------------------------------------------------------------------------
    void handleMidi(const int* pv, const mpc::MidiEvent& e)
    {
        if (e.isNoteOn()) synth_->noteOn(pv, e.note(), e.velocity());
        else if (e.isNoteOff()) synth_->noteOff(pv, e.note());
        else if (e.isPitchBend()) synth_->ctl.bend = (float)e.pitchBend() / 8192.0f;
        else if (e.isAftertouch()) synth_->ctl.pressure = (float)e.data[1] / 127.0f;
        else if (e.status() == 0xA0) synth_->ctl.pressure = (float)e.data[2] / 127.0f;
        else if (e.isController())
        {
            const int cc = e.controller(), val = e.controllerValue();
            const float f = (float)val / 127.0f;
            switch (cc)
            {
                case 1: synth_->ctl.wheel = f; return;
                case 7: synth_->ctl.ccVolume = f; return;
                case 64: synth_->sustain(pv, val >= 64); return;
                case 120: case 123: synth_->allNotesOff(); return;
                case 121: synth_->ctl = Controllers(); return;
                default: break;
            }
            if (kCcParam[cc] >= 0)
            {
                const int pi = kCcParam[cc];
                const ParamDef& d = kParams[pi];
                set(pi, (float)(d.lo + (int)std::lround(f * (float)(d.hi - d.lo))));
                ccDirty_[pi].store(true);
            }
        }
    }

    // Record: the Grit In stream (mono) into recBuf_. 0 idle, 1 waiting for the threshold, 2 recording, 3 done (worker's turn)
    void record(const int* pv, const float* inL, const float* inR, int n)
    {
        const bool want = pv[P_REC] != 0;
        int st = recState_.load(std::memory_order_relaxed);
        if (st == 3) { for (int i = 0; i < n; ++i) pushPre(0.5f * (inL[i] + inR[i])); return; }     // the worker has the buffer
        if (st == 0 && want && !recSeen_)
        {
            recLen_.store(0, std::memory_order_relaxed);
            st = pv[P_RECTHR] > 0 ? 1 : 2;
        }
        recSeen_ = want;
        if (st == 0) { for (int i = 0; i < n; ++i) pushPre(0.5f * (inL[i] + inR[i])); return; }
        const float thr = dbToLin(-60.0f + 0.6f * (float)pv[P_RECTHR]);
        int len = recLen_.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            const float x = 0.5f * (inL[i] + inR[i]);
            if (st == 1)
            {
                if (std::fabs(x) >= thr)
                {
                    st = 2;
                    for (int k = 0; k < kPre && len < kRecMax; ++k) recBuf_[(size_t)len++] = pre_[(prePos_ + k) & (kPre - 1)];
                }
                else pushPre(x);
            }
            if (st == 2)
            {
                if (len < kRecMax) recBuf_[(size_t)len++] = x;
                else { st = 3; break; }
            }
        }
        if (!want && st != 3) st = len > 0 ? 3 : 0;
        recLen_.store(len, std::memory_order_relaxed);
        recState_.store(st, std::memory_order_release);
    }
    inline void pushPre(float x) { pre_[prePos_] = x; prePos_ = (prePos_ + 1) & (kPre - 1); }

    // ----- worker ------------------------------------------------------------------------------------------
    void setStatus(const std::string& s)
    {
        asked_.clear();                                    // DELETE FILE's question is off the display: it no longer counts
        { std::lock_guard<std::mutex> lk(txt_); status_ = s.size() > 31 ? s.substr(0, 31) : s; }
        notifyHostParameterChanged(P_STATUS);
    }

    // the sample that plays from now on; the one before it is where DELETE FILE goes back to
    void nowPlaying(const std::string& path, const std::string& name)
    {
        std::lock_guard<std::mutex> lk(txt_);
        if (path != curPath_) prevPath_ = curPath_;
        curPath_ = path; curName_ = name;
    }

    void statusForSample()
    {
        char buf[64];
        const MachineSample& ms = synth_->bank.ms[synth_->bank.h.pub.load()];
        if (ms.frames <= 0) { setStatus("No sample"); return; }
        std::snprintf(buf, sizeof(buf), "%s %.1fk %d bit %.2f s", machineDef(ms.machine).name, (double)ms.storeRate * 0.001, ms.bits,
                      (double)ms.frames * (double)ms.speed / (double)ms.storeRate);
        setStatus(buf);
    }

    // the values that decide how the sample is held in memory
    int machineKeyNow() const
    {
        return getInt(P_MACHINE) | (getInt(P_MRATE) << 8) | (getInt(P_MBITS) << 16) | (getInt(P_RECSPEED) << 20) | ((getInt(P_RECGAIN) + 24) << 23);
    }
    Intake intakeNow() const
    {
        Intake in;
        in.gainDb = (float)getInt(P_RECGAIN);
        in.speed = recSpeed(getInt(P_RECSPEED));
        return in;
    }

    // wait until the audio thread is off the copy that is about to be overwritten (at most 300 ms: if no audio is
    // running nobody reads it, and a block in progress is long finished by then)
    static void waitFree(const Handoff& h)
    {
        for (int i = 0; i < 150 && !h.spareFree(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    void renderCurrent()
    {
        if (src_.mono.empty()) return;
        SampleBank& b = synth_->bank;
        waitFree(b.h);
        const int sp = b.h.spare();
        const int bits = getInt(P_MBITS), machine = getInt(P_MACHINE);
        fileRate_.store(src_.rate, std::memory_order_relaxed);
        renderMachine(src_, machine, rateKnobHz(getInt(P_MRATE), machineOwnRate(machine, src_.rate)), bits > 0 ? bits + 3 : 0,
                      b.buf[sp].get(), kMaxSampleFrames, b.ms[sp], intakeNow());
        b.h.publish(sp);
    }

    SampleView viewNow() const
    {
        SampleView sv;
        sv.data = src_.mono.data();
        sv.frames = (int)src_.mono.size();
        sv.rate = src_.rate;
        sv.rootHz = midiToHz((float)getInt(P_SMPROOT));
        sv.start = (int)((float)getInt(P_SMPSTART) * 0.001f * (float)sv.frames);
        sv.end = (int)((float)getInt(P_SMPEND) * 0.001f * (float)sv.frames);
        if (sv.end < sv.start + 600) sv.end = std::min(sv.frames, sv.start + 600);
        return sv;
    }

    void buildSets(bool wave, bool spectra)
    {
        SetBank& sb = synth_->sets;
        const SampleView sv = viewNow();
        const SampleView* svp = src_.mono.empty() ? nullptr : &sv;
        if (wave)
        {
            waitFree(sb.hw);
            const int sp = sb.hw.spare();
            buildWaveSet(getInt(P_WTTABLE), *sb.ws[sp], svp);
            sb.hw.publish(sp);
        }
        if (spectra)
        {
            waitFree(sb.hs);
            const int sp = sb.hs.spare();
            buildAddSpectra(sb.spec[sp], svp);
            sb.hs.publish(sp);
        }
    }

    // load list entry `idx` and make it the playing sample. `first`: from the constructor (no host yet)
    bool loadIndex(int idx, bool first)
    {
        SampleEntry e;
        {
            std::lock_guard<std::mutex> lk(txt_);
            if (idx < 0 || idx >= (int)samples_.size()) { if (!first) { /* an empty slot: keep what is playing */ } return false; }
            e = samples_[(size_t)idx];
        }
        SampleSrc s;
        if (!loadWavMono(e.path, s)) { if (!first) setStatus("Cannot read " + e.name); return false; }
        src_ = std::move(s);
        haveUndo_ = false; waveDirty_ = true;
        nowPlaying(e.path, e.name);
        renderCurrent();
        buildSets(getInt(P_WTTABLE) == kWtSample, true);
        setsKey_ = setsKeyNow();
        if (!first) statusForSample();
        else
        {
            char buf[64];
            const MachineSample& ms = synth_->bank.ms[synth_->bank.h.pub.load()];
            std::snprintf(buf, sizeof(buf), "%s %.1fk %d bit %.2f s", machineDef(ms.machine).name, (double)ms.storeRate * 0.001, ms.bits,
                          (double)ms.frames * (double)ms.speed / (double)ms.storeRate);
            status_ = buf;
        }
        return true;
    }

    // what the wavetable / spectrum built from the sample depend on
    int64_t setsKeyNow() const
    {
        return (int64_t)getInt(P_WTTABLE) | ((int64_t)getInt(P_SMPROOT) << 8) | ((int64_t)getInt(P_SMPSTART) << 16) | ((int64_t)getInt(P_SMPEND) << 28);
    }

    int findSample(const std::string& path, const std::string& name)
    {
        std::lock_guard<std::mutex> lk(txt_);
        for (size_t i = 0; i < samples_.size(); ++i) if (samples_[i].path == path) return (int)i;
        // the drive may be mounted somewhere else, or the plugin folder moved: go by name, built-in ones first
        for (size_t i = 0; i < samples_.size(); ++i) if (samples_[i].name == name) return (int)i;
        return -1;
    }

    void rescan(bool say)
    {
        std::vector<SampleEntry> list = scanSamples(pluginDir_);
        std::string path, name;
        bool changed;
        {
            std::lock_guard<std::mutex> lk(txt_);
            changed = !(list == samples_);
            samples_ = list;
            path = curPath_; name = curName_;
        }
        const int idx = findSample(path, name);
        if (idx >= 0 && idx != getInt(P_SAMPLE)) { set(P_SAMPLE, (float)idx); lastSampleParam_ = idx; }
        notifyHostParameterChanged(P_SAMPLE);
        if (say)
        {
            char buf[48];
            std::snprintf(buf, sizeof(buf), "%d samples found", (int)list.size());
            setStatus(buf);
        }
        (void)changed;
    }

    void finishRecording()
    {
        const int len = recLen_.load();
        std::string msg;
        if (len < 2205) msg = "Recording too short";
        else
        {
            // trim the tail that is only silence, then bring the peak to -1 dB
            int end = len;
            while (end > 2205 && std::fabs(recBuf_[(size_t)end - 1]) < 0.001f) --end;
            float pk = 0.0f;
            for (int i = 0; i < end; ++i) pk = std::fmax(pk, std::fabs(recBuf_[(size_t)i]));
            if (pk < 0.0005f) msg = "Recorded only silence";
            else
            {
                SampleSrc s;
                s.rate = sr_;
                s.mono.assign(recBuf_.get(), recBuf_.get() + end);
                const float g = 0.89f / pk;
                for (auto& v : s.mono) v *= g;
                const int fade = std::min(64, end / 4);
                for (int i = 0; i < fade; ++i) s.mono[(size_t)(end - 1 - i)] *= (float)i / (float)fade;
                // keep it: "Grit Samples/Rec NNN.wav" on the drive the plugin is on
                std::string path, name;
                bool saved = false;
                if (makeDir(userDir_))
                    for (int k = 1; k < 1000; ++k)
                    {
                        char nm[32];
                        std::snprintf(nm, sizeof(nm), "Rec %03d", k);
                        path = userDir_ + "/" + nm + ".wav";
                        if (fileExists(path)) continue;
                        name = nm;
                        saved = writeWav16(path, s.mono.data(), end, (int)std::lround(sr_));
                        break;
                    }
                s.name = saved ? name : "Recording";
                s.path = saved ? path : "";
                src_ = std::move(s);
                haveUndo_ = false; waveDirty_ = true;
                nowPlaying(src_.path, src_.name);
                renderCurrent();
                buildSets(getInt(P_WTTABLE) == kWtSample, true);
                setsKey_ = setsKeyNow();
                if (saved)
                {
                    rescan(false);
                    showSaved(path);
                    char buf[48];
                    std::snprintf(buf, sizeof(buf), "Saved %s  %.2f s", name.c_str(), (double)end / (double)sr_);
                    msg = buf;
                }
                else msg = "Recorded (not saved: no drive)";
            }
        }
        if (getInt(P_REC)) { set(P_REC, 0.0f); notifyHostParameterChanged(P_REC); }
        recState_.store(0, std::memory_order_release);
        setStatus(msg);
    }

    // ----- editor ------------------------------------------------------------------------------------------
    bool takeKey(int param)
    {
        if (!getInt(param)) return false;
        set(param, 0.0f);
        notifyHostParameterChanged(param);
        return true;
    }

    void editorTick()
    {
        static const int keys[kNumEditOps] = {P_EDTRIM, P_EDCUT, P_EDSIL, P_EDNORM, P_EDREV, P_EDFIN, P_EDFOUT, P_EDGAINAP};
        for (int op = 0; op < kNumEditOps; ++op)
            if (takeKey(keys[op])) doEdit(op);
        if (takeKey(P_EDUNDO))
        {
            if (!haveUndo_) setStatus("Nothing to undo");
            else
            {
                std::swap(src_.mono, undo_.mono);
                std::swap(src_.rate, undo_.rate);
                set(P_SMPSTART, 0.0f); set(P_SMPEND, 1000.0f);
                notifyHostParameterChanged(P_SMPSTART); notifyHostParameterChanged(P_SMPEND);
                commitEdit("Undone (Undo again = redo)");
            }
        }
    }

    void doEdit(int op)
    {
        const int n = (int)src_.mono.size();
        if (n < 32) { setStatus("No sample to edit"); return; }
        const Selection sel = selectionOf(n, getInt(P_SMPSTART), getInt(P_SMPEND));
        SampleSrc before;
        before.mono = src_.mono;
        before.rate = src_.rate;
        bool changed = false;
        const std::string msg = applyEdit(src_, op, sel, getInt(P_EDZERO) != 0, getInt(P_EDFADE), (float)getInt(P_EDGAIN), changed);
        if (!changed) { setStatus(msg); return; }
        undo_ = std::move(before);
        haveUndo_ = true;
        if (op == kEdTrim || op == kEdCut)
        {
            // the selection is gone: back to the whole sample
            set(P_SMPSTART, 0.0f); set(P_SMPEND, 1000.0f);
            notifyHostParameterChanged(P_SMPSTART); notifyHostParameterChanged(P_SMPEND);
        }
        commitEdit(msg);
    }

    // The edited sample becomes the playing one and is kept on the drive: in place if it is one of Grit's own
    // files (an earlier edit copy, a recording), otherwise as a new "<name> E1.wav". The original stays as it was.
    void commitEdit(const std::string& msg)
    {
        std::string name, path;
        { std::lock_guard<std::mutex> lk(txt_); name = curName_; path = curPath_; }
        const bool mine = path.rfind(userDir_ + "/", 0) == 0 && isEditFile(name);
        if (!mine)
        {
            std::string base = name.empty() ? std::string("Sample") : name;
            const size_t k = base.rfind(" E");
            if (isEditFile(base) && base.rfind("Rec ", 0) != 0 && k != std::string::npos) base = base.substr(0, k);
            for (int i = 1; i < 1000; ++i)
            {
                name = base + " E" + std::to_string(i);
                path = userDir_ + "/" + name + ".wav";
                if (!fileExists(path)) break;
            }
        }
        const bool saved = makeDir(userDir_) && writeWav16(path, src_.mono.data(), (int)src_.mono.size(), (int)std::lround(src_.rate));
        src_.name = name;
        src_.path = saved ? path : std::string();
        nowPlaying(src_.path, name);
        renderCurrent();
        buildSets(getInt(P_WTTABLE) == kWtSample, true);
        setsKey_ = setsKeyNow();
        if (saved) rescan(false);
        if (saved && !mine) showSaved(path);
        waveDirty_ = true;
        setStatus(saved ? msg : msg + " (not saved)");
    }

    // ----- browser -----------------------------------------------------------------------------------------
    void setCursor(int c)
    {
        const int n = (int)brList_.size();
        brCursor_ = clampv(c, 0, n > 0 ? n - 1 : 0);
        const int v = n <= 1 ? 0 : (int)std::lround((double)brCursor_ * 999.0 / (double)(n - 1));
        lastBrPos_ = v;
        if (getInt(P_BRPOS) != v) set(P_BRPOS, (float)v);
    }

    // show a folder ("" = the list of places); `select` = the entry to put the cursor on
    void openFolder(const std::string& dir, const std::string& select, bool notify)
    {
        brDir_ = dir;
        brList_ = dir.empty() ? listPlaces(pluginDir_) : listFolder(dir);
        int c = 0;
        for (size_t i = 0; i < brList_.size(); ++i) if (brList_[i].path == select) c = (int)i;
        setCursor(c);
        browserText(notify);
    }

    void browserText(bool notify)
    {
        {
            std::lock_guard<std::mutex> lk(txt_);
            const int n = (int)brList_.size();
            for (int k = 0; k < kBrowseLines; ++k)
            {
                const int i = brCursor_ + k - kBrowseLines / 2;
                if (i < 0 || i >= n) brLines_[k].clear();
                else brLines_[k] = brList_[(size_t)i].dir ? "[" + fitText(brList_[(size_t)i].name, 29) + "]" : fitText(brList_[(size_t)i].name, 31);
            }
            if (n == 0) brLines_[kBrowseLines / 2] = brDir_.empty() ? "(no drives)" : "(no folders or WAV files)";
            char buf[48];
            if (n > 0) std::snprintf(buf, sizeof(buf), "%d/%d ", brCursor_ + 1, n);
            else std::snprintf(buf, sizeof(buf), "0/0");
            brPosText_ = buf;
            if (n > 0) brPosText_ += fitText(brList_[(size_t)brCursor_].name, 31 - brPosText_.size());
            brPathText_ = brDir_.empty() ? std::string("Places") : (brDir_.size() > 31 ? ".." + brDir_.substr(brDir_.size() - 29) : brDir_);
        }
        if (!notify) return;
        for (int k = 0; k < kBrowseLines; ++k) notifyHostParameterChanged(P_BRL1 + k);
        notifyHostParameterChanged(P_BRPATH);
        notifyHostParameterChanged(P_BRPOS);
    }

    // a new recording or edit copy: the LOAD page shows it, so DELETE FILE is one touch away. Not while the player is
    // looking through some other folder.
    void showSaved(const std::string& path) { if (brDir_.empty() || brDir_ == userDir_) openFolder(userDir_, path, true); }

    void browserOpen()
    {
        if (brCursor_ < 0 || brCursor_ >= (int)brList_.size()) return;
        const BrowseEntry e = brList_[(size_t)brCursor_];
        if (e.dir) openFolder(e.path, "", true);
        else importFile(e.path);
    }

    void browserBack()
    {
        if (brDir_.empty()) return;
        const std::string from = brDir_;
        for (const BrowseEntry& pl : listPlaces(pluginDir_))
            if (pl.path == from) { openFolder("", from, true); return; }
        const size_t k = from.find_last_of('/');
        openFolder(k == std::string::npos || k == 0 ? std::string() : from.substr(0, k), from, true);
    }

    // DELETE FILE: for recordings and edits nobody wants to keep. The first press asks, the second one, on the same file
    // and within six seconds, erases it. Only a WAV that lies in "Grit Samples" on Grit's own drive: not in a folder of
    // it, no built-in sample, and nothing anywhere else.
    void deleteKey()
    {
        const int64_t t = now();
        if (!asked_.empty() && t - askedAt_ < 250) return;         // a bounce, not an answer
        const std::string asked = t - askedAt_ <= kAskMs ? asked_ : std::string();
        if (brCursor_ < 0 || brCursor_ >= (int)brList_.size() || brList_[(size_t)brCursor_].dir) { setStatus("Pick the file to delete first"); return; }
        const std::string path = brList_[(size_t)brCursor_].path;
        if (path != userDir_ + "/" + baseName(path)) { setStatus("Only files in Grit Samples"); return; }
        if (asked != path)
        {
            setStatus("Delete " + fitText(stem(path), 11) + "? Press again");
            asked_ = path; askedAt_ = t;
            return;
        }
        if (!eraseFile(path)) { setStatus("Cannot delete that file"); return; }
        std::string prev;
        bool mine;
        { std::lock_guard<std::mutex> lk(txt_); mine = curPath_ == path; prev = prevPath_; }
        if (mine)                                                  // it was playing: back to the sample before it, else the first one
        {
            int idx = 0;
            { std::lock_guard<std::mutex> lk(txt_); for (size_t i = 0; i < samples_.size(); ++i) if (samples_[i].path == prev) idx = (int)i; }
            if (loadIndex(idx, false) || (idx = 0, loadIndex(0, false)))
            {
                set(P_SAMPLE, (float)idx);
                lastSampleParam_ = idx; pendSample_ = -1;
                machineKey_ = machineKeyNow();
            }
        }
        rescan(false);                                             // the list closes up: Sample keeps naming the one that plays
        const int at = brCursor_;
        openFolder(brDir_, "", false);
        setCursor(at);
        browserText(true);
        setStatus("Deleted: " + fitText(stem(path), 22));
    }

    void browserTick()
    {
        // any other key, a turn of the knob or six seconds: the question is off
        bool other = getInt(P_BRUP) || getInt(P_BRDOWN) || getInt(P_BRBACK) || getInt(P_BROPEN) || getInt(P_BRPOS) != lastBrPos_;
        for (int k = 0; k < kBrowseLines; ++k) other = other || getInt(P_BRPK1 + k);
        if (!asked_.empty() && (other || now() - askedAt_ > kAskMs)) statusForSample();
        if (takeKey(P_BRDEL)) deleteKey();
        if (takeKey(P_BRUP)) { setCursor(brCursor_ - 1); notifyHostParameterChanged(P_BRPOS); browserText(true); }
        if (takeKey(P_BRDOWN)) { setCursor(brCursor_ + 1); notifyHostParameterChanged(P_BRPOS); browserText(true); }
        if (takeKey(P_BRBACK)) browserBack();
        if (takeKey(P_BROPEN)) browserOpen();
        for (int k = 0; k < kBrowseLines; ++k)
            if (takeKey(P_BRPK1 + k))
            {
                // touching a line: the middle one opens, any other moves there
                if (k == kBrowseLines / 2) browserOpen();
                else if (brCursor_ + k - kBrowseLines / 2 >= 0 && brCursor_ + k - kBrowseLines / 2 < (int)brList_.size())
                {
                    setCursor(brCursor_ + k - kBrowseLines / 2);
                    notifyHostParameterChanged(P_BRPOS);
                    browserText(true);
                }
            }
        // the Browse knob: its whole travel is the list
        const int v = getInt(P_BRPOS);
        if (v != lastBrPos_)
        {
            lastBrPos_ = v;
            const int n = (int)brList_.size();
            brCursor_ = n <= 1 ? 0 : clampv((int)std::lround((double)v * (double)(n - 1) / 999.0), 0, n - 1);
            browserText(true);
        }
    }

    // Take a WAV from anywhere on the drives: it is copied into "Grit Samples" as Grit holds it (mono, 16 bit, at
    // most 23.8 s), so the project can find it again whatever happens to the drive it came from.
    void importFile(const std::string& path)
    {
        const std::string nm = stem(path);
        // already in the list: just select it
        int idx = -1;
        { std::lock_guard<std::mutex> lk(txt_); for (size_t i = 0; i < samples_.size(); ++i) if (samples_[i].path == path) idx = (int)i; }
        if (idx < 0 && path.rfind(userDir_ + "/", 0) == 0) { rescan(false); idx = findSample(path, ""); }
        if (idx >= 0)
        {
            set(P_SAMPLE, (float)idx);
            notifyHostParameterChanged(P_SAMPLE);
            setStatus("Loading " + nm);
            return;
        }
        setStatus("Loading " + nm);
        SampleSrc s;
        if (!loadWavMono(path, s)) { setStatus("Cannot read " + nm); return; }
        const bool cut = (int)s.mono.size() >= kMaxSampleFrames;
        std::string name, dest;
        bool have = false, saved = false;
        if (makeDir(userDir_))
        {
            for (int i = 1; i < 200 && !have; ++i)
            {
                name = i == 1 ? nm : nm + " " + std::to_string(i);
                dest = userDir_ + "/" + name + ".wav";
                if (!fileExists(dest)) break;
                // the same sound is there already (an earlier load of this file): use it
                SampleSrc old;
                if (loadWavMono(dest, old) && old.mono.size() == s.mono.size() && old.rate == s.rate)
                {
                    bool same = true;
                    const size_t m = std::min<size_t>(old.mono.size(), 4000);
                    for (size_t k = 0; k < m && same; ++k) if (std::fabs(old.mono[k] - s.mono[k]) > 0.0002f) same = false;
                    have = same;
                }
            }
            saved = have || writeWav16(dest, s.mono.data(), (int)s.mono.size(), (int)std::lround(s.rate));
        }
        s.name = saved ? name : nm;
        s.path = saved ? dest : std::string();
        src_ = std::move(s);
        haveUndo_ = false; waveDirty_ = true;
        nowPlaying(src_.path, src_.name);
        renderCurrent();
        buildSets(getInt(P_WTTABLE) == kWtSample, true);
        setsKey_ = setsKeyNow();
        if (saved) rescan(false);
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%s %.2f s%s", fitText(src_.name, 14).c_str(), (double)src_.mono.size() / (double)src_.rate,
                      !saved ? " (not saved)" : (cut ? " (cut)" : ""));
        setStatus(buf);
    }

    // ----- the Bank knob: a file of the plugin's Banks folder; it follows what is loaded in another way ----------------
    void lookBanks() { if (shelf_.look(pluginDir_)) { rescan(false); notifyHostParameterChanged(P_BANK); } }
    int entryOf(const std::string& path)
    {
        std::lock_guard<std::mutex> lk(txt_);
        for (size_t i = 0; i < samples_.size(); ++i) if (samples_[i].path == path) return (int)i;
        return -1;
    }
    void banksTick()
    {
        const int n = bankKnob_.turned(getInt(P_BANK), now() < quietUntil_.load());
        if (n == 0) lookBanks();                                    // back at None: look for new files
        const std::string file = n > 0 ? shelf_.path(n) : std::string();
        if (!file.empty())
        {
            int idx = entryOf(file);
            if (idx < 0) { rescan(false); idx = entryOf(file); }
            if (idx >= 0 && loadIndex(idx, false))                  // a file that cannot be read changes nothing
            {
                set(P_SAMPLE, (float)idx);
                notifyHostParameterChanged(P_SAMPLE);
                lastSampleParam_ = idx; pendSample_ = -1;
                machineKey_ = machineKeyNow();
            }
        }
        if (!bankKnob_.idle()) return;
        std::string used;
        { std::lock_guard<std::mutex> lk(txt_); used = curPath_; }
        if (used == bankPath_) return;
        bankPath_ = used;
        const int place = shelf_.find(used);
        if (getInt(P_BANK) != place) set(P_BANK, (float)place);
        bankKnob_.set(place);
        notifyHostParameterChanged(P_BANK);
    }

    // ----- waveform display --------------------------------------------------------------------------------
    // Works out what the EDIT page should show when the sample, the region or the zoom changed, then hands the host
    // a few columns per tick (a burst of notifications disturbs the MPC's audio: the TouchEQ lesson).
    void waveTick(bool notify)
    {
        const int st = getInt(P_SMPSTART), en = getInt(P_SMPEND), ls = getInt(P_SMPLSTART), lm = getInt(P_SMPLOOP), zm = getInt(P_EDZOOM);
        const int n = (int)src_.mono.size();
        if (st != wvStart_ || en != wvEnd_ || ls != wvLoop_ || lm != wvLoopMode_ || zm != wvZoom_) waveDirty_ = true;
        if (waveDirty_)
        {
            const Selection sel = selectionOf(std::max(n, 16), st, en);
            const int loopAt = sel.start + (int)((double)ls * 0.001 * (double)(sel.end - sel.start));
            // the view follows whichever marker moved last
            if (st != wvStart_) wvFocus_ = 0; else if (en != wvEnd_) wvFocus_ = 1; else if (ls != wvLoop_) wvFocus_ = 2;
            wvStart_ = st; wvEnd_ = en; wvLoop_ = ls; wvLoopMode_ = lm; wvZoom_ = zm;
            WaveView v;
            v.zoom = zm;
            v.start = sel.start; v.end = sel.end;
            v.loopStart = lm != kLoopOff ? loopAt : -1;
            v.focus = wvFocus_ == 0 ? sel.start : (wvFocus_ == 1 ? sel.end : loopAt);
            waveColumns(src_.mono, v, kWaveCols, kWaveLevels, wvTarget_);
            char buf[64];
            const double sec = n > 0 ? 1.0 / (double)src_.rate : 0.0;
            std::snprintf(buf, sizeof(buf), "%.2f s  sel %.2f - %.2f s", (double)n * sec, (double)sel.start * sec, (double)sel.end * sec);
            { std::lock_guard<std::mutex> lk(txt_); edInfo_ = buf; }
            if (notify) notifyHostParameterChanged(P_EDINFO);
            waveDirty_ = false;
        }
        int budget = notify ? 32 : kWaveCols;
        for (int c = 0; c < kWaveCols && budget > 0; ++c)
        {
            const int col = (wvNext_ + c) % kWaveCols;
            if (getInt(P_WV001 + col) == wvTarget_[col]) continue;
            set(P_WV001 + col, (float)wvTarget_[col]);
            if (notify) notifyHostParameterChanged(P_WV001 + col);
            if (--budget == 0) wvNext_ = (col + 1) % kWaveCols;
        }
    }

    void workerLoop()
    {
#if defined(__linux__)
        setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
        std::unique_lock<std::mutex> lk(wm_);
        while (!quit_)
        {
            wcv_.wait_for(lk, std::chrono::milliseconds(25));
            if (quit_) break;
            lk.unlock();
            workerTick();
            lk.lock();
        }
    }

    void workerTick()
    {
        const int64_t t = now();
        for (int i = 0; i < kNumParams; ++i)
            if (ccDirty_[i].exchange(false)) notifyHostParameterChanged(i);

        // ---- a project or preset named its sample: find it in the list
        if (haveWant_.exchange(false))
        {
            if (!asked_.empty()) statusForSample();        // (and DELETE FILE's question is off)
            bankPath_ = "?";                               // (the Bank knob's number again, from the path)
            std::string path, name;
            { std::lock_guard<std::mutex> lk(txt_); path = wantPath_; name = wantName_; }
            if (!name.empty())
            {
                int idx = findSample(path, name);
                if (idx < 0) { rescan(false); idx = findSample(path, name); }
                if (idx >= 0)
                {
                    if (idx != getInt(P_SAMPLE)) { set(P_SAMPLE, (float)idx); notifyHostParameterChanged(P_SAMPLE); }
                    std::string cur;
                    { std::lock_guard<std::mutex> lk(txt_); cur = curPath_; }
                    std::string want;
                    { std::lock_guard<std::mutex> lk(txt_); want = samples_[(size_t)idx].path; }
                    if (cur != want) loadIndex(idx, false);
                    lastSampleParam_ = idx; pendSample_ = -1;
                    machineKey_ = machineKeyNow();
                }
                else setStatus("Missing: " + name);
            }
        }

        // ---- keys
        if (getInt(P_RESCAN))
        {
            set(P_RESCAN, 0.0f);
            notifyHostParameterChanged(P_RESCAN);
            rescan(true);
            openFolder(brDir_, brCursor_ < (int)brList_.size() ? brList_[(size_t)brCursor_].path : std::string(), true);
        }
        for (int dir = -1; dir <= 1; dir += 2)
        {
            const int p = dir < 0 ? P_SMPPREV : P_SMPNEXT;
            if (!getInt(p)) continue;
            set(p, 0.0f);
            notifyHostParameterChanged(p);
            int count;
            { std::lock_guard<std::mutex> lk(txt_); count = (int)samples_.size(); }
            if (count > 0)
            {
                const int idx = ((getInt(P_SAMPLE) + dir) % count + count) % count;
                set(P_SAMPLE, (float)idx);
                notifyHostParameterChanged(P_SAMPLE);
            }
        }

        // ---- Sample moved (touch, data wheel, a program, automation): load once the value has settled
        const int sp = getInt(P_SAMPLE);
        if (sp != lastSampleParam_)
        {
            if (sp != pendSample_) { pendSample_ = sp; pendSince_ = t; }
            else if (t - pendSince_ >= 120)
            {
                lastSampleParam_ = sp; pendSample_ = -1;
                if (!loadIndex(sp, false))
                {
                    int count;
                    { std::lock_guard<std::mutex> lk(txt_); count = (int)samples_.size(); }
                    if (sp >= count) setStatus("No sample in that slot");
                }
                machineKey_ = machineKeyNow();
            }
        }

        // ---- Machine / Rate / Bits: take the sample in again
        const int mk = machineKeyNow();
        if (mk != machineKey_)
        {
            if (mk != pendMachine_) { pendMachine_ = mk; pendMachineSince_ = t; }
            else if (t - pendMachineSince_ >= 80)
            {
                machineKey_ = mk; pendMachine_ = -1;
                renderCurrent();
                statusForSample();
                notifyHostParameterChanged(P_MRATE);          // their texts name the machine's own values
                notifyHostParameterChanged(P_MBITS);
            }
        }

        // ---- wavetable choice, and the tables that are made from the sample
        const int64_t sk = setsKeyNow();
        if (sk != setsKey_)
        {
            if (sk != pendSets_) { pendSets_ = sk; pendSetsSince_ = t; }
            else if (t - pendSetsSince_ >= 150)
            {
                const bool tableChanged = (sk & 255) != (setsKey_ & 255);
                const bool fromSample = (sk & 255) == kWtSample;
                setsKey_ = sk; pendSets_ = -1;
                buildSets(tableChanged || fromSample, getInt(P_ADDSPEC) == kAddSample);
            }
        }

        // ---- pick-lists (drawn by the skin while Open List says which): close the list once its parameter was
        // set from it, and whenever a project or preset was loaded
        {
            const int open = getInt(P_UIOPEN);
            const bool forced = closeLists_.exchange(false);
            if (open != 0 && (forced || (open == uiSeen_ && getInt(kMenuParam[open - 1]) != uiValue_)))
            {
                set(P_UIOPEN, 0.0f);
                notifyHostParameterChanged(P_UIOPEN);
                uiSeen_ = 0;
            }
            else if (open != uiSeen_)
            {
                uiSeen_ = open;
                if (open > 0) uiValue_ = getInt(kMenuParam[open - 1]);
            }
        }

        // ---- editor, browser, waveform
        editorTick();
        browserTick();
        banksTick();
        waveTick(true);

        // ---- recording
        const int rs = recState_.load(std::memory_order_acquire);
        if (rs == 3) finishRecording();
        else if (rs != lastRecState_ || (rs != 0 && t - recSaid_ > 250))
        {
            recSaid_ = t;
            char buf[48];
            if (rs == 1) setStatus(busActive_.load() ? "Armed: waiting for sound" : "Armed: no Grit In running");
            else if (rs == 2)
            {
                std::snprintf(buf, sizeof(buf), "Recording %.1f s", (double)recLen_.load() / (double)sr_);
                setStatus(buf);
            }
        }
        lastRecState_ = rs;
    }

    float sr_ = 44100.0f;
    std::unique_ptr<Synth> synth_;
    Bus bus_;
    BusReader reader_;
    std::atomic<bool> busActive_{false};
    std::atomic<float> inMeter_{0.0f};

    // recording (audio thread writes, the worker takes over at state 3)
    std::unique_ptr<float[]> recBuf_;
    std::atomic<int> recState_{0}, recLen_{0};
    bool recSeen_ = false;
    float pre_[kPre] = {};
    int prePos_ = 0;
    int lastRecState_ = 0;
    int64_t recSaid_ = 0;

    // samples (worker; the list and the texts are shared with the UI thread under txt_)
    std::string pluginDir_, userDir_;
    std::vector<SampleEntry> samples_;
    gcbanks::Shelf shelf_{ gcbanks::wav };
    gcbanks::Knob bankKnob_;
    std::string bankPath_;
    std::atomic<int64_t> quietUntil_{0};
    SampleSrc src_;
    std::string curPath_, curName_, prevPath_, wantPath_, wantName_, status_;
    std::atomic<bool> haveWant_{false};
    std::atomic<bool> closeLists_{true};                   // put Open List back to 0 (set on load)
    std::atomic<float> fileRate_{44100.0f};                // rate of the loaded file, for the Sample Rate text
    int uiSeen_ = 0, uiValue_ = 0;                         // the pick-list that is open and the value it opened on
    std::mutex txt_;
    int lastSampleParam_ = 0, pendSample_ = -1, machineKey_ = 0, pendMachine_ = -1;
    int64_t pendSince_ = 0, pendMachineSince_ = 0, setsKey_ = 0, pendSets_ = -1, pendSetsSince_ = 0, startedAt_ = 0;
    std::atomic<bool> ccDirty_[kNumParams] = {};

    // editor / browser / waveform (worker; the texts are shared with the UI thread under txt_)
    SampleSrc undo_;
    bool haveUndo_ = false, waveDirty_ = true;
    std::string brDir_, brPosText_, brPathText_, edInfo_, brLines_[kBrowseLines];
    std::vector<BrowseEntry> brList_;
    int brCursor_ = 0, lastBrPos_ = 0;
    std::string asked_;                                    // the file DELETE FILE is asking about (worker only)
    int64_t askedAt_ = 0;
    int wvTarget_[kWaveCols] = {}, wvNext_ = 0, wvFocus_ = 0;
    int wvStart_ = -1, wvEnd_ = -1, wvLoop_ = -1, wvLoopMode_ = -1, wvZoom_ = -1;

    std::thread worker_;
    std::mutex wm_;
    std::condition_variable wcv_;
    bool quit_ = false;
};

GC_PLUGIN_ENTRY(Grit)

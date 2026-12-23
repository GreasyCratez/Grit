// gr_synth.h - Grit's voices and signal path.
// SPDX-License-Identifier: MIT
//
// Signal flow (one voice, mono):
//
//   SAMPLE (as the Machine holds and replays it) --+        (Mirage and SP-1200: the AMP envelope and the velocity
//                                                  |         sit here, in front of the filter, as in the machine)
//   OSC + sub ------------------------------------ +--> mix --> RESONATOR (string / modal, dry-wet)
//   WAVETABLE ------------------------------------ +                |
//   ADDITIVE ------------------------------------- +                v
//   INPUT (from "Grit In") ----------------------- +      FILTER (one model per sampler; LP / BP / HP)
//        (Machine > All Engines also sends the                      |
//         four lower sources through the converter)                 v
//                                                    AMP envelope --> pan --> voice sum (stereo)
//
//   voice sum --> machine output filter --> DRIVE --> CRUSHER --> VERB --> LOSSY --> VINYL SIM --> width --> volume
//
// Modulation is worked out every 32 samples (kCtl): three envelopes (amp per sample, filter, mod), two LFOs, eight
// modulation slots. Everything here runs on the audio thread and allocates nothing; the sample, the wavetable and
// the additive spectra are built by the plugin's worker thread and handed over through SampleBank / SetBank.
#pragma once
#include "gr_engines.h"
#include "gr_filters.h"
#include "gr_fx.h"
#include "gr_lossy.h"
#include "gr_machine.h"
#include "gr_morph.h"
#include "gr_math.h"
#include "gr_params.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>

namespace gr {

constexpr int kMaxVoices = 8;
// octaves, at most half a step of 0.42 semitones to either side
constexpr float kUnitTune[8] = {0.004f, -0.011f, 0.015f, -0.006f, 0.009f, -0.016f, 0.012f, -0.002f};
constexpr int kSlots = 12;            // polyphony + room for voices that are being faded out for a steal

// ---------------------------------------------------------------------------------------------------------------
// handing data from the worker thread to the audio thread: two copies, the audio thread says which one it is on
// ---------------------------------------------------------------------------------------------------------------
struct Handoff
{
    std::atomic<int> pub{0}, ack{0};
    int spare() const { return 1 - pub.load(std::memory_order_acquire); }
    // worker: true once the audio thread has left the spare copy (or is not running: the caller waits a moment)
    bool spareFree() const { return ack.load(std::memory_order_acquire) == pub.load(std::memory_order_acquire); }
    void publish(int idx) { pub.store(idx, std::memory_order_release); }
    // audio thread, at the start of a block: the copy to use; `changed` if it is a new one
    int take(bool& changed)
    {
        const int p = pub.load(std::memory_order_acquire);
        changed = p != ack.load(std::memory_order_relaxed);
        ack.store(p, std::memory_order_release);
        return p;
    }
};

struct SampleBank
{
    std::unique_ptr<int16_t[]> buf[2];
    MachineSample ms[2];
    Handoff h;
    SampleBank()
    {
        for (int i = 0; i < 2; ++i)
        {
            buf[i].reset(new int16_t[(size_t)(kMaxSampleFrames + 2 * kGuard)]);
            std::memset(buf[i].get(), 0, sizeof(int16_t) * (size_t)(kMaxSampleFrames + 2 * kGuard));
            ms[i].data = buf[i].get() + kGuard;
            ms[i].frames = 0;
        }
    }
};

struct SetBank
{
    std::unique_ptr<WaveSet> ws[2];
    AddSpectra spec[2];
    Handoff hw, hs;
    SetBank()
    {
        for (int i = 0; i < 2; ++i)
        {
            ws[i].reset(new WaveSet());
            buildWaveSet(kWtClassic, *ws[i], nullptr);
            buildAddSpectra(spec[i], nullptr);
        }
    }
};

// ---------------------------------------------------------------------------------------------------------------
struct Env
{
    float v = 0.0f;
    int st = 0;                        // 0 idle, 1 attack, 2 decay, 3 sustain, 4 release
    void on() { st = 1; }
    void off() { if (st != 0) st = 4; }
    void kill() { st = 0; v = 0.0f; }
    bool idle() const { return st == 0; }
    // aInc: linear rise per step; dC, rC: one-pole coefficients per step
    inline float step(float aInc, float dC, float sus, float rC)
    {
        switch (st)
        {
            case 1: v += aInc; if (v >= 1.0f) { v = 1.0f; st = 2; } break;
            case 2: v += dC * (sus - v); if (v - sus < 0.0005f) st = 3; break;
            case 3: v += 0.02f * (sus - v); break;
            case 4: v -= rC * v; if (v < 0.00006f) { v = 0.0f; st = 0; } break;
            default: break;
        }
        return v;
    }
};

inline float expCoef(float seconds, float stepsPerSecond) { return 1.0f - std::exp(-4.0f / (std::fmax(seconds, 0.0005f) * stepsPerSecond)); }

struct Controllers
{
    float bend = 0.0f, wheel = 0.0f, pressure = 0.0f, ccVolume = 1.0f;
};

struct Voice
{
    bool active = false, gate = false, held = false, choke = false;
    int note = 60, slotId = 0;
    uint32_t age = 0;
    float vel = 1.0f, pitch = 60.0f, target = 60.0f, rnd = 0.0f, chokeGain = 1.0f, basePan = 0.0f;
    SamplePlayer sp;
    PlayRegion region;
    Osc osc;
    WtOsc wt;
    AddOsc add;
    Resonator res;
    VoiceFilter flt;
    LiveHold hold;
    VoiceFilter spFlt;                    // SP-1200 outputs 1-2: the filter that every note opens
    SpSweep sweep;
    Morph morph;
    Env aenv, fenv, menv;
    float lfoPh[2] = {0, 0}, lfoHold[2] = {0, 0}, lfoNext[2] = {0, 0}, lfoAge = 0.0f;
    float gSmp = 0, gOsc = 0, gWt = 0, gAdd = 0, gIn = 0, gRes = 0, gSub = 0, panL = 0.7f, panR = 0.7f, cutSm = -1.0f;
    float ampMod = 1.0f, mphSm = -1.0f;
    int addCount = 0;
};

class Synth
{
public:
    Controllers ctl;
    SampleBank bank;
    SetBank sets;
    float inputLevel = 0.0f;              // follower of the Grit In signal (also read by the plugin for metering)

    void prepare(float sampleRate)
    {
        sr_ = sampleRate;
        stepTable(); sincTable(); levelLaw();                       // built here, not on the audio thread
        deEmph_.set(sr_);
        drive_.prepare(sr_);
        crush_.prepare();
        vinyl_.prepare(sr_);
        verb_.prepare();
        lossy_.prepare(sr_);
        mout_.reset();
        reset();
    }

    void reset()
    {
        for (int i = 0; i < kSlots; ++i)
        {
            Voice& v = v_[i];
            v.active = false; v.slotId = i;
            v.res.reset(); v.flt.reset(); v.hold.reset(); v.spFlt.reset(); v.sp.stop();
            v.aenv.kill(); v.fenv.kill(); v.menv.kill();
        }
        nHeld_ = 0; sustain_ = false; lastPitch_ = 60.0f; age_ = 0;
        for (auto& p : freeLfo_) p = 0.0f;
        gmod_[0] = gmod_[1] = gmod_[2] = 0.0f;
        volSm_ = -1.0f;
        lossy_.reset();
    }

    // ----- notes ------------------------------------------------------------------------------------------
    void noteOn(const int* pv, int note, int velocity)
    {
        const float vel = (float)velocity / 127.0f;
        const int mode = pv[P_VMODE];
        if (mode != 0)
        {
            // mono / legato: one voice, last note wins
            pushNote(note);
            Voice* cur = nullptr;
            for (auto& v : v_) if (v.active && !v.choke) cur = &v;
            if (cur && mode == 2 && cur->gate)
            {
                cur->note = note; cur->target = (float)note; cur->vel = vel;      // legato: glide, no new attack
                return;
            }
            if (cur) { cur->choke = true; }
            startVoice(pv, note, vel);
            return;
        }
        // poly: a key played again takes its own voice over
        for (auto& v : v_) if (v.active && !v.choke && v.note == note) v.choke = true;
        int playing = 0;
        Voice* oldest = nullptr;
        for (auto& v : v_)
            if (v.active && !v.choke)
            {
                ++playing;
                const bool rel = !v.gate;
                if (!oldest || (rel && oldest->gate) || (rel == !oldest->gate && v.age < oldest->age)) oldest = &v;
            }
        if (playing >= clampv(pv[P_VOICES], 1, kMaxVoices) && oldest) oldest->choke = true;
        startVoice(pv, note, vel);
    }

    void noteOff(const int* pv, int note)
    {
        if (pv[P_VMODE] != 0)
        {
            popNote(note);
            Voice* cur = nullptr;
            for (auto& v : v_) if (v.active && !v.choke) cur = &v;
            if (nHeld_ > 0 && cur && cur->gate)
            {
                const int back = heldNotes_[nHeld_ - 1];
                if (cur->note == note) { cur->note = back; cur->target = (float)back; }
                return;
            }
        }
        for (auto& v : v_)
            if (v.active && v.gate && v.note == note)
            {
                if (sustain_) v.held = true;
                else release(pv, v);
            }
    }

    void sustain(const int* pv, bool on)
    {
        sustain_ = on;
        if (!on) for (auto& v : v_) if (v.active && v.held) { v.held = false; release(pv, v); }
    }

    void allNotesOff()
    {
        for (auto& v : v_) if (v.active) { v.gate = false; v.held = false; v.aenv.off(); v.fenv.off(); v.menv.off(); v.choke = true; }
        nHeld_ = 0;
    }

    int activeVoices() const { int n = 0; for (auto& v : v_) if (v.active) ++n; return n; }

    // ----- render: adds nothing, writes L/R (n <= kCtl is not required; any n) ---------------------------------
    // inL/inR: the Grit In stream for this block (may be null)
    void render(const int* pv, float* L, float* R, int n, const float* inL, const float* inR)
    {
        bool changed = false;
        const int si = bank.h.take(changed);
        const MachineSample& ms = bank.ms[si];
        if (changed)
        {
            // The sample under the voices was replaced (Sample Rate or Bits turned, an edit, another sample). A voice
            // that is sounding carries on at the same place in the new one, so the change is heard while a key is held.
            for (auto& v : v_)
            {
                if (v.sp.done) continue;
                if (lastFrames_ > 16 && ms.frames > 16)
                    v.sp.pos = clampv(v.sp.pos * (double)ms.frames / (double)lastFrames_, 0.0, (double)(ms.frames - 1));
                else v.sp.done = true;
            }
        }
        lastFrames_ = ms.frames;
        bool c2 = false;
        const WaveSet& ws = *sets.ws[sets.hw.take(c2)];
        const AddSpectra& spec = sets.spec[sets.hs.take(c2)];

        for (int start = 0; start < n; start += kCtl)
        {
            const int m = n - start < kCtl ? n - start : kCtl;
            float* l = L + start;
            float* r = R + start;
            for (int i = 0; i < m; ++i) l[i] = r[i] = 0.0f;
            // input: mono for the voices, follower for metering / modulation / record threshold
            float in[kCtl];
            float pk = 0.0f;
            for (int i = 0; i < m; ++i)
            {
                in[i] = inL ? 0.5f * (inL[start + i] + (inR ? inR[start + i] : inL[start + i])) : 0.0f;
                const float a = std::fabs(in[i]);
                if (a > pk) pk = a;
            }
            inputLevel += (pk > inputLevel ? 0.5f : 0.01f) * (pk - inputLevel);
            // free-running LFO phases (voices without key sync share them)
            for (int k = 0; k < 2; ++k)
            {
                freeLfo_[k] += lfoHz((float)pv[k == 0 ? P_L1RATE : P_L2RATE]) * (float)m / sr_;
                if (freeLfo_[k] >= 1.0f) { freeLfo_[k] -= std::floor(freeLfo_[k]); freeHold_[k] = freeNext_[k]; freeNext_[k] = rng_.bip(); }
            }
            envCoefs(pv, m);
            bool any = false;
            for (auto& v : v_)
                if (v.active) { renderVoice(pv, v, ms, ws, spec, l, r, m, in); any = true; }
            if (!any) gmod_[0] = gmod_[1] = gmod_[2] = 0.0f;
            // input straight into the chain
            if (inL && pv[P_INROUTE] == 1 && pv[P_INLEVEL] > 0)
            {
                const float g = (float)pv[P_INLEVEL] * 0.01f;
                for (int i = 0; i < m; ++i) { l[i] += inL[start + i] * g; r[i] += (inR ? inR[start + i] : inL[start + i]) * g; }
            }
        }
        effects(pv, L, R, n);
    }

    static inline float lfoHz(float v) { return 0.02f * fastExp2(v * 0.115f); }          // 0.02 .. 58 Hz
    static inline float cutoffHz(float v127) { return 20.0f * fastExp2(v127 * (10.0f / 127.0f)); }
    static inline int speedFrame(int v) { return v < 20 ? 4096 : (v < 40 ? 2048 : (v < 60 ? 1024 : (v < 80 ? 512 : 256))); }
    static inline float crushHz(int v, float sr) { return v >= 100 ? sr : 300.0f * fastExp2((float)v * 0.072f); }   // 300 Hz .. 44 kHz
    static inline float lossyHz(int v) { return 80.0f * fastExp2((float)v * 0.0766f); }                             // 80 Hz .. 16 kHz

private:
    void pushNote(int note)
    {
        popNote(note);
        if (nHeld_ < 16) heldNotes_[nHeld_++] = note;
    }
    void popNote(int note)
    {
        int w = 0;
        for (int i = 0; i < nHeld_; ++i) if (heldNotes_[i] != note) heldNotes_[w++] = heldNotes_[i];
        nHeld_ = w;
    }

    void release(const int* pv, Voice& v)
    {
        if (pv[P_SMPONESHOT] && !v.sp.done && pv[P_SMPLEVEL] > 0) { v.gate = false; v.held = true; return; }   // plays out
        v.gate = false;
        v.aenv.off(); v.fenv.off(); v.menv.off();
    }

    void startVoice(const int* pv, int note, float vel)
    {
        Voice* slot = nullptr;
        for (auto& v : v_) if (!v.active) { slot = &v; break; }
        if (!slot)
        {
            // every slot is busy fading: take the one closest to silence
            for (auto& v : v_) if (v.choke && (!slot || v.chokeGain < slot->chokeGain)) slot = &v;
            if (!slot) slot = &v_[0];
        }
        Voice& v = *slot;
        const bool gliding = pv[P_GLIDE] > 0 && anyStarted_;
        v.active = true; v.gate = true; v.held = false; v.choke = false; v.chokeGain = 1.0f;
        v.note = note; v.vel = vel; v.age = ++age_;
        v.target = (float)note;
        v.pitch = gliding ? lastPitch_ : (float)note;
        v.rnd = rng_.bip();
        v.basePan = ((v.slotId & 1) ? 1.0f : -1.0f) * (0.35f + 0.65f * rng_.uni());
        v.osc.reset(rng_.next());
        v.wt.reset(0.0f);
        v.add.reset(rng_);
        v.res.reset();
        v.flt.clearState();
        v.spFlt.clearState(); v.sweep.start();
        v.hold.reset();
        v.aenv.kill(); v.fenv.kill(); v.menv.kill();
        v.aenv.on(); v.fenv.on(); v.menv.on();
        v.lfoAge = 0.0f;
        for (int k = 0; k < 2; ++k) { v.lfoPh[k] = 0.0f; v.lfoHold[k] = rng_.bip(); v.lfoNext[k] = rng_.bip(); }
        v.gSmp = v.gOsc = v.gWt = v.gAdd = v.gIn = v.gSub = 0.0f; v.gRes = -1.0f;
        v.cutSm = -1.0f; v.ampMod = 1.0f; v.addCount = 0;
        v.mphSm = -1.0f; v.morph.primed = false;
        v.sp.stop();                            // started in renderVoice, once the start modulation is known
        fresh_[v.slotId] = true;
        anyStarted_ = true;
        lastPitch_ = (float)note;
    }

    // envelope rates for this block: the same for every voice, and worked out again only when a time changes
    struct EnvCo { float fA = 1, fD = 1, fR = 1, mA = 1, mD = 1, mR = 1, aA = 1, aD = 1, aR = 1; int key[10] = {-1, 0, 0, 0, 0, 0, 0, 0, 0, 0}; };
    void envCoefs(const int* pv, int m)
    {
        const int k[10] = {pv[P_FA], pv[P_FD], pv[P_FR], pv[P_MA], pv[P_MD], pv[P_MR], pv[P_AA], pv[P_AD], pv[P_AR], m};
        bool same = true;
        for (int i = 0; i < 10; ++i) if (k[i] != ec_.key[i]) same = false;
        if (same) return;
        for (int i = 0; i < 10; ++i) ec_.key[i] = k[i];
        const float ctlRate = sr_ / (float)m;
        ec_.fA = (float)m / (envSeconds((float)k[0]) * sr_);
        ec_.fD = expCoef(envSeconds((float)k[1]), ctlRate);
        ec_.fR = expCoef(envSeconds((float)k[2]), ctlRate);
        ec_.mA = (float)m / (envSeconds((float)k[3]) * sr_);
        ec_.mD = expCoef(envSeconds((float)k[4]), ctlRate);
        ec_.mR = expCoef(envSeconds((float)k[5]), ctlRate);
        ec_.aA = 1.0f / (envSeconds((float)k[6]) * sr_);
        ec_.aD = expCoef(envSeconds((float)k[7]), sr_);
        ec_.aR = expCoef(envSeconds((float)k[8]), sr_);
    }

    static inline float lfoShape(int shape, float ph, float hold, float next)
    {
        switch (shape)
        {
            default:
            case 0: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
            case 1: return 1.0f - 2.0f * ph;
            case 2: return 2.0f * ph - 1.0f;
            case 3: return ph < 0.5f ? 1.0f : -1.0f;
            case 4: return hold;
            case 5: { const float t = ph * ph * (3.0f - 2.0f * ph); return hold + (next - hold) * t; }
        }
    }

    void renderVoice(const int* pv, Voice& v, const MachineSample& ms, const WaveSet& ws, const AddSpectra& spec,
                     float* L, float* R, int m, const float* in)
    {
        const float dt = (float)m / sr_;

        // ---- envelopes at control rate
        const float fe = v.fenv.step(ec_.fA, ec_.fD, (float)pv[P_FS] * 0.01f, ec_.fR);
        const float me = v.menv.step(ec_.mA, ec_.mD, (float)pv[P_MS] * 0.01f, ec_.mR);

        // ---- LFOs
        float lfo[2];
        float lfoRateMod[2] = {lfoRateMod_[v.slotId][0], lfoRateMod_[v.slotId][1]};
        v.lfoAge += dt;
        for (int k = 0; k < 2; ++k)
        {
            const int shape = pv[k == 0 ? P_L1SHAPE : P_L2SHAPE];
            const bool sync = pv[k == 0 ? P_L1SYNC : P_L2SYNC] != 0;
            float val;
            if (sync || lfoRateMod[k] != 0.0f)
            {
                v.lfoPh[k] += lfoHz((float)pv[k == 0 ? P_L1RATE : P_L2RATE]) * fastExp2(lfoRateMod[k] * 4.0f) * dt;
                if (v.lfoPh[k] >= 1.0f) { v.lfoPh[k] -= std::floor(v.lfoPh[k]); v.lfoHold[k] = v.lfoNext[k]; v.lfoNext[k] = rng_.bip(); }
                val = lfoShape(shape, v.lfoPh[k], v.lfoHold[k], v.lfoNext[k]);
            }
            else val = lfoShape(shape, freeLfo_[k], freeHold_[k], freeNext_[k]);
            const float fade = (float)pv[k == 0 ? P_L1FADE : P_L2FADE];
            if (fade > 0.0f) { const float fs = envSeconds(fade); val *= clampv(v.lfoAge / fs, 0.0f, 1.0f); }
            lfo[k] = val;
        }

        // ---- modulation slots
        float src[kNumModSrc];
        src[kMsOff] = 0.0f; src[kMsLfo1] = lfo[0]; src[kMsLfo2] = lfo[1]; src[kMsLfo1XWheel] = lfo[0] * ctl.wheel;
        src[kMsModEnv] = me; src[kMsFilterEnv] = fe; src[kMsAmpEnv] = v.aenv.v; src[kMsVelocity] = v.vel;
        src[kMsKey] = clampv(((float)v.note - 60.0f) / 48.0f, -1.0f, 1.0f); src[kMsModWheel] = ctl.wheel;
        src[kMsAftertouch] = ctl.pressure; src[kMsPitchBend] = ctl.bend; src[kMsRandom] = v.rnd;
        src[kMsInputLevel] = clampv(inputLevel * 3.0f, 0.0f, 1.0f);
        float d[kNumModDest];
        for (int i = 0; i < kNumModDest; ++i) d[i] = 0.0f;
        for (int k = 0; k < kNumMods; ++k)
        {
            const int s = pv[P_M1SRC + 3 * k], dst = pv[P_M1DEST + 3 * k], amt = pv[P_M1AMT + 3 * k];
            if (s == 0 || dst == 0 || amt == 0) continue;
            const float a = (float)amt * 0.01f;
            d[dst] += (dst == kMdPitch || dst == kMdSamplePitch ? a * std::fabs(a) : a) * src[s];
        }
        lfoRateMod_[v.slotId][0] = d[kMdLfo1Rate]; lfoRateMod_[v.slotId][1] = d[kMdLfo2Rate];
        gmod_[0] = d[kMdCrushRate]; gmod_[1] = d[kMdLossyLoss]; gmod_[2] = d[kMdDrive];

        // ---- pitch
        const int glide = pv[P_GLIDE];
        if (glide > 0)
        {
            const float gs = (float)glide * 0.01f;
            v.pitch += clampv(dt / (gs * gs * 0.6f + 0.002f), 0.0f, 1.0f) * (v.target - v.pitch);
        }
        else v.pitch = v.target;
        if (v.gate) lastPitch_ = v.pitch;
        const float common = (float)pv[P_TUNE] * 0.01f + ctl.bend * (float)pv[P_BEND] + d[kMdPitch] * 48.0f;
        const float p = v.pitch + (float)pv[P_XPOSE] + common;

        // ---- sample
        const float smpLevel = clampv((float)pv[P_SMPLEVEL] * 0.01f + d[kMdSampleLevel], 0.0f, 1.5f);
        const bool haveSample = ms.frames > 16;
        if (haveSample)
        {
            PlayRegion& rg = v.region;
            const float fr = (float)ms.frames;
            int s0 = (int)((float)pv[P_SMPSTART] * 0.001f * fr), e0 = (int)((float)pv[P_SMPEND] * 0.001f * fr);
            if (e0 > ms.frames) e0 = ms.frames;
            if (s0 > ms.frames - 16) s0 = ms.frames - 16;
            if (s0 < 0) s0 = 0;
            if (e0 < s0 + 16) e0 = s0 + 16;
            rg.start = s0; rg.end = e0;
            rg.loopMode = pv[P_SMPLOOP];
            rg.loopStart = clampv(s0 + (int)((float)pv[P_SMPLSTART] * 0.001f * (float)(e0 - s0)), s0, e0 - 8);
            const int room = rg.loopStart - s0 < e0 - rg.loopStart ? rg.loopStart - s0 : e0 - rg.loopStart;
            rg.xfade = (int)((float)pv[P_SMPXFADE] * 0.01f * (float)room);
            rg.reverse = pv[P_SMPREV] != 0;
            if (fresh_[v.slotId])
            {
                const float off = clampv(d[kMdSampleStart], 0.0f, 0.98f) * (float)(e0 - s0);
                v.sp.start(ms, rg, (float)s0 + off);
            }
        }
        fresh_[v.slotId] = false;
        const float smpSemis = (pv[P_SMPKEY] ? v.pitch + (float)pv[P_XPOSE] - (float)pv[P_SMPROOT] : 0.0f) + common
                               + (float)pv[P_SMPCOARSE] + (float)pv[P_SMPFINE] * 0.01f + d[kMdSamplePitch] * 48.0f;
        PlayRate prate;
        prate.set(ms, clampv(semiToRatio(smpSemis), 0.01f, 16.0f), sr_);
        const bool looping = v.gate || v.held;                                // the loop is left on release

        // ---- engine levels (ramped across the block)
        const float tOsc = clampv((float)pv[P_OSCLEVEL] * 0.01f + d[kMdOscLevel], 0.0f, 1.5f);
        const float tWt = clampv((float)pv[P_WTLEVEL] * 0.01f + d[kMdWaveLevel], 0.0f, 1.5f);
        const float tAdd = clampv((float)pv[P_ADDLEVEL] * 0.01f + d[kMdAddLevel], 0.0f, 1.5f);
        const float tIn = pv[P_INROUTE] == 0 ? clampv((float)pv[P_INLEVEL] * 0.01f + d[kMdInputLevel], 0.0f, 1.5f) : 0.0f;
        const float tSub = (float)pv[P_OSCSUB] * 0.01f;
        const float tSmp = haveSample ? smpLevel : 0.0f;
        const float inv = 1.0f / (float)m;
        float buf[kCtl];
        float eng[kCtl];
        for (int i = 0; i < m; ++i) buf[i] = eng[i] = 0.0f;

        // Morph: the sample on its way to the oscillator or the wavetable (gr_morph.h). Sample Level is the level
        // of the result; the partner is taken at full level whatever its own Level knob says.
        const int mphMode = pv[P_MPHMODE];
        const bool smpOn = tSmp > 0.0f || v.gSmp > 0.0f;
        const float tMph = mphMode != kMphOff ? clampv((float)pv[P_MPHAMT] * 0.01f + d[kMdMorph], 0.0f, 1.0f) : 0.0f;
        if (v.mphSm < 0.0f) v.mphSm = tMph;
        const bool morphing = mphMode != kMphOff && smpOn && (mphMode == kMphSpectral || tMph > 0.0f || v.mphSm > 0.0f);
        const bool mOsc = morphing && pv[P_MPHSRC] == kMphOsc, mWt = morphing && pv[P_MPHSRC] == kMphWave;
        float part[kCtl] = {}, pph[kCtl] = {};
        float partInc = 0.01f;

        if (smpOn && haveSample)
        {
            v.sp.block(ms, v.region, prate, looping, buf, m);
            if ((ms.quirks & kQPreEmph) != 0)
                for (int i = 0; i < m; ++i) buf[i] = v.sp.deEmph(buf[i], deEmph_.b0, deEmph_.b1, deEmph_.p);
        }

        bool engines = false;
        if (tOsc > 0.0f || v.gOsc > 0.0f || tSub > 0.0f || v.gSub > 0.0f || mOsc)
        {
            const float inc = clampv(midiToHz(p + (float)pv[P_OSCCOARSE] + (float)pv[P_OSCFINE] * 0.01f) / sr_, 0.00001f, 0.45f);
            const float oinv = 1.0f / inc;
            const float shape = clampv((float)pv[P_OSCSHAPE] * 0.01f + d[kMdOscShape], 0.0f, 1.0f);
            const int wave = pv[P_OSCWAVE];
            float g = v.gOsc, gs = v.gSub;
            const float dg = (tOsc - g) * inv, dgs = (tSub - gs) * inv;
            // the sub has a level of its own, so it is heard with Osc Level at 0 too
            const bool mainOn = tOsc > 0.001f || v.gOsc > 0.001f || mOsc, subOn = tSub > 0.0f || v.gSub > 0.0f;
            for (int i = 0; i < m; ++i)
            {
                float e = 0.0f;
                g += dg;
                if (mainOn)
                {
                    const float o = v.osc.tick(wave, inc, oinv, shape, 0.0f) * 0.5f;
                    if (mOsc) { part[i] = o; pph[i] = v.osc.ph; }
                    e = o * g;
                }
                if (subOn) { gs += dgs; e += v.osc.subTick(inc, oinv) * gs * 0.5f; }
                eng[i] += e;
            }
            if (mOsc) partInc = inc;
            v.gOsc = tOsc; v.gSub = tSub;
            engines = true;
        }
        else { v.gOsc = tOsc; v.gSub = tSub; }

        if (tWt > 0.0f || v.gWt > 0.0f || mWt)
        {
            const float hz = midiToHz(p + (float)pv[P_WTCOARSE] + (float)pv[P_WTFINE] * 0.01f);
            const float inc = clampv(hz / sr_, 0.0f, 0.45f);
            const int level = WtOsc::levelFor(hz);
            const float pos = clampv((float)pv[P_WTPOS] * 0.01f + d[kMdWavePosition], 0.0f, 1.0f);
            float g = v.gWt;
            const float dg = (tWt - g) * inv;
            for (int i = 0; i < m; ++i)
            {
                const float o = v.wt.tick(ws, inc, pos, level) * 0.7f;
                if (mWt) { part[i] = o; pph[i] = v.wt.ph; }
                g += dg;
                eng[i] += o * g;
            }
            if (mWt) partInc = inc;
            v.gWt = tWt;
            engines = true;
        }
        else v.gWt = tWt;

        if (tAdd > 0.0f || v.gAdd > 0.0f)
        {
            const float hz = midiToHz(p + (float)pv[P_ADDCOARSE] + (float)pv[P_ADDFINE] * 0.01f);
            v.add.control(spec.amp[clampv(pv[P_ADDSPEC], 0, kNumAddSpectra - 1)], hz, sr_, pv[P_ADDPARTS],
                          clampv((float)pv[P_ADDTILT] * 0.01f + d[kMdAddTilt], -1.0f, 1.0f), (float)pv[P_ADDODD] * 0.01f,
                          clampv((float)pv[P_ADDSTRETCH] * 0.01f + d[kMdAddStretch], -1.0f, 1.0f), (float)pv[P_ADDDECAY] * 0.01f, m);
            float g = v.gAdd;
            const float dg = (tAdd - g) * inv;
            for (int i = 0; i < m; ++i) { g += dg; eng[i] += v.add.tick() * g; }
            if ((++v.addCount & 63) == 0) v.add.renormalise();
            v.gAdd = tAdd;
            engines = true;
        }
        else v.gAdd = tAdd;

        if (tIn > 0.0f || v.gIn > 0.0f)
        {
            float g = v.gIn;
            const float dg = (tIn - g) * inv;
            for (int i = 0; i < m; ++i) { g += dg; eng[i] += in[i] * g; }
            v.gIn = tIn;
            engines = true;
        }
        else v.gIn = tIn;

        // ---- the sample (morphed, if Morph is on) at Sample Level
        if (smpOn)
        {
            if (morphing) v.morph.process(mph_, mphMode, buf, part, pph, m, v.mphSm, tMph, partInc);
            float g = v.gSmp;
            const float dg = (tSmp - g) * inv;
            for (int i = 0; i < m; ++i) { g += dg; buf[i] *= g; }
        }
        v.gSmp = tSmp;
        v.mphSm = tMph;

        if (engines)
        {
            // Machine > All Engines: the synthesised sources go through the same converter as the sample
            if (pv[P_MROUTE] == 1 && (ms.pitch != kPmClean || ms.bits < 16) && ms.frames > 0)
            {
                const float keyRatio = semiToRatio(v.pitch + common - (float)pv[P_SMPROOT]);
                const float fc = ms.pitch == kPmVarClock ? ms.storeRate * clampv(keyRatio / ms.speed, 0.05f, 8.0f) : ms.frameRate;
                const float inc = clampv(fc / sr_, 0.001f, 4.0f), hinv = 1.0f / inc;
                const float lv = (float)(1 << (ms.bits - 1));
                v.hold.block(eng, inc, hinv, lv, buf, m);
            }
            else for (int i = 0; i < m; ++i) buf[i] += eng[i];
        }

        // ---- the machine's level converter: on the Mirage and the SP-1200 the envelope and the velocity act on the
        // converter, so the filter behind it sees a loud note hot and a fading one clean
        const float velGain = 1.0f - (float)pv[P_AVEL] * 0.01f * (1.0f - v.vel * v.vel);
        const float aInc = ec_.aA, dC = ec_.aD, rC = ec_.aR;
        const float sus = (float)pv[P_AS] * 0.01f;
        const float chokeStep = 1.0f / (0.004f * sr_);
        float env[kCtl];                                                      // what is left to do at the end of the voice
        const bool preAmp = (ms.machine == kMacMirage || ms.machine == kMacSP1200) && haveSample && smpOn;
        const float* law = levelLaw().t[ms.machine == kMacMirage ? 0 : 1];
        for (int i = 0; i < m; ++i)
        {
            const float e = v.aenv.step(aInc, dC, sus, rC);
            float g = e * e * velGain;
            if (preAmp)
            {
                buf[i] *= law[clampv((int)(g * 255.0f + 0.5f), 0, 255)];
                // the end of the note also closes the output, or a filter that rings by itself would go on
                g = e < 0.125f ? e * 8.0f : 1.0f;
            }
            if (v.choke) { v.chokeGain -= chokeStep; if (v.chokeGain < 0.0f) v.chokeGain = 0.0f; g *= v.chokeGain; }
            env[i] = g;
        }
        if (ms.machine == kMacSP1200 && pv[P_MOUT] != 0 && pv[P_SPOUT] == kSpOut12 && smpOn)
        {
            FilterSetup so;
            so.type = kFltSP1200; so.mode = kFmLP; so.hz = v.sweep.hz(dt); so.sr = sr_;
            v.spFlt.control(so);
            v.spFlt.process(buf, m);
        }

        // ---- resonator
        const float tRes = clampv((float)pv[P_RESMIX] * 0.01f + d[kMdResMix], 0.0f, 1.0f);
        if (v.gRes < 0.0f) v.gRes = tRes;
        if (tRes > 0.0f || v.gRes > 0.0f)
        {
            const float hz = midiToHz((pv[P_RESKEY] ? p : 60.0f + common) + (float)pv[P_RESTUNE]);
            v.res.control(pv[P_RESMODEL], hz, sr_, clampv((float)pv[P_RESSTRUCT] * 0.01f + d[kMdResStructure], 0.0f, 1.0f),
                          clampv((float)pv[P_RESBRIGHT] * 0.01f + d[kMdResBright], 0.0f, 1.0f), (float)pv[P_RESDECAY] * 0.01f);
            float g = v.gRes;
            const float dg = (tRes - g) * inv;
            for (int i = 0; i < m; ++i)
            {
                g += dg;
                const float w = v.res.tick(buf[i]);
                buf[i] += (w - buf[i]) * g;
            }
            v.gRes = tRes;
        }

        // ---- filter
        const int ftype = pv[P_FTYPE];
        if (ftype != kFltOff)
        {
            float cut = (float)pv[P_FCUT];
            if (v.cutSm < 0.0f) v.cutSm = cut;
            v.cutSm += 0.35f * (cut - v.cutSm);
            const float octs = fe * (float)pv[P_FENV] * 0.1f + (float)pv[P_FKEY] * 0.01f * (v.pitch - 60.0f) * (1.0f / 12.0f)
                               + (float)pv[P_FVEL] * 0.01f * (v.vel - 1.0f) * 6.0f + d[kMdCutoff] * 8.0f;
            FilterSetup fs;
            fs.type = ftype; fs.mode = pv[P_FMODE];
            // the eight filter chips of a Mirage are tuned one by one, to the nearest step of a 0.42 semitone converter
            const float unit = ftype == kFltMirage ? kUnitTune[v.slotId & 7] : 0.0f;
            fs.hz = cutoffHz(v.cutSm) * fastExp2(clampv(octs + unit, -12.0f, 12.0f));
            fs.res = clampv((float)pv[P_FRES] * 0.01f + d[kMdResonance], 0.0f, 1.0f);
            fs.drive = clampv((float)pv[P_FDRIVE] * 0.01f + d[kMdFilterDrive], 0.0f, 1.0f);
            fs.sr = sr_;
            v.flt.control(fs);
            v.flt.process(buf, m);
        }

        // ---- amp, pan
        const float tAmp = clampv(1.0f + d[kMdAmp], 0.0f, 2.0f);
        const float panPos = clampv((float)pv[P_PAN] * 0.02f + v.basePan * (float)pv[P_SPREAD] * 0.01f + d[kMdPan], -1.0f, 1.0f);
        const float tl = fastSin01(0.125f * (1.0f - panPos)) * 1.41421f, tr = fastSin01(0.125f * (1.0f + panPos)) * 1.41421f;
        float am = v.ampMod, pl = v.panL, pr = v.panR;
        const float dam = (tAmp - am) * inv, dpl = (tl - pl) * inv, dpr = (tr - pr) * inv;
        for (int i = 0; i < m; ++i)
        {
            am += dam; pl += dpl; pr += dpr;
            const float s = buf[i] * env[i] * am * 0.42f;
            L[i] += s * pl; R[i] += s * pr;
        }
        v.ampMod = tAmp; v.panL = tl; v.panR = tr;

        // ---- end of the voice
        if (v.held && !v.gate && !sustain_ && v.sp.done) { v.held = false; v.aenv.off(); v.fenv.off(); v.menv.off(); }   // one shot played out
        if (v.aenv.idle() || (v.choke && v.chokeGain <= 0.0f)) v.active = false;
        // only the sample was sounding and it has ended: nothing more can come out of this voice
        if (v.sp.quiet() && tOsc <= 0.0f && tWt <= 0.0f && tAdd <= 0.0f && tIn <= 0.0f && tSub <= 0.0f && tRes <= 0.0f && !v.choke
            && !(morphing && tMph > 0.0f && tSmp > 0.0f))
        {
            if (++silent_[v.slotId] > 40) v.active = false;                  // ~30 ms for the filter to ring out
        }
        else silent_[v.slotId] = 0;
    }

    void effects(const int* pv, float* L, float* R, int n)
    {
        mout_.setup(pv[P_MACHINE], pv[P_MOUT] != 0, pv[P_SPOUT], sr_);
        mout_.process(L, R, n);
        drive_.process(L, R, n, pv[P_DRVTYPE], clampv((float)pv[P_DRVAMT] * 0.01f + gmod_[2], 0.0f, 1.0f), (float)pv[P_DRVTONE] * 0.01f, sr_);
        const float crHz = clampv(crushHz(pv[P_CRRATE], sr_) * fastExp2(gmod_[0] * 4.0f), 100.0f, sr_);
        crush_.process(L, R, n, pv[P_CRBITS], crHz, (float)pv[P_CRJIT] * 0.01f, (float)pv[P_CRMIX] * 0.01f, sr_);
        LossyParams lp;
        lp.mix = (float)pv[P_LSMIX] * 0.01f;
        verb_.process(L, R, n, lp.mix > 0.0f ? (float)pv[P_LSVERB] * 0.01f : 0.0f, (float)pv[P_LSDECAY] * 0.01f);
        lp.loss = clampv((float)pv[P_LSLOSS] * 0.01f + gmod_[1], 0.0f, 1.0f);
        lp.mode = pv[P_LSMODE]; lp.packet = pv[P_LSPKT]; lp.frame = speedFrame(pv[P_LSSPEED]); lp.freeze = pv[P_LSFREEZE];
        lp.freqHz = lossyHz(pv[P_LSFREQ]); lp.width = (float)pv[P_LSFILT] * 0.01f; lp.slope = pv[P_LSSLOPE];
        lp.gate = (float)pv[P_LSGATE] * 0.01f;
        lossy_.process(L, R, n, lp);
        vinyl_.process(L, R, n, (float)pv[P_VNCOMP] * 0.01f, (float)pv[P_VNNOISE] * 0.01f, (float)pv[P_VNWOW] * 0.01f, (float)pv[P_VNFLUT] * 0.01f);
        // width, volume
        const float wd = (float)pv[P_WIDTH] * 0.01f;
        const float vol = (float)pv[P_VOLUME] * 0.01f;
        const float tv = vol * vol * 1.4f * ctl.ccVolume;
        if (volSm_ < 0.0f) volSm_ = tv;
        const float dv = (tv - volSm_) / (float)n;
        for (int i = 0; i < n; ++i)
        {
            volSm_ += dv;
            const float mid = 0.5f * (L[i] + R[i]), side = 0.5f * (L[i] - R[i]) * wd;
            const float l = softLimit((mid + side) * volSm_), r = softLimit((mid - side) * volSm_);
            L[i] = std::fabs(l) < 1e-15f ? 0.0f : l;
            R[i] = std::fabs(r) < 1e-15f ? 0.0f : r;
        }
        volSm_ = tv;
    }

    static inline float softLimit(float x)
    {
        const float a = std::fabs(x);
        if (a < 0.7f) return x;
        const float y = 0.7f + 0.3f * fastTanh((a - 0.7f) / 0.3f);
        return x < 0.0f ? -y : y;
    }

    float sr_ = 44100.0f;
    Voice v_[kSlots];
    bool fresh_[kSlots] = {};
    int silent_[kSlots] = {};
    float lfoRateMod_[kSlots][2] = {};
    int heldNotes_[16] = {};
    int nHeld_ = 0;
    bool sustain_ = false, anyStarted_ = false;
    float lastPitch_ = 60.0f;
    uint32_t age_ = 0;
    float freeLfo_[2] = {0, 0}, freeHold_[2] = {0, 0}, freeNext_[2] = {0.3f, -0.6f};
    float gmod_[3] = {0, 0, 0};
    float volSm_ = -1.0f;
    int lastFrames_ = 0;
    MorphShared mph_;
    EnvCo ec_;
    Rng rng_;
    DeEmphCoef deEmph_;
    MachineOut mout_;
    Drive drive_;
    Crusher crush_;
    Verb verb_;
    Lossy lossy_;
    VinylSim vinyl_;
};

} // namespace gr

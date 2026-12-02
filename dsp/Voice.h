#pragma once
// Wraps a core with: oversampling and decimation, retrigger crossfade, choke,
// drive, a multimode filter with its own envelope, a DC blocker and a
// bit/sample-rate crusher. Two cores per voice so a new hit can start while
// the previous one fades out over a few milliseconds.
//
// Signal path:  core -> drive -> filter -> circuit (all oversampled) -> decimate -> DC block -> crusher
// (The Bass core takes Drive itself, as its mixer level into its own ladder.)

#include "Bass.h"
#include "FmSynth.h"
#include "Poly.h"
#include "Wave.h"
#include "Cores.h"
#include "Ladder.h"
#include "SampleCore.h"
#include "Decimator.h"
#include "Tape.h"

#include <memory>
#include <type_traits>
#include <utility>

namespace drums {

// Does a core take a new hit into what is already ringing? (See CoreBase::kInPlace.)
template <class C, class = void> struct InPlace : std::false_type {};
template <class C> struct InPlace<C, std::void_t<decltype(C::kInPlace)>> : std::bool_constant<C::kInPlace> {};
// Does a core take the Drive knob itself (instead of the voice's drive stage)?
template <class C, class = void> struct OwnDrive : std::false_type {};
template <class C> struct OwnDrive<C, std::void_t<decltype(C::kOwnDrive)>> : std::bool_constant<C::kOwnDrive> {};
// Does a core play legato and hear key releases (a keyboard voice)?
template <class C, class = void> struct Keyed : std::false_type {};
template <class C> struct Keyed<C, std::void_t<decltype(&C::release)>> : std::true_type {};
// Does a core hold several notes, each released by its key (a poly voice)?
template <class C, class = void> struct Poly : std::false_type {};
template <class C> struct Poly<C, std::void_t<decltype(&C::releaseKey)>> : std::true_type {};

// Continuous controls, read every sample (so knob moves are heard during a hit).
struct VoiceCtl {
    float drive = 0.f;       // 0..1
    int   filterType = 0;    // 0 off, 1 low-pass, 2 band-pass, 3 high-pass, 4 ladder, 5 OTA (both 24 dB low-pass)
    float cutoff = 2000.f;   // Hz
    float res = 0.2f;        // 0..1
    float envAmt = 0.f;      // -1..1 (+/- 6 octaves)
    float envDecayMs = 200.f;
    float bits = 16.f;       // 2..16 (16 = off)
    float srr = 0.f;         // 0..1 (0 = off)
    // hardware character (set by the kit from the Circuit knob)
    float pitchMul = 1.f;    // tolerance x thermal drift x supply sag
    float circuit = 0.f;     // 0..1: amount of circuit saturation and bandwidth limiting
    float satBias = 0.2f;    // this voice's asymmetry (component tolerance)
    // tape: how hard this drum is recorded to its tape track (0 = no tape), and the machine's bias
    float tape = 0.f;
    float tapeBias = 0.35f;
    float beatSeconds = 0.5f;   // the tempo, for Sample slices in Sync
    BassOtaSettings bass;       // the Bass's OTA model: sub type, pulse width and its modulation, the LFO
    FmSynthSettings fm;         // the FM Synth: algorithm, attack, Vintage
    PolySettings poly;          // Poly (v0.30): its layers, filter envelope, swell, vibrato, bend
    WaveSettings wave;          // Wave (v0.37): its table, mode, warp, sub, noise, envelopes
    float bend = 0.f;           // the track's pitch bend, -1..1 (Poly, Wave)
    const float* knobs = nullptr;   // the track's machine knobs as they are now, 0..1 (Poly's live ones, v0.31)
};

class VoiceBase {
public:
    virtual ~VoiceBase() = default;
    virtual void prepare(double hostRate) = 0;
    virtual void trigger(float vel, const float* coreParams, float drift) = 0;
    virtual void choke(float seconds = 0.008f) = 0;   // fade out over this long (cut off by another sound)
    // Keyboard voices (Bass): a key let go, and a new key while another is held.
    virtual void release() {}
    virtual void legato(float vel, const float* coreParams, float drift) { trigger(vel, coreParams, drift); }
    // Poly voices (FM Synth): the key the next note belongs to, and a key let go.
    virtual void setKey(int) {}
    virtual void setFmSettings(const FmSynthSettings&) {}   // before a note starts (the voice may be idle)
    virtual void setWaveSettings(const WaveSettings&) {}    // the same, for Wave (its table, Hit, envelopes)
    virtual void releaseKey(int) {}
    // Poly (v0.30): a tie holds a trig's notes on, and aftertouch (key -1: every key)
    virtual void renewHold(float = -1.f) {}
    virtual float side() const { return 0.f; }   // Poly's Ensemble: the stereo difference, for the last process()
    virtual void pressure(int, float) {}
    virtual float process(const VoiceCtl& ctl) = 0;
    virtual bool busy() const = 0;
    // Sample machine only: the sound the next hit plays, and where it's playing.
    virtual void setSample(std::shared_ptr<const SampleData>) {}
    virtual void setSlices(std::shared_ptr<const SliceMap>) {}
    virtual float playPosition() const { return -1.f; }
    // A looping sample held forever (Hold at Inf) moves on to its Decay: the pad or key
    // was let go, or the song ended. Anything else ignores it.
    virtual void endHold() {}
};

template <class Core>
class Voice final : public VoiceBase {
public:
    // Voices run at 176.4 kHz or more: 4x at 44.1/48 kHz, 2x at 88.2/96 kHz,
    // and as they are at 176.4 kHz and up.
    static int oversampling(double hostRate) { return hostRate >= 170000.0 ? 1 : hostRate >= 85000.0 ? 2 : 4; }
    static int latencySamples(double hostRate) {
        const int os = oversampling(hostRate);
        return os == 4 ? Decimator<4>::latency() : os == 2 ? Decimator<2>::latency() : 0;
    }

    explicit Voice(uint32_t seed) : rng(seed) {}

    void prepare(double hostRate) override {
        os = oversampling(hostRate);
        fs = hostRate * os;
        for (auto& c : cores) { c.setSampleRate(fs); c.active = false; }
        filter.setSampleRate(fs); filter.reset();
        ladder.setSampleRate(fs); ladder.reset();
        ota.setSampleRate(fs); ota.reset();
        tapeShape.prepare(fs); tapeShape.reset();
        dec4.reset(); dec2.reset(); sdec4.reset(); sdec2.reset(); sideOut = 0.f;
        driveCached = cutCached = resCached = -1.f;
        dcR = static_cast<float>(1.0 - 2.0 * 3.14159265358979 * 5.0 / hostRate);
        dcX = dcY = 0.f; tail = 0; held = 0.f; holdCount = 0;
    }

    void trigger(float vel, const float* p, float drift) override {
        if constexpr (InPlace<Core>::value) {
            if (cores[0].active && cores[0].fadeStep == 0.f) { cores[0].retrigger(vel, p, drift, rng); fEnv = 1.f; return; }
        }
        std::swap(cores[0], cores[1]);
        cores[1].beginFade(0.003);
        if constexpr (std::is_same_v<Core, SampleCore>) { cores[0].sample = smp; cores[0].slices = sl; }
        cores[0].start(vel, p, drift, rng);
        fEnv = 1.f;
    }

    void release() override {
        if constexpr (Keyed<Core>::value) if (cores[0].active && cores[0].fadeStep == 0.f) cores[0].release();
    }
    void legato(float vel, const float* p, float drift) override {
        if constexpr (Keyed<Core>::value) {
            if (cores[0].active && cores[0].fadeStep == 0.f) { cores[0].legato(vel, p, drift); return; }
        }
        trigger(vel, p, drift);
    }

    void setKey(int key) override { if constexpr (Poly<Core>::value) { cores[0].setKey(key); cores[1].setKey(key); } }
    void setFmSettings(const FmSynthSettings& f) override { if constexpr (std::is_same_v<Core, FmSynthCore>) cores[0].fmSet = cores[1].fmSet = f; }
    void setWaveSettings(const WaveSettings& w) override { if constexpr (std::is_same_v<Core, WaveCore>) cores[0].set = cores[1].set = w; }
    void releaseKey(int key) override { if constexpr (Poly<Core>::value) { cores[0].releaseKey(key); cores[1].releaseKey(key); } }
    void renewHold(float holdSteps = -1.f) override { if constexpr (std::is_same_v<Core, PolyCore> || std::is_same_v<Core, WaveCore>) cores[0].renewHold(holdSteps); }
    float side() const override { return sideOut; }
    void pressure(int key, float v) override { if constexpr (std::is_same_v<Core, PolyCore>) { cores[0].pressure(key, v); cores[1].pressure(key, v); } }

    void choke(float seconds) override {
        cores[0].beginFade(std::max(0.001f, seconds));
        cores[1].beginFade(0.003);
    }

    void setSample(std::shared_ptr<const SampleData> s) override { smp = std::move(s); }
    void setSlices(std::shared_ptr<const SliceMap> s) override { sl = std::move(s); }
    float playPosition() const override {
        if constexpr (std::is_same_v<Core, SampleCore>) return cores[0].position();
        else return -1.f;
    }

    void endHold() override { if constexpr (std::is_same_v<Core, SampleCore>) cores[0].endHold(); }

    bool busy() const override { return cores[0].active || cores[1].active || tail > 0; }
    float process(const VoiceCtl& ctl) override {
        if (!busy()) return 0.f;

        // Drive: tanh(g x) / tanh(g). At g -> 0 this is transparent.
        if (ctl.drive != driveCached) {   // only recompute when the knob moves
            driveCached = ctl.drive;
            g = 0.05f + 8.f * ctl.drive * ctl.drive;
            norm = 1.f / std::tanh(g);
        }

        // Filter cutoff with envelope, updated once per output sample.
        const bool filt = ctl.filterType > 0;
        if (filt) {
            const float hz = ctl.envAmt != 0.f ? ctl.cutoff * std::exp2(ctl.envAmt * 6.f * fEnv) : ctl.cutoff;
            if (hz != cutCached || ctl.res != resCached) {
                cutCached = hz; resCached = ctl.res;
                if (ctl.filterType == 4) ladder.set(std::clamp(hz, 20.f, 20000.f), kLadderRes * ctl.res);
                else if (ctl.filterType == 5) ota.set(std::clamp(hz, 20.f, 20000.f), kLadderRes * ctl.res);
                else filter.set(std::clamp(hz, 20.f, 20000.f), ctl.res);
            }
            if (ctl.envDecayMs != envDecayCached) {   // only recompute when the knob moves
                envDecayCached = ctl.envDecayMs;
                envCoeff = std::pow(coeffFor60dB(std::max(5.f, ctl.envDecayMs), fs), float(os));
            }
            fEnv *= envCoeff;
        }

        cores[0].pitchMul = cores[1].pitchMul = ctl.pitchMul;
        if constexpr (std::is_same_v<Core, SampleCore>) cores[0].beatSec = cores[1].beatSec = ctl.beatSeconds;

        // Circuit stage: asymmetric saturation (even harmonics, like a single
        // transistor stage) with unity gain for small signals, then a gentle
        // bandwidth limit. Each voice has its own asymmetry.
        const bool circ = ctl.circuit > 0.001f;
        float k = 1.f, b = 0.f, cNorm = 1.f, tb = 0.f;
        if (circ) {
            k = 1.f + 1.3f * ctl.circuit;   // runs with headroom: peaks saturate, the body doesn't
            b = ctl.satBias * ctl.circuit;
            tb = fastTanh(b);
            cNorm = 1.f / (k * (1.f - tb * tb));
            if (ctl.circuit != bwCached) {
                bwCached = ctl.circuit;
                bwA = std::exp(-kTwoPi * (22000.f - 8000.f * ctl.circuit) / float(fs));
            }
        }

        const bool tp = ctl.tape > 0.0005f;
        if (tp) tapeShape.set(ctl.tape, ctl.tapeBias);

        if constexpr (OwnDrive<Core>::value) { cores[0].drive = cores[1].drive = ctl.drive; cores[0].ota = cores[1].ota = ctl.bass; }
        if constexpr (std::is_same_v<Core, FmSynthCore>) cores[0].fmSet = cores[1].fmSet = ctl.fm;
        if constexpr (std::is_same_v<Core, PolyCore>)
            for (auto& c : cores) { c.set = ctl.poly; c.beatSec = ctl.beatSeconds; c.bend = ctl.bend; c.live = ctl.knobs; }
        if constexpr (std::is_same_v<Core, WaveCore>)
            for (auto& c : cores) { c.set = ctl.wave; c.beatSec = ctl.beatSeconds; c.bend = ctl.bend; c.live = ctl.knobs; }
        const float ladderGain = 1.f + 0.5f * kLadderRes * ctl.res;   // gives back half the bass the feedback takes

        float block[4], sideBlock[4] {};
        for (int i = 0; i < os; ++i) {
            if constexpr (std::is_same_v<Core, PolyCore>) sideBlock[i] = 0.f;
            float x;
            if constexpr (OwnDrive<Core>::value) x = cores[0].tick() + cores[1].tick();
            else x = tanhAcc((cores[0].tick() + cores[1].tick()) * g) * norm;
            if constexpr (std::is_same_v<Core, PolyCore>) sideBlock[i] = cores[0].sideOut + cores[1].sideOut;
            if (filt) {
                if (ctl.filterType == 4) x = ladder.process(x * kLadderIn) * (ladderGain / kLadderIn);
                else if (ctl.filterType == 5) x = ota.process(x * kLadderIn) * (ladderGain / kLadderIn);
                else {
                    const auto o = filter.process(x);
                    x = ctl.filterType == 1 ? o.lp : (ctl.filterType == 2 ? o.bp : o.hp);
                }
            }
            if (circ) {
                const float sat = (fastTanh(k * x + b) - tb) * cNorm;
                x += ctl.circuit * (sat - x);
                bwZ = x + bwA * (bwZ - x);
                x = bwZ;
            }
            if (tp) x = tapeShape.process(x);
            block[i] = x;
        }
        const float y = os == 4 ? dec4.process(block) : os == 2 ? dec2.process(block) : block[0];
        if constexpr (std::is_same_v<Core, PolyCore>) sideOut = os == 4 ? sdec4.process(sideBlock) : os == 2 ? sdec2.process(sideBlock) : sideBlock[0];
        float out = y - dcX + dcR * dcY;
        dcX = y; dcY = out;

        // Crusher: sample-and-hold, then bit-depth reduction.
        if (ctl.srr > 0.001f) {
            const int holdLen = 1 + int(ctl.srr * ctl.srr * 31.f);
            if (++holdCount >= holdLen) { holdCount = 0; held = out; }
            out = held;
        }
        if (ctl.bits < 15.5f) {
            const float q = std::exp2(ctl.bits - 1.f);
            out = std::round(out * q) / q;
        }

        // keep running briefly after the cores stop so the filter tail drains
        if (cores[0].active || cores[1].active) tail = 2048;   // ~40 ms for resonant filter ring
        else if (--tail <= 0) { tail = 0; dcX = dcY = 0.f; filter.reset(); ladder.reset(); ota.reset(); tapeShape.reset(); held = 0.f; }
        return out;
    }

private:
    // The Filter page's Ladder: a full-level drum (1.0) reaches the input
    // transistors at 1.2 x 2 V_T, enough to round it off; Resonance at full is
    // the edge of self-oscillation.
    static constexpr float kLadderIn = 1.2f, kLadderRes = 4.f;
    double fs = 192000.0;
    int os = 4;
    float g = 1.f, norm = 1.f, driveCached = -1.f, cutCached = -1.f, resCached = -1.f;
    Core cores[2];
    Rng rng;
    Svf filter;
    Ladder ladder;
    OtaCascade ota;
    float fEnv = 0.f, envCoeff = 0.99f, envDecayCached = -1.f;
    float bwA = 0.f, bwZ = 0.f, bwCached = -1.f;
    TapeShape tapeShape;
    Decimator<4> dec4, sdec4;
    Decimator<2> dec2, sdec2;
    float sideOut = 0.f;
    float dcX = 0.f, dcY = 0.f, dcR = 0.9993f;
    float held = 0.f; int holdCount = 0;
    int tail = 0;
    std::shared_ptr<const SampleData> smp;   // Sample machine: what the next hit plays
    std::shared_ptr<const SliceMap> sl;      // and its slices
};

} // namespace drums

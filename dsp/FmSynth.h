#pragma once
// FM Synth (v0.24): a four-operator FM voice for the utility tracks, built for
// classic digital FM sounds (electric pianos, bells, solid basses, brass and
// dub chords) without operator pages.
//
// The design follows the simplified FM synths rather than the six-operator
// originals: four sine operators, a short list of algorithms (how they are
// wired), one Ratio knob that steps through ratios known to work, one
// Brightness knob for how hard the modulators push, and one modulation
// envelope with an end level (Pluck and Sustain) instead of an envelope per
// operator. Feedback goes both ways: one way the operator leans towards a
// saw, the other towards a square (odd harmonics only).
//
// Built in, with no knobs: velocity opens the brightness as well as the level,
// higher notes decay faster and modulate less, and every attack has a short
// burst of extra modulation (the punch at the start of a classic FM note).
//
// Polyphony: one core holds up to six notes (eight slots, so a stolen note can
// fade out while the new one starts). A trig with a Chord set, or held keys,
// play several notes at once. Notes started together share their level, so a
// chord is about as loud as one note.
//
// Vintage: the grit of early-80s FM hardware, on its lines: envelopes that
// move in small steps, a 12-bit output sampled at 49.096 kHz (the aliasing of
// the original's sample rate) and a gentle output filter.
//
// Runs at the voice's oversampled rate, so bright patches stay clean.

#include "Cores.h"

#include <array>
#include <cstdint>

namespace drums {

// The FM Synth's track settings (not knobs; set by the voice every sample).
struct FmSynthSettings { int algo = 0; float attackMs = 0.f; int vintage = 0; };
enum FmAlgo { FmStack, FmPairs, FmThreeOne, FmOneThree, FmStackSub, FmAdditive, NumFmAlgos };

// The Ratio knob's ratios (modulator to carrier), in order. Most are whole
// numbers (harmonic); 1.41 and 2.76 are the classic bell and metal ratios.
constexpr int NumFmRatios = 14;
inline const std::array<float, NumFmRatios>& fmRatios() {
    static const std::array<float, NumFmRatios> r { 0.5f, 1.f, 1.41f, 2.f, 2.76f, 3.f, 3.5f, 4.f, 5.f, 6.f, 7.f, 9.f, 11.f, 14.f };
    return r;
}
// Knob (0..1) to ratio: each ratio holds for most of its stretch of the knob,
// and the gaps between glide (in pitch), so a sweep or an LFO moves smoothly
// but a knob left alone sits on a ratio.
inline float fmRatioAt(float x) {
    const auto& r = fmRatios();
    const float p = std::clamp(x, 0.f, 1.f) * float(NumFmRatios - 1);
    const int i = std::min(NumFmRatios - 2, int(p));
    const float f = p - float(i);
    constexpr float hold = 0.3f;   // each side of a ratio
    if (f <= hold) return r[size_t(i)];
    if (f >= 1.f - hold) return r[size_t(i + 1)];
    float t = (f - hold) / (1.f - 2.f * hold);
    t = t * t * (3.f - 2.f * t);
    return std::exp2((1.f - t) * std::log2(r[size_t(i)]) + t * std::log2(r[size_t(i + 1)]));
}
// on a ratio (not between two)?
inline bool fmRatioOnStep(float x) {
    const float p = std::clamp(x, 0.f, 1.f) * float(NumFmRatios - 1);
    const float f = p - std::floor(p);
    return f <= 0.3f || f >= 0.7f || p >= float(NumFmRatios - 1);
}

// An algorithm: how the four operators are wired and tuned. Operator 0 is
// always a carrier; a modulator always has a higher number than what it
// modulates, so the operators are computed from 3 down to 0.
struct FmAlgoDef {
    std::array<float, 4> ratio;    // tuning (times the Ratio knob's ratio where useM)
    std::array<bool, 4> useM;
    std::array<float, 4> mix;      // carriers: their level in the output (0: a modulator)
    float mod[4][4];               // mod[to][from]: how hard one operator modulates another
    int fbOp;                      // the operator with feedback
    std::array<float, 4> detune;   // how far Detune moves each operator (times the knob's cents)
    std::array<float, 4> modSpeed; // how much faster than Pluck each modulator fades
    bool additive = false;         // every operator a carrier: Brightness and the envelope set the upper ones' levels
};

inline const std::array<FmAlgoDef, NumFmAlgos>& fmAlgos() {
    static const std::array<FmAlgoDef, NumFmAlgos> a {{
        // Stack: 3 > 2 > 1 > 0. Basses and leads: the most harmonics from one carrier.
        { { 1.f, 1.f, 2.f, 1.f }, { false, true, true, true }, { 1.f, 0.f, 0.f, 0.f },
          { { 0.f, 1.f, 0.f, 0.f }, { 0.f, 0.f, 0.45f, 0.f }, { 0.f, 0.f, 0.f, 0.3f }, { 0.f, 0.f, 0.f, 0.f } },
          1, { -0.5f, 0.5f, 0.5f, 0.5f }, { 1.f, 1.f, 1.6f, 2.5f } },
        // Pairs: 1 > 0 and 3 > 2. Electric piano: a body set by Ratio, and a bright tine (14:1) that fades fast.
        { { 1.f, 1.f, 1.f, 14.f }, { false, true, false, false }, { 0.62f, 0.f, 0.5f, 0.f },
          { { 0.f, 1.f, 0.f, 0.f }, { 0.f, 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f, 0.35f }, { 0.f, 0.f, 0.f, 0.f } },
          1, { -0.5f, -0.5f, 0.5f, 0.5f }, { 1.f, 1.f, 1.f, 4.f } },
        // Three into one: 1, 2 and 3 > 0. Brass and stabs.
        { { 1.f, 1.f, 1.f, 3.f }, { false, true, false, true }, { 1.f, 0.f, 0.f, 0.f },
          { { 0.f, 1.f, 0.5f, 0.22f }, { 0.f, 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f, 0.f } },
          1, { -0.5f, 0.5f, 0.8f, 0.5f }, { 1.f, 1.f, 1.3f, 2.f } },
        // One into three: 3 > 0, 1 and 2. Organs and pads: carriers an octave apart around the note.
        { { 1.f, 2.f, 0.5f, 1.f }, { false, false, false, true }, { 0.6f, 0.32f, 0.42f, 0.f },
          { { 0.f, 0.f, 0.f, 1.f }, { 0.f, 0.f, 0.f, 0.7f }, { 0.f, 0.f, 0.f, 0.8f }, { 0.f, 0.f, 0.f, 0.f } },
          3, { 0.f, 1.f, -1.f, 0.f }, { 1.f, 1.f, 1.f, 1.f } },
        // Stack and sub: 2 > 1 > 0, with 3 a sine an octave down. Techno basses.
        { { 1.f, 1.f, 1.f, 0.5f }, { false, true, true, false }, { 0.85f, 0.f, 0.f, 0.5f },
          { { 0.f, 1.f, 0.f, 0.f }, { 0.f, 0.f, 0.5f, 0.f }, { 0.f, 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f, 0.f } },
          1, { -0.5f, 0.5f, 0.5f, 0.f }, { 1.f, 1.f, 1.6f, 1.f } },
        // Additive: four carriers (the note, then Ratio, twice and three times it), like drawbars.
        { { 1.f, 1.f, 2.f, 3.f }, { false, true, true, true }, { 0.7f, 0.5f, 0.35f, 0.25f },
          { { 0.f, 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f, 0.f }, { 0.f, 0.f, 0.f, 0.f } },
          0, { -0.5f, 0.5f, 0.25f, -0.25f }, { 1.f, 1.f, 1.4f, 1.8f }, true },
    }};
    return a;
}

// Sine of a 32-bit phase (a whole cycle is 2^32), from the shared 4096-point
// table: integer phase wraps by itself, as an FM chip's accumulators do.
inline float sinU32(uint32_t ph) {
    const uint32_t i = ph >> 20;
    const float fr = float(ph & 0xFFFFFu) * (1.f / 1048576.f);
    return kSineTable.t[i] + fr * (kSineTable.t[i + 1] - kSineTable.t[i]);
}

struct FmSynthCore : CoreBase {
    enum { Note, Ratio, Bright, Pluck, Sustain, Feedback, Detune, Decay, NumParams };
    static constexpr bool kInPlace = true;   // a new note joins the ones sounding
    static constexpr int kMaxNotes = 6, kSlots = 8;
    static constexpr float kIndex = 9.f / kTwoPi;   // Brightness at full: 9 radians of modulation, in cycles

    FmSynthSettings fmSet;   // the track settings, set by the voice every sample

    void setSampleRate(double r) {
        fs = r;
        spikeC = coeffForTau(0.003, r);
        gainC = coeffForTau(0.003, r);
        groupWindow = int64_t(0.006 * r);
        holdStep = 49096.0 / r;   // Vintage: the output's sample rate
        vlpA = std::exp(-kTwoPi * 11000.f / float(r));
        for (auto& n : notes) n.on = false;
    }

    // the first note after silence (the bank starts empty)
    void start(float v, const float* p, float drift, Rng& rng) {
        resetFade();
        for (auto& n : notes) n.on = false;
        heldPh = 0.0; heldOut = 0.f; vz1 = vz2 = 0.f;
        algo = std::clamp(fmSet.algo, 0, NumFmAlgos - 1);
        addNote(v, p, drift, rng);
        active = true;
    }
    // another note while some sound
    void retrigger(float v, const float* p, float drift, Rng& rng) { addNote(v, p, drift, rng); }
    // a new note that overlaps the last (the arp's Legato): the newest held note moves to it
    void legato(float v, const float* p, float drift) {
        Slot* best = nullptr;
        for (auto& n : notes) if (n.on && !n.dying && !n.released && (!best || n.order > best->order)) best = &n;
        if (!best) { addNote(v, p, drift, noise); return; }
        best->note = std::clamp(std::round(p[Note]), 0.f, 127.f);
        best->key = pendingKey; pendingKey = -1;
        tune(*best);
    }
    void release() { for (auto& n : notes) if (n.on) n.released = true; }
    void releaseKey(int key) { if (key >= 0) for (auto& n : notes) if (n.on && n.key == key) n.released = true; }
    void setKey(int key) { pendingKey = key; }

    float tick() {
        if (!active) return 0.f;
        ++clock;
        if (std::clamp(fmSet.algo, 0, NumFmAlgos - 1) != algo) {   // a new algorithm: retune what's sounding
            algo = std::clamp(fmSet.algo, 0, NumFmAlgos - 1);
            for (auto& n : notes) if (n.on) tune(n);
        }
        const auto& A = fmAlgos()[size_t(algo)];
        const bool vintage = fmSet.vintage != 0;
        const bool stepEnv = vintage && (clock & 31) == 0;
        float sum = 0.f;
        int on = 0;
        for (auto& n : notes) {
            if (!n.on) continue;
            ++on;
            // amplitude: attack, decay, release
            if (n.attacking) {
                n.aEnv = 1.25f + n.atkC * (n.aEnv - 1.25f);
                if (n.aEnv >= 1.f) { n.aEnv = 1.f; n.attacking = false; }
            } else n.aEnv *= n.released ? n.relC : n.aDec;
            const float att = n.attacking ? n.aEnv : 1.f;   // the modulation swells with a slow attack
            float lev[4];
            for (int k = 0; k < 4; ++k) {
                n.e[k] = n.e[k] > 1e-6f ? n.e[k] * n.eC[k] : 0.f;   // (no denormals)
                lev[k] = n.lev[k] * (n.sus + (1.f - n.sus) * n.e[k]);
            }
            const float punch = 1.f + 0.4f * n.spike;
            n.spike = n.spike > 1e-6f ? n.spike * spikeC : 0.f;
            float out[4] = { 0.f, 0.f, 0.f, 0.f };
            const float incMul = pitchMul * 4294967296.f;
            for (int k = 3; k >= 0; --k) {
                float in = 0.f;
                for (int s = k + 1; s < 4; ++s) if (A.mod[k][s] != 0.f) in += A.mod[k][s] * lev[s] * out[s];
                in *= punch * att;
                if (k == A.fbOp && n.fb != 0.f) {
                    const float avg = 0.5f * (n.fb1 + n.fb2);   // the average of the last two outputs keeps it stable
                    in += n.fb > 0.f ? n.fb * avg : -n.fb * (avg * avg - 0.5f);   // squared: odd harmonics only (square-like)
                }
                const float y = sinU32(n.ph[k] + uint32_t(int64_t(in * 4294967296.f)));   // the phase offset, wrapped to a cycle
                if (k == A.fbOp) { n.fb2 = n.fb1; n.fb1 = y; }
                out[k] = vintage ? std::round(y * 8192.f) * (1.f / 8192.f) : y;   // Vintage: 14-bit operators
                n.ph[k] += uint32_t(int64_t(n.inc[k] * incMul));
            }
            float y = 0.f;
            if (A.additive) {
                y = A.mix[0] * out[0];
                for (int k = 1; k < 4; ++k) y += A.mix[size_t(k)] * out[k] * n.bright * (n.sus + (1.f - n.sus) * n.e[k]) * att;
            } else for (int k = 0; k < 4; ++k) y += A.mix[size_t(k)] * out[k];
            float env = n.aEnv;
            if (vintage) {   // envelopes in 0.375 dB steps, updated every 32 samples (about 6 kHz)
                if (stepEnv || n.envHeld < 0.f) {
                    const float db = 20.f * std::log10(std::max(1e-6f, n.aEnv));
                    n.envHeld = std::pow(10.f, std::round(db / 0.375f) * 0.375f / 20.f);
                }
                env = n.envHeld;
            } else n.envHeld = -1.f;
            n.gain = n.gainTarget + gainC * (n.gain - n.gainTarget);
            float x = y * env * n.gain * n.amp;
            if (n.dying) {
                n.fade -= n.fadeStep;
                if (n.fade <= 0.f) { n.on = false; continue; }
                x *= n.fade;
            }
            if (!n.attacking && n.aEnv < 1e-4f) { n.on = false; continue; }
            sum += x;
        }
        if (vintage) {   // 12 bits at 49.096 kHz, through a gentle output filter
            heldPh += holdStep;
            if (heldPh >= 1.0) { heldPh -= 1.0; heldOut = std::round(std::clamp(sum, -1.f, 1.f) * 2048.f) * (1.f / 2048.f); }
            vz1 = heldOut + vlpA * (vz1 - heldOut);
            vz2 = vz1 + vlpA * (vz2 - vz1);
            sum = vz2 * 1.06f;
        }
        if (!applyFade(sum)) return 0.f;
        if (on == 0) { active = false; return 0.f; }
        return sum;
    }

    // for tests
    int notesSounding() const { int c = 0; for (auto& n : notes) if (n.on && !n.dying) ++c; return c; }
    int notesHeld() const { int c = 0; for (auto& n : notes) if (n.on && !n.dying && !n.released) ++c; return c; }
    float noteGain(int pitch) const { for (auto& n : notes) if (n.on && !n.dying && int(n.note) == pitch) return n.gainTarget; return 0.f; }

private:
    struct Slot {
        bool on = false, dying = false, released = false, attacking = false;
        int key = -1, group = 0;
        uint64_t order = 0;
        int64_t born = 0;
        float note = 60.f, vel = 1.f, drift = 0.f;
        uint32_t ph[4] {};
        float inc[4] {}, lev[4] {}, e[4] {}, eC[4] {};
        float sus = 0.f, bright = 0.f, fb = 0.f, fb1 = 0.f, fb2 = 0.f, spike = 0.f;
        float ratio = 1.f, detune = 0.f;
        float aEnv = 0.f, atkC = 0.f, aDec = 0.f, relC = 0.f, envHeld = -1.f;
        float amp = 1.f, gain = 1.f, gainTarget = 1.f, fade = 1.f, fadeStep = 0.f;
    };

    void tune(Slot& n) {
        const auto& A = fmAlgos()[size_t(algo)];
        const float hz = 440.f * std::exp2((n.note - 69.f) / 12.f) * std::exp2(n.drift / 1200.f);
        for (int k = 0; k < 4; ++k) {
            const float r = A.ratio[size_t(k)] * (A.useM[size_t(k)] ? n.ratio : 1.f);
            n.inc[k] = hz * r * std::exp2(A.detune[size_t(k)] * n.detune / 1200.f) / float(fs);
        }
    }

    void addNote(float v, const float* p, float drift, Rng& rng) {
        v = std::clamp(v, 0.f, 1.f);
        const float pitch = std::clamp(std::round(p[Note]), 0.f, 127.f);
        const int key = pendingKey; pendingKey = -1;
        // the same note again: start its envelopes again where they are (no click)
        Slot* n = nullptr;
        for (auto& s : notes) if (s.on && !s.dying && s.note == pitch) { n = &s; break; }
        const bool fresh = n == nullptr;
        if (fresh) {
            int sounding = 0; Slot* oldest = nullptr;
            for (auto& s : notes)
                if (s.on && !s.dying) {
                    ++sounding;
                    // steal released notes before held ones, then the oldest
                    if (!oldest || (s.released && !oldest->released) || (s.released == oldest->released && s.order < oldest->order)) oldest = &s;
                }
            if (sounding >= kMaxNotes && oldest) { oldest->dying = true; oldest->fade = 1.f; oldest->fadeStep = float(1.0 / (0.004 * fs)); }
            for (auto& s : notes) if (!s.on) { n = &s; break; }
            if (!n) {   // every slot busy (some fading out): take the quietest of those
                for (auto& s : notes) if (s.dying && (!n || s.fade < n->fade)) n = &s;
                if (!n) n = &notes[0];
            }
            *n = Slot {};
            n->on = true;
            n->note = pitch;
            n->drift = 4.f * std::clamp(drift, 0.f, 1.f) * rng.bi();   // cents: each note a little off
            for (int k = 0; k < 4; ++k) n->ph[k] = 0u;               // operators in phase: the same attack every time
            n->aEnv = 0.f;
            n->born = clock;
        }
        n->key = key;
        n->order = ++orderCount;
        n->released = false;
        n->vel = v;
        n->ratio = fmRatioAt(p[Ratio]);
        n->detune = std::max(0.f, p[Detune]);
        tune(*n);

        // higher notes: faster decays, less modulation
        const float above = n->note - 60.f;
        const float timeScale = std::clamp(std::exp2(-above / 30.f), 0.25f, 2.f);
        const float idxScale = above > 0.f ? std::exp2(-above / 36.f) : 1.f;
        const float b = std::clamp(p[Bright], 0.f, 1.f);
        n->bright = b;
        const float idx = kIndex * b * b * idxScale * (0.3f + 0.7f * v);   // velocity opens it up
        const auto& A = fmAlgos()[size_t(algo)];
        const float pluck = std::max(3.f, p[Pluck]) * timeScale;
        for (int k = 0; k < 4; ++k) {
            n->lev[k] = idx;
            n->e[k] = 1.f;
            n->eC[k] = coeffFor60dB(pluck / A.modSpeed[size_t(k)], fs);
        }
        n->sus = std::clamp(p[Sustain], 0.f, 1.f);
        const float f = std::clamp(p[Feedback], -1.f, 1.f);
        n->fb = (f < 0.f ? -1.f : 1.f) * 1.6f * std::pow(std::abs(f), 1.3f) * kInv2PiF;   // cycles
        n->spike = 1.f;
        // amplitude envelope
        const float atk = std::max(0.f, fmSet.attackMs);
        n->atkC = coeffForTau(atk < 1.f ? 0.0004 : atk * 0.001 / 1.609, fs);
        n->attacking = true;
        const float decay = std::max(20.f, p[Decay] * timeScale);
        n->aDec = coeffFor60dB(decay, fs);
        n->relC = coeffFor60dB(std::clamp(0.15f * decay, 40.f, 1200.f), fs);   // a key let go
        n->amp = 0.55f * velAmp(v);

        // notes started together are a chord: they share the level of one note
        if (clock - groupStart > groupWindow || groupCount == 0) { groupStart = clock; groupCount = 0; ++groupId; }
        if (fresh || n->group != groupId) ++groupCount;
        n->group = groupId;
        const float share = 1.f / std::sqrt(float(groupCount));
        for (auto& s : notes)
            if (s.on && s.group == groupId) {
                s.gainTarget = share;
                if (clock - s.born < groupWindow) s.gain = share;   // just started: no glide into place
            }
        if (fresh) n->gain = n->gainTarget;
    }

    static constexpr float kInv2PiF = 0.15915494309189535f;
    std::array<Slot, kSlots> notes {};
    int algo = 0, pendingKey = -1;
    uint64_t orderCount = 0;
    int64_t clock = 0, groupStart = -1000000, groupWindow = 1000;
    int groupCount = 0, groupId = 0;
    float spikeC = 0.99f, gainC = 0.9995f;
    // Vintage output
    double heldPh = 0.0, holdStep = 0.25;
    float heldOut = 0.f, vlpA = 0.f, vz1 = 0.f, vz2 = 0.f;
};

} // namespace drums

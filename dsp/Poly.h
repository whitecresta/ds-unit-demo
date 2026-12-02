#pragma once
// Poly (v0.30): a polyphonic analogue synth in the spirit of the late-70s
// Japanese flagships. Eight notes, each two complete layers (saw, square,
// pulse with its own width wobble, saw and pulse, or sine, at 16', 8' or 4')
// detuned against each other, through a 12 dB high-pass and then a 12 dB
// resonant low-pass with its own envelope. Swell leans into each note after
// it starts: the filter opens, it gets louder, and (with Swell Pitch) it rises
// a little, the way players pressed into those keyboards. Aftertouch drives
// it too, per note when the keyboard sends pressure per key. Vibrato fades
// in after a delay. Pitch bend slides, as slowly as Bend Glide says. Last,
// Ensemble: three slowly wobbling delays, the 70s string machine's shimmer.

#include "Cores.h"
#include "Svf.h"
#include <array>
#include <cmath>

namespace drums {

// The track settings (bassParams' Poly part), set by the voice every sample.
struct PolySettings {
    int wave1 = 0, wave2 = 0;      // PolyWave
    int feet1 = 1, feet2 = 1;      // 0 16', 1 8', 2 4'
    float mix = 0.5f;              // 0 layer 1 only .. 1 layer 2 only
    float detune = 9.f;            // cents, the layers apart
    float pwm = 0.4f;              // the pulse's width wobble
    float noise = 0.f;
    float hp = 60.f;               // high-pass, Hz
    float fenv = 0.2f;             // filter envelope, -1..1 (+-5 octaves)
    float fdecay = 800.f;          // ms
    float swellMs = 1200.f;        // how long Swell takes to lean in
    float swellPitch = 0.f;        // cents it rises at full swell
    float vib = 0.15f;             // vibrato depth (0..1: up to 35 cents)
    float vibDelay = 600.f;        // ms before it fades in
    float bendRange = 2.f;         // semitones
    float bendGlide = 0.f;         // ms: how slowly pitch bend follows
};
enum PolyWave { PolySaw, PolySquare, PolyPulse, PolySawPulse, PolySine, NumPolyWaves };

struct PolyCore : CoreBase {
    enum { Note, Bright, Res, Attack, Hold, Release, Swell, Ensemble, NumParams };
    static constexpr bool kInPlace = true;   // a new note joins the ones sounding
    static constexpr int kMaxNotes = 8, kSlots = 10;

    PolySettings set;            // track settings, from the voice every sample
    float beatSec = 0.5f;        // a beat, for Hold (in steps)
    float bend = 0.f;            // pitch bend, -1..1 (the wheel), from the voice every sample
    float sideOut = 0.f;         // Ensemble's stereo difference (left minus right, halved), with each tick
    // the knobs as they are now (0..1), from the voice every sample: turning Brightness,
    // Resonance or Swell moves notes already sounding, from where their trig put them,
    // and Ensemble follows straight away (v0.31). Null: each note keeps its trig's.
    const float* live = nullptr;

    void setSampleRate(double r) {
        fs = r;
        gainC = coeffForTau(0.003, r);
        groupWindow = int64_t(0.006 * r);
        dlen = 1; while (dlen < int(0.03 * r)) dlen <<= 1;
        delay.assign(size_t(dlen), 0.f);
        for (auto& n : notes) n.on = false;
    }

    void start(float v, const float* p, float drift, Rng& rng) {
        resetFade();
        for (auto& n : notes) n.on = false;
        std::fill(delay.begin(), delay.end(), 0.f);
        dpos = 0; bendNow = bend * set.bendRange; chanPressure = 0.f;
        addNote(v, p, drift, rng);
        ensemble = ensembleTarget;
        active = true;
    }
    void retrigger(float v, const float* p, float drift, Rng& rng) { addNote(v, p, drift, rng); }
    // the arp's Legato: the newest held note moves to the new pitch
    void legato(float v, const float* p, float drift) {
        Slot* best = nullptr;
        for (auto& n : notes) if (n.on && !n.dying && !n.released && (!best || n.order > best->order)) best = &n;
        if (!best) { addNote(v, p, drift, noise); return; }
        best->note = std::clamp(std::round(p[Note]), 0.f, 127.f);
        best->key = pendingKey; pendingKey = -1;
    }
    void release() { for (auto& n : notes) if (n.on) n.released = true; }
    void releaseKey(int key) { if (key >= 0) for (auto& n : notes) if (n.on && n.key == key) n.released = true; }
    void setKey(int key) { pendingKey = key; }
    // a tied trig with the same notes: they're held on for another Hold
    // (holdSteps: the tied trig's own Hold when it has one locked, v0.39; below zero: the note's own again)
    void renewHold(float holdSteps = -1.f) {
        for (auto& n : notes) {
            // a Hold that ran out on this very step (16 steps, tied on at the 16th) carries on too
            if (n.on && !n.dying && n.released && n.key < 0 && n.gateEnd >= 0 && clock - n.gateEnd < int64_t(0.03 * fs)) { n.released = false; }
            if (!(n.on && !n.dying && !n.released && n.key < 0)) continue;
            n.gateEnd = -1;
            if (holdSteps >= 0.f) n.holdLen = int64_t(std::max(0.05f, holdSteps) * beatSec * 0.25f * float(fs));
            n.gate = n.holdLen;
        }
    }
    // aftertouch: one key's (poly pressure), or every key's (key -1: channel pressure)
    void pressure(int key, float v) {
        v = std::clamp(v, 0.f, 1.f);
        if (key < 0) { chanPressure = v; return; }
        for (auto& n : notes) if (n.on && n.key == key) n.pressure = v;
    }

    float tick() {
        if (!active) { sideOut = 0.f; return 0.f; }
        ++clock;
        // pitch bend, at Bend Glide's pace (a ribbon's slow slide)
        const float bendTarget = std::clamp(bend, -1.f, 1.f) * set.bendRange;
        if (set.bendGlide < 1.f) bendNow = bendTarget;
        else {
            if (set.bendGlide != glideCached) { glideCached = set.bendGlide; glideC = coeffForTau(set.bendGlide * 0.001 / 2.3, fs); }
            bendNow = bendTarget + glideC * (bendNow - bendTarget);
        }
        // the shared modulators: vibrato (5.6 Hz), and each layer's pulse-width wobble (0.8 and 1.1 Hz)
        vibPh += 5.6 / fs; if (vibPh >= 1.0) vibPh -= 1.0;
        pwPh1 += 0.8 / fs; if (pwPh1 >= 1.0) pwPh1 -= 1.0;
        pwPh2 += 1.13 / fs; if (pwPh2 >= 1.0) pwPh2 -= 1.0;
        const float vibSin = sin01(vibPh);   // (the table sine: std::sin per sample was the biggest cost, v0.33)
        const float pw1 = 0.5f - 0.42f * set.pwm * (0.5f + 0.5f * sin01(pwPh1));
        const float pw2 = 0.5f - 0.42f * set.pwm * (0.5f + 0.5f * sin01(pwPh2));
        const bool control = (clock & 15) == 0;   // filters and pitches every 16 samples

        float sum = 0.f;
        int on = 0;
        for (auto& n : notes) {
            if (!n.on) continue;
            ++on;
            // a trig's note is held for Hold; a key's until it's let go
            if (!n.released && n.key < 0 && n.gate >= 0 && --n.gate <= 0) { n.released = true; n.gateEnd = clock; }
            // amplitude: attack to full, held, then released
            if (n.released) n.aEnv *= n.relC;
            else if (n.aEnv < 1.f) { n.aEnv = 1.02f + n.atkC * (n.aEnv - 1.02f); if (n.aEnv > 1.f) n.aEnv = 1.f; }
            // the filter's envelope rises with the attack, then falls away over Filter Decay
            if (n.fRising) { n.fEnv = 1.02f + n.atkC * (n.fEnv - 1.02f); if (n.fEnv >= 1.f) { n.fEnv = 1.f; n.fRising = false; } }
            else n.fEnv *= n.fDecC;
            // Swell leans in, and aftertouch pushes it further
            n.swell = n.swellAmt + n.swellC * (n.swell - n.swellAmt);
            const float lean = std::max(n.swell, std::max(n.pressure, chanPressure));
            n.leanS = lean + n.leanC * (n.leanS - lean);   // smoothed (no zipper from MIDI pressure)
            ++n.age;

            if (control) {
                const float vibAmt = set.vib * 35.f * std::clamp(float(n.age - n.vibStart) / float(0.4 * fs), 0.f, 1.f);
                const float cents = n.drift + vibAmt * vibSin + set.swellPitch * n.leanS + bendNow * 100.f;
                const float hz = 440.f * std::exp2((n.note - 69.f) / 12.f + cents / 1200.f) * pitchMul;
                const float halfDet = 0.5f * set.detune;
                n.inc1 = double(hz * feetMul(set.feet1) * std::exp2(-halfDet / 1200.f)) / fs;
                n.inc2 = double(hz * feetMul(set.feet2) * std::exp2(halfDet / 1200.f)) / fs;
                if (live) {   // the knobs moved since the trig: by as much
                    const float b = std::clamp(n.brightP + live[Bright] - n.brightRef, 0.f, 1.f);
                    n.cutBase = 50.f * std::exp2(8.6f * b);
                    n.res = 0.93f * std::clamp(n.resP + live[Res] - n.resRef, 0.f, 1.f);
                    n.swellAmt = std::clamp(n.swellP + live[Swell] - n.swellRef, 0.f, 1.f);
                }
                // the low-pass: Brightness, following the keyboard by half, the envelope, velocity, and the lean
                const float oct = n.brightOct + set.fenv * 5.f * n.fEnv + 3.f * n.leanS;
                const float cut = std::clamp(n.cutBase * std::exp2(oct), 30.f, 0.45f * float(fs));
                n.lp.set(std::min(cut, 20000.f), n.res);
                n.hp.set(std::clamp(set.hp, 20.f, 4000.f), 0.35f * n.res);
            }

            // the two layers
            // (a layer mixed out entirely isn't worked out at all)
            float x = set.mix >= 1.f ? layer(set.wave2, n.ph2, n.inc2, pw2) * set.mix
                    : set.mix <= 0.f ? (1.f - set.mix) * layer(set.wave1, n.ph1, n.inc1, pw1)
                    : (1.f - set.mix) * layer(set.wave1, n.ph1, n.inc1, pw1) + set.mix * layer(set.wave2, n.ph2, n.inc2, pw2);
            n.ph1 += n.inc1; if (n.ph1 >= 1.0) n.ph1 -= 1.0;
            n.ph2 += n.inc2; if (n.ph2 >= 1.0) n.ph2 -= 1.0;
            if (set.noise > 0.f) x += set.noise * 0.6f * noise.bi();
            x = fastTanh(1.3f * x) * 0.85f;   // the mixer runs a little hot
            x = n.hp.process(x).hp;
            x = n.lp.process(x).lp;

            n.gain = n.gainTarget + gainC * (n.gain - n.gainTarget);
            float y = x * n.aEnv * n.gain * n.amp * (1.f + 0.6f * n.leanS);
            if (n.dying) {
                n.fade -= n.fadeStep;
                if (n.fade <= 0.f) { n.on = false; continue; }
                y *= n.fade;
            }
            if (n.released && n.aEnv < 1e-4f) { n.on = false; continue; }
            sum += y;
        }

        // Ensemble: three delays, 120 degrees apart, each moved by a slow and a fast wobble
        if (live) ensembleTarget = std::clamp(ensP + live[Ensemble] - ensRef, 0.f, 1.f);
        ensemble = ensembleTarget + gainC * (ensemble - ensembleTarget);   // no jump when it's turned
        if (ensemble > 0.001f || ensembleTarget > 0.001f) {
            ensSlow += 0.63 / fs; if (ensSlow >= 1.0) ensSlow -= 1.0;
            ensFast += 5.9 / fs; if (ensFast >= 1.0) ensFast -= 1.0;
            delay[size_t(dpos)] = sum;
            float wet = 0.f, tap[3];
            for (int k = 0; k < 3; ++k) {
                const double off = double(k) / 3.0;
                const float ms = 7.f + 2.6f * sin01(ensSlow + off) + 0.35f * sin01(ensFast + off);
                const float d = ms * 0.001f * float(fs);
                float rp = float(dpos) - d; while (rp < 0.f) rp += float(dlen);
                const int i0 = int(rp); const float fr = rp - float(i0);
                const float a = delay[size_t(i0 & (dlen - 1))], b = delay[size_t((i0 + 1) & (dlen - 1))];
                tap[k] = a + fr * (b - a);
                wet += tap[k];
            }
            dpos = (dpos + 1) & (dlen - 1);
            sum = (1.f - 0.5f * ensemble) * sum + ensemble * 0.55f * wet;
            // left hears the first delay most, right the third: the same three, spread
            sideOut = ensemble * 0.3f * (tap[0] - tap[2]);
        } else sideOut = 0.f;

        if (fadeStep > 0.f) sideOut *= fade;
        if (!applyFade(sum)) { sideOut = 0.f; return 0.f; }
        if (on == 0) {   // the last note gone: let the ensemble's delays empty first
            if (ensemble > 0.001f && ++tailCount < int(0.03 * fs)) return sum;
            active = false; sideOut = 0.f; return 0.f;
        }
        tailCount = 0;
        return sum;
    }

    // for tests
    int notesSounding() const { int c = 0; for (auto& n : notes) if (n.on && !n.dying) ++c; return c; }
    int notesHeld() const { int c = 0; for (auto& n : notes) if (n.on && !n.dying && !n.released) ++c; return c; }
    float lean(int pitch) const { for (auto& n : notes) if (n.on && !n.dying && int(n.note) == pitch) return n.leanS; return -1.f; }

private:
    struct Slot {
        bool on = false, dying = false, released = false, fRising = true;
        int key = -1, group = 0;
        uint64_t order = 0;
        int64_t born = 0, age = 0, vibStart = 0, gate = -1, holdLen = 0, gateEnd = -1;
        float note = 60.f, vel = 1.f, drift = 0.f;
        double ph1 = 0.0, ph2 = 0.0, inc1 = 0.0, inc2 = 0.0;
        float aEnv = 0.f, atkC = 0.f, relC = 0.f, fEnv = 0.f, fDecC = 0.f;
        float swell = 0.f, swellAmt = 0.f, swellC = 0.f, pressure = 0.f, leanS = 0.f, leanC = 0.f;
        float cutBase = 1000.f, brightOct = 0.f, res = 0.f;
        float brightP = 0.5f, resP = 0.f, swellP = 0.f, brightRef = 0.5f, resRef = 0.f, swellRef = 0.f;   // the trig's, and the knobs' then
        float amp = 1.f, gain = 1.f, gainTarget = 1.f, fade = 1.f, fadeStep = 0.f;
        Svf hp, lp;
    };

    static float feetMul(int f) { return f <= 0 ? 0.5f : f >= 2 ? 2.f : 1.f; }

    static float layer(int wave, double ph, double d, float pw) {
        switch (wave) {
            case PolySquare: return (ph < 0.5 ? 1.f : -1.f) + BlepSquare::blep(ph, d) - BlepSquare::blep(ph + (ph < 0.5 ? 0.5 : -0.5), d);
            case PolyPulse: {
                double t = ph - double(pw); if (t < 0.0) t += 1.0;
                return (ph < double(pw) ? 1.f : -1.f) + BlepSquare::blep(ph, d) - BlepSquare::blep(t, d) - (2.f * pw - 1.f);
            }
            case PolySawPulse: {
                double t = ph - double(pw); if (t < 0.0) t += 1.0;
                const float saw = float(2.0 * ph - 1.0) - BlepSquare::blep(ph, d);
                const float pulse = (ph < double(pw) ? 1.f : -1.f) + BlepSquare::blep(ph, d) - BlepSquare::blep(t, d) - (2.f * pw - 1.f);
                return 0.6f * (saw + pulse);
            }
            case PolySine: return 1.2f * sin01(ph);
            default: return float(2.0 * ph - 1.0) - BlepSquare::blep(ph, d);   // saw
        }
    }

    void addNote(float v, const float* p, float drift, Rng& rng) {
        v = std::clamp(v, 0.f, 1.f);
        const float pitch = std::clamp(std::round(p[Note]), 0.f, 127.f);
        const int key = pendingKey; pendingKey = -1;
        ensembleTarget = ensP = std::clamp(p[Ensemble], 0.f, 1.f);
        ensRef = live ? live[Ensemble] : ensP;
        // the same note again: start it again from where it is (no click)
        Slot* n = nullptr;
        for (auto& s : notes) if (s.on && !s.dying && s.note == pitch) { n = &s; break; }
        const bool fresh = n == nullptr;
        if (fresh) {
            int sounding = 0; Slot* oldest = nullptr;
            for (auto& s : notes)
                if (s.on && !s.dying) {
                    ++sounding;
                    if (!oldest || (s.released && !oldest->released) || (s.released == oldest->released && s.order < oldest->order)) oldest = &s;
                }
            if (sounding >= kMaxNotes && oldest) { oldest->dying = true; oldest->fade = 1.f; oldest->fadeStep = float(1.0 / (0.006 * fs)); }
            for (auto& s : notes) if (!s.on) { n = &s; break; }
            if (!n) {
                for (auto& s : notes) if (s.dying && (!n || s.fade < n->fade)) n = &s;
                if (!n) n = &notes[0];
            }
            *n = Slot {};
            n->on = true;
            n->note = pitch;
            n->drift = 3.f * std::clamp(drift, 0.f, 1.f) * rng.bi() + 2.f * rng.bi();   // each note a little off, as on old boards
            n->ph1 = rng.uni(); n->ph2 = rng.uni();   // free-running oscillators: every note starts somewhere else
            n->hp.setSampleRate(fs); n->lp.setSampleRate(fs);
            n->born = clock;
            n->aEnv = 0.f;
        }
        n->key = key;
        n->order = ++orderCount;
        n->released = false;
        n->vel = v;
        n->age = 0;
        n->vibStart = int64_t(std::max(0.f, set.vibDelay) * 0.001f * float(fs));
        // the low-pass: Brightness from 50 Hz to 20 kHz, following the keyboard by half, opened by velocity
        const float b = std::clamp(p[Bright], 0.f, 1.f);
        n->cutBase = 50.f * std::exp2(8.6f * b);
        n->brightOct = 0.5f * (pitch - 60.f) / 12.f + 1.2f * (v - 0.75f);
        n->res = 0.93f * std::clamp(p[Res], 0.f, 1.f);
        const float atk = std::max(0.f, p[Attack]);
        n->atkC = coeffForTau(atk < 1.f ? 0.0006 : atk * 0.001 / 2.0, fs);
        n->relC = coeffFor60dB(std::max(10.f, p[Release]), fs);
        n->fRising = true; n->fEnv = fresh ? 0.f : n->fEnv;
        n->fDecC = coeffFor60dB(std::max(20.f, set.fdecay), fs);
        n->swellAmt = std::clamp(p[Swell], 0.f, 1.f);
        n->brightP = b; n->resP = std::clamp(p[Res], 0.f, 1.f); n->swellP = n->swellAmt;
        n->brightRef = live ? live[Bright] : b; n->resRef = live ? live[Res] : n->resP; n->swellRef = live ? live[Swell] : n->swellP;
        n->swell = fresh ? 0.f : n->swell;
        n->swellC = coeffForTau(std::max(20.f, set.swellMs) * 0.001 / 3.0, fs);   // most of the way in Swell Time
        n->leanC = coeffForTau(0.02, fs);
        n->holdLen = int64_t(std::max(0.05f, p[Hold]) * beatSec * 0.25f * float(fs));   // Hold is in steps (a quarter of a beat)
        n->gate = key < 0 ? n->holdLen : -1;
        n->amp = 0.32f * (0.45f + 0.55f * velAmp(v));

        // notes started together are a chord: they share the level of one note (louder than one, quieter than all)
        if (clock - groupStart > groupWindow || groupCount == 0) { groupStart = clock; groupCount = 0; ++groupId; }
        if (fresh || n->group != groupId) ++groupCount;
        n->group = groupId;
        const float share = 1.f / std::pow(float(groupCount), 0.4f);
        for (auto& s : notes)
            if (s.on && s.group == groupId) {
                s.gainTarget = share;
                if (clock - s.born < groupWindow) s.gain = share;
            }
        if (fresh) n->gain = n->gainTarget;
    }

    std::array<Slot, kSlots> notes {};
    int pendingKey = -1;
    uint64_t orderCount = 0;
    int64_t clock = 0, groupStart = -1000000, groupWindow = 1000;
    int groupCount = 0, groupId = 0, tailCount = 0;
    float gainC = 0.9995f, chanPressure = 0.f, ensemble = 0.f, ensembleTarget = 0.f, ensP = 0.f, ensRef = 0.f;
    float bendNow = 0.f, glideC = 0.f, glideCached = -1.f;
    double vibPh = 0.0, pwPh1 = 0.0, pwPh2 = 0.31, ensSlow = 0.0, ensFast = 0.0;
    std::vector<float> delay;
    int dlen = 1, dpos = 0;
};

} // namespace drums

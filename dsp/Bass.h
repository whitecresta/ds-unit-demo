#pragma once
// Bass: a monophonic voice on the lines of the Minimoog Model D.
//
// Two free-running oscillators (the second for Detune), a mixer whose level
// (the track's Drive knob) pushes the ladder filter's input transistors as the
// Model D's mixer does, the transistor ladder itself (Ladder.h), and filter
// and loudness contours shaped like the Model D's RC contour generators: they
// charge towards a level above the peak and stop there, and a new note starts
// them from wherever they are, so legato lines never click.
//
// Wave sweeps the Model D's six shapes in panel order: triangle, shark tooth
// (its triangle/saw hybrid), saw, square, wide pulse and narrow pulse. Between
// the first four it crossfades; across the pulses it narrows the width
// (50%, then 35%, then 15%).
//
// Glide is the Model D's: an RC lag on the pitch voltage, so a slide takes the
// same time whatever the interval, and the filter (which follows the keyboard)
// slides with it. Like the rest of the knobs it is read when a note starts, so
// a lock on one step slides into that step only.
//
// The OTA model (v0.21, on the lines of the SH-101) is the same voice with the
// Roland parts: one oscillator whose saw and pulse are mixed by Wave, a sub
// oscillator made the 101's way (flip-flops toggled by the oscillator, so it is
// locked to it: one octave down, two down, or two down as a 25% pulse), the OTA
// cascade filter (Ladder.h), and the 101's single envelope driving both the
// filter and the amp. The pulse width is set by hand, or moved by the track's
// LFO or the envelope, as the 101's PWM switch does. The knobs that make a line
// (Note, Wave, Cutoff, Resonance, Contour, Decay, Glide) are where the Ladder
// model has them, so a line and its locks play on either; knob 3 is Detune on
// one and Sub on the other.

#include "Cores.h"
#include "Ladder.h"

namespace drums {

// The OTA model's settings that aren't knobs (track settings, set by the voice every sample).
struct BassOtaSettings { int subType = 0; float width = 0.f; int pwm = 0; float lfo = 0.f; };
enum BassSubType { SubOneOctave, SubTwoOctaves, SubTwoPulse };
enum BassPwmSource { PwmManual, PwmLfo, PwmEnv };

template <bool Ota>
struct BassVoiceCore : CoreBase {
    enum { Note, Wave, Detune, Cutoff, Resonance, Contour, Decay, Glide, NumParams };
    static constexpr int Sub = Detune;        // the OTA model's knob 3
    static constexpr bool kInPlace = true;    // mono: a new note goes into the one that is sounding
    static constexpr bool kOwnDrive = true;   // the track's Drive is this voice's mixer level (see Voice)
    static constexpr float kKeyTrack = 0.5f;  // the filter follows the keyboard by half (the Model D offers 1/3 and 2/3)
    static constexpr float kResMax = 4.3f;    // Resonance at full: past the edge of self-oscillation (4)
    static constexpr float kContourOct = 6.f; // Contour at full sweeps this many octaves

    float drive = 0.f;   // 0..1, set by the voice every sample
    BassOtaSettings ota; // the OTA model's settings, set by the voice every sample

    void setSampleRate(double r) {
        fs = r;
        ladder.setSampleRate(r);
        otaFilter.setSampleRate(r);
        atkC = coeffForTau(0.0006, r);       // ~1 ms to the peak, the Model D's shortest attack
        relC = coeffFor60dB(40.0, r);        // a released key: gone in 40 ms
        velC = coeffForTau(0.0015, r);
        const double tau = 0.7;              // the oscillators' wander: a random walk with a 0.7 s memory
        wanderA = float(std::exp(-double(kWanderEvery) / (tau * r)));
        wanderB = std::sqrt(1.f - wanderA * wanderA);
    }

    void start(float v, const float* p, float drift, Rng& rng) {
        resetFade();
        ladder.reset();
        otaFilter.reset();
        q1 = q2 = false; subPrev = subValue();
        ph1 = rng.uni(); ph2 = rng.uni();     // free-running: a note starts wherever the oscillators are
        w1 = rng.bi(); w2 = rng.bi();
        latch(v, p, drift);
        semi = target;
        velGain = velTarget;
        aEnv = fEnv = 0.f;
        aAttack = fAttack = true; released = false;
        active = true;
    }
    // a new note while one sounds: the contours start again from where they are
    void retrigger(float v, const float* p, float drift, Rng&) {
        latch(v, p, drift);
        if (glideC == 0.f) semi = target;
        aAttack = fAttack = true; released = false;
    }
    // a new key while another is held (MIDI): the pitch moves, the contours carry on
    void legato(float v, const float* p, float drift) {
        const float keep = velTarget;
        latch(v, p, drift);
        velTarget = keep;
        if (glideC == 0.f) semi = target;
        released = false;
    }
    void release() { released = true; aAttack = fAttack = false; }

    float tick() {
        if (!active) return 0.f;

        // pitch: glide towards the note, plus each oscillator's own wander
        semi = glideC > 0.f ? target + glideC * (semi - target) : target;
        if (--wanderCount <= 0) {
            wanderCount = kWanderEvery;
            w1 = wanderA * w1 + wanderB * noise.bi();
            w2 = wanderA * w2 + wanderB * noise.bi();
        }
        const float base = 440.f * fastExp2((semi - 69.f) * (1.f / 12.f)) * pitchMul / float(fs);
        float x;
        if constexpr (Ota) {
            const float dt1 = base * fastExp2(wander * w1 * (1.f / 1200.f));
            x = otaOsc(dt1);
        } else {
            const float dt1 = base * fastExp2((-0.5f * detune + wander * w1) * (1.f / 1200.f));
            x = osc(ph1, dt1);
            ph1 += dt1; if (ph1 >= 1.0) ph1 -= 1.0;
            if (osc2 > 0.f) {
                const float dt2 = base * fastExp2((0.5f * detune + wander * w2) * (1.f / 1200.f));
                x = (x + osc2 * osc(ph2, dt2)) * mixNorm;
                ph2 += dt2; if (ph2 >= 1.0) ph2 -= 1.0;
            }
        }

        // contours (the OTA model has one envelope, for filter and amp: see below)
        if (Ota && released) { fEnv *= relC; }
        else if (released) { aEnv *= relC; fEnv *= fDec; }
        else {
            if (aAttack) { aEnv = 1.25f + atkC * (aEnv - 1.25f); if (aEnv >= 1.f) { aEnv = 1.f; aAttack = false; } }
            else aEnv *= aDec;
            if (fAttack) { fEnv = 1.25f + atkC * (fEnv - 1.25f); if (fEnv >= 1.f) { fEnv = 1.f; fAttack = false; } }
            else fEnv *= fDec;
        }
        velGain = velTarget + velC * (velGain - velTarget);

        // the mixer into the ladder: Drive is the mixer level
        const float in = fastExp2(3.6f * std::clamp(drive, 0.f, 1.f));   // 1 .. 12 (in units of 2 V_T): already warm at 0
        const float hz = cutoff * fastExp2(kKeyTrack * (semi - 36.f) * (1.f / 12.f) + octs * fEnv);
        float y;
        if constexpr (Ota) { otaFilter.set(hz, k); y = otaFilter.process(x * in); }
        else { ladder.set(hz, k); y = ladder.process(x * in); }
        // level: undo the mixer gain (the filter's own saturation stays), and give
        // back half of the bass the feedback takes away (the 101 does it at the output too)
        // (the OTA stages follow their input at any level, only slower, so their level is undone in full)
        y *= Ota ? makeup / in : makeup / std::sqrt(in);

        const float env = Ota ? fEnv : aEnv;
        const bool attacking = Ota ? fAttack : aAttack;
        float out = y * env * velGain * amp;
        if (!attacking && env < 1e-4f) { active = false; return 0.f; }
        if (!applyFade(out)) return 0.f;
        return out;
    }

    // for tests: where the pitch is now (semitones) and the contours
    float pitchNow() const { return semi; }
    float ampEnv() const { return Ota ? fEnv : aEnv; }
    float pulseWidth() const { return lastWidth; }

private:
    static constexpr int kWanderEvery = 256;

    void latch(float v, const float* p, float drift) {
        target = std::round(p[Note]);
        wave = std::clamp(p[Wave], 0.f, 1.f);
        detune = Ota ? 0.f : std::max(0.f, p[Detune]);
        subLevel = Ota ? std::clamp(p[Sub], 0.f, 1.f) : 0.f;
        osc2 = Ota ? 0.f : std::clamp(detune / 3.f, 0.f, 1.f);   // the second oscillator fades in over the first 3 cents
        mixNorm = 1.f / (1.f + 0.4f * osc2);
        cutoff = std::clamp(p[Cutoff], 10.f, 20000.f);
        k = kResMax * std::clamp(p[Resonance], 0.f, 1.f);
        makeup = 1.f + 0.5f * k;
        v = std::clamp(v, 0.f, 1.f);
        octs = kContourOct * std::clamp(p[Contour], 0.f, 1.f) * (0.6f + 0.4f * v);   // harder notes open further
        const float decay = std::max(10.f, p[Decay]);
        fDec = coeffFor60dB(decay, fs);
        aDec = coeffFor60dB(2.5f * decay + 80.f, fs);         // the loudness contour outlasts the filter's
        glideC = p[Glide] > 0.5f ? coeffForTau(p[Glide] * 0.001 / 3.0, fs) : 0.f;   // ~95% of the way in the Glide time
        velTarget = velAmp(v);
        wander = 3.f * std::clamp(drift, 0.f, 1.f);           // cents (one standard deviation)
        amp = Ota ? 1.1f : 0.7f;   // the two models about level at their defaults
    }

    // ---- the OTA model's oscillator: saw and pulse from one ramp, plus the flip-flop sub
    float subValue() const {
        switch (ota.subType) {
            case SubTwoOctaves: return q2 ? 1.f : -1.f;
            case SubTwoPulse:   return (q1 || q2) ? 0.5f : -1.5f;   // high 3/4 of the time (two flip-flops through diodes), DC removed
            default:            return q1 ? 1.f : -1.f;
        }
    }
    float otaOsc(float dt) {
        // the pulse width: by hand, or moved by the LFO or the envelope (the 101's PWM switch)
        float depth = std::clamp(ota.width, 0.f, 1.f);
        if (ota.pwm == PwmLfo) depth *= 0.5f + 0.5f * std::clamp(ota.lfo, -1.f, 1.f);
        else if (ota.pwm == PwmEnv) depth *= std::clamp(fEnv, 0.f, 1.f);
        const float w = 0.5f - 0.45f * depth;   // 50% down to 5%
        lastWidth = w;
        const double ph = ph1, d = dt;
        const float saw = float(2.0 * ph - 1.0) - BlepSquare::blep(ph, d);
        double t = ph + 1.0 - double(w); if (t >= 1.0) t -= 1.0;
        const float pulse = (ph < double(w) ? 1.f : -1.f) + BlepSquare::blep(ph, d) - BlepSquare::blep(t, d) - (2.f * w - 1.f);
        // Wave: saw, then saw and pulse together, then pulse
        const float sawG = std::min(1.f, 2.f * (1.f - wave)), pulseG = std::min(1.f, 2.f * wave);
        // the sub: its steps fall on the oscillator's reset, so they get the same band-limiting
        float sub = subValue();
        if (ph > 1.0 - d) {   // about to reset: the step coming
            bool n1 = !q1, n2 = q2; if (q1 && !n1) n2 = !q2;
            const bool s1 = q1, s2 = q2; q1 = n1; q2 = n2;
            const float next = subValue(); q1 = s1; q2 = s2;
            sub += 0.5f * (next - sub) * BlepSquare::blep(ph, d);
        } else if (ph < d) {  // just reset: the step taken
            sub += 0.5f * (sub - subPrev) * BlepSquare::blep(ph, d);
        }
        ph1 += dt;
        if (ph1 >= 1.0) {
            ph1 -= 1.0;
            subPrev = subValue();
            const bool was = q1; q1 = !q1;
            if (was && !q1) q2 = !q2;   // the second flip-flop toggles on the first one's falling edge
        }
        return 0.5f * (sawG * saw + pulseG * pulse) + 0.6f * subLevel * sub;
    }

    // one oscillator sample at phase ph (cycles) and increment dt
    float osc(double ph, float dt) const {
        const float pos = wave * 5.f;
        const double d = dt;
        auto saw = [&] { return float(2.0 * ph - 1.0) - BlepSquare::blep(ph, d); };
        auto tri = [&] { return 1.f - 4.f * std::abs(float(ph) - 0.5f); };
        auto shark = [&] { return 1.2f * 0.5f * (tri() + saw()); };
        auto pulse = [&](float w) {
            double t = ph + 1.0 - double(w); if (t >= 1.0) t -= 1.0;
            const float v = (ph < double(w) ? 1.f : -1.f) + BlepSquare::blep(ph, d) - BlepSquare::blep(t, d);
            return v - (2.f * w - 1.f);   // AC-coupled: a narrow pulse sits off-centre, as it reaches the filter
        };
        if (pos < 1.f) return tri() + pos * (shark() - tri());
        if (pos < 2.f) { const float f = pos - 1.f; return shark() + f * (saw() - shark()); }
        if (pos < 3.f) { const float f = pos - 2.f; return saw() + f * (pulse(0.5f) - saw()); }
        const float w = pos < 4.f ? 0.5f - 0.15f * (pos - 3.f) : 0.35f - 0.2f * (pos - 4.f);
        return pulse(w);
    }

    Ladder ladder;
    OtaCascade otaFilter;
    bool q1 = false, q2 = false; float subPrev = -1.f, subLevel = 0.f, lastWidth = 0.5f;
    double ph1 = 0.0, ph2 = 0.37;
    float semi = 36.f, target = 36.f, glideC = 0.f;
    float wave = 0.4f, detune = 0.f, osc2 = 0.f, mixNorm = 1.f;
    float cutoff = 400.f, k = 0.f, makeup = 1.f, octs = 0.f;
    float aEnv = 0.f, fEnv = 0.f, aDec = 0.999f, fDec = 0.999f, atkC = 0.99f, relC = 0.99f;
    bool aAttack = false, fAttack = false, released = false;
    float velGain = 1.f, velTarget = 1.f, velC = 0.99f;
    float w1 = 0.f, w2 = 0.f, wanderA = 0.99f, wanderB = 0.1f, wander = 0.f;
    int wanderCount = 0;
};

using BassCore = BassVoiceCore<false>;   // the Ladder model
using BassOtaCore = BassVoiceCore<true>; // the OTA model

} // namespace drums

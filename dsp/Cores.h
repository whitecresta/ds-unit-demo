#pragma once
// Sound generators ("cores") for each kind of drum.
//
// Every core runs at the oversampled rate and exposes:
//   start(velocity, params, drift, rng)  latch the knobs and begin a hit
//   tick()                               one sample
//   beginFade(seconds)                   fade out (retrigger or choke)
//   active                               false once silent
//
// Knob values are read when a hit starts (like an analog drum's trigger),
// so turning a knob affects the next hit. Drive, level and pan live in the
// Voice wrapper and respond continuously.

#include "Common.h"
#include "Svf.h"

#include <array>

namespace drums {

struct CoreBase {
    bool active = false;
    double fs = 192000.0;
    float fade = 1.f, fadeStep = 0.f;
    float amp = 1.f;
    float pitchMul = 1.f;   // set by the voice each sample: drift, tolerance, supply sag
    Rng noise { 0x1234567u };
    // Cores modelled on resonant circuits take a new hit into what is already
    // ringing (retrigger) instead of fading the last one out.
    static constexpr bool kInPlace = false;

    void beginFade(double seconds) {
        if (active) fadeStep = static_cast<float>(1.0 / (seconds * fs));
    }
    void resetFade() { fade = 1.f; fadeStep = 0.f; }

    // Applies the retrigger/choke fade; returns false when the fade has finished.
    bool applyFade(float& x) {
        if (fadeStep > 0.f) {
            fade -= fadeStep;
            if (fade <= 0.f) { active = false; x = 0.f; return false; }
            x *= fade;
        }
        return true;
    }
    static float velAmp(float v) { return std::pow(std::clamp(v, 0.f, 1.f), 1.3f); }
};

// The 808's "swing" VCA (Werner, Abel & Smith, ICMC-SMC 2014): a transistor
// stage whose supply is the envelope. It clips on purpose, adding dense,
// inharmonic partials, leans to one side, and a diode shuts it off when the
// envelope gets low. Grit 0 is a clean multiply (the sound before v0.19).
struct SwingVca {
    float grit = 0.f, ceil = 1.f, gain = 1.f, bias = 0.f, tb = 0.f, gate = 0.f, att = 0.f, attC = 0.f;
    void set(float g, double fs) {
        grit = g; ceil = 1.f / (1.f + 6.f * g); gain = 1.f + 2.f * g; bias = 0.3f * g; tb = tanhAcc(bias);
        gate = 0.004f * g; att = 0.f; attC = coeffForTau(0.0001, fs);   // the circuit's ~0.1 ms attack
    }
    bool on() const { return grit > 0.001f; }
    float process(float x, float env) {
        att = 1.f + attC * (att - 1.f);
        const float e = env * att;
        float y = (tanhAcc(gain * x / ceil + bias) - tb) * ceil / (1.f - tb * tb);
        if (e < 2.f * gate) y *= std::max(0.f, (e - gate) / gate);   // the diode gate
        return y * e;
    }
};

// --------------------------------------------------------------------------
// Body: kick drum and toms. Pitch-swept oscillator plus a filtered-noise click.
struct BodyCore : CoreBase {
    enum { Tune, Sweep, SweepTime, Hold, Decay, Click, ClickTone, Wave, NumParams };

    double phase = 0.0;
    float baseHz = 50.f, sweepSemis = 0.f, pEnv = 0.f, pCoeff = 0.f, wave = 0.f;
    float aEnv = 0.f, aCoeff = 0.f; int hold = 0;
    Svf clickFilt; float clickAmp = 0.f, cEnv = 0.f, cCoeff = 0.f;

    void setSampleRate(double r) { fs = r; clickFilt.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        baseHz     = p[Tune] * semis(rng.bi() * 0.06f * drift);
        sweepSemis = p[Sweep] * (0.8f + 0.2f * vel);
        pEnv = 1.f;
        pCoeff = coeffForTau(p[SweepTime] * 0.001 * (1.f + rng.bi() * 0.05f * drift), fs);
        phase = 0.0;
        wave = p[Wave];
        aEnv = 1.f;
        aCoeff = coeffFor60dB(p[Decay] * (1.f + rng.bi() * 0.03f * drift), fs);
        hold = static_cast<int>(p[Hold] * 0.001 * fs);
        clickFilt.reset();
        clickFilt.set(800.f * std::exp2(p[ClickTone] * 3.5f), 0.35f);
        clickAmp = p[Click] * (0.4f + 0.6f * vel) * (1.f + rng.bi() * 0.1f * drift);
        cEnv = 1.f; cCoeff = coeffForTau(0.0012, fs);
        amp = velAmp(vel);
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        // pitch sweep (skipped once it has settled, which saves most of the CPU)
        float hz = baseHz;
        if (pEnv > 1e-5f) { hz *= semis(sweepSemis * pEnv); pEnv *= pCoeff; }
        phase += hz * pitchMul / fs; if (phase >= 1.0) phase -= 1.0;
        const float s = sin01(phase);
        float body = s;
        if (wave > 0.001f) body += wave * (tri01(phase) - s);   // blend towards triangle
        float click = 0.f;
        if (cEnv > 1e-6f) { click = clickFilt.process(noise.bi() * cEnv).bp * clickAmp; cEnv *= cCoeff; }
        if (hold > 0) --hold; else aEnv *= aCoeff;
        float x = (body * aEnv + click) * amp;
        if (!applyFade(x)) return 0.f;
        if (aEnv < 1e-6f && cEnv < 1e-6f) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// Toms: a struck drumhead rings at several pitches that aren't harmonics
// (a circular membrane's first modes); higher ones die sooner. Modes sets how
// much of them you hear (harder hits bring more), Skin is the 808's splash of
// tuned noise, Click the stick. Knobs 0-4 match the kick's, so the envelope
// view works the same.
struct TomCore : CoreBase {
    enum { Tune, Sweep, SweepTime, Hold, Decay, Click, Skin, Modes, NumParams };
    static constexpr std::array<float, 4> ratio { 1.f, 1.594f, 2.136f, 2.653f };

    std::array<double, 4> ph {};
    std::array<float, 4> e {}, c {}, g {};
    float baseHz = 100.f, sweepSemis = 0.f, pEnv = 0.f, pCoeff = 0.f, norm = 1.f;
    int hold = 0;
    Svf clickF, skinF;
    float clickAmp = 0.f, cEnv = 0.f, cCoeff = 0.f, skin = 0.f, sEnv = 0.f, sCoeff = 0.f;
    float glide = 0.f;   // tension modulation: a hard hit stretches the head, so it starts sharp and falls as it quietens

    void setSampleRate(double r) { fs = r; clickF.setSampleRate(r); skinF.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        baseHz = p[Tune] * semis(rng.bi() * 0.06f * drift);
        sweepSemis = p[Sweep] * (0.7f + 0.3f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(p[SweepTime] * 0.001 * (1.f + rng.bi() * 0.05f * drift), fs);
        const float m = p[Modes] * (0.5f + 0.5f * vel);
        glide = 0.05f * vel * vel;   // up to about +0.8 semitone, falling with the energy (Avanzini et al.)
        g = { 1.f, 0.55f * m, 0.4f * m, 0.25f * m };
        norm = 1.f / (1.f + 0.5f * m);
        const float d = p[Decay] * (1.f + rng.bi() * 0.03f * drift);
        const std::array<float, 4> share { 1.f, 0.5f, 0.35f, 0.25f };
        for (size_t i = 0; i < 4; ++i) { e[i] = 1.f; c[i] = coeffFor60dB(std::max(10.f, d * share[i]), fs); ph[i] = 0.0; }
        hold = static_cast<int>(p[Hold] * 0.001 * fs);
        clickF.reset(); clickF.set(2800.f, 0.35f);
        clickAmp = p[Click] * (0.4f + 0.6f * vel); cEnv = 1.f; cCoeff = coeffForTau(0.0012, fs);
        skinF.reset(); skinF.set(std::min(baseHz * 2.4f, 12000.f), 0.5f);
        skin = p[Skin] * (0.4f + 0.6f * vel); sEnv = 1.f; sCoeff = coeffForTau(0.03, fs);
        amp = velAmp(vel);
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float hz = baseHz;
        if (pEnv > 1e-5f) { hz *= semis(sweepSemis * pEnv); pEnv *= pCoeff; }
        hz *= pitchMul * (1.f + glide * e[0] * e[0]);
        float body = 0.f;
        const double step = double(hz) / fs;
        for (size_t i = 0; i < 4; ++i) {
            if (i > 0 && g[i] <= 0.f) break;
            ph[i] += step * ratio[i]; if (ph[i] >= 1.0) ph[i] -= 1.0;
            if (e[i] > 1e-6f) body += g[i] * sin01(ph[i]) * e[i];   // a mode that has died away costs nothing
        }
        if (hold > 0) --hold; else e[0] *= c[0];
        for (size_t i = 1; i < 4; ++i) e[i] *= c[i];
        const float nz = noise.bi();
        float extra = 0.f;
        if (cEnv > 1e-6f) { extra += clickF.process(nz * cEnv).bp * clickAmp; cEnv *= cCoeff; }
        if (sEnv > 1e-6f && skin > 0.f) { extra += skinF.process(nz).bp * skin * sEnv * 0.8f; sEnv *= sCoeff; }
        float x = (body * norm + extra) * amp;
        if (!applyFade(x)) return 0.f;
        if (e[0] < 1e-6f && cEnv < 1e-6f) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// Snare: two tuned oscillators for the shell, filtered noise for the wires.
struct SnareCore : CoreBase {
    enum { Tune, Sweep, BodyDecay, Snap, SnapTone, SnapDecay, Crack, Rattle, NumParams };
    // The head rings at three modes (a struck membrane's first circular modes);
    // the stick lands with a short crack; the wires start a moment after the
    // hit and buzz in time with the head.

    double ph1 = 0.0, ph2 = 0.0, ph3 = 0.0;
    float baseHz = 180.f, sweepSemis = 0.f, pEnv = 0.f, pCoeff = 0.f;
    float e1 = 0.f, c1 = 0.f, e2 = 0.f, c2 = 0.f, e3 = 0.f, c3 = 0.f;
    Svf wires, sizzle, crackF;
    float snap = 0.f, sEnv = 0.f, sCoeff = 0.f, sRise = 0.f, sRiseStep = 0.f;
    float crack = 0.f, kEnv = 0.f, kCoeff = 0.f;
    float rattle = 0.f, follow = 0.f, fCoeff = 0.f;
    int onset = 0;

    void setSampleRate(double r) { fs = r; wires.setSampleRate(r); sizzle.setSampleRate(r); crackF.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        baseHz = p[Tune] * semis(rng.bi() * 0.06f * drift);
        sweepSemis = p[Sweep] * (0.7f + 0.3f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(0.010, fs);
        ph1 = ph2 = ph3 = 0.0;
        const float dv = 1.f + rng.bi() * 0.04f * drift;
        e1 = e2 = e3 = 1.f;
        c1 = coeffFor60dB(p[BodyDecay] * dv, fs);
        c2 = coeffFor60dB(p[BodyDecay] * 0.6f * dv, fs);
        c3 = coeffFor60dB(p[BodyDecay] * 0.3f * dv, fs);
        const float tone = 1200.f * std::exp2(p[SnapTone] * 2.8f);
        wires.reset();  wires.set(tone, 0.35f);
        sizzle.reset(); sizzle.set(std::min(tone * 2.2f, 16000.f), 0.1f);
        snap = p[Snap] * (0.6f + 0.4f * vel);   // harder hits are brighter/noisier
        sEnv = 1.f; sCoeff = coeffFor60dB(p[SnapDecay] * dv, fs);
        // the wires lift off the head a moment after the stick lands
        onset = int(0.0012 * fs * (1.f - 0.4f * vel));
        sRise = 0.f; sRiseStep = float(1.0 / (0.004 * fs));
        crack = p[Crack] * (0.5f + 0.5f * vel);
        crackF.reset(); crackF.set(5200.f, 0.25f);
        kEnv = 1.f; kCoeff = coeffForTau(0.0011, fs);
        rattle = p[Rattle];
        follow = 0.f; fCoeff = coeffForTau(0.0015, fs);
        amp = velAmp(vel);
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float hz = baseHz;
        if (pEnv > 1e-5f) { hz *= semis(sweepSemis * pEnv); pEnv *= pCoeff; }
        ph1 += hz * pitchMul / fs;          if (ph1 >= 1.0) ph1 -= 1.0;
        ph2 += hz * pitchMul * 1.59 / fs;   if (ph2 >= 1.0) ph2 -= 1.0;
        ph3 += hz * pitchMul * 2.14 / fs;   if (ph3 >= 1.0) ph3 -= 1.0;
        // a little saturation rounds the sines towards the 909's shaped waves
        const float body = fastTanh(1.4f * (0.62f * sin01(ph1) * e1 + 0.42f * sin01(ph2) * e2 + 0.22f * sin01(ph3) * e3)) * 0.82f;
        e1 *= c1; e2 *= c2; e3 *= c3;

        // wires: band of noise plus sizzle, starting just after the hit and
        // (with Rattle) slapping against the head in time with it
        const float nz = noise.bi();
        float n = 0.f;
        if (onset > 0) --onset;
        else {
            if (sRise < 1.f) sRise = std::min(1.f, sRise + sRiseStep);
            const auto w = wires.process(nz);
            const auto z = sizzle.process(nz);
            follow += (std::fabs(body) - follow) * (1.f - fCoeff);
            const float slap = 1.f - rattle + rattle * std::min(1.f, follow * 3.2f) * 1.6f;
            n = (w.bp * 1.15f + 0.45f * z.hp) * sEnv * sRise * snap * slap * 1.25f;
            sEnv *= sCoeff;
        }
        // stick crack: a very short, bright burst
        float k = 0.f;
        if (kEnv > 1e-5f) { const auto c = crackF.process(nz); k = (c.bp * 2.2f + c.hp) * kEnv * crack; kEnv *= kCoeff; }

        float x = (body + n + k) * amp;
        if (!applyFade(x)) return 0.f;
        if (e1 < 1e-6f && sEnv < 1e-6f && onset <= 0) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// Rimshot: two inharmonic oscillators, very short, high-passed, plus a tick.
constexpr float kRimCircuitGain = 2.7f;   // puts Circuit at Classic's level at the default tuning

struct RimCore : CoreBase {
    enum { Tune, Decay, Tone, Click, Snap, Model, NumParams };
    // Model: Classic (two oscillators, as before v0.19) or Circuit (the 808's
    // way: two resonators rung by the trigger pulse).
    // Two ringing tones (the 808's 455 Hz and 1667 Hz pair, a ratio of 3.66),
    // high-passed, then driven into clipping: Snap is what gives the 808 rim its bite.

    double ph1 = 0.0, ph2 = 0.0; float hz = 480.f;
    float env = 0.f, coeff = 0.f, drive = 1.f, driveNorm = 1.f;
    Svf hp; float clickAmp = 0.f, cEnv = 0.f, cCoeff = 0.f;
    bool circuit = false; float rz1[2] {}, rz2[2] {}, rc1[3] {}, rc2[3] {}, pulse = 0.f, pulseC = 0.f, r1n = 1.f, r2n = 1.f;
    int t = 0, quiet = 0;

    void setSampleRate(double r) { fs = r; hp.setSampleRate(r); }
    // a two-pole resonator as a plain biquad (fixed during the hit): coefficients for f and decay
    void reso(float f, float t60, float* c) const {
        const float r = std::exp(-6.9078f / (std::max(0.002f, t60) * float(fs)));
        c[0] = 2.f * r * std::cos(kTwoPi * f / float(fs)); c[1] = -r * r; c[2] = 1.f;
    }

    void start(float vel, const float* p, float drift, Rng& rng) {
        hz = p[Tune] * semis(rng.bi() * 0.08f * drift);
        ph1 = ph2 = 0.0;
        env = 1.f; coeff = coeffFor60dB(p[Decay] * (1.f + rng.bi() * 0.04f * drift), fs);
        hp.reset(); hp.set(150.f * std::exp2(p[Tone] * 4.3f + 0.4f * (vel - 0.75f)), 0.3f);   // harder: brighter
        clickAmp = p[Click] * (0.5f + 0.5f * vel); cEnv = 1.f; cCoeff = coeffForTau(0.0004, fs);
        drive = 1.f + p[Snap] * 7.f * (0.5f + 0.5f * vel);
        driveNorm = 1.f / fastTanh(drive);
        amp = velAmp(vel) * 1.4f;
        circuit = p[Model] > 0.5f;
        if (circuit) {
            const float t60 = p[Decay] * 0.001f * 1.6f;
            reso(hz, t60, rc1); reso(hz * 3.66f, t60 * 0.6f, rc2);
            rz1[0] = rz1[1] = rz2[0] = rz2[1] = 0.f;
            // a pulse of n samples rings a resonator at about n / sin(w): scale that out, so the level doesn't follow the tuning
            const float n = float(0.0008 * fs);
            r1n = std::sin(kTwoPi * hz / float(fs)) / n; r2n = std::sin(kTwoPi * hz * 3.66f / float(fs)) / n;
            pulse = 1.f; pulseC = coeffForTau(0.00012, fs);
            t = 0; quiet = 0;
        }
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float osc;
        if (circuit) {
            // the 0.8 ms trigger, smoothed, rings both resonators
            const float in = (t < int(0.0008 * fs) ? 1.f : 0.f) * (1.f - pulse);
            pulse *= pulseC; ++t;
            const float a = rc1[0] * rz1[0] + rc1[1] * rz1[1] + in * rc1[2]; rz1[1] = rz1[0]; rz1[0] = a;
            const float b = rc2[0] * rz2[0] + rc2[1] * rz2[1] + in * rc2[2]; rz2[1] = rz2[0]; rz2[0] = b;
            osc = (a * r1n + 0.7f * b * r2n) * kRimCircuitGain;
            env = std::abs(a) + std::abs(b) > 1e-7f || t < int(0.002 * fs) ? 1.f : 0.f;
        } else {
            ph1 += hz * pitchMul / fs;         if (ph1 >= 1.0) ph1 -= 1.0;
            ph2 += hz * pitchMul * 3.66 / fs;  if (ph2 >= 1.0) ph2 -= 1.0;
            osc = (sin01(ph1) + 0.7f * sin01(ph2)) * env;
            env *= coeff;
        }
        const float in = osc + noise.bi() * cEnv * clickAmp;
        cEnv *= cCoeff;
        float y = hp.process(in).hp;
        if (drive > 1.01f) y = fastTanh(y * drive) * driveNorm;
        float x = y * amp;
        if (!applyFade(x)) return 0.f;
        if (env < 1e-6f && cEnv < 1e-6f) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// Clap: band-passed noise fired in a quick series of bursts, then a tail.
struct ClapCore : CoreBase {
    enum { Tone, Spread, Bursts, Tail, TailLevel, Room, Hands, Shape, NumParams };
    // Shape: 0 smooth bursts with the tail after the last clap (before v0.19);
    // 1 the 808's way: sawtooth bursts, with the long "reverb" envelope running
    // alongside them from the start.
    // Several hands, never quite together or alike (Hands), then the room
    // answering: a darker, wider tail with its own filter (Room).

    Svf bp, tailBp;
    std::array<int, 8> onsets {};
    std::array<float, 8> gains {}, freqs {};
    int numBursts = 4, nextBurst = 0, t = 0;
    float bEnv = 0.f, bCoeff = 0.f, bGain = 1.f, tEnv = 0.f, tCoeff = 0.f, tailLevel = 0.f;
    float bloom = 1.f, bloomStep = 1.f, tailGain = 1.f, shape = 0.f;
    int sinceBurst = 0, burstLen = 1;

    void setSampleRate(double r) { fs = r; bp.setSampleRate(r); tailBp.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        const float tone = p[Tone] * semis(rng.bi() * 0.3f * drift) * std::exp2(0.4f * (vel - 0.75f));   // harder: brighter
        const float hands = p[Hands];
        numBursts = std::clamp(static_cast<int>(std::lround(p[Bursts])), 1, 8);
        const double spacing = p[Spread] * 0.001 * fs;
        double at = 0.0;
        for (int i = 0; i < numBursts; ++i) {
            onsets[size_t(i)] = static_cast<int>(at);
            at += spacing * (1.0 + rng.bi() * (0.15 * drift + 0.25 * hands));   // hands are never quite even
            gains[size_t(i)] = 1.f - hands * 0.55f * rng.uni();                  // nor equally loud
            freqs[size_t(i)] = tone * std::exp2(hands * 0.45f * rng.bi());       // nor the same pitch
        }
        bp.reset(); bp.set(tone, 0.45f);
        const float room = p[Room];
        tailBp.reset(); tailBp.set(tone * (1.f - 0.45f * room), 0.45f * (1.f - 0.6f * room));
        tailGain = 1.f + room * 0.6f;   // a wider filter passes less: keep the tail's level
        bloom = 1.f; bloomStep = room > 0.01f ? float(1.0 / (0.012 * room * fs)) : 1.f;
        nextBurst = 0; t = 0;
        bEnv = 0.f; bCoeff = coeffForTau(p[Spread] * 0.001 * 0.35, fs); bGain = 1.f;
        tEnv = 0.f; tCoeff = coeffFor60dB(p[Tail] * (1.f + rng.bi() * 0.04f * drift), fs);
        tailLevel = p[TailLevel];
        shape = p[Shape];
        burstLen = std::max(1, int(spacing * 0.95));
        sinceBurst = 1 << 29;
        if (shape > 0.5f) { tEnv = tailLevel; bloom = bloomStep >= 1.f ? 1.f : 0.f; }   // the reverb VCA starts with the hit
        amp = velAmp(vel) * 5.0f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        if (nextBurst < numBursts && t == onsets[size_t(nextBurst)]) {
            bEnv = 1.f; bGain = gains[size_t(nextBurst)]; sinceBurst = 0;
            bp.set(freqs[size_t(nextBurst)], 0.45f);
            if (nextBurst == numBursts - 1 && shape <= 0.5f) { tEnv = tailLevel; bloom = bloomStep >= 1.f ? 1.f : 0.f; }   // the room answers the last clap
            ++nextBurst;
        }
        ++t;
        const float n = noise.bi();
        if (bloom < 1.f) bloom = std::min(1.f, bloom + bloomStep);
        float be = bEnv;
        if (shape > 0.001f) {   // towards a sawtooth: straight down to nothing, then the next clap
            const float saw = sinceBurst < burstLen ? 1.f - float(sinceBurst) / float(burstLen) : 0.f;
            be = bEnv + shape * (saw - bEnv);
        }
        ++sinceBurst;
        float x = (bp.process(n * be * bGain).bp * (1.f - 0.35f * shape) + tailBp.process(n * tEnv * bloom).bp * tailGain * (1.f - 0.25f * shape)) * amp;   // sawtooths carry more energy: keep the level
        bEnv *= bCoeff; tEnv *= tCoeff;
        if (!applyFade(x)) return 0.f;
        if (nextBurst >= numBursts && bEnv < 1e-6f && tEnv < 1e-6f) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// Metal: six detuned square waves (the 808 method) for hats and cymbal.
// The 606's six oscillators (approximately; Moritz Klein's measurements).
constexpr std::array<double, 6> kRatiosClose { 245.0, 306.0, 365.0, 415.0, 437.0, 619.0 };

struct MetalCore : CoreBase {
    enum { Tune, Decay, Tone, Noise, Tick, Choke, Grit, Model, NumParams };
    // Grit: the 808's clipping VCA (SwingVca). Model: the 808's oscillators,
    // the 606's, or the 606's with decay following the tempo (the kit does that).
    // Hats: the 808's six square waves, band-passed. The level drops fast then
    // tails off (the "chick" then the sizzle), Tick adds the stick, and harder
    // hits are brighter. Choke (used by the kit) is how fast it closes when cut off.

    static constexpr std::array<double, 6> ratios { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
    std::array<BlepSquare, 6> osc;
    std::array<double, 6> dt {};
    Svf bp, hp, tickF;
    float fast = 0.f, fastC = 0.f, slow = 0.f, slowC = 0.f, noiseMix = 0.f;
    float tick_ = 0.f, kEnv = 0.f, kCoeff = 0.f;
    SwingVca vca;

    void setSampleRate(double r) { fs = r; bp.setSampleRate(r); hp.setSampleRate(r); tickF.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        const float scale = semis(p[Tune] + rng.bi() * 0.05f * drift);
        const auto& set = p[Model] > 0.5f ? kRatiosClose : ratios;
        vca.set(p[Grit], fs);
        for (size_t i = 0; i < osc.size(); ++i) {
            dt[i] = set[i] * scale / fs;
            osc[i].reset(rng.uni());   // free-running oscillators: random phase each hit
        }
        const float centre = 3000.f * std::exp2(p[Tone] * 2.f + 0.6f * (vel - 0.75f));   // harder: brighter
        bp.reset(); bp.set(std::min(centre, 16000.f), 0.35f);
        hp.reset(); hp.set(std::min(centre * 0.6f, 12000.f), 0.f);
        noiseMix = p[Noise];
        const float d = p[Decay] * (1.f + rng.bi() * 0.04f * drift);
        fast = 0.35f; fastC = coeffForTau(0.006, fs);
        slow = 0.65f; slowC = coeffFor60dB(d, fs);
        tick_ = p[Tick] * (0.4f + 0.6f * vel); kEnv = 1.f; kCoeff = coeffForTau(0.0007, fs);
        tickF.reset(); tickF.set(8000.f, 0.2f);
        amp = velAmp(vel) * 7.0f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float m = 0.f;
        for (size_t i = 0; i < osc.size(); ++i) m += osc[i].tick(dt[i] * pitchMul);
        const float nz = noise.bi();
        const float src = m * (1.f / 6.f) * (1.f - 0.7f * noiseMix) + nz * noiseMix;
        const float env = fast + slow;
        float x = vca.on() ? hp.process(vca.process(bp.process(src).bp * 2.f, env) * (0.5f + 0.27f * vca.grit)).hp   // the 808's order: band-pass, VCA, high-pass (with make-up)
                           : hp.process(bp.process(src).bp).hp * env;
        fast *= fastC; slow *= slowC;
        if (kEnv > 1e-5f) { x += tickF.process(nz).hp * tick_ * kEnv * 0.25f; kEnv *= kCoeff; }
        x *= amp;
        if (!applyFade(x)) return 0.f;
        if (env < 1e-6f) active = false;
        return x;
    }
};

struct CymbalCore : CoreBase {
    enum { Tune, Decay, Tone, Noise, Ping, Shimmer, Grit, Model, NumParams };
    // Grit puts each band through its own clipping VCA, as on the 808, and adds
    // the output stage's rising tilt. Model: the 808's oscillators or the 606's.
    // The same six square waves split into three bands that die away at
    // different rates, as on the 808: the low clang goes first, the high
    // shimmer hangs on (Shimmer sets how long). Ping is the stick's bright attack.

    static constexpr std::array<double, 6> ratios { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
    std::array<BlepSquare, 6> osc;
    std::array<double, 6> dt {};
    Svf lo, mid, hi, hi2, pingF;
    float eLo = 0.f, cLo = 0.f, eMid = 0.f, cMid = 0.f, eHi = 0.f, cHi = 0.f, hiGain = 1.f, noiseMix = 0.f;
    float ping = 0.f, pEnv = 0.f, pCoeff = 0.f, bell = 0.f, bEnv = 0.f, bCoeff = 0.f;
    double bph = 0.0, bhz = 3000.0;
    SwingVca vLo, vMid, vHi; float prevOut = 0.f, tilt = 0.f;

    void setSampleRate(double r) { fs = r; lo.setSampleRate(r); mid.setSampleRate(r); hi.setSampleRate(r); hi2.setSampleRate(r); pingF.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        const float scale = semis(p[Tune] + rng.bi() * 0.05f * drift);
        const auto& set = p[Model] > 0.5f ? kRatiosClose : ratios;
        for (size_t i = 0; i < osc.size(); ++i) { dt[i] = set[i] * scale / fs; osc[i].reset(rng.uni()); }
        vLo.set(p[Grit], fs); vMid.set(p[Grit], fs); vHi.set(p[Grit], fs);
        tilt = p[Grit] * 2.5f * float(fs / 192000.0); prevOut = 0.f;
        const float tf = std::exp2((p[Tone] - 0.5f) * 1.5f + 0.5f * (vel - 0.75f));   // harder: brighter
        lo.reset();  lo.set(std::min(3400.f * tf, 14000.f), 0.5f);
        mid.reset(); mid.set(std::min(6800.f * tf, 16000.f), 0.4f);
        hi.reset();  hi.set(std::min(9000.f * tf, 17000.f), 0.1f);
        hi2.reset(); hi2.set(std::min(7000.f * tf, 15000.f), 0.f);
        const float d = p[Decay] * (1.f + rng.bi() * 0.04f * drift);
        const float sh = p[Shimmer];
        eLo = 1.f; cLo = coeffFor60dB(d * (0.3f + 0.3f * (1.f - sh)), fs);
        eMid = 1.f; cMid = coeffFor60dB(d * 0.65f, fs);
        eHi = 1.f; cHi = coeffFor60dB(d * (0.8f + 0.6f * sh), fs);
        hiGain = 0.55f + 0.6f * sh;
        noiseMix = p[Noise];
        ping = p[Ping] * (0.4f + 0.6f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(0.0025, fs);
        pingF.reset(); pingF.set(7000.f * tf, 0.15f);
        bell = ping * 0.5f; bEnv = 1.f; bCoeff = coeffForTau(0.04, fs);
        bhz = 3100.0 * scale; bph = 0.0;
        amp = velAmp(vel) * 5.2f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float m = 0.f;
        for (size_t i = 0; i < osc.size(); ++i) m += osc[i].tick(dt[i] * pitchMul);
        const float nz = noise.bi();
        const float src = m * (1.f / 6.f) * (1.f - 0.7f * noiseMix) + nz * noiseMix;
        float x;
        if (vLo.on()) {
            x = vLo.process(lo.process(src).bp * 2.f, eLo) * 0.25f + vMid.process(mid.process(src).bp * 2.f, eMid) * 0.35f
              + hi2.process(vHi.process(hi.process(src).hp * 2.f, eHi) * 0.5f).hp * hiGain;
            const float d = x - prevOut; prevOut = x; x += tilt * d;   // the output buffer's rising response
        } else
            x = lo.process(src).bp * eLo * 0.5f + mid.process(src).bp * eMid * 0.7f
              + hi2.process(hi.process(src).hp).hp * eHi * hiGain;
        eLo *= cLo; eMid *= cMid; eHi *= cHi;
        if (pEnv > 1e-5f) { x += pingF.process(nz).hp * ping * pEnv * 0.3f; pEnv *= pCoeff; }
        if (bEnv > 1e-5f && bell > 0.f) {
            x += sin01(bph) * bell * bEnv * 0.12f;
            bph += bhz * pitchMul / fs; if (bph >= 1.0) bph -= 1.0;
            bEnv *= bCoeff;
        }
        x *= amp;
        if (!applyFade(x)) return 0.f;
        if (eHi < 1e-6f && eMid < 1e-6f) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// Cowbell: two square waves a fixed interval apart, band-passed,
// with a fast initial drop into a longer decay.
struct CowbellCore : CoreBase {
    enum { Tune, Interval, Decay, Tone, Grit, NumParams };
    // Grit: the two squares go through the 808's clipping VCA before the band-pass.

    BlepSquare o1, o2; double dt1 = 0.0, dt2 = 0.0;
    Svf bp;
    SwingVca vca;
    float fast = 0.f, fastC = 0.f, slow = 0.f, slowC = 0.f;

    void setSampleRate(double r) { fs = r; bp.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        const float hz = p[Tune] * semis(rng.bi() * 0.06f * drift);
        dt1 = hz / fs; dt2 = hz * p[Interval] / fs;
        o1.reset(); o2.reset();
        bp.reset(); bp.set(std::min(p[Tone] * std::exp2(0.4f * (vel - 0.75f)), 15000.f), 0.55f);   // harder: brighter
        fast = 1.f; fastC = coeffForTau(0.004, fs);
        slow = 1.f; slowC = coeffFor60dB(p[Decay] * (1.f + rng.bi() * 0.04f * drift), fs);
        vca.set(p[Grit], fs);
        amp = velAmp(vel) * 2.6f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        const float sq = 0.5f * (o1.tick(dt1 * pitchMul) + o2.tick(dt2 * pitchMul));
        const float env = 0.65f * fast + 0.35f * slow;
        fast *= fastC; slow *= slowC;
        float x = (vca.on() ? bp.process(vca.process(sq * 0.5f, env) * 2.f * (1.f + 2.2f * vca.grit)).bp : bp.process(sq).bp * env) * amp;   // with make-up
        if (!applyFade(x)) return 0.f;
        if (slow < 1e-6f) active = false;
        return x;
    }
};


} // namespace drums

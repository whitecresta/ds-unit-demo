#pragma once
// The 808 and 909 machines for the kick and snare, built the way the
// circuits work rather than as oscillators with envelopes.
//
// 808 kick and snare: Roland's bridged-T networks are resonant band-pass
// filters that ring when a trigger pulse hits them (Werner, Abel & Smith,
// DAFx-14). So these voices excite resonators with a shaped 1 ms pulse:
//   - a hit while the last one rings adds to (or cancels) the ringing, as on
//     the real machine, instead of cutting it off
//   - the attack click is the pulse itself, the same on every hit
//   - harder hits drive a bigger pulse, which changes the attack, not just the level
// The 808 kick's character also comes from two pitch effects the paper
// separates: for about 6 ms after the trigger the circuit jumps up by more
// than an octave with a higher Q (heard as punch, not as a sweep), and over
// the first 300 ms the pitch drifts up by about 20% (the "sigh").
//
// 909 kick and snare: triangle oscillators reset on every hit, shaped into
// near-sines by a diode shaper (which Overload / Grit pushes into clipping),
// with separate attack circuits: a click and filtered noise for the kick,
// low-passed noise for the snare, part of it inside the body's envelope.
//
// Same interface as Cores.h; runs at the voice's oversampled rate.

#include "Cores.h"

namespace drums {

// A two-pole resonator (zero-delay-feedback band-pass) set by its frequency
// and how long it rings (time to fall 60 dB). A short pulse of area a (in
// seconds) sets it ringing at about 2 pi f a, whatever the decay: callers
// scale by 1 / (2 pi f) to keep the level independent of the tuning.
struct Resonator {
    double fs = 192000.0;
    float ic1 = 0.f, ic2 = 0.f, a1 = 0.f, a2 = 0.f, a3 = 0.f, k = 0.1f;
    void reset() { ic1 = ic2 = 0.f; }
    void set(float hz, float t60Sec) {
        hz = std::clamp(hz, 5.f, float(fs * 0.45));
        const float w = kTwoPi * hz;
        k = std::clamp(13.8155f / (w * std::max(0.005f, t60Sec)), 0.0002f, 1.8f);   // 2 * zeta, from the decay
        const float g = std::tan(kPi * hz / float(fs));
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    float process(float x) {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2;
        return v1;   // band-pass
    }
    float energy() const { return ic1 * ic1 + ic2 * ic2; }
};

// The trigger pulse after the 808's pulse shaper. The trigger is a 1 ms
// pulse the size of the accent voltage. The shaper is a low shelf: it passes
// the edges in full and the pulse's body reduced, and a diode holds the
// falling edge to a smaller size. A one-pole (~0.1 ms) smooths it all, as the
// circuit's attack does. tick() gives what the resonator sees; edge() the
// sharp part alone (the click that leaks to the output).
struct TriggerPulse {
    double fs = 192000.0;
    int t = 1 << 30, width = 192;
    float rise = 0.f, fall = 0.f, hp = 0.f, hpDecay = 0.99f, y = 0.f, smooth = 0.9f, e = 0.f;
    static constexpr float kShelf = 0.45f;   // the shelf's gain for the pulse's body
    void prepare(double r) { fs = r; width = int(0.001 * r); hpDecay = coeffForTau(0.00025, r); smooth = coeffForTau(0.0001, r); }
    void arm(float size) { rise = size; fall = -std::min(size, 0.35f * size + 0.12f); t = 1 << 30; }
    void fire(float size) { arm(size); t = 0; }
    void go() { t = 0; }
    float tick() {
        float edgeIn = 0.f;
        if (t == 0) edgeIn = rise; else if (t == width) edgeIn = fall;
        const float body = t < width ? rise * kShelf : 0.f;
        if (t < (1 << 29)) ++t;
        hp = hp * hpDecay + edgeIn;
        e = hp;
        y = (body + hp) + smooth * (y - (body + hp));
        return y;
    }
    float edge() const { return e; }
};

// --------------------------------------------------------------------------
// 808 kick
struct KickBridgeCore : CoreBase {
    enum { Tune, Attack, AttackTime, Sigh, Decay, Tone, Punch, Clip, NumParams };
    static constexpr bool kInPlace = true;   // a hit adds to the ringing, as on the real circuit

    Resonator res; TriggerPulse pulse, re;
    float f0 = 50.f, jump = 1.f, sigh = 0.f, t60 = 0.8f, lp = 0.f, lpA = 0.f, drive = 0.f, driveNorm = 1.f;
    int t = 0, jumpLen = 0, ctr = 0;
    float jumpEnv = 0.f, jumpFall = 0.f, quiet = 0.f, norm = 1.f, click = 0.f;

    void setSampleRate(double r) { fs = r; res.fs = r; pulse.prepare(r); re.prepare(r); }

    void latch(float vel, const float* p, float drift, Rng& rng) {
        f0 = p[Tune] * semis(rng.bi() * 0.06f * drift);
        jump = semis(p[Attack] * (0.6f + 0.4f * vel));
        jumpLen = int(p[AttackTime] * 0.001 * fs);
        jumpFall = coeffForTau(0.0004, fs);
        sigh = p[Sigh];
        t60 = p[Decay] * 0.001f * (1.f + rng.bi() * 0.03f * drift);
        lpA = std::exp(-kTwoPi * (200.f * std::exp2(p[Tone] * 6.f)) / float(fs));
        drive = p[Clip]; driveNorm = drive > 0.01f ? 1.f / tanhAcc(1.f + 3.f * drive) : 1.f;
        const float size = vel * (0.55f + 0.45f * p[Punch]);
        pulse.fire(size);
        norm = 0.62f / (kTwoPi * f0 * 0.001f * TriggerPulse::kShelf);   // about the pulse's size, at any tuning
        click = 0.25f * p[Punch];
        re.arm(jumpLen > 0 && p[Attack] > 0.01f ? size * 0.35f : 0.f);   // the circuit's second pulse, as the pitch returns
        amp = 1.f;
        t = 0; ctr = 0; jumpEnv = 1.f;
    }
    void start(float vel, const float* p, float drift, Rng& rng) {
        res.reset(); lp = 0.f;
        latch(vel, p, drift, rng);
        resetFade(); active = true;
    }
    void retrigger(float vel, const float* p, float drift, Rng& rng) { latch(vel, p, drift, rng); resetFade(); }

    float tick() {
        if (!active) return 0.f;
        // pitch: the attack jump, then the sigh rising to the tuned pitch
        if (t >= jumpLen) jumpEnv *= jumpFall;
        if ((ctr++ & 7) == 0) {
            const float tt = float(t / fs);
            const float s = (1.f + 0.2f * sigh * (1.f - std::exp(-tt / 0.1f))) / (1.f + 0.2f * sigh);
            const float j = 1.f + (jump - 1.f) * jumpEnv;
            res.set(f0 * s * j * pitchMul, t60 * (jumpEnv > 0.01f ? 0.25f + 0.75f * (1.f - jumpEnv) : 1.f));
        }
        float in = pulse.tick();
        if (t == jumpLen) re.go();
        in += re.tick();
        ++t;
        float x = res.process(in) * norm + pulse.edge() * click;
        lp = x + lpA * (lp - x); x = lp;
        if (drive > 0.01f) x = tanhAcc(x * (1.f + 3.f * drive)) * driveNorm;
        if (!applyFade(x)) return 0.f;
        quiet = std::abs(x) > 1e-5f ? 0.f : quiet + 1.f;
        if (t > 4 * pulse.width && quiet > fs * 0.01 && res.energy() < 1e-12f) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// 909 kick
struct KickTriCore : CoreBase {
    enum { Tune, Sweep, SweepTime, Hold, Decay, Attack, AttackTone, Overload, NumParams };

    double phase = 0.0;
    float baseHz = 50.f, sweep = 0.f, pEnv = 0.f, pCoeff = 0.f, aEnv = 0.f, aCoeff = 0.f;
    int hold = 0, clickT = 0, clickLen = 0;
    float od = 0.f, odNorm = 1.f, bias = 0.06f;
    Svf noiseLp; float nEnv = 0.f, nCoeff = 0.f, attack = 0.f, clickHp = 0.f, clickPrev = 0.f;

    void setSampleRate(double r) { fs = r; noiseLp.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        baseHz = p[Tune] * semis(rng.bi() * 0.05f * drift);
        sweep = p[Sweep] * (0.75f + 0.25f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(p[SweepTime] * 0.001 * (1.f + rng.bi() * 0.04f * drift), fs);
        phase = 0.0;   // the 909 resets its oscillator on every hit
        hold = int(p[Hold] * 0.001 * fs);
        aEnv = 1.f; aCoeff = coeffFor60dB(p[Decay] * (1.f + rng.bi() * 0.03f * drift), fs);
        od = p[Overload];
        const float g = 0.35f + 5.f * od * od;   // into the shaper: gentle at 0, clipping hard at 1
        odNorm = 1.f / tanhAcc(g);
        attack = p[Attack] * (0.45f + 0.55f * vel);
        noiseLp.reset(); noiseLp.set(1500.f * std::exp2(p[AttackTone] * 2.6f + 0.5f * (vel - 0.75f)), 0.2f);
        nEnv = 1.f; nCoeff = coeffForTau(0.0018, fs);
        clickT = 0; clickLen = int(0.0004 * fs); clickPrev = 0.f; clickHp = 0.f;
        amp = velAmp(vel);
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float hz = baseHz;
        if (pEnv > 1e-5f) { hz *= semis(sweep * pEnv); pEnv *= pCoeff; }
        phase += double(hz * pitchMul) / fs; if (phase >= 1.0) phase -= 1.0;
        // triangle, a little DC bias, the diode shaper (near-sine), pushed by Overload
        const float tri = tri01(phase) + bias;
        const float sine = sin01(0.25 * double(std::clamp(tri, -1.f, 1.f)));   // sin(pi/2 * tri)
        const float g = 0.35f + 5.f * od * od;
        float body = tanhAcc(sine * g) * odNorm - bias * 0.9f;
        if (hold > 0) --hold; else aEnv *= aCoeff;
        // attack: a short click (the trigger feeding through, high-passed) and low-passed noise
        float atk = 0.f;
        if (clickT < 4 * clickLen) {
            const float c = clickT < clickLen ? std::sin(kPi * float(clickT) / float(clickLen)) : 0.f;
            clickHp = 0.97f * (clickHp + c - clickPrev); clickPrev = c; ++clickT;
            atk += clickHp * 0.9f;
        }
        if (nEnv > 1e-5f) { atk += noiseLp.process(noise.bi()).lp * nEnv * 1.6f; nEnv *= nCoeff; }
        float x = (body * aEnv + atk * attack) * amp;
        if (!applyFade(x)) return 0.f;
        if (aEnv < 1e-6f && nEnv < 1e-6f && clickT >= 4 * clickLen) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// 808 snare
struct SnareBridgeCore : CoreBase {
    enum { Tune, Tone, Decay, Snappy, SnapTone, SnapDecay, Shell, Clip, NumParams };
    static constexpr bool kInPlace = true;

    Resonator r1, r2, r3; TriggerPulse pulse;
    Svf noiseHp;
    float f = 238.f, ratio2 = 2.f, g1 = 0.6f, g2 = 0.4f, g3 = 0.f, t60 = 0.16f;
    float nEnv = 0.f, nCoeff = 0.f, nLevel = 0.f, drive = 0.f, driveNorm = 1.f, quiet = 0.f;
    float n1 = 1.f, n2 = 1.f, n3 = 1.f;
    int ctr = 0, t = 0;

    void setSampleRate(double r) { fs = r; r1.fs = r2.fs = r3.fs = r; pulse.prepare(r); noiseHp.setSampleRate(r); }

    void latch(float vel, const float* p, float drift, Rng& rng) {
        f = p[Tune] * semis(rng.bi() * 0.06f * drift);
        const float shell = p[Shell];
        ratio2 = 2.f + (1.59f - 2.f) * shell;   // the 808's harmonic pair, towards a real head's modes
        g3 = 0.5f * shell;
        g1 = 1.f - 0.7f * p[Tone]; g2 = 0.25f + 0.85f * p[Tone];   // Tone: fundamental against harmonic
        t60 = p[Decay] * 0.001f * (1.f + rng.bi() * 0.04f * drift);
        r1.set(f, t60); r2.set(f * ratio2, t60 * 0.55f); r3.set(f * 2.14f, t60 * 0.35f);
        const float a = 0.001f * TriggerPulse::kShelf;   // level independent of the tuning
        n1 = 0.8f / (kTwoPi * f * a); n2 = 0.8f / (kTwoPi * f * ratio2 * a); n3 = 0.8f / (kTwoPi * f * 2.14f * a);
        // Snappy sets the size of the pulse into the shells as well as the noise
        pulse.fire(vel * (0.6f + 0.4f * p[Snappy]));
        noiseHp.reset(); noiseHp.set(600.f * std::exp2(p[SnapTone] * 3.3f + 0.4f * (vel - 0.75f)), 0.15f);
        nLevel = p[Snappy] * (0.5f + 0.5f * vel); nEnv = 1.f;
        nCoeff = coeffFor60dB(p[SnapDecay] * (1.f + rng.bi() * 0.04f * drift), fs);
        drive = p[Clip]; driveNorm = drive > 0.01f ? 1.f / tanhAcc(1.f + 3.f * drive) : 1.f;
        amp = 1.f; t = 0;
    }
    void start(float vel, const float* p, float drift, Rng& rng) {
        r1.reset(); r2.reset(); r3.reset(); latch(vel, p, drift, rng); resetFade(); active = true;
    }
    void retrigger(float vel, const float* p, float drift, Rng& rng) { latch(vel, p, drift, rng); resetFade(); }

    float tick() {
        if (!active) return 0.f;
        if ((ctr++ & 15) == 0 && pitchMul != 1.f) { r1.set(f * pitchMul, t60); r2.set(f * ratio2 * pitchMul, t60 * 0.55f); r3.set(f * 2.14f * pitchMul, t60 * 0.35f); }
        const float in = pulse.tick();
        float body = r1.process(in) * g1 * n1 + r2.process(in) * g2 * n2;
        if (g3 > 0.f) body += r3.process(in) * g3 * n3;
        float n = 0.f;
        if (nEnv > 1e-5f) { n = noiseHp.process(noise.bi()).hp * nEnv * nLevel * 0.9f; nEnv *= nCoeff; }
        float x = body + n + pulse.edge() * 0.15f;
        if (drive > 0.01f) x = tanhAcc(x * (1.f + 3.f * drive)) * driveNorm;
        ++t;
        if (!applyFade(x)) return 0.f;
        quiet = std::abs(x) > 1e-5f ? 0.f : quiet + 1.f;
        if (t > 4 * pulse.width && nEnv < 1e-5f && quiet > fs * 0.01 && r1.energy() + r2.energy() < 1e-12f) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// 909 snare
struct SnareTriCore : CoreBase {
    enum { Tune, Sweep, BodyDecay, Snappy, Tone, SnapDecay, Interval, Grit, NumParams };

    double ph1 = 0.0, ph2 = 0.0;
    float hz = 180.f, ratio = 1.65f, sweep = 0.f, pEnv = 0.f, pCoeff = 0.f;
    float e1 = 0.f, c1 = 0.f, e2 = 0.f, c2 = 0.f, sEnv = 0.f, sCoeff = 0.f, snappy = 0.f, grit = 0.f, gritNorm = 1.f;
    Svf noiseLp, snapHp;

    void setSampleRate(double r) { fs = r; noiseLp.setSampleRate(r); snapHp.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        hz = p[Tune] * semis(rng.bi() * 0.06f * drift);
        ratio = p[Interval];
        sweep = p[Sweep] * (0.7f + 0.3f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(0.008, fs);
        ph1 = ph2 = 0.0;   // reset on every hit, like the 909's oscillators
        const float dv = 1.f + rng.bi() * 0.04f * drift;
        e1 = e2 = 1.f; c1 = coeffFor60dB(p[BodyDecay] * dv, fs); c2 = coeffFor60dB(p[BodyDecay] * 0.6f * dv, fs);
        noiseLp.reset(); noiseLp.set(2000.f * std::exp2(p[Tone] * 2.6f + 0.5f * (vel - 0.75f)), 0.1f);   // harder: brighter
        snapHp.reset(); snapHp.set(1100.f, 0.1f);
        snappy = p[Snappy] * (0.55f + 0.45f * vel);
        sEnv = 1.f; sCoeff = coeffFor60dB(p[SnapDecay] * dv, fs);
        grit = p[Grit]; gritNorm = 1.f / tanhAcc(0.6f + 4.f * grit * grit);
        amp = velAmp(vel);
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float f = hz * pitchMul;
        if (pEnv > 1e-5f) { f *= semis(sweep * pEnv); pEnv *= pCoeff; }
        ph1 += double(f) / fs; if (ph1 >= 1.0) ph1 -= 1.0;
        ph2 += double(f * ratio) / fs; if (ph2 >= 1.0) ph2 -= 1.0;
        // triangles through sine shapers
        const float s1 = sin01(0.25 * double(tri01(ph1))), s2 = sin01(0.25 * double(tri01(ph2)));
        const float nz = noiseLp.process(noise.bi()).lp;   // the 909's noise is low-passed first...
        // ...then part of it rides inside the body, the rest is the snappy wires
        float body = (0.65f * s1 * e1 + 0.45f * s2 * e2) + nz * 0.35f * e1;
        e1 *= c1; e2 *= c2;
        float n = 0.f;
        if (sEnv > 1e-5f) { n = snapHp.process(nz).hp * sEnv * snappy * 1.5f; sEnv *= sCoeff; }
        float x = body + n;
        x = tanhAcc(x * (0.6f + 4.f * grit * grit)) * gritNorm;
        x *= amp;
        if (!applyFade(x)) return 0.f;
        if (e1 < 1e-6f && sEnv < 1e-5f) active = false;
        return x;
    }
};

} // namespace drums

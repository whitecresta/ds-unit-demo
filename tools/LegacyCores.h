#pragma once
// Earlier cores (v0.8 snare and FM; v0.11 FM kick, toms, snare, clap, rim/cowbell; v0.9 toms, rim, clap, hats and cymbal), kept only so the render tools can play
// before-and-after comparisons. Not used by the plugin.
#include "Cores.h"
#include "FmDrums.h"
namespace drums::legacy {
struct SnareCore08 : CoreBase {
    enum { Tune, Sweep, BodyDecay, Snap, SnapTone, SnapDecay, NumParams };

    double ph1 = 0.0, ph2 = 0.0;
    float baseHz = 180.f, sweepSemis = 0.f, pEnv = 0.f, pCoeff = 0.f;
    float e1 = 0.f, c1 = 0.f, e2 = 0.f, c2 = 0.f;
    Svf wires; float snap = 0.f, sEnv = 0.f, sCoeff = 0.f;

    void setSampleRate(double r) { fs = r; wires.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        baseHz = p[Tune] * semis(rng.bi() * 0.06f * drift);
        sweepSemis = p[Sweep] * (0.7f + 0.3f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(0.010, fs);
        ph1 = ph2 = 0.0;
        const float dv = 1.f + rng.bi() * 0.04f * drift;
        e1 = e2 = 1.f;
        c1 = coeffFor60dB(p[BodyDecay] * dv, fs);
        c2 = coeffFor60dB(p[BodyDecay] * 0.6f * dv, fs);
        wires.reset();
        wires.set(1200.f * std::exp2(p[SnapTone] * 2.8f), 0.15f);
        snap = p[Snap] * (0.6f + 0.4f * vel);   // harder hits are brighter/noisier
        sEnv = 1.f; sCoeff = coeffFor60dB(p[SnapDecay] * dv, fs);
        amp = velAmp(vel);
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float hz = baseHz;
        if (pEnv > 1e-5f) { hz *= semis(sweepSemis * pEnv); pEnv *= pCoeff; }
        ph1 += hz * pitchMul / fs;          if (ph1 >= 1.0) ph1 -= 1.0;
        ph2 += hz * pitchMul * 1.6 / fs;    if (ph2 >= 1.0) ph2 -= 1.0;
        const float body = 0.65f * std::sin(kTwoPi * float(ph1)) * e1
                         + 0.45f * std::sin(kTwoPi * float(ph2)) * e2;
        e1 *= c1; e2 *= c2;
        const auto w = wires.process(noise.bi());
        const float n = (w.bp + 0.3f * w.hp) * sEnv * snap * 1.4f;
        sEnv *= sCoeff;
        float x = (body + n) * amp;
        if (!applyFade(x)) return 0.f;
        if (e1 < 1e-6f && sEnv < 1e-6f) active = false;
        return x;
    }
};

struct FmCore08 : CoreBase {
    enum { Tune, Sweep, Ratio, Amount, FmDecay, Feedback, Decay, Noise, NumParams };

    double pc = 0.0, pm = 0.0;
    float baseHz = 100.f, sweepSemis = 0.f, pEnv = 0.f, pCoeff = 0.f, ratio = 1.f;
    float index = 0.f, iEnv = 0.f, iCoeff = 0.f, fb = 0.f, prevMod = 0.f;
    float aEnv = 0.f, aCoeff = 0.f;
    Svf noiseFilt; float noiseAmt = 0.f, nEnv = 0.f, nCoeff = 0.f;

    void setSampleRate(double r) { fs = r; noiseFilt.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        baseHz = p[Tune] * semis(rng.bi() * 0.06f * drift);
        sweepSemis = p[Sweep] * (0.75f + 0.25f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(0.02, fs);
        ratio = std::max(0.05f, p[Ratio]);
        index = p[Amount] * p[Amount] * 12.f * (0.6f + 0.4f * vel);    // harder hits are brighter
        iEnv = 1.f; iCoeff = coeffFor60dB(p[FmDecay] * (1.f + rng.bi() * 0.04f * drift), fs);
        fb = p[Feedback] * 1.3f;
        aEnv = 1.f; aCoeff = coeffFor60dB(p[Decay] * (1.f + rng.bi() * 0.03f * drift), fs);
        noiseFilt.reset(); noiseFilt.set(std::clamp(p[Tune] * 6.f, 1500.f, 12000.f), 0.2f);
        noiseAmt = p[Noise]; nEnv = 1.f; nCoeff = coeffForTau(0.025, fs);
        pc = pm = 0.0; prevMod = 0.f;
        amp = velAmp(vel) * 0.9f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float hz = baseHz;
        if (pEnv > 1e-5f) { hz *= semis(sweepSemis * pEnv); pEnv *= pCoeff; }
        hz *= pitchMul;
        pm += double(hz * ratio) / fs; if (pm >= 1.0) pm -= std::floor(pm);
        const float m = std::sin(kTwoPi * float(pm) + fb * prevMod);
        prevMod = 0.5f * (m + prevMod);                    // averaged feedback stays smooth
        pc += double(hz) / fs; if (pc >= 1.0) pc -= std::floor(pc);
        const float y = std::sin(kTwoPi * float(pc) + index * iEnv * m);
        iEnv *= iCoeff;
        float n = 0.f;
        if (nEnv > 1e-6f && noiseAmt > 0.f) { n = noiseFilt.process(noise.bi()).hp * nEnv * noiseAmt; nEnv *= nCoeff; }
        float x = (y * aEnv + n) * amp;
        aEnv *= aCoeff;
        if (!applyFade(x)) return 0.f;
        if (aEnv < 1e-6f && nEnv < 1e-6f) active = false;
        return x;
    }
};

struct BodyCore09 : CoreBase {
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
        const float s = std::sin(kTwoPi * static_cast<float>(phase));
        float body = s;
        if (wave > 0.001f) body += wave * (std::asin(s) * (2.f / kPi) - s);   // blend towards triangle
        float click = 0.f;
        if (cEnv > 1e-6f) { click = clickFilt.process(noise.bi() * cEnv).bp * clickAmp; cEnv *= cCoeff; }
        if (hold > 0) --hold; else aEnv *= aCoeff;
        float x = (body * aEnv + click) * amp;
        if (!applyFade(x)) return 0.f;
        if (aEnv < 1e-6f && cEnv < 1e-6f) active = false;
        return x;
    }
};

struct RimCore09 : CoreBase {
    enum { Tune, Decay, Tone, Click, NumParams };

    double ph1 = 0.0, ph2 = 0.0; float hz = 480.f;
    float env = 0.f, coeff = 0.f;
    Svf hp; float clickAmp = 0.f, cEnv = 0.f, cCoeff = 0.f;

    void setSampleRate(double r) { fs = r; hp.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        hz = p[Tune] * semis(rng.bi() * 0.08f * drift);
        ph1 = ph2 = 0.0;
        env = 1.f; coeff = coeffFor60dB(p[Decay] * (1.f + rng.bi() * 0.04f * drift), fs);
        hp.reset(); hp.set(150.f * std::exp2(p[Tone] * 4.3f), 0.3f);
        clickAmp = p[Click]; cEnv = 1.f; cCoeff = coeffForTau(0.0004, fs);
        amp = velAmp(vel) * 1.6f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        ph1 += hz * pitchMul / fs;         if (ph1 >= 1.0) ph1 -= 1.0;
        ph2 += hz * pitchMul * 3.66 / fs;  if (ph2 >= 1.0) ph2 -= 1.0;
        const float osc = (std::sin(kTwoPi * float(ph1)) + 0.7f * std::sin(kTwoPi * float(ph2))) * env;
        env *= coeff;
        const float in = osc + noise.bi() * cEnv * clickAmp;
        cEnv *= cCoeff;
        float x = hp.process(in).hp * amp;
        if (!applyFade(x)) return 0.f;
        if (env < 1e-6f && cEnv < 1e-6f) active = false;
        return x;
    }
};

struct ClapCore09 : CoreBase {
    enum { Tone, Spread, Bursts, Tail, TailLevel, NumParams };

    Svf bp;
    std::array<int, 8> onsets {};
    int numBursts = 4, nextBurst = 0, t = 0;
    float bEnv = 0.f, bCoeff = 0.f, tEnv = 0.f, tCoeff = 0.f, tailLevel = 0.f;

    void setSampleRate(double r) { fs = r; bp.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        bp.reset(); bp.set(p[Tone] * semis(rng.bi() * 0.3f * drift), 0.45f);
        numBursts = std::clamp(static_cast<int>(std::lround(p[Bursts])), 1, 8);
        const double spacing = p[Spread] * 0.001 * fs;
        double at = 0.0;
        for (int i = 0; i < numBursts; ++i) {
            onsets[i] = static_cast<int>(at);
            at += spacing * (1.0 + rng.bi() * 0.15 * drift);   // hands are never quite even
        }
        nextBurst = 0; t = 0;
        bEnv = 0.f; bCoeff = coeffForTau(p[Spread] * 0.001 * 0.35, fs);
        tEnv = 0.f; tCoeff = coeffFor60dB(p[Tail] * (1.f + rng.bi() * 0.04f * drift), fs);
        tailLevel = p[TailLevel];
        amp = velAmp(vel) * 5.0f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        if (nextBurst < numBursts && t == onsets[nextBurst]) {
            bEnv = 1.f;
            if (nextBurst == numBursts - 1) tEnv = tailLevel;   // tail starts on the last burst
            ++nextBurst;
        }
        ++t;
        const float env = std::max(bEnv, tEnv);
        bEnv *= bCoeff; tEnv *= tCoeff;
        float x = bp.process(noise.bi() * env).bp * amp;
        if (!applyFade(x)) return 0.f;
        if (nextBurst >= numBursts && bEnv < 1e-6f && tEnv < 1e-6f) active = false;
        return x;
    }
};

struct MetalCore09 : CoreBase {
    enum { Tune, Decay, Tone, Noise, NumParams };

    static constexpr std::array<double, 6> ratios { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
    std::array<BlepSquare, 6> osc;
    std::array<double, 6> dt {};
    Svf bp, hp;
    float env = 0.f, coeff = 0.f, noiseMix = 0.f;

    void setSampleRate(double r) { fs = r; bp.setSampleRate(r); hp.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        const float scale = semis(p[Tune] + rng.bi() * 0.05f * drift);
        for (size_t i = 0; i < osc.size(); ++i) {
            dt[i] = ratios[i] * scale / fs;
            osc[i].reset(rng.uni());   // free-running oscillators: random phase each hit
        }
        const float centre = 3000.f * std::exp2(p[Tone] * 2.f);
        bp.reset(); bp.set(centre, 0.35f);
        hp.reset(); hp.set(centre * 0.6f, 0.f);
        noiseMix = p[Noise];
        env = 1.f; coeff = coeffFor60dB(p[Decay] * (1.f + rng.bi() * 0.04f * drift), fs);
        amp = velAmp(vel) * 7.0f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float m = 0.f;
        for (size_t i = 0; i < osc.size(); ++i) m += osc[i].tick(dt[i] * pitchMul);
        const float src = m * (1.f / 6.f) * (1.f - 0.7f * noiseMix) + noise.bi() * noiseMix;
        float x = hp.process(bp.process(src).bp).hp * env * amp;
        env *= coeff;
        if (!applyFade(x)) return 0.f;
        if (env < 1e-6f) active = false;
        return x;
    }
};

struct FmBodyBase11 : CoreBase {
    double pc = 0.0, pm = 0.0, pk = 0.0;
    float baseHz = 50.f, punch = 0.f, pEnv = 0.f, pCoeff = 0.f, ratio = 1.f;
    float index = 0.f, iEnv = 0.f, iCoeff = 0.f, fb = 0.f, prev = 0.f, sat = 0.f, satNorm = 1.f;
    float click = 0.f, kEnv = 0.f, kCoeff = 0.f, kHz = 3200.f;
    float aEnv = 0.f, aCoeff = 0.f; int hold = 0;
    Svf clickNoise;

    void setSampleRate(double r) { fs = r; clickNoise.setSampleRate(r); }

    void begin(float vel, float tune, float punchSemis, float punchMs, float clk, float tone, float rat,
               float grit, float holdMs, float decayMs, float drift, Rng& rng) {
        baseHz = tune * semis(rng.bi() * 0.06f * drift);
        punch = punchSemis * (0.75f + 0.25f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(std::max(1.f, punchMs) * 0.001, fs);
        ratio = rat;
        index = tone * tone * 3.5f * (0.7f + 0.3f * vel) + grit * 1.2f;
        iEnv = 1.f; iCoeff = coeffForTau(std::max(0.03, decayMs * 0.00025), fs);
        fb = grit * 1.5f;
        sat = grit * 2.5f; satNorm = sat > 0.01f ? 1.f / fastTanh(1.f + sat) : 1.f;
        click = clk * (0.5f + 0.5f * vel);
        kEnv = 1.f; kCoeff = coeffForTau(0.0016, fs); kHz = 2600.f + tune * 8.f;
        clickNoise.reset(); clickNoise.set(4500.f, 0.2f);
        hold = int(std::max(0.f, holdMs) * 0.001f * float(fs));
        aEnv = 1.f; aCoeff = coeffFor60dB(std::max(10.f, decayMs * (1.f + rng.bi() * 0.03f * drift)), fs);
        pc = pm = pk = 0.0; prev = 0.f;
        amp = velAmp(vel) * 0.9f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float hz = baseHz;
        if (pEnv > 1e-5f) { hz *= semis(punch * pEnv); pEnv *= pCoeff; }
        hz *= pitchMul;
        const float m = sin01(pm + double(fb * prev * kInv2Pi));
        prev = 0.5f * (m + prev);
        pm += double(hz * ratio) / fs; wrap(pm);
        const float ie = 0.3f + 0.7f * iEnv; iEnv *= iCoeff;   // warmth never quite leaves
        float pmod = index * ie * m;
        float nz = 0.f;
        if (kEnv > 1e-5f) {
            const float k = sin01(pk); pk += double(kHz) / fs; wrap(pk);
            pmod += click * 5.f * kEnv * k;
            nz = clickNoise.process(noise.bi()).hp * click * 0.35f * kEnv;
            kEnv *= kCoeff;
        }
        float y = sin01(pc + double(pmod * kInv2Pi));
        pc += double(hz) / fs; wrap(pc);
        if (sat > 0.01f) y = fastTanh(y * (1.f + sat)) * satNorm;
        if (hold > 0) --hold; else aEnv *= aCoeff;
        float x = (y * aEnv + nz) * amp;
        if (!applyFade(x)) return 0.f;
        if (aEnv < 1e-5f && kEnv < 1e-5f) active = false;
        return x;
    }
};

struct FmKickCore11 : FmBodyBase11 {
    enum { Tune, Punch, PunchTime, Click, Warmth, Grit, Hold, Decay, NumParams };
    void start(float vel, const float* p, float drift, Rng& rng) {
        begin(vel, p[Tune], p[Punch], p[PunchTime], p[Click], p[Warmth], 1.f, p[Grit], p[Hold], p[Decay], drift, rng);
    }
};

struct FmTomCore11 : FmBodyBase11 {
    enum { Tune, Punch, Skin, Ring, Click, Grit, Hold, Decay, NumParams };
    void start(float vel, const float* p, float drift, Rng& rng) {
        static const float rings[] = { 1.f, 1.5f, 2.f, 2.76f, 3.5f };   // round, hollow, octave, metallic
        begin(vel, p[Tune], p[Punch], 28.f, p[Click], p[Skin], pickRatio(rings, 5, p[Ring]), p[Grit], p[Hold], p[Decay], drift, rng);
    }
};

struct FmSnareCore11 : CoreBase {
    enum { Tune, Head, Body, Snap, SnapTone, Crack, BodyDecay, SnapDecay, NumParams };

    double p1 = 0.0, p2 = 0.0, pm = 0.0, pn = 0.0;
    float baseHz = 180.f, hr = 1.5f, sweep = 0.f, pEnv = 0.f, pCoeff = 0.f;
    float index = 0.f, iEnv = 0.f, iCoeff = 0.f;
    float e1 = 0.f, c1 = 0.f, e2 = 0.f, c2 = 0.f, body = 0.f;
    float snap = 0.f, sEnv = 0.f, sCoeff = 0.f, sRise = 0.f, sRiseStep = 0.f, nPrev = 0.f, follow = 0.f, fCoeff = 0.f;
    float crack = 0.f, kEnv = 0.f, kCoeff = 0.f;
    int onset = 0;
    Svf wires, sizzle, crackF;

    void setSampleRate(double r) { fs = r; wires.setSampleRate(r); sizzle.setSampleRate(r); crackF.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        static const float heads[] = { 1.f, 1.41f, 1.59f, 2.14f, 2.76f };   // round to rattly
        baseHz = p[Tune] * semis(rng.bi() * 0.06f * drift);
        hr = pickRatio(heads, 5, p[Head]);
        sweep = 6.f * (0.6f + 0.4f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(0.007, fs);
        index = (0.3f + p[Head] * 2.2f) * (0.7f + 0.3f * vel);
        const float dv = 1.f + rng.bi() * 0.04f * drift;
        iEnv = 1.f; iCoeff = coeffForTau(std::max(0.008, p[BodyDecay] * 0.0004), fs);
        e1 = e2 = 1.f;
        c1 = coeffFor60dB(p[BodyDecay] * dv, fs); c2 = coeffFor60dB(p[BodyDecay] * 0.6f * dv, fs);
        body = p[Body];
        const float tone = 1500.f * std::exp2(p[SnapTone] * 3.f);
        wires.reset(); wires.set(std::min(tone, 15000.f), 0.35f);
        sizzle.reset(); sizzle.set(std::min(tone * 2.f, 16000.f), 0.1f);
        snap = p[Snap] * (0.6f + 0.4f * vel);
        sEnv = 1.f; sCoeff = coeffFor60dB(p[SnapDecay] * dv, fs);
        onset = int(0.001 * fs); sRise = 0.f; sRiseStep = float(1.0 / (0.003 * fs));
        follow = 0.f; fCoeff = coeffForTau(0.0015, fs); nPrev = 0.f;
        crack = p[Crack] * (0.5f + 0.5f * vel);
        crackF.reset(); crackF.set(5500.f, 0.25f);
        kEnv = 1.f; kCoeff = coeffForTau(0.0011, fs);
        p1 = p2 = pm = pn = 0.0;
        amp = velAmp(vel) * 0.9f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float hz = baseHz;
        if (pEnv > 1e-5f) { hz *= semis(sweep * pEnv); pEnv *= pCoeff; }
        hz *= pitchMul;
        const float m = sin01(pm); pm += double(hz * (1.f + hr)) / fs; wrap(pm);
        const float im = index * (0.15f + 0.85f * iEnv) * m * kInv2Pi; iEnv *= iCoeff;
        const float h = 0.62f * sin01(p1 + im) * e1 + 0.42f * sin01(p2 + im * 0.7f) * e2;
        p1 += double(hz) / fs; wrap(p1);
        p2 += double(hz * hr) / fs; wrap(p2);
        e1 *= c1; e2 *= c2;

        // wires: white noise blended with a chaotic FM operator (the grainy "DX" texture)
        const float wn = sin01(pn + double(1.9f * nPrev * kInv2Pi)); nPrev = wn;
        pn += double(baseHz * 5.3f) / fs; wrap(pn);
        const float src = 0.6f * noise.bi() + 0.4f * wn;
        float n = 0.f;
        if (onset > 0) --onset;
        else {
            if (sRise < 1.f) sRise = std::min(1.f, sRise + sRiseStep);
            follow += (std::fabs(h) - follow) * (1.f - fCoeff);
            const float slap = 0.6f + 0.4f * std::min(1.f, follow * 3.2f) * 1.6f;
            n = (wires.process(src).bp * 1.15f + 0.45f * sizzle.process(src).hp) * sEnv * sRise * snap * slap * 1.3f;
            sEnv *= sCoeff;
        }
        float k = 0.f;
        if (kEnv > 1e-5f) { const auto c = crackF.process(noise.bi()); k = (c.bp * 2.2f + c.hp) * kEnv * crack; kEnv *= kCoeff; }
        float x = (h * body * 1.2f + n + k) * amp;
        if (!applyFade(x)) return 0.f;
        if (e1 < 1e-6f && sEnv < 1e-6f && onset <= 0) active = false;
        return x;
    }
};

struct FmClapCore11 : CoreBase {
    enum { Tone, Spread, Bursts, Grit, Body, Snap, Tail, TailLevel, NumParams };

    double pn = 0.0, pc = 0.0, pb = 0.0;
    float tone = 1200.f, grit = 0.f, nPrev = 0.f, fb = 1.2f, idx = 3.f;
    float bEnv = 0.f, bCoeff = 0.f, tEnv = 0.f, tCoeff = 0.f, tailLevel = 0.f;
    int bursts = 4, burst = 0, gap = 0, untilNext = 0;
    float body = 0.f, yEnv = 0.f, yCoeff = 0.f, yPitch = 0.f, yPCoeff = 0.f;
    Svf band, low;

    void setSampleRate(double r) { fs = r; band.setSampleRate(r); low.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        tone = p[Tone] * semis(rng.bi() * 0.3f * drift);
        grit = p[Grit];
        fb = 1.1f + grit * 0.8f; idx = 2.f + grit * 5.f;
        band.reset(); band.set(tone, 0.45f);
        low.reset(); low.set(tone * 0.45f, 0.1f);
        bursts = std::clamp(int(std::lround(p[Bursts])), 1, 8);
        gap = int(p[Spread] * 0.001f * float(fs) * (1.f + rng.bi() * 0.1f * drift));
        burst = 0; untilNext = gap;
        bEnv = 1.f; bCoeff = coeffForTau(std::max(0.5f, p[Snap]) * 0.001, fs);
        tailLevel = p[TailLevel]; tEnv = bursts == 1 ? tailLevel : 0.f;
        tCoeff = coeffFor60dB(p[Tail], fs);
        body = p[Body]; yEnv = 1.f; yCoeff = coeffForTau(0.035, fs); yPitch = 1.f; yPCoeff = coeffForTau(0.01, fs);
        pn = pc = pb = 0.0; nPrev = 0.f;
        amp = velAmp(vel) * 1.1f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        // the next burst (the last one hands over to the tail)
        if (burst < bursts - 1 && --untilNext <= 0) {
            ++burst; untilNext = gap; bEnv = 1.f;
            if (burst == bursts - 1) tEnv = tailLevel;
        }
        const float n = sin01(pn + double(fb * nPrev * kInv2Pi)); nPrev = n;
        pn += double(tone * 1.73f * pitchMul) / fs; wrap(pn);
        const float fmNoise = sin01(pc + double(idx * n * kInv2Pi));
        pc += double(tone * pitchMul) / fs; wrap(pc);
        const float src = (1.f - 0.6f * grit) * noise.bi() + (0.4f + 0.6f * grit) * fmNoise;
        const float b = band.process(src).bp * 1.6f + low.process(src).hp * 0.3f;
        const float env = std::max(bEnv, tEnv);
        bEnv *= bCoeff; tEnv *= tCoeff;
        float y = 0.f;
        if (body > 0.f && yEnv > 1e-5f) {
            const float hz = tone * 0.22f * (1.f + yPitch);
            y = sin01(pb) * yEnv * body * 0.8f; pb += double(hz * pitchMul) / fs; wrap(pb);
            yEnv *= yCoeff; yPitch *= yPCoeff;
        }
        float x = (b * env + y) * amp;
        if (!applyFade(x)) return 0.f;
        if (burst >= bursts - 1 && env < 1e-5f && yEnv < 1e-4f) active = false;
        return x;
    }
};

struct FmPercCore11 : CoreBase {
    enum { Tune, Interval, Metal, Bright, Wood, Click, Drop, Decay, NumParams };

    double p1 = 0.0, p2 = 0.0, pm = 0.0;
    float baseHz = 500.f, interval = 1.48f, mratio = 1.f, index = 0.f, iEnv = 0.f, iCoeff = 0.f;
    float drop = 0.f, pEnv = 0.f, pCoeff = 0.f;
    float wood = 0.f, wEnv = 0.f, wCoeff = 0.f, click = 0.f, kEnv = 0.f, kCoeff = 0.f;
    float eFast = 0.f, cFast = 0.f, eSlow = 0.f, cSlow = 0.f;
    Svf knock, clickF;

    void setSampleRate(double r) { fs = r; knock.setSampleRate(r); clickF.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        static const float mods[] = { 1.f, 2.f, 3.5f, 5.19f };   // woody to metallic
        baseHz = p[Tune] * semis(rng.bi() * 0.05f * drift);
        interval = p[Interval];
        mratio = pickRatio(mods, 4, p[Metal]);
        index = (0.2f + p[Bright] * 3.8f) * (0.7f + 0.3f * vel);
        iEnv = 1.f; iCoeff = coeffForTau(std::max(0.004, p[Decay] * 0.0004), fs);
        drop = p[Drop]; pEnv = 1.f; pCoeff = coeffForTau(0.006, fs);
        wood = p[Wood]; wEnv = 1.f; wCoeff = coeffForTau(0.012, fs);
        knock.reset(); knock.set(std::min(baseHz * 1.1f, 9000.f), 0.85f);
        click = p[Click] * (0.5f + 0.5f * vel); kEnv = 1.f; kCoeff = coeffForTau(0.0008, fs);
        clickF.reset(); clickF.set(6000.f, 0.2f);
        eFast = 0.35f; cFast = coeffForTau(0.005, fs);
        eSlow = 0.65f; cSlow = coeffFor60dB(p[Decay] * (1.f + rng.bi() * 0.03f * drift), fs);
        p1 = p2 = pm = 0.0;
        amp = velAmp(vel) * 0.9f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        float hz = baseHz;
        if (pEnv > 1e-5f && drop > 0.f) { hz *= semis(drop * pEnv); pEnv *= pCoeff; }
        hz *= pitchMul;
        const float m = sin01(pm); pm += double(hz * mratio) / fs; wrap(pm);
        const float im = index * (0.2f + 0.8f * iEnv) * m * kInv2Pi; iEnv *= iCoeff;
        const float tones = 0.55f * sin01(p1 + im) + 0.45f * sin01(p2 + im * 0.8f);
        p1 += double(hz) / fs; wrap(p1);
        p2 += double(hz * interval) / fs; wrap(p2);
        const float env = eFast + eSlow; eFast *= cFast; eSlow *= cSlow;
        const float nz = noise.bi();
        float y = tones * env;
        if (wEnv > 1e-5f) { y += knock.process(nz).bp * wood * 2.5f * wEnv; wEnv *= wCoeff; }
        if (kEnv > 1e-5f) { y += clickF.process(nz).hp * click * kEnv; kEnv *= kCoeff; }
        float x = y * amp;
        if (!applyFade(x)) return 0.f;
        if (env < 1e-5f && wEnv < 1e-5f) active = false;
        return x;
    }
};

} // namespace drums::legacy

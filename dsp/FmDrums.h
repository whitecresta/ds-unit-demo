#pragma once
// The FM machine, voiced per drum. Each track gets an FM design built for its
// job behind eight knobs named in drum terms. The operators never show.
//
// The skin drums (kick, toms, snare) follow how FM drums are built on the
// Elektron machines and in Chowning's original FM drum: a drum is a burst
// that collapses into a tone.
//   - Body: the FM index starts high at the hit and falls to zero within
//     tens of milliseconds (Body Time), the modulator sweeping down as it
//     goes, leaving close to a sine, which the ear hears as the drum's resonance
//   - the attack is noise, not a tone: an operator driven into chaos by
//     feedback, band-passed, with its own fast envelope (Click, Crack)
//   - the pitch falls with the loudness, as a struck skin's tension does,
//     on top of the fast punch sweep
//   - harder hits give a bigger burst, more attack noise and more glide
// Ratios still come from sets known to work, moved through smoothly.
//
// Cores follow the same interface as Cores.h and run at the voice's
// oversampled rate.

#include "Cores.h"

#include <array>

namespace drums {

// sin01 (the table sine) lives in Common.h, shared with the analogue cores.
constexpr float kInv2Pi = 0.15915494309189535f;

// Moves smoothly through a set of good ratios (interpolating in pitch).
inline float pickRatio(const float* set, int n, float x) {
    const float p = std::clamp(x, 0.f, 1.f) * float(n - 1);
    const int i = std::min(n - 2, int(p));
    const float f = p - float(i);
    return std::exp2((1.f - f) * std::log2(set[i]) + f * std::log2(set[i + 1]));
}

inline void wrap(double& ph) { if (ph >= 1.0) ph -= std::floor(ph); }

// The attack of a hit: an operator with so much feedback that it turns to
// noise (the DX7 and Digitone trick), mixed with white noise, band-passed,
// with a near-instant envelope.
struct FmTransient {
    double ph = 0.0, fs = 192000.0;
    float prev = 0.f, level = 0.f, env = 0.f, coeff = 0.f, hz = 3000.f;
    int hold = 0;
    Svf bp;
    void setSampleRate(double r) { fs = r; bp.setSampleRate(r); }
    void start(float lvl, float centreHz, float tauMs, float q = 0.3f) {
        level = lvl; env = 1.f; coeff = coeffForTau(std::max(0.2f, tauMs) * 0.001, fs);
        hold = int(0.0004 * fs);
        hz = centreHz * 0.83f; ph = 0.0; prev = 0.f;
        bp.reset(); bp.set(std::min(centreHz, 16000.f), q);
    }
    float tick(float white) {
        if (env < 1e-5f || level <= 0.f) return 0.f;
        const float op = sin01(ph + double(2.4f * prev * kInv2Pi)); prev = op;
        ph += double(hz) / fs; if (ph >= 1.0) ph -= std::floor(ph);
        const float y = bp.process(0.55f * op + 0.6f * white).bp * env * level * 1.6f;
        if (hold > 0) --hold; else env *= coeff;
        return y;
    }
};

// --------------------------------------------------------------------------
// Kick and toms: a carrier whose FM burst (Body) collapses within Body Time,
// leaving a near-sine; a punch sweep plus a glide tied to the loudness; a
// feedback-noise click; and drive.
struct FmSkinBase : CoreBase {
    double pc = 0.0, pm = 0.0;
    float baseHz = 50.f, punch = 0.f, pEnv = 0.f, pCoeff = 0.f, glide = 0.f, ratio = 1.f;
    float index = 0.f, iEnv = 0.f, iCoeff = 0.f, modSweep = 12.f, prev = 0.f;
    float sat = 0.f, satNorm = 1.f;
    float aEnv = 0.f, aCoeff = 0.f; int hold = 0;
    FmTransient click;

    void setSampleRate(double r) { fs = r; click.setSampleRate(r); }

    void begin(float vel, float tune, float punchSemis, float punchMs, float clk, float body, float bodyMs, float rat,
               float drive, float glideSemis, float holdMs, float decayMs, float drift, Rng& rng) {
        baseHz = tune * semis(rng.bi() * 0.06f * drift);
        punch = punchSemis * (0.75f + 0.25f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(std::max(1.f, punchMs) * 0.001, fs);
        glide = glideSemis * (0.4f + 0.6f * vel);            // harder hits stretch the skin further
        ratio = rat;
        index = body * body * 14.f * (0.45f + 0.55f * vel);   // the burst: up to Chowning's territory
        iEnv = 1.f; iCoeff = coeffForTau(std::max(1.f, bodyMs) * 0.001, fs);
        sat = drive * 3.f; satNorm = sat > 0.01f ? 1.f / fastTanh(1.f + sat) : 1.f;
        click.start(clk * (0.4f + 0.6f * vel), 2400.f + tune * 12.f, 1.2f + 1.5f * (1.f - vel));
        hold = int(std::max(0.f, holdMs) * 0.001f * float(fs));
        aEnv = 1.f; aCoeff = coeffFor60dB(std::max(10.f, decayMs * (1.f + rng.bi() * 0.03f * drift)), fs);
        pc = pm = 0.0; prev = 0.f;
        amp = velAmp(vel) * 1.08f;   // a clean body has less energy than a buzzy one: keep the level
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        // pitch: the fast punch, then the skin's glide down as it quietens
        const float st = punch * pEnv + glide * aEnv;
        pEnv *= pCoeff;
        const float hz = baseHz * semis(st) * pitchMul;
        float pmod = 0.f;
        if (iEnv > 1e-4f) {
            const float m = sin01(pm + double(1.2f * iEnv * prev * kInv2Pi));   // gritty only while the burst lasts
            prev = 0.5f * (m + prev);
            pm += double(hz * ratio * semis(modSweep * iEnv)) / fs; wrap(pm);   // the modulator chirps down
            pmod = index * iEnv * m;
            iEnv *= iCoeff;
        }
        float y = sin01(pc + double(pmod * kInv2Pi));
        pc += double(hz) / fs; wrap(pc);
        if (sat > 0.01f) y = fastTanh(y * (1.f + sat)) * satNorm;
        if (hold > 0) --hold; else aEnv *= aCoeff;
        float x = (y * aEnv + click.tick(noise.bi())) * amp;
        if (!applyFade(x)) return 0.f;
        if (aEnv < 1e-5f && click.env < 1e-5f) active = false;
        return x;
    }
};

struct FmKickCore : FmSkinBase {
    enum { Tune, Punch, PunchTime, Click, Body, BodyTime, Grit, Decay, NumParams };
    void start(float vel, const float* p, float drift, Rng& rng) {
        begin(vel, p[Tune], p[Punch], p[PunchTime], p[Click], p[Body], p[BodyTime], 1.f, p[Grit], 1.5f, 0.f, p[Decay], drift, rng);
    }
};

struct FmTomCore : FmSkinBase {
    enum { Tune, Punch, Body, BodyTime, Ring, Click, Glide, Decay, NumParams };
    void start(float vel, const float* p, float drift, Rng& rng) {
        static const float rings[] = { 1.f, 1.5f, 2.f, 2.76f, 3.5f };   // round, hollow, octave, metallic
        begin(vel, p[Tune], p[Punch], 22.f, p[Click], p[Body], p[BodyTime], pickRatio(rings, 5, p[Ring]), 0.f,
              p[Glide], 0.f, p[Decay], drift, rng);
    }
};
// --------------------------------------------------------------------------
// Snare: a two-mode head that gets a short FM burst (Head sets its character
// and how big the burst is), the upper mode dying twice as fast; band-limited
// noise wires that start just after the hit and rattle with the head; and a
// feedback-noise stick crack. Harder hits are brighter and noisier.
struct FmSnareCore : CoreBase {
    enum { Tune, Head, Body, Snap, SnapTone, Crack, BodyDecay, SnapDecay, NumParams };

    double p1 = 0.0, p2 = 0.0, pm = 0.0, pn = 0.0;
    float baseHz = 180.f, hr = 1.5f, sweep = 0.f, pEnv = 0.f, pCoeff = 0.f, glide = 0.f;
    float index = 0.f, iEnv = 0.f, iCoeff = 0.f, mPrev = 0.f;
    float e1 = 0.f, c1 = 0.f, e2 = 0.f, c2 = 0.f, body = 0.f;
    float snap = 0.f, sEnv = 0.f, sCoeff = 0.f, sRise = 0.f, sRiseStep = 0.f, nPrev = 0.f, follow = 0.f, fCoeff = 0.f;
    int onset = 0;
    Svf wires, sizzle;
    FmTransient crack;

    void setSampleRate(double r) { fs = r; wires.setSampleRate(r); sizzle.setSampleRate(r); crack.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        static const float heads[] = { 1.f, 1.41f, 1.59f, 2.14f, 2.76f };   // round to rattly
        baseHz = p[Tune] * semis(rng.bi() * 0.06f * drift);
        hr = pickRatio(heads, 5, p[Head]);
        sweep = 7.f * (0.5f + 0.5f * vel);
        pEnv = 1.f; pCoeff = coeffForTau(0.006, fs);
        glide = 1.2f * (0.4f + 0.6f * vel);
        index = (1.5f + p[Head] * 8.f) * (0.45f + 0.55f * vel);
        iEnv = 1.f; iCoeff = coeffForTau(0.004 + 0.012 * p[Head], fs);
        const float dv = 1.f + rng.bi() * 0.04f * drift;
        e1 = e2 = 1.f;
        c1 = coeffFor60dB(p[BodyDecay] * dv, fs); c2 = coeffFor60dB(p[BodyDecay] * 0.45f * dv, fs);
        body = p[Body];
        const float tone = 1300.f * std::exp2(p[SnapTone] * 3.f + 0.6f * (vel - 0.75f));
        wires.reset(); wires.set(std::min(tone, 15000.f), 0.35f);
        sizzle.reset(); sizzle.set(std::min(tone * 2.f, 16000.f), 0.1f);
        snap = p[Snap] * (0.55f + 0.45f * vel);
        sEnv = 1.f; sCoeff = coeffFor60dB(p[SnapDecay] * dv, fs);
        onset = int(0.001 * fs); sRise = 0.f; sRiseStep = float(1.0 / (0.003 * fs));
        follow = 0.f; fCoeff = coeffForTau(0.0015, fs); nPrev = 0.f; mPrev = 0.f;
        crack.start(p[Crack] * (0.4f + 0.6f * vel), 4200.f + 1500.f * vel, 1.f, 0.25f);
        p1 = p2 = pm = pn = 0.0;
        amp = velAmp(vel) * 0.9f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        const float hz = baseHz * semis(sweep * pEnv + glide * e1) * pitchMul;
        pEnv *= pCoeff;
        float im = 0.f;
        if (iEnv > 1e-4f) {
            const float m = sin01(pm + double(0.9f * iEnv * mPrev * kInv2Pi)); mPrev = m;
            pm += double(hz * (1.f + hr) * semis(12.f * iEnv)) / fs; wrap(pm);
            im = index * iEnv * m * kInv2Pi;
            iEnv *= iCoeff;
        }
        const float h = 0.66f * sin01(p1 + im) * e1 + 0.4f * sin01(p2 + im * 0.7f) * e2;
        p1 += double(hz) / fs; wrap(p1);
        p2 += double(hz * hr) / fs; wrap(p2);
        e1 *= c1; e2 *= c2;

        // wires: band-limited noise, a little FM grain in it
        const float white = noise.bi();
        const float wn = sin01(pn + double(1.9f * nPrev * kInv2Pi)); nPrev = wn;
        pn += double(baseHz * 5.3f) / fs; wrap(pn);
        const float src = 0.75f * white + 0.25f * wn;
        float n = 0.f;
        if (onset > 0) --onset;
        else {
            if (sRise < 1.f) sRise = std::min(1.f, sRise + sRiseStep);
            follow += (std::fabs(h) - follow) * (1.f - fCoeff);
            const float slap = 0.6f + 0.4f * std::min(1.f, follow * 3.2f) * 1.6f;
            n = (wires.process(src).bp * 1.15f + 0.45f * sizzle.process(src).hp) * sEnv * sRise * snap * slap * 1.3f;
            sEnv *= sCoeff;
        }
        float x = (h * body * 1.2f + n + crack.tick(white)) * amp;
        if (!applyFade(x)) return 0.f;
        if (e1 < 1e-6f && sEnv < 1e-6f && onset <= 0) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// Hats and cymbal: three carrier/modulator pairs at clashing ratios. Metal
// moves through four ratio sets (808-like, tight, bell, trashy).
struct FmMetalCore : CoreBase {
    enum { Tune, Metal, Bright, Noise, Spread, Tone, Shimmer, Decay, NumParams };

    std::array<double, 3> pc {}, pm {};
    std::array<float, 3> cr {}, mr {}, prev {};
    float baseHz = 400.f, index = 0.f, iEnv = 0.f, iCoeff = 0.f, fb = 0.f, noiseAmt = 0.f, shimmer = 0.f;
    float eFast = 0.f, cFast = 0.f, eSlow = 0.f, cSlow = 0.f;
    double wob = 0.0;
    Svf hp1, hp2;
    FmTransient tick_;

    void setSampleRate(double r) { fs = r; hp1.setSampleRate(r); hp2.setSampleRate(r); tick_.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        // carrier and modulator ratios for each of the four sets
        static const float sets[4][6] = {
            { 1.f, 1.80f, 2.63f,   1.483f, 2.546f, 3.897f },   // 808-like (from its six square waves)
            { 1.f, 1.73f, 2.42f,   1.414f, 2.83f,  3.61f  },   // tight
            { 1.f, 1.5f,  2.76f,   3.5f,   5.25f,  1.41f  },   // bell
            { 1.f, 1.37f, 2.13f,   2.31f,  3.17f,  4.89f  },   // trashy
        };
        const float x = std::clamp(p[Metal], 0.f, 1.f) * 3.f;
        const int s = std::min(2, int(x));
        const float f = x - float(s);
        const float spread = p[Spread] * 0.03f;
        for (size_t i = 0; i < 3; ++i) {
            const float c = std::exp2((1.f - f) * std::log2(sets[s][i]) + f * std::log2(sets[s + 1][i]));
            const float m = std::exp2((1.f - f) * std::log2(sets[s][i + 3]) + f * std::log2(sets[s + 1][i + 3]));
            const float d = 1.f + spread * (float(i) - 1.f) + rng.bi() * 0.002f * drift;
            cr[i] = c * d; mr[i] = m * d;
            pc[i] = rng.uni(); pm[i] = rng.uni(); prev[i] = 0.f;   // free-running, like analog oscillators
        }
        baseHz = p[Tune] * semis(rng.bi() * 0.04f * drift);
        const float trash = std::clamp((p[Metal] - 0.66f) / 0.34f, 0.f, 1.f);
        fb = trash * 1.1f;
        index = (0.4f + p[Bright] * 4.6f) * (0.75f + 0.25f * vel);
        shimmer = p[Shimmer];
        iEnv = 1.f; iCoeff = coeffForTau(std::max(0.004, p[Decay] * 0.001 * (0.12 + 0.88 * shimmer) * 0.4), fs);
        noiseAmt = p[Noise];
        const float cut = 1500.f * std::exp2(p[Tone] * 2.4f);
        hp1.reset(); hp2.reset(); hp1.set(cut, 0.15f); hp2.set(cut * 0.8f, 0.1f);
        eFast = 0.45f; cFast = coeffForTau(0.006, fs);
        eSlow = 0.55f; cSlow = coeffFor60dB(p[Decay] * (1.f + rng.bi() * 0.04f * drift), fs);
        wob = 0.0;
        tick_.start((0.15f + 0.35f * p[Bright]) * vel, 8000.f, 0.6f, 0.2f);
        amp = velAmp(vel) * 2.8f;
        resetFade(); active = true;
    }

    float tick() {
        if (!active) return 0.f;
        const float hz = baseHz * pitchMul;
        const float w = 1.f + shimmer * 0.25f * sin01(wob); wob += 6.3 / fs;
        const float ie = index * (0.25f + 0.75f * iEnv) * w; iEnv *= iCoeff;
        float y = 0.f;
        for (size_t i = 0; i < 3; ++i) {
            const float m = sin01(pm[i] + double(fb * prev[i] * kInv2Pi)); prev[i] = m;
            pm[i] += double(hz * mr[i]) / fs; wrap(pm[i]);
            y += sin01(pc[i] + double(ie * m * kInv2Pi));
            pc[i] += double(hz * cr[i]) / fs; wrap(pc[i]);
        }
        y = y * 0.4f * (1.f - 0.5f * noiseAmt) + noise.bi() * noiseAmt * 0.6f;
        y = hp2.process(hp1.process(y).hp).hp + tick_.tick(noise.bi()) * 0.5f;
        const float env = eFast + eSlow;
        eFast *= cFast; eSlow *= cSlow;
        float x = y * env * amp;
        if (!applyFade(x)) return 0.f;
        if (env < 1e-5f) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// Clap: bursts of FM-grained noise, a tail, and an optional tonal thwack.
struct FmClapCore : CoreBase {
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
            const float burst = 3.f * yPitch * sin01(pb * 1.41);   // a thwack, not a tone
            y = sin01(pb + double(burst * kInv2Pi)) * yEnv * body * 0.8f; pb += double(hz * pitchMul) / fs; wrap(pb);
            yEnv *= yCoeff; yPitch *= yPCoeff;
        }
        float x = (b * env + y) * amp;
        if (!applyFade(x)) return 0.f;
        if (burst >= bursts - 1 && env < 1e-5f && yEnv < 1e-4f) active = false;
        return x;
    }
};

// --------------------------------------------------------------------------
// Rim and cowbell: two tuned tones (Interval apart) whose modulator moves
// from woody to metallic, a resonant knock, a click and a small pitch drop.
struct FmPercCore : CoreBase {
    enum { Tune, Interval, Metal, Bright, Wood, Click, Drop, Decay, NumParams };

    double p1 = 0.0, p2 = 0.0, pm = 0.0;
    float baseHz = 500.f, interval = 1.48f, mratio = 1.f, index = 0.f, iEnv = 0.f, iCoeff = 0.f;
    float drop = 0.f, pEnv = 0.f, pCoeff = 0.f;
    float wood = 0.f, wEnv = 0.f, wCoeff = 0.f, iFloor = 0.f;
    float eFast = 0.f, cFast = 0.f, eSlow = 0.f, cSlow = 0.f;
    Svf knock;
    FmTransient click;

    void setSampleRate(double r) { fs = r; knock.setSampleRate(r); click.setSampleRate(r); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        static const float mods[] = { 1.f, 2.f, 3.5f, 5.19f };   // woody to metallic
        baseHz = p[Tune] * semis(rng.bi() * 0.05f * drift);
        interval = p[Interval];
        mratio = pickRatio(mods, 4, p[Metal]);
        // wood: a short FM burst that dies to nothing; metal: brightness that rings on
        const float metal = std::clamp(p[Metal], 0.f, 1.f);
        index = (0.3f + p[Bright] * 6.f) * (0.5f + 0.5f * vel);
        iFloor = 0.55f * metal * metal;
        iEnv = 1.f; iCoeff = coeffForTau(0.003 + metal * std::max(0.0, p[Decay] * 0.0004), fs);
        drop = p[Drop]; pEnv = 1.f; pCoeff = coeffForTau(0.006, fs);
        wood = p[Wood]; wEnv = 1.f; wCoeff = coeffForTau(0.012, fs);
        knock.reset(); knock.set(std::min(baseHz * 1.1f, 9000.f), 0.85f);
        click.start(p[Click] * (0.4f + 0.6f * vel), 5000.f, 0.7f, 0.25f);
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
        const float im = index * (iFloor + (1.f - iFloor) * iEnv) * m * kInv2Pi; iEnv *= iCoeff;
        const float tones = 0.55f * sin01(p1 + im) + 0.45f * sin01(p2 + im * 0.8f);
        p1 += double(hz) / fs; wrap(p1);
        p2 += double(hz * interval) / fs; wrap(p2);
        const float env = eFast + eSlow; eFast *= cFast; eSlow *= cSlow;
        const float nz = noise.bi();
        float y = tones * env;
        if (wEnv > 1e-5f) { y += knock.process(nz).bp * wood * 2.5f * wEnv; wEnv *= wCoeff; }
        y += click.tick(nz) * 0.8f;
        float x = y * amp;
        if (!applyFade(x)) return 0.f;
        if (env < 1e-5f && wEnv < 1e-5f) active = false;
        return x;
    }
};

} // namespace drums

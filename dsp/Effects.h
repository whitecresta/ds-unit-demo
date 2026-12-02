#pragma once
// Shared effects: delay, reverb and chorus (send effects), compressor and
// kick ducker (master). Allocation happens only in prepare().

#include "Common.h"
#include "Loudness.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace drums {

inline float dbToGain(float db) { return std::pow(10.f, db / 20.f); }

struct OnePole {
    float a = 0.f, z = 0.f;
    void setCutoff(float hz, double fs) { a = std::exp(-kTwoPi * std::clamp(hz, 5.f, float(fs * 0.45)) / float(fs)); }
    float lp(float x) { z = x + a * (z - x); return z; }
    float hp(float x) { return x - lp(x); }
    void reset() { z = 0.f; }
};

// Circular buffer with fractional (linear-interpolated) reads.
class DelayLine {
public:
    void init(int maxSamples) {
        int n = 1; while (n < maxSamples + 4) n <<= 1;
        buf.assign(size_t(n), 0.f); mask = n - 1; w = 0;
    }
    void clear() { std::fill(buf.begin(), buf.end(), 0.f); }
    // delay >= 1 sample; read before push
    float read(float delay) const {
        delay = std::clamp(delay, 1.f, float(mask - 2));
        const int i = int(delay);
        const float f = delay - float(i);
        const float s0 = buf[size_t((w - i) & mask)], s1 = buf[size_t((w - i - 1) & mask)];
        return s0 + f * (s1 - s0);
    }
    void push(float x) { buf[size_t(w)] = x; w = (w + 1) & mask; }
    // 4-point Hermite read (v0.23): no high-frequency loss and less noise while the delay moves
    float readHermite(float delay) const {
        delay = std::clamp(delay, 2.f, float(mask - 3));
        const int i = int(delay);
        const float f = delay - float(i);
        const float xm1 = buf[size_t((w - i + 1) & mask)], x0 = buf[size_t((w - i) & mask)];
        const float x1 = buf[size_t((w - i - 1) & mask)], x2 = buf[size_t((w - i - 2) & mask)];
        const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
    // the nearest sample, as the first digital reverbs read their modulated lines
    float readNearest(float delay) const {
        delay = std::clamp(delay, 1.f, float(mask - 2));
        return buf[size_t((w - int(delay + 0.5f)) & mask)];
    }
private:
    std::vector<float> buf { 0.f, 0.f };
    int mask = 1, w = 0;
};

// Schroeder allpass for reverb diffusion.
class Allpass {
public:
    void init(int len) { buf.assign(size_t(std::max(1, len)), 0.f); i = 0; }
    void clear() { std::fill(buf.begin(), buf.end(), 0.f); }
    float process(float x, float g) {
        const float d = buf[i];
        const float y = -g * x + d;
        buf[i] = x + g * y;
        if (++i >= buf.size()) i = 0;
        return y;
    }
private:
    std::vector<float> buf { 0.f };
    size_t i = 0;
};

// --------------------------------------------------------------------------
// Tempo-synced stereo delay with ping-pong and filtered, saturating feedback.
class StereoDelay {
public:
    void prepare(double sr) {
        fs = sr;
        L.init(int(sr * 4.0)); R.init(int(sr * 4.0));
        hpL.reset(); hpR.reset(); lpL.reset(); lpR.reset();
        smoothK = 1.f - std::exp(-1.f / float(0.08 * sr));
        current = target;
    }
    void clear() { L.clear(); R.clear(); hpL.reset(); hpR.reset(); lpL.reset(); lpR.reset(); }   // no allocation
    void set(float timeSec, float feedback, float pingPong, float hpHz, float lpHz) {
        target = std::clamp(timeSec, 0.005f, 3.9f) * float(fs);
        fb = std::clamp(feedback, 0.f, 1.f);
        pp = std::clamp(pingPong, 0.f, 1.f);
        hpL.setCutoff(hpHz, fs); hpR.setCutoff(hpHz, fs);
        lpL.setCutoff(lpHz, fs); lpR.setCutoff(lpHz, fs);
    }
    void process(float inL, float inR, float& outL, float& outR) {
        current += (target - current) * smoothK;           // glides when the time changes
        const float yl = L.read(current), yr = R.read(current);
        const float fl = lpL.lp(hpL.hp(yl)), fr = lpR.lp(hpR.hp(yr));
        const float xl = (1.f - pp) * fl + pp * fr;          // ping-pong: feedback crosses sides
        const float xr = (1.f - pp) * fr + pp * fl;
        const float mono = 0.5f * (inL + inR);
        const float wl = inL * (1.f - pp) + mono * pp;       // ping-pong starts on the left
        const float wr = inR * (1.f - pp);
        L.push(wl + std::tanh(fb * xl));
        R.push(wr + std::tanh(fb * xr));
        outL = yl; outR = yr;
    }
private:
    double fs = 48000.0;
    DelayLine L, R;
    OnePole hpL, hpR, lpL, lpR;
    float target = 12000.f, current = 12000.f, smoothK = 0.001f, fb = 0.4f, pp = 0.5f;
};

// --------------------------------------------------------------------------
// Age (v0.23): the first digital effects units. Up to the middle, coarser and
// coarser gain-ranging converters (14 bits down to 8; their range follows the
// level, slowly, so decaying tails get grainy); past it, a lower
// internal sampling rate and less bandwidth (12 kHz down to 5 kHz, slightly
// aliased). At zero it does nothing. Two channels in, two out.
class AgeStage {
public:
    void prepare(double sr) {
        fs = sr;
        envRel = std::exp(-1.f / (0.3f * float(sr)));
        for (auto& f : lp) f.reset();
        for (auto& e : envIn) e = 0.f;
        for (auto& e : envOut) e = 0.f;
        set(age);
    }
    void set(float a) {
        age = std::clamp(a, 0.f, 1.f);
        dark = std::max(0.f, age - 0.5f) * 2.f;
        const float bw = 12000.f * std::exp2(-1.263f * dark);
        for (auto& f : lp) f.setCutoff(bw, fs);
        holdInc = float((32000.0 - 12000.0 * dark) / fs);
        steps = std::exp2(13.f - 12.f * std::min(age, 0.5f));   // 2^(bits - 1)
    }
    bool active() const { return age > 0.f; }
    float amount() const { return age; }
    // the nearest-sample reads of modulated lines, as the early units did: how much
    float grain() const { return std::min(1.f, age * 2.f) * 0.8f; }
    float in(float x, int ch) {
        const float a = std::abs(x);
        envIn[ch] = a > envIn[ch] ? a : envIn[ch] * envRel;
        float v = x;
        if (dark > 0.f) {   // a lower internal rate: band-limit, then hold each sample
            const float b = lp[ch].lp(lp[2 + ch].lp(x));
            holdPh[ch] += holdInc;
            if (holdPh[ch] >= 1.f) { holdPh[ch] -= 1.f; held[ch] = b; }
            v = x + std::min(1.f, dark * 3.f) * (held[ch] - x);
        }
        return v + std::min(1.f, age * 4.f) * (quantise(v, envIn[ch], steps) - v);
    }
    float out(float v, int ch) {
        const float a = std::abs(v);
        envOut[ch] = a > envOut[ch] ? a : envOut[ch] * envRel;
        float q = quantise(v, envOut[ch], steps);
        if (dark > 0.f) q = lp[4 + ch].lp(q);
        return v + std::min(1.f, age * 4.f) * (q - v);
    }
private:
    static float quantise(float v, float env, float steps) {
        const float range = std::exp2(std::ceil(std::log2(std::max(env, 1.f / 64.f))));
        const float step = range / steps;
        return std::round(v / step) * step;
    }
    double fs = 48000.0;
    float age = 0.f, dark = 0.f, holdInc = 0.7f, envRel = 0.999f, steps = 2048.f;
    OnePole lp[6];
    float holdPh[2] {}, held[2] {}, envIn[2] {}, envOut[2] {};
};

// --------------------------------------------------------------------------
// Reverb: input diffusion + 8-line feedback delay network (Householder matrix),
// with damping in every line and decay set as an RT60 time.
class Reverb {
public:
    static constexpr int N = 8;

    void prepare(double sr) {
        fs = sr;
        const float scale = float(sr / 44100.0);
        for (int i = 0; i < N; ++i) { lines[i].init(int(kLen[i] * scale * 1.6f) + 8); damp[i].reset(); }
        pre.init(int(sr * 0.25) + 8);
        const int ap[4] = { 142, 107, 379, 277 };
        for (int i = 0; i < 4; ++i) diff[i].init(int(ap[i] * scale));
        inHp.reset();
        sizeSm = size;
        updateLengths();
        prepareCharacter();
    }
    void clear() {   // no allocation
        for (int i = 0; i < N; ++i) { lines[i].clear(); damp[i].reset(); }
        pre.clear(); for (auto& a : diff) a.clear(); inHp.reset();
    }
    void set(float decaySec, float preDelayMs, float sizeAmt, float dampHz, float hpHz) {
        const float t = std::clamp(decaySec, 0.1f, 20.f);
        const bool newDecay = t != t60;
        t60 = t;
        preSamples = std::clamp(preDelayMs, 0.f, 240.f) * 0.001f * float(fs) + 1.f;
        size = std::clamp(sizeAmt, 0.f, 1.f);
        for (auto& d : damp) d.setCutoff(dampHz, fs);
        inHp.setCutoff(hpHz, fs);
        if (newDecay) updateLengths();   // (v0.23: before, Decay only took effect when Size moved too)
    }
    // v0.23. Motion: slow modulation of the lines, so long tails don't ring.
    // Age: the first digital reverbs. Up to the middle, 12-bit gain-ranging
    // converters and the nearest-sample reads of modulated lines (grain); past
    // it, a lower internal sampling rate and less bandwidth (dark, aliased).
    // Both at zero: exactly the reverb as it was.
    void setCharacter(float motionAmt, float ageAmt) {
        motion = std::clamp(motionAmt, 0.f, 1.f);
        age = std::clamp(ageAmt, 0.f, 1.f);
        ager.set(age);
    }
    void process(float inL, float inR, float& outL, float& outR) {
        if (std::abs(sizeSm - size) > 1e-4f) { sizeSm += (size - sizeSm) * 0.002f; updateLengths(); }
        float x = inHp.hp(0.5f * (inL + inR));
        if (age > 0.f) x = ager.in(x, 0);
        const float p = pre.read(preSamples); pre.push(x); x = p;
        for (auto& a : diff) x = a.process(x, 0.6f);

        std::array<float, N> y {};
        float sum = 0.f;
        if (motion > 0.f || age > 0.f) {
            const float depth = motion * 14.f * float(fs / 44100.0);
            const float grain = ager.grain();
            for (int i = 0; i < N; ++i) {
                // each line its own slow sine (a rotating phasor, renormalised now and then)
                const float c = modC[i], sn = modS[i];
                modC[i] = c * rotC[i] - sn * rotS[i];
                modS[i] = sn * rotC[i] + c * rotS[i];
                const float d = len[i] + (i < 4 ? depth * modS[i] : 0.f);
                float v = lines[i].read(d);
                if (grain > 0.f) v += grain * (lines[i].readNearest(d) - v);
                y[size_t(i)] = damp[i].lp(v);
                sum += y[size_t(i)];
            }
            if (++renorm >= 4096) {
                renorm = 0;
                for (int i = 0; i < N; ++i) { const float m = 1.f / std::sqrt(modC[i] * modC[i] + modS[i] * modS[i]); modC[i] *= m; modS[i] *= m; }
            }
        } else
            for (int i = 0; i < N; ++i) { y[size_t(i)] = damp[i].lp(lines[i].read(len[i])); sum += y[size_t(i)]; }
        const float h = sum * (2.f / N);   // Householder reflection: lossless mixing
        for (int i = 0; i < N; ++i) lines[i].push(x * 0.35f + g[i] * (y[size_t(i)] - h));
        outL = 0.6f * (y[0] - y[2] + y[4] - y[6]);
        outR = 0.6f * (y[1] - y[3] + y[5] - y[7]);
        if (age > 0.f) { outL = ager.out(outL, 0); outR = ager.out(outR, 1); }
    }
private:
    void updateLengths() {
        const float scale = float(fs / 44100.0) * (0.5f + sizeSm);
        for (int i = 0; i < N; ++i) {
            len[i] = kLen[i] * scale;
            g[i] = std::pow(10.f, -3.f * (len[i] / float(fs)) / t60);
        }
    }
    static constexpr float kLen[N] = { 1557.f, 1617.f, 1491.f, 1422.f, 1277.f, 1356.f, 1188.f, 1116.f };
    double fs = 48000.0;
    DelayLine lines[N], pre;
    Allpass diff[4];
    OnePole damp[N], inHp;
    float len[N] {}, g[N] {};
    float t60 = 2.f, preSamples = 1.f, size = 0.6f, sizeSm = 0.6f;
    // v0.23 character
    float motion = 0.f, age = 0.f;
    float modC[N] { 1, 1, 1, 1, 1, 1, 1, 1 }, modS[N] {}, rotC[N] {}, rotS[N] {};
    int renorm = 0;
    AgeStage ager;
    void prepareCharacter() {
        static constexpr float rates[N] = { 0.37f, 0.53f, 0.71f, 0.89f, 0.31f, 0.47f, 0.61f, 0.79f };
        for (int i = 0; i < N; ++i) {
            const float w = kTwoPi * rates[i] / float(fs);
            rotC[i] = std::cos(w); rotS[i] = std::sin(w);
            modC[i] = std::cos(1.3f * float(i)); modS[i] = std::sin(1.3f * float(i));
        }
        ager.prepare(fs);
        setCharacter(motion, age);
    }
};

// --------------------------------------------------------------------------
// Gated reverb, the 1980s snare sound: a big, dense room that would ring for
// seconds, cut off by a gate after a set time. The gate opens on every hit of
// a track that sends to it (the kit calls trigger()), so its length is the
// same however loud the hit is. The room keeps ringing behind the closed gate,
// as it did when the gate was keyed by the snare on a mixing desk.
class GatedReverb {
public:
    void prepare(double sr) {
        fs = sr; room.prepare(sr); g = 0.f; hold = 0; open = 0;
        attStep = float(1.0 / (0.0015 * sr));
    }
    void set(float gateMs, float releaseMs, float size, float toneHz, float lowCutHz) {
        holdSamples = int(std::clamp(gateMs, 10.f, 2000.f) * 0.001f * float(fs));
        relStep = float(1.0 / (std::clamp(releaseMs, 1.f, 1000.f) * 0.001 * fs));
        const float sz = std::clamp(size, 0.f, 1.f);
        // a long, flat tail so the gate has something to cut: 1.5 to 6 s
        room.set(1.5f + 4.5f * sz, 6.f, 0.25f + 0.75f * sz, toneHz, lowCutHz);
    }
    void trigger() { hold = holdSamples; open = 1; }
    void clear() { room.clear(); g = 0.f; hold = 0; open = 0; }
    void process(float inL, float inR, float& outL, float& outR) {
        float rl, rr;
        room.process(inL, inR, rl, rr);
        if (hold > 0) { --hold; g = std::min(1.f, g + attStep); }
        else { open = 0; g = std::max(0.f, g - relStep); }
        outL = rl * g * 1.6f; outR = rr * g * 1.6f;
    }
    bool isOpen() const { return open != 0 || g > 0.f; }
private:
    double fs = 48000.0;
    Reverb room;
    float g = 0.f, attStep = 0.01f, relStep = 0.001f;
    int hold = 0, holdSamples = 12000, open = 0;
};

// --------------------------------------------------------------------------
// Stereo chorus: three modulated taps, spread across the stereo field.
class Chorus {
public:
    void prepare(double sr) { fs = sr; line.init(int(sr * 0.06)); phase = 0.f; }
    void clear() { line.clear(); }
    void set(float rateHz, float depth) { inc = std::clamp(rateHz, 0.01f, 10.f) / float(fs); dep = std::clamp(depth, 0.f, 1.f); }
    void process(float in, float& outL, float& outR) {
        phase += inc; if (phase >= 1.f) phase -= 1.f;
        const float base = 0.012f * float(fs), range = 0.007f * float(fs) * dep;
        const float a = line.read(base + range * sin01(phase));
        const float b = line.read(base + range * sin01(phase + 0.333f));
        const float c = line.read(base + range * sin01(phase + 0.667f));
        line.push(in);
        outL = 0.7f * a + 0.35f * b;
        outR = 0.7f * c + 0.35f * b;
    }
private:
    double fs = 48000.0;
    DelayLine line;
    float phase = 0.f, inc = 0.f, dep = 0.5f;
};

// --------------------------------------------------------------------------
// Character compressor: one knob morphs between two designs.
//
//   Glue (0)   clean VCA bus style: feed-forward detection, firm knee, a
//              low-cut on the detector so the kick doesn't pump everything,
//              predictable release, no added colour.
//   Smash (1)  vintage FET style, after the "all buttons in" trick: feedback
//              detection (it listens to its own output, so it grabs and
//              breathes), soft knee, harder effective ratio, faster attack,
//              release that slows the harder it works, full-range detector,
//              and saturation that grows with gain reduction.
//
// In between, every one of those blends continuously, so the middle is its own
// sound rather than a crossfade. An automatic gain trim keeps the knob roughly
// level-matched, so you hear the character change rather than a volume change.
class Compressor {
public:
    void prepare(double sr) {
        fs = sr; env = 0.f; prevL = prevR = 0.f; grPrev = 0.f;
        meterRel = std::exp(-1.f / (0.3f * float(sr)));
        scL.setCutoff(90.f, sr); scR.setCutoff(90.f, sr); scL.reset(); scR.reset();
        lpL.reset(); lpR.reset();
    }
    void set(float threshDb, float ratio, float attackMs, float releaseMs, float makeupDb, float mix, float character) {
        th = threshDb; rt = std::max(1.f, ratio); mk = dbToGain(makeupDb); mx = std::clamp(mix, 0.f, 1.f);
        c = std::clamp(character, 0.f, 1.f);
        att = 1.f - std::exp(-1.f / (std::max(0.05f, attackMs * (1.f - 0.7f * c)) * 0.001f * float(fs)));
        relMs = std::max(5.f, releaseMs);
        const float lpHz = 20000.f - 8000.f * c;   // Smash softens the top a little
        lpL.setCutoff(lpHz, fs); lpR.setCutoff(lpHz, fs);
    }
    void process(float& l, float& r) {
        // detector: feed-forward (input) blending into feedback (own output)
        float dl = (1.f - c) * l + c * prevL, dr = (1.f - c) * r + c * prevR;
        // detector low-cut, fading out towards Smash
        dl = c * dl + (1.f - c) * scL.hp(dl);
        dr = c * dr + (1.f - c) * scR.hp(dr);
        const float x = std::max(std::abs(dl), std::abs(dr));

        // program-dependent release towards Smash
        const float relEff = relMs * (1.f + c * 1.5f * std::min(1.f, -grPrev / 12.f));
        const float rel = 1.f - std::exp(-1.f / (relEff * 0.001f * float(fs)));
        env += (x - env) * (x > env ? att : rel);

        const float lev = 20.f * std::log10(env + 1e-9f);
        const float knee = 2.f + 10.f * c;
        const float ratio = rt * (1.f + c);
        const float over = lev - th;
        float grDb = 0.f;
        if (over > knee * 0.5f) grDb = over * (1.f / ratio - 1.f);
        else if (over > -knee * 0.5f) { const float o = over + knee * 0.5f; grDb = (1.f / ratio - 1.f) * o * o / (2.f * knee); }
        grPrev = grDb;

        const float g = dbToGain(grDb) * mk;
        float yl = l * g, yr = r * g;
        prevL = yl; prevR = yr;

        // colour: saturation that grows with the Smash amount and the gain reduction
        const float drive = c * (0.4f + std::min(1.f, -grDb / 10.f));
        if (drive > 0.001f) {
            const float k = 1.f + 3.f * drive, b = 0.12f * drive, tb = std::tanh(b);
            const float norm = 1.f / (k * (1.f - tb * tb));
            yl = (std::tanh(k * yl + b) - tb) * norm;
            yr = (std::tanh(k * yr + b) - tb) * norm;
        }
        if (c > 0.001f) { yl = lpL.lp(yl); yr = lpR.lp(yr); }

        // automatic trim so moving between Glue and Smash stays roughly level
        const float trim = 1.f + c * 1.15f * std::min(1.f, -grDb / 12.f);
        yl *= trim; yr *= trim;

        l = l * (1.f - mx) + yl * mx;
        r = r * (1.f - mx) + yr * mx;
        gr = std::min(gr * meterRel, grDb * mx);          // meter: instant attack, ~300 ms release
    }
    float gainReductionDb() const { return gr; }
private:
    double fs = 48000.0;
    float env = 0.f, th = 0.f, rt = 4.f, mk = 1.f, mx = 1.f, att = 0.01f, relMs = 150.f, c = 0.f;
    float prevL = 0.f, prevR = 0.f, grPrev = 0.f, gr = 0.f, meterRel = 0.9999f;
    OnePole scL, scR, lpL, lpR;
};

// Ducks everything except the kick, following the kick's level.
class Ducker {
public:
    void prepare(double sr) { fs = sr; env = 0.f; att = 1.f - std::exp(-1.f / (0.0008f * float(sr))); }
    void set(float amount, float releaseMs) {
        amt = std::clamp(amount, 0.f, 1.f);
        rel = 1.f - std::exp(-1.f / (std::max(10.f, releaseMs) * 0.001f * float(fs)));
    }
    float gain(float kickL, float kickR) {
        const float x = std::min(1.f, 2.5f * std::max(std::abs(kickL), std::abs(kickR)));
        env += (x - env) * (x > env ? att : rel);
        return 1.f - amt * 0.95f * env;
    }
private:
    double fs = 48000.0;
    float env = 0.f, amt = 0.f, att = 0.01f, rel = 0.001f;
};

// The master limiter (v0.24): a lookahead brickwall limiter, last in the chain.
//
// Gain pushes the mix into it; nothing passes above Ceiling. It looks 1.5 ms
// ahead, so the gain is already down when a peak arrives (no overshoot, no
// clipped attacks): the gain each sample needs is held at its lowest across
// the lookahead, then averaged over the same length, so it glides down in
// time and still reaches the peak's gain exactly.
//
// True Peak: the peaks are found on a 4x oversampled copy, so the peaks
// between samples (what a converter or an encoder makes of them) stay under
// the ceiling too, and Ceiling reads in dBTP.
//
// Release, Manual: back up at the Release time. Auto: program dependent. A
// slow follower tracks how much it has been limiting lately; anything deeper
// than that (a brief peak) comes back fast, and the rest comes back slowly,
// so hits keep their punch and loudness and sustained reduction doesn't pump.
// Release then scales both (80 ms is the middle).
//
// Either way it holds the gain for a moment before letting go (20 ms in
// Auto, a quarter of Release up to 20 ms in Manual), and holds again on every
// peak as deep as the last. Without that, the gain rises between the cycles
// of a low bass and dips on each one, which distorts it.
//
// Clip: a soft clipper in front, shaving the sharpest transients before the
// limiter sees them. It leaves anything 6 dB under the ceiling alone and
// bends what is above it smoothly towards the ceiling.
//
// The audio is delayed by the lookahead (and the true-peak detector's six
// samples) whether it is on or off, so the plugin's latency never changes.
class Limiter {
public:
    struct Settings {
        bool on = false, autoRelease = true, truePeak = true;
        float gainDb = 0.f, ceilingDb = -1.f, releaseMs = 80.f, clip = 0.f;
    };
    void prepare(double rate) {
        fs = rate;
        look = std::max(1, int(std::lround(0.0015 * rate)));
        len = look + TruePeakDetector::kDelay;
        bufL.assign(size_t(len), 0.f); bufR.assign(size_t(len), 0.f);   // read before write: a delay of exactly len
        minV.assign(size_t(look) + 2, 1.f); minT.assign(size_t(look) + 2, 0);   // the minimum over look + 1 samples
        box.assign(size_t(look), 1.f);
        clear();
        set(cur);
    }
    void clear() {
        std::fill(bufL.begin(), bufL.end(), 0.f); std::fill(bufR.begin(), bufR.end(), 0.f);
        std::fill(box.begin(), box.end(), 1.f);
        tpL.reset(); tpR.reset();
        head = qHead = qTail = 0; t = 0; env = avg = 1.f; boxSum = double(look); boxPos = 0; recount = 0;
        grMin = 1.f; inPeak = 0.f;
    }
    void set(const Settings& s) {
        cur = s;
        gain = std::pow(10.f, s.gainDb / 20.f);
        ceiling = std::pow(10.f, std::min(0.f, s.ceilingDb) / 20.f);
        const double r = std::max(1.f, s.releaseMs) * 0.001;
        relC = coeffForTau(r / 2.0, fs);
        fastC = coeffForTau(r * 0.15, fs);   // Auto: a brief peak
        slowC = coeffForTau(r * 3.0, fs);    // Auto: sustained limiting
        avgC = coeffForTau(r * 6.0, fs);     // how much it has been limiting lately
        clipAmt = std::clamp(s.clip, 0.f, 1.f);
        // hold before letting go: longer than half a cycle of a low bass, so the gain
        // doesn't rise and fall with each cycle (which distorts it). Manual: up to a quarter of Release.
        const float hold = holdMsOverride >= 0.f ? holdMsOverride : s.autoRelease ? 20.f : std::clamp(0.25f * s.releaseMs, 1.f, 20.f);
        holdLen = int(std::lround(double(hold) * 0.001 * fs));
    }
    float holdMsOverride = -1.f;   // (tests: a fixed hold)
    // (the v0.24 first draft's call, kept for tests)
    void set(bool isOn, float gDb, float cDb, float relMs) { Settings s = cur; s.on = isOn; s.gainDb = gDb; s.ceilingDb = cDb; s.releaseMs = relMs; s.autoRelease = false; s.truePeak = false; set(s); }
    bool active() const { return cur.on; }
    int latency() const { return len; }


    // in place; delayed by latency() samples
    void process(float& l, float& r) {
        const float dl = bufL[size_t(head)], dr = bufR[size_t(head)];
        if (!cur.on) {
            bufL[size_t(head)] = l; bufR[size_t(head)] = r;
            if (++head >= len) head = 0;
            l = dl; r = dr;
            return;
        }
        l *= gain; r *= gain;
        if (clipAmt > 0.f) { l = clipped(l); r = clipped(r); }
        bufL[size_t(head)] = l; bufR[size_t(head)] = r;
        if (++head >= len) head = 0;
        // the peak (between samples too, with True Peak), six samples late like the detector
        const float pk = std::max(tpL.process(l, cur.truePeak), tpR.process(r, cur.truePeak));
        inPeak = std::max(inPeak, pk);
        const float need = pk > ceiling ? ceiling / pk : 1.f;
        // its lowest over the lookahead (a queue of rising minima)
        while (qTail != qHead && minV[size_t(prevIdx(qTail))] >= need) qTail = prevIdx(qTail);
        minV[size_t(qTail)] = need; minT[size_t(qTail)] = t; qTail = nextIdx(qTail);
        while (minT[size_t(qHead)] < t - look) qHead = nextIdx(qHead);
        const float held = minV[size_t(qHead)];
        ++t;
        // down at once; back up at the Release rate, or (Auto) fast to the recent level and slowly from there
        if (held <= env * 1.0005f) { env = std::min(env, held); holdLeft = holdLen; }   // (as deep as now, or deeper: hold again)
        else if (holdLeft > 0) --holdLeft;
        else if (!cur.autoRelease) env = held + relC * (env - held);
        else env = held + (env < avg ? fastC : slowC) * (env - held);
        avg = env + avgC * (avg - env);
        // averaged over the lookahead: glides down in time to meet the peak
        boxSum += double(env) - double(box[size_t(boxPos)]);
        box[size_t(boxPos)] = env;
        if (++boxPos >= look) boxPos = 0;
        if (++recount >= 65536) { recount = 0; boxSum = 0.0; for (float v : box) boxSum += double(v); }   // no drift
        const float g = float(boxSum / double(look));
        grMin = std::min(grMin, g);
        l = std::clamp(dl * g, -ceiling, ceiling);
        r = std::clamp(dr * g, -ceiling, ceiling);
    }
    // the most gain reduction since the last call, in dB (0 or below)
    float takeReductionDb() { const float g = grMin; grMin = 1.f; return 20.f * std::log10(std::max(1e-6f, g)); }
    // the highest level going in (after Gain and Clip; between samples with True Peak) since the last call, dB
    float takeInputPeakDb() { const float p = inPeak; inPeak = 0.f; return 20.f * std::log10(std::max(1e-6f, p)); }

private:
    float clipped(float x) const {
        const float s = 0.5f * ceiling, a = std::abs(x);
        if (a <= s) return x;
        const float c = s + (ceiling - s) * std::tanh((a - s) / (ceiling - s));
        return std::copysign(a + clipAmt * (c - a), x);
    }
    int prevIdx(int i) const { return i == 0 ? int(minV.size()) - 1 : i - 1; }
    int nextIdx(int i) const { return i + 1 >= int(minV.size()) ? 0 : i + 1; }
    double fs = 48000.0;
    Settings cur;
    int holdLen = 0, holdLeft = 0;
    int look = 72, len = 78, head = 0, qHead = 0, qTail = 0, boxPos = 0, recount = 0;
    int64_t t = 0;
    float gain = 1.f, ceiling = 1.f, relC = 0.999f, fastC = 0.99f, slowC = 0.9999f, avgC = 0.9999f, clipAmt = 0.f;
    float env = 1.f, avg = 1.f, grMin = 1.f, inPeak = 0.f;
    double boxSum = 72.0;
    std::vector<float> bufL, bufR, minV, box;
    std::vector<int64_t> minT;
    TruePeakDetector tpL, tpR;
};

} // namespace drums

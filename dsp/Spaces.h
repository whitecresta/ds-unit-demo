#pragma once
// v0.23: the delay's types (Digital, Tape, Bucket), the reverb's (Hall, Plate)
// and the BBD chorus.
//
// BbdChorus: two bucket-brigade delay lines moved by one LFO, the second
// inverted, as in the classic polysynth chorus: modes I (0.513 Hz) and II
// (0.863 Hz) sweep 1.66 to 5.35 ms; I+II is fast (9.75 Hz), shallow (3.3 to
// 3.7 ms) and mono, the two lines moving together; Free uses Rate and Depth.
// Each line has the 12 dB filters around the chip, its soft overload and its
// hiss. The output is the dry plus the delayed copy, which is where the sound
// comes from: they comb against each other.
//
// The delay's types: Digital (the clean delay of earlier versions, with Age and
// Motion), Tape (wow, flutter and drift on the read, the tape duller and
// saturating with Wear on every pass, hiss; changing Time bends the repeats)
// and Bucket (a clocked bucket-brigade line: the clock sets the delay, so a
// longer delay is a darker one, the filters around the chip following the
// clock; its compander, noise and overload come with Grit).
//
// The reverb's types: Hall (the 8-line network of earlier versions) and Plate
// (Dattorro's plate: four input diffusers into a figure-eight tank of two
// modulated all-pass and delay branches, read from fourteen taps).
//
// DelaySet and ReverbSet hold the types and crossfade when the type changes.

#include "Effects.h"

namespace drums {

// 2-pole state-variable low-pass (12 dB/oct), Butterworth by default.
struct Lp2 {
    float a1 = 1.f, a2 = 0.f, a3 = 0.f, k = 1.41421356f, ic1 = 0.f, ic2 = 0.f;
    void set(float hz, double fs, float q = 0.7071f) {
        const float g = std::tan(kPi * std::clamp(hz, 10.f, float(fs * 0.49)) / float(fs));
        k = 1.f / q;
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    float process(float x) {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2;
        return v2;
    }
    void reset() { ic1 = ic2 = 0.f; }
};

// Follows a signal's level; used to let hiss come and go with use.
struct Activity {
    float v = 0.f, rel = 0.9999f;
    void prepare(double fs, float releaseSec) { rel = std::exp(-1.f / (releaseSec * float(fs))); v = 0.f; }
    float follow(float x) { const float a = std::min(1.f, std::abs(x) * 30.f); v = a > v ? a : v * rel; return v; }
};

// --------------------------------------------------------------------------
class BbdChorus {
public:
    enum Mode { Clean = 0, One, Two, Both, Free };

    void prepare(double sr) {
        fs = sr;
        for (auto& l : line) l.init(int(sr * 0.02) + 8);
        for (int c = 0; c < 2; ++c) { pre[c].set(9000.f, sr); post[c].set(8000.f, sr); dc[c].setCutoff(15.f, sr); }
        act.prepare(sr, 1.5f);
        smK = 1.f - std::exp(-1.f / (0.03f * float(sr)));
        clear();
        snap = true;
    }
    void clear() {
        for (auto& l : line) l.clear();
        for (int c = 0; c < 2; ++c) { pre[c].reset(); post[c].reset(); dc[c].reset(); }
        act.v = 0.f;
    }
    void set(int m, float rateHz, float depth, float hissAmt, float levelAmt) {
        mode = std::clamp(m, 0, 4);
        float r = rateHz, lo = 1.66f, hi = 5.35f, sh = 0.f, mo = 0.f;
        switch (mode) {
            case One:  r = 0.513f; break;
            case Two:  r = 0.863f; break;
            case Both: r = 9.75f; lo = 3.3f; hi = 3.7f; sh = 1.f; mo = 1.f; break;
            case Free: {
                const float w = 2.6f * std::clamp(depth, 0.f, 1.f);
                lo = 3.5f - w; hi = 3.5f + w;
                break;
            }
            default: break;
        }
        inc = std::clamp(r, 0.01f, 20.f) / float(fs);
        tCentre = 0.5f * (lo + hi) * 0.001f * float(fs);
        tWidth = 0.5f * (hi - lo) * 0.001f * float(fs);
        tShape = sh; tMono = mo;
        if (snap) { centre = tCentre; width = tWidth; shape = tShape; mono = tMono; snap = false; }
        hiss = std::clamp(hissAmt, 0.f, 1.f);
        wet = 1.25f * std::clamp(levelAmt, 0.f, 1.f);   // Level 80% is the 1:1 mix of the original
        norm = 1.f / (1.f + 0.6f * wet);   // the dry and its delayed copy add up most in the lows
    }
    // In: the tracks blended into the chorus. Out: their dry plus the chorus.
    void process(float inL, float inR, float& outL, float& outR) {
        centre += (tCentre - centre) * smK; width += (tWidth - width) * smK;
        shape += (tShape - shape) * smK;    mono += (tMono - mono) * smK;
        phase += inc; if (phase >= 1.f) phase -= 1.f;
        const float tri = 4.f * std::abs(phase - 0.5f) - 1.f;
        const float sine = std::sin(kTwoPi * phase);
        const float lfo = tri + shape * (sine - tri);
        // with mono at 0 the right line moves opposite the left; at 1, with it
        const float d[2] = { centre + width * lfo, centre + width * lfo * (2.f * mono - 1.f) };
        const float level = act.follow(inL + inR);
        const float in[2] = { inL, inR };
        float out[2];
        for (int c = 0; c < 2; ++c) {
            float x = pre[c].process(in[c]);
            x = std::tanh(0.9f * x) * (1.f / 0.9f) + 0.03f * x * x;   // the chip's soft overload, a touch of even harmonics
            line[c].push(x);
            float y = line[c].readHermite(std::max(2.f, d[c]));
            y += hiss * 0.006f * level * noise.bi();
            y = dc[c].hp(post[c].process(y));
            out[c] = (in[c] + wet * y) * norm;
        }
        outL = out[0]; outR = out[1];
    }
    float delayMs(int c) const {   // for tests: where each line is now
        const float tri = 4.f * std::abs(phase - 0.5f) - 1.f, sine = std::sin(kTwoPi * phase), lfo = tri + shape * (sine - tri);
        const float d = c == 0 ? centre + width * lfo : centre + width * lfo * (2.f * mono - 1.f);
        return d / float(fs) * 1000.f;
    }
private:
    double fs = 48000.0;
    DelayLine line[2];
    Lp2 pre[2], post[2];
    OnePole dc[2];
    Activity act;
    Rng noise { 0x51A5Eu };
    int mode = One;
    float phase = 0.f, inc = 0.f, smK = 0.001f;
    float centre = 168.f, width = 88.f, shape = 0.f, mono = 0.f;
    float tCentre = 168.f, tWidth = 88.f, tShape = 0.f, tMono = 0.f;
    float hiss = 0.f, wet = 1.f, norm = 0.707f;
    bool snap = true;
};

// --------------------------------------------------------------------------
// An all-pass whose delay can move (Hermite-read), as in Dattorro's tank.
class ModAllpass {
public:
    void init(int maxLen) { line.init(maxLen + 8); }
    void clear() { line.clear(); }
    float process(float x, float delay, float g) {
        const float z = line.readHermite(delay);
        const float w = x - g * z;
        line.push(w);
        return z + g * w;
    }
    float tap(int d) const { return line.read(float(d)); }
private:
    DelayLine line;
};

// --------------------------------------------------------------------------
class PlateReverb {
public:
    void prepare(double sr) {
        fs = sr;
        k = float(sr / 29761.0);
        const float big = 1.5f * k;
        for (int i = 0; i < 4; ++i) inAp[i].init(int(kIn[i] * big) + 4);
        apA1.init(int((672 + 32) * big)); apB1.init(int((908 + 32) * big));
        apA2.init(int(1800 * big)); apB2.init(int(2656 * big));
        dA1.init(int(4453 * big) + 4); dA2.init(int(3720 * big) + 4);
        dB1.init(int(4217 * big) + 4); dB2.init(int(3163 * big) + 4);
        pre.init(int(sr * 0.25) + 8);
        ager.prepare(sr);
        clear();
    }
    void clear() {
        for (auto& a : inAp) a.clear();
        apA1.clear(); apB1.clear(); apA2.clear(); apB2.clear();
        dA1.clear(); dA2.clear(); dB1.clear(); dB2.clear(); pre.clear();
        bw.reset(); hp.reset(); dampA.reset(); dampB.reset();
        fbA = fbB = 0.f;
    }
    void set(float decaySec, float preDelayMs, float size, float dampHz, float hpHz, float motionAmt, float ageAmt) {
        t60 = std::clamp(decaySec, 0.1f, 20.f);
        preSamples = std::clamp(preDelayMs, 0.f, 240.f) * 0.001f * float(fs) + 1.f;
        scale = 0.55f + 0.75f * std::clamp(size, 0.f, 1.f);   // Size 60%: Dattorro's lengths
        dampA.setCutoff(std::clamp(dampHz, 500.f, 20000.f), fs);
        dampB.setCutoff(std::clamp(dampHz, 500.f, 20000.f), fs);
        bw.setCutoff(std::min(16000.f, float(fs) * 0.45f), fs);
        hp.setCutoff(hpHz, fs);
        // a trip round the figure eight passes four decay gains
        const float loopSec = float(kA1 + kA2 + kA3 + kA4 + kB1 + kB2 + kB3 + kB4) * k * scale / float(fs);
        decay = std::min(0.9995f, std::pow(10.f, -3.f * loopSec / (4.f * t60)));
        excursion = std::clamp(motionAmt, 0.f, 1.f) * 24.f * k;
        ager.set(ageAmt);
        rateInc = 1.0f / float(fs);
    }
    void process(float inL, float inR, float& outL, float& outR) {
        float x = hp.hp(bw.lp(0.5f * (inL + inR)));
        if (ager.active()) x = ager.in(x, 0);
        const float p = pre.read(preSamples); pre.push(x); x = p;
        static constexpr float gIn[4] = { 0.75f, 0.75f, 0.625f, 0.625f };
        for (int i = 0; i < 4; ++i) x = inAp[i].process(x, float(kIn[i]) * k, gIn[i]);
        // the tank: two branches, each feeding the other
        lfoPh += rateInc; if (lfoPh >= 1.f) lfoPh -= 1.f;
        const float mA = excursion * std::sin(kTwoPi * lfoPh), mB = excursion * std::cos(kTwoPi * lfoPh);
        float a = apA1.process(x + fbB * decay, float(kA1) * k * scale + excursion + mA, -0.7f);
        dA1.push(a);
        a = dampA.lp(dA1.read(float(kA2) * k * scale)) * decay;
        a = apA2.process(a, float(kA3) * k * scale, 0.5f);
        dA2.push(a);
        float b = apB1.process(x + fbA * decay, float(kB1) * k * scale + excursion + mB, -0.7f);
        dB1.push(b);
        b = dampB.lp(dB1.read(float(kB2) * k * scale)) * decay;
        b = apB2.process(b, float(kB3) * k * scale, 0.5f);
        dB2.push(b);
        fbA = dA2.read(float(kA4) * k * scale);
        fbB = dB2.read(float(kB4) * k * scale);
        // Dattorro's output taps
        const float s = k * scale;
        auto t = [s](const DelayLine& d, int n) { return d.read(float(n) * s); };
        float l = t(dB1, 266) + t(dB1, 2974) - apB2.tap(int(1913 * s)) + t(dB2, 1996) - t(dA1, 1990) - apA2.tap(int(187 * s)) - t(dA2, 1066);
        float r = t(dA1, 353) + t(dA1, 3627) - apA2.tap(int(1228 * s)) + t(dA2, 2673) - t(dB1, 2111) - apB2.tap(int(335 * s)) - t(dB2, 121);
        l *= kOut; r *= kOut;
        if (ager.active()) { l = ager.out(l, 0); r = ager.out(r, 1); }
        outL = l; outR = r;
    }
private:
    // Dattorro's lengths at 29,761 Hz
    static constexpr int kIn[4] = { 142, 107, 379, 277 };
    static constexpr int kA1 = 672, kA2 = 4453, kA3 = 1800, kA4 = 3720, kB1 = 908, kB2 = 4217, kB3 = 2656, kB4 = 3163;
    static constexpr float kOut = 0.6f;
    double fs = 48000.0;
    float k = 1.6f, scale = 1.f, t60 = 2.f, preSamples = 1.f, decay = 0.5f, excursion = 0.f, lfoPh = 0.f, rateInc = 0.f;
    ModAllpass inAp[4], apA1, apB1, apA2, apB2;
    DelayLine dA1, dA2, dB1, dB2, pre;
    OnePole bw, hp, dampA, dampB;
    AgeStage ager;
    float fbA = 0.f, fbB = 0.f;
};

// --------------------------------------------------------------------------
// The reverb send: Hall or Plate, crossfading for 40 ms when the type changes.
class ReverbSet {
public:
    enum Type { Hall = 0, Plate, NumTypes };
    void prepare(double sr) { hall.prepare(sr); plate.prepare(sr); xfStep = float(1.0 / (0.04 * sr)); prev = -1; xf = 1.f; }
    void clear() { hall.clear(); plate.clear(); prev = -1; xf = 1.f; }
    void set(int t, float decaySec, float preDelayMs, float size, float dampHz, float hpHz, float age, float motion) {
        t = std::clamp(t, 0, int(NumTypes) - 1);
        if (t != type) { prev = type; type = t; xf = 0.f; if (t == Hall) hall.clear(); else plate.clear(); }
        hall.set(decaySec, preDelayMs, size, dampHz, hpHz);
        hall.setCharacter(motion, age);
        plate.set(decaySec, preDelayMs, size, dampHz, hpHz, motion, age);
    }
    void process(float inL, float inR, float& outL, float& outR) {
        run(type, inL, inR, outL, outR);
        if (prev >= 0) {
            float pl, pr;
            run(prev, 0.f, 0.f, pl, pr);
            xf = std::min(1.f, xf + xfStep);
            outL = xf * outL + (1.f - xf) * pl; outR = xf * outR + (1.f - xf) * pr;
            if (xf >= 1.f) prev = -1;
        }
    }
    int current() const { return type; }
private:
    void run(int t, float l, float r, float& ol, float& orr) {
        if (t == Hall) hall.process(l, r, ol, orr);
        else { plate.process(l, r, ol, orr); ol *= kPlateGain; orr *= kPlateGain; }
    }
    static constexpr float kPlateGain = 0.485f;   // level-matched to Hall (see test_spaces)
    Reverb hall;
    PlateReverb plate;
    int type = Hall, prev = -1;
    float xf = 1.f, xfStep = 0.001f;
};

// --------------------------------------------------------------------------
// The delays share the ping-pong layout of the digital delay: a line each side,
// the feedback filtered (Low Cut, High Cut) and crossing sides by Ping-Pong.
struct DelaySettings { float time = 0.25f, feedback = 0.45f, pingPong = 0.7f, lowcut = 250.f, highcut = 6000.f, character = 0.f, motion = 0.f; };

// Digital: exactly the delay of earlier versions while Age and Motion are zero.
// Motion moves the read a little (chorused repeats); Age is the AgeStage.
class DigitalDelay {
public:
    void prepare(double sr) {
        fs = sr;
        L.init(int(sr * 4.0)); R.init(int(sr * 4.0));
        smoothK = 1.f - std::exp(-1.f / float(0.08 * sr));
        ager.prepare(sr);
        clear();
        current = target;
    }
    void clear() { L.clear(); R.clear(); hpL.reset(); hpR.reset(); lpL.reset(); lpR.reset(); }
    void set(const DelaySettings& s) {
        target = std::clamp(s.time, 0.005f, 3.9f) * float(fs);
        fb = std::clamp(s.feedback, 0.f, 1.f);
        pp = std::clamp(s.pingPong, 0.f, 1.f);
        hpL.setCutoff(s.lowcut, fs); hpR.setCutoff(s.lowcut, fs);
        lpL.setCutoff(s.highcut, fs); lpR.setCutoff(s.highcut, fs);
        motion = std::clamp(s.motion, 0.f, 1.f);
        ager.set(s.character);
        modInc = 0.37f / float(fs);
    }
    void process(float inL, float inR, float& outL, float& outR) {
        current += (target - current) * smoothK;
        float yl, yr;
        if (motion > 0.f) {   // up to +-0.4 ms, slowly, the two sides apart
            modPh += modInc; if (modPh >= 1.f) modPh -= 1.f;
            const float m = motion * 0.0004f * float(fs);
            yl = L.readHermite(current + m * std::sin(kTwoPi * modPh));
            yr = R.readHermite(current + m * std::cos(kTwoPi * modPh));
        } else { yl = L.read(current); yr = R.read(current); }
        const float fl = lpL.lp(hpL.hp(yl)), fr = lpR.lp(hpR.hp(yr));
        const float xl = (1.f - pp) * fl + pp * fr;
        const float xr = (1.f - pp) * fr + pp * fl;
        const float mono = 0.5f * (inL + inR);
        float wl = inL * (1.f - pp) + mono * pp + std::tanh(fb * xl);
        float wr = inR * (1.f - pp) + std::tanh(fb * xr);
        if (ager.active()) { wl = ager.in(wl, 0); wr = ager.in(wr, 1); }
        L.push(wl); R.push(wr);
        outL = yl; outR = yr;
    }
private:
    double fs = 48000.0;
    DelayLine L, R;
    OnePole hpL, hpR, lpL, lpR;
    AgeStage ager;
    float target = 12000.f, current = 12000.f, smoothK = 0.001f, fb = 0.4f, pp = 0.5f, motion = 0.f, modPh = 0.f, modInc = 0.f;
};

// Tape: one head on a loop of tape. Motion is wow, flutter and drift; Wear dulls
// the tape and saturates it on every pass, and adds hiss. Time glides slowly,
// so changing it bends the repeats, as moving a tape echo's speed does.
class TapeDelay {
public:
    void prepare(double sr) {
        fs = sr;
        L.init(int(sr * 4.2)); R.init(int(sr * 4.2));
        glideK = 1.f - std::exp(-1.f / float(0.25 * sr));
        act.prepare(sr, 2.f);
        clear();
        snap = true;
    }
    void clear() {
        L.clear(); R.clear();
        for (auto* f : { &hpL, &hpR, &lpL, &lpR, &tapeL, &tapeR }) f->reset();
        act.v = 0.f; drift = 0.f;
    }
    void set(const DelaySettings& s) {
        target = std::clamp(s.time, 0.005f, 3.9f) * float(fs);
        if (snap) { current = target; snap = false; }
        fb = std::clamp(s.feedback, 0.f, 1.f);
        pp = std::clamp(s.pingPong, 0.f, 1.f);
        wear = std::clamp(s.character, 0.f, 1.f);
        motion = std::clamp(s.motion, 0.f, 1.f);
        hpL.setCutoff(s.lowcut, fs); hpR.setCutoff(s.lowcut, fs);
        lpL.setCutoff(s.highcut, fs); lpR.setCutoff(s.highcut, fs);
        const float tapeHz = 14000.f * std::exp2(-2.2f * wear);   // a pass over worn tape: 14 kHz down to 3 kHz
        tapeL.setCutoff(tapeHz, fs); tapeR.setCutoff(tapeHz, fs);
        drive = 0.6f + 2.4f * wear;
    }
    void process(float inL, float inR, float& outL, float& outR) {
        current += (target - current) * glideK;
        wowPh += 0.55f / float(fs); if (wowPh >= 1.f) wowPh -= 1.f;
        flPh += 6.1f / float(fs);   if (flPh >= 1.f) flPh -= 1.f;
        drift += (noise.bi() - drift) * 0.00005f;
        const float speed = 1.f + motion * (0.004f * std::sin(kTwoPi * wowPh) + 0.0012f * std::sin(kTwoPi * flPh) + 0.05f * drift);
        const float yl = L.readHermite(current * speed), yr = R.readHermite(current * speed * 1.0007f);
        const float fl = tapeL.lp(lpL.lp(hpL.hp(yl))), fr = tapeR.lp(lpR.lp(hpR.hp(yr)));
        const float xl = (1.f - pp) * fl + pp * fr;
        const float xr = (1.f - pp) * fr + pp * fl;
        const float mono = 0.5f * (inL + inR);
        const float level = act.follow(mono);
        const float hiss = wear * 0.0012f * level;
        float wl = inL * (1.f - pp) + mono * pp + fb * xl + hiss * noise.bi();
        float wr = inR * (1.f - pp) + fb * xr + hiss * noise.bi();
        L.push(std::tanh(drive * wl) / drive);   // recorded to tape: it saturates
        R.push(std::tanh(drive * wr) / drive);
        outL = yl; outR = yr;
    }
private:
    double fs = 48000.0;
    DelayLine L, R;
    OnePole hpL, hpR, lpL, lpR, tapeL, tapeR;
    Activity act;
    Rng noise { 0x7A9Eu };
    float target = 12000.f, current = 12000.f, glideK = 0.001f, fb = 0.4f, pp = 0.5f;
    float wear = 0.f, motion = 0.f, drive = 0.6f, wowPh = 0.f, flPh = 0.3f, drift = 0.f;
    bool snap = true;
};

// Bucket: a bucket-brigade line, clocked. The clock sets the delay (stages / 2
// per clock tick), so a longer delay runs a slower clock and is darker: the
// filters around the chip follow the clock. Up to 300 ms it's one 4096-stage
// chip; longer delays chain chips (as long BBD delays did), so they don't get
// darker past that. A 2:1 compander is around the chip; Grit slows its expander
// (the breathing) and adds the chip's noise and overload. Motion wobbles the clock.
class BucketDelay {
public:
    void prepare(double sr) {
        fs = sr;
        for (auto& c : chip) c.ring.assign(kMaxRing, 0.f);
        smoothK = 1.f - std::exp(-1.f / float(0.08 * sr));
        att = std::exp(-1.f / (0.003f * float(sr)));
        act.prepare(sr, 2.f);
        clear();
        snap = true;
    }
    void clear() {
        for (auto& c : chip) {
            std::fill(c.ring.begin(), c.ring.end(), 0.f);
            c.w = 0; c.phase = 0.0; c.out = 0.f; c.envC = c.envE = 0.f;
            for (auto& f : c.aa) f.reset();
            for (auto& f : c.rec) f.reset();
        }
        for (auto* f : { &hpL, &hpR, &lpL, &lpR }) f->reset();
        act.v = 0.f;
    }
    void set(const DelaySettings& s) {
        target = std::clamp(s.time, 0.005f, 3.9f);
        // how many chips: enough that the clock stays at or above a 300 ms chip's
        int n = 1;
        while (n < 8 && target / float(n) > 0.3f) n *= 2;
        if (snap) { current = target; snap = false; chips = n; }
        if (n != chips) { chips = n; current = target; for (auto& c : chip) { std::fill(c.ring.begin(), c.ring.end(), 0.f); c.w = 0; } }
        fb = std::clamp(s.feedback, 0.f, 1.f);
        pp = std::clamp(s.pingPong, 0.f, 1.f);
        grit = std::clamp(s.character, 0.f, 1.f);
        motion = std::clamp(s.motion, 0.f, 1.f);
        hpL.setCutoff(s.lowcut, fs); hpR.setCutoff(s.lowcut, fs);
        lpL.setCutoff(s.highcut, fs); lpR.setCutoff(s.highcut, fs);
        relC = std::exp(-1.f / (0.03f * float(fs)));
        relE = std::exp(-1.f / ((0.03f + 0.2f * grit) * float(fs)));
    }
    void process(float inL, float inR, float& outL, float& outR) {
        current += (target - current) * smoothK;   // the clock glides: the repeats bend in pitch
        wobPh += 0.7f / float(fs); if (wobPh >= 1.f) wobPh -= 1.f;
        const float wob = 1.f + motion * 0.006f * std::sin(kTwoPi * wobPh);
        const int ring = 2048 * chips;   // samples held: stages / 2
        const float fclk = float(ring) / current * wob;
        if (std::abs(fclk - tunedTo) > tunedTo * 0.003f) {
            const float fc = std::min(0.3f * fclk, float(fs) * 0.45f);
            for (auto& c : chip) { for (auto& f : c.aa) f.set(fc, fs); for (auto& f : c.rec) f.set(fc, fs); }
            tunedTo = fclk;
        }
        const float yl = chip[0].y, yr = chip[1].y;
        const float fl = lpL.lp(hpL.hp(yl)), fr = lpR.lp(hpR.hp(yr));
        const float xl = (1.f - pp) * fl + pp * fr;
        const float xr = (1.f - pp) * fr + pp * fl;
        const float mono = 0.5f * (inL + inR);
        const float level = act.follow(mono);
        const float w[2] = { inL * (1.f - pp) + mono * pp + std::tanh(fb * xl), inR * (1.f - pp) + std::tanh(fb * xr) };
        for (int c = 0; c < 2; ++c) {
            auto& ch = chip[c];
            // compress 2:1, filter, overload, add the chip's noise
            const float a = std::abs(w[c]);
            ch.envC = a > ch.envC ? a + (ch.envC - a) * att : ch.envC * relC;
            float v = w[c] / std::sqrt(std::max(ch.envC, 1e-4f) / kRef);
            v = ch.aa[1].process(ch.aa[0].process(v));
            const float drv = 0.8f + 1.6f * grit;
            v = std::tanh(drv * v) / drv + (0.0006f + 0.004f * grit) * level * noise.bi();
            ch.phase += double(fclk) / fs;
            while (ch.phase >= 1.0) {   // a clock tick: everything moves one bucket along
                ch.phase -= 1.0;
                ch.out = ch.ring[size_t(ch.w)];
                ch.ring[size_t(ch.w)] = v;
                ch.w = (ch.w + 1) % ring;
            }
            float y = ch.rec[1].process(ch.rec[0].process(ch.out));
            const float ae = std::abs(y);
            ch.envE = ae > ch.envE ? ae + (ch.envE - ae) * att : ch.envE * relE;
            ch.y = y * std::min(std::max(ch.envE, 1e-4f) / kRef, 8.f);
        }
        outL = yl; outR = yr;
    }
private:
    static constexpr int kMaxRing = 2048 * 8;
    static constexpr float kRef = 0.25f;
    struct Chip { std::vector<float> ring; int w = 0; double phase = 0.0; float out = 0.f, y = 0.f, envC = 0.f, envE = 0.f; Lp2 aa[2], rec[2]; };
    double fs = 48000.0;
    Chip chip[2];
    OnePole hpL, hpR, lpL, lpR;
    Activity act;
    Rng noise { 0xB0CCu };
    float target = 0.25f, current = 0.25f, smoothK = 0.001f, att = 0.99f, relC = 0.999f, relE = 0.999f;
    float fb = 0.4f, pp = 0.5f, grit = 0.f, motion = 0.f, wobPh = 0.f, tunedTo = 0.f;
    int chips = 1;
    bool snap = true;
};

// The delay send: one of the three, crossfading for 40 ms when the type changes.
class DelaySet {
public:
    enum Type { Digital = 0, Tape, Bucket, NumTypes };
    void prepare(double sr) { digital.prepare(sr); tape.prepare(sr); bucket.prepare(sr); xfStep = float(1.0 / (0.04 * sr)); prev = -1; xf = 1.f; }
    void clear() { digital.clear(); tape.clear(); bucket.clear(); prev = -1; xf = 1.f; }
    void set(int t, const DelaySettings& s) {
        t = std::clamp(t, 0, int(NumTypes) - 1);
        if (t != type) { prev = type; type = t; xf = 0.f; if (t == Digital) digital.clear(); else if (t == Tape) tape.clear(); else bucket.clear(); }
        digital.set(s); tape.set(s); bucket.set(s);
    }
    void process(float inL, float inR, float& outL, float& outR) {
        run(type, inL, inR, outL, outR);
        if (prev >= 0) {
            float pl, pr;
            run(prev, 0.f, 0.f, pl, pr);
            xf = std::min(1.f, xf + xfStep);
            outL = xf * outL + (1.f - xf) * pl; outR = xf * outR + (1.f - xf) * pr;
            if (xf >= 1.f) prev = -1;
        }
    }
    int current() const { return type; }
private:
    void run(int t, float l, float r, float& ol, float& orr) {
        if (t == Digital) digital.process(l, r, ol, orr);
        else if (t == Tape) tape.process(l, r, ol, orr);
        else bucket.process(l, r, ol, orr);
    }
    DigitalDelay digital;
    TapeDelay tape;
    BucketDelay bucket;
    int type = Digital, prev = -1;
    float xf = 1.f, xfStep = 0.001f;
};

} // namespace drums

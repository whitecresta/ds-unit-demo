#pragma once
// Tape: a multitrack tape machine.
//
// TapeShape is one drum recorded onto its own tape track. It runs inside the
// voice at 4x oversampling: pre-emphasis (so the highs saturate first, as on
// tape), a soft curve whose bias adds even harmonics, then de-emphasis that
// exactly undoes the EQ.
//
// TapeMachine is the mixdown: the same saturation on the stereo bus (4x
// oversampled, with antiderivative anti-aliasing), then what the playback
// adds: head bump, high-frequency loss, wow and flutter, and hiss, blended
// in with Mix.
//
// Both keep a typical hit (-6 dB peak) at about the same level, so more
// drive squashes peaks and brings tails and quiet hits up, as tape does.

#include "Common.h"
#include "Decimator.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace drums {

namespace tape {
// v0.26: how much the Bias knob tilts the curve (even harmonics); gentler low down than before
inline float biasAmount(float bias) { return 0.6f * std::pow(std::clamp(bias, 0.f, 1.f), 1.3f); }


// log(cosh(z)), stable for large |z|
inline double logCosh(double z) {
    const double a = std::fabs(z);
    return a > 15.0 ? a - 0.69314718055994531 : std::log(std::cosh(z));
}

// f(x) = tanh(x + b) - tanh(b): soft, asymmetric when b != 0, f(0) = 0.
// F(x) = logcosh(x + b) - x tanh(b) is its antiderivative.
struct Saturator {
    double x1 = 0.0, F1 = 0.0, b1 = 0.0;
    void reset() { x1 = 0.0; F1 = 0.0; b1 = 0.0; }
    static double F(double x, double b) { return logCosh(x + b) - x * std::tanh(b); }
    static double f(double x, double b) { return std::tanh(x + b) - std::tanh(b); }
    float process(float xf, float bias) {
        const double x = xf, b = bias;
        if (b != b1) { F1 = F(x1, b); b1 = b; }
        const double Fx = F(x, b);
        const double d = x - x1;
        const double y = std::fabs(d) < 1e-5 ? f(0.5 * (x + x1), b) : (Fx - F1) / d;
        x1 = x; F1 = Fx;
        return float(y);
    }
};

// First-order section from an analog prototype (b1 s + b0) / (a1 s + a0),
// bilinear without prewarping (so a section and its swapped inverse cancel exactly).
struct FirstOrder {
    float B0 = 1.f, B1 = 0.f, A1 = 0.f, xz = 0.f, yz = 0.f;
    void design(double b1, double b0, double a1, double a0, double fs) {
        const double K = 2.0 * fs;
        const double nb0 = b1 * K + b0, nb1 = -b1 * K + b0, na0 = a1 * K + a0, na1 = -a1 * K + a0;
        B0 = float(nb0 / na0); B1 = float(nb1 / na0); A1 = float(na1 / na0);
    }
    void reset() { xz = yz = 0.f; }
    float process(float x) { const float y = B0 * x + B1 * xz - A1 * yz; xz = x; yz = y; return y; }
};

// 2x interpolator: the Decimator's windowed sinc, run as two polyphase branches.
template <int Taps = 63>
class Upsampler2 {
public:
    Upsampler2() {
        constexpr double pi = 3.14159265358979323846;
        const double fc = 0.45 / 2.0, beta = 9.0; const int M = Taps - 1;
        double sum = 0.0;
        for (int n = 0; n < Taps; ++n) {
            const double m = n - M / 2.0;
            const double sinc = std::abs(m) < 1e-9 ? 2.0 * fc : std::sin(2.0 * pi * fc * m) / (pi * m);
            const double r = 2.0 * n / M - 1.0;
            h[size_t(n)] = sinc * bessel0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / bessel0(beta);
            sum += h[size_t(n)];
        }
        for (auto& c : h) c *= 2.0 / sum;   // zero-stuffing halves the level; this puts it back
        buf.fill(0.f);
    }
    void reset() { buf.fill(0.f); pos = 0; }
    // one input sample in, two out
    void process(float x, float& y0, float& y1) {
        buf[size_t(pos)] = buf[size_t(pos + Half)] = x;
        pos = (pos + 1) % Half;
        const float* z = &buf[size_t(pos)];   // oldest first
        double a = 0.0, c = 0.0;
        // output phase 0 uses even taps, phase 1 odd taps (zero-stuffed input)
        for (int k = 0; k < Half; ++k) {
            const int newest = Half - 1 - k;
            const int e = 2 * k, o = 2 * k + 1;
            a += h[size_t(e)] * z[newest];
            if (o < Taps) c += h[size_t(o)] * z[newest];
        }
        y0 = float(a); y1 = float(c);
    }
    static constexpr int latency2x() { return (Taps - 1) / 2; }   // in 2x samples
private:
    static constexpr int Half = (Taps + 1) / 2;
    static double bessel0(double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 30; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; }
    std::array<double, Taps> h {};
    std::array<float, 2 * Half> buf {};
    int pos = 0;
};

// RBJ biquad (peaking and low-pass)
struct Biquad {
    float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f, z1 = 0.f, z2 = 0.f;
    void reset() { z1 = z2 = 0.f; }
    void peak(double fs, double hz, double q, double dB) {
        const double A = std::pow(10.0, dB / 40.0), w = 2.0 * 3.14159265358979 * hz / fs, al = std::sin(w) / (2.0 * q), c = std::cos(w);
        const double a0 = 1.0 + al / A;
        b0 = float((1.0 + al * A) / a0); b1 = float(-2.0 * c / a0); b2 = float((1.0 - al * A) / a0);
        a1 = float(-2.0 * c / a0); a2 = float((1.0 - al / A) / a0);
    }
    void lowpass(double fs, double hz, double q) {
        hz = std::min(hz, fs * 0.45);
        const double w = 2.0 * 3.14159265358979 * hz / fs, al = std::sin(w) / (2.0 * q), c = std::cos(w);
        const double a0 = 1.0 + al;
        b0 = float((1.0 - c) * 0.5 / a0); b1 = float((1.0 - c) / a0); b2 = b0;
        a1 = float(-2.0 * c / a0); a2 = float((1.0 - al) / a0);
    }
    void highpass(double fs, double hz, double q) {
        const double w = 2.0 * 3.14159265358979 * hz / fs, al = std::sin(w) / (2.0 * q), c = std::cos(w);
        const double a0 = 1.0 + al;
        b0 = float((1.0 + c) * 0.5 / a0); b1 = float(-(1.0 + c) / a0); b2 = b0;
        a1 = float(-2.0 * c / a0); a2 = float((1.0 - al) / a0);
    }
    float process(float x) {   // transposed direct form II
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// f(x) = tanh(x + b) - tanh(b) with fastTanh, for the oversampled tracks.
inline float curve(float x, float b, float tb) { return fastTanh(x + b) - tb; }

// Makeup: at 0 dB drive, quiet sounds pass at unity; turning the drive up
// keeps a hit peaking at `ref` (-6 dB) where it was, so peaks squash and
// quieter parts come up. Both halves of the curve count (bias makes them differ).
inline double makeup(double g, double b, double ref = 0.5) {
    auto half = [&](double gain) { return 0.5 * ((std::tanh(gain * ref + b) - std::tanh(b)) - (std::tanh(-gain * ref + b) - std::tanh(b))); };
    const double sech = 1.0 / std::cosh(b);
    const double y1 = half(1.0), yg = half(g);
    return yg > 1e-9 ? (y1 / yg) / (sech * sech) : 1.0;
}

// Emphasis: +8 dB above ~2.5 kHz before the curve, the exact inverse after.
struct Emphasis {
    FirstOrder pre, post;
    void prepare(double fs) {
        const double w = 2.0 * 3.14159265358979 * 2500.0, k = 1.5;   // (1 + k) = +8 dB at the top
        pre.design(1.0 + k, w, 1.0, w, fs);
        post.design(1.0, w, 1.0 + k, w, fs);
        pre.reset(); post.reset();
    }
};

} // namespace tape

// ---------------------------------------------------------------------------
// One drum on its own tape track, run by the voice at its oversampled rate.
// amount 0..1 = 0..+18 dB into the tape; bias 0..1 = clean to fat.
class TapeShape {
public:
    void prepare(double oversampledRate) { emph.prepare(oversampledRate); }
    void reset() { emph.pre.reset(); emph.post.reset(); }
    void set(float amount, float bias) {
        if (amount == lastAmount && bias == lastBias) return;
        lastAmount = amount; lastBias = bias;
        g = std::pow(10.f, std::pow(std::clamp(amount, 0.f, 1.f), 1.6f) * 18.f / 20.f);   // v0.26: 50% is 6 dB of drive (was 9)
        b = tape::biasAmount(bias);
        tb = fastTanh(b);
        comp = float(tape::makeup(g, b));
    }
    float process(float x) {
        const float e = emph.pre.process(x);
        return emph.post.process(tape::curve(e * g, b, tb) * comp);
    }
private:
    tape::Emphasis emph;
    float lastAmount = -1.f, lastBias = -1.f, g = 1.f, b = 0.f, tb = 0.f, comp = 1.f;
};

// ---------------------------------------------------------------------------
// The machine's mixdown and playback, on the stereo bus.
class TapeMachine {
public:
    void prepare(double sampleRate) {
        fs = sampleRate;
        for (auto& c : ch) {
            c.emph.prepare(4.0 * fs); c.sat.reset(); c.up.reset(); c.up2.reset(); c.down.reset(); c.down2.reset(); c.bump.reset(); c.lowCut.reset(); c.hf1.reset(); c.hf2.reset(); c.hiss.reset();
            c.dcX = c.dcY = 0.f;
            c.line.assign(size_t(fs * 0.02) + 8, 0.f);
            c.dline.assign(c.line.size(), 0.f);
            c.w = 0;
        }
        dcR = float(1.0 - 2.0 * 3.14159265358979 * 8.0 / fs);
        base = 0.003 * fs;   // the transport's delay, around which wow and flutter swing
        osLatency = 39;      // up and down filters: 31 + 31 at 2x, 16 + 16 at 4x = 39 host samples
        wowPh = flutPh = 0.0; drift = 0.f; driftT = 0.f; driftCount = 0;
        inMix = 0.f;
        configured = false;
    }

    // drive 0..24 dB, bias/bump/hf/wow/hiss/mix 0..1
    void set(float driveDb, float bias, float bump, float hf, float wow, float hiss, float mix) {
        if (configured && driveDb == pDrive && bias == pBias && bump == pBump && hf == pHf && wow == pWow && hiss == pHiss && mix == pMix) return;
        configured = true;
        pDrive = driveDb; pBias = bias; pBump = bump; pHf = hf; pWow = wow; pHiss = hiss; pMix = mix;
        g = std::pow(10.f, std::clamp(driveDb, 0.f, 24.f) / 20.f);
        b = tape::biasAmount(bias);
        comp = float(tape::makeup(g, b));
        for (auto& c : ch) {
            c.bump.peak(fs, 72.0, 0.9, 4.0 * std::pow(double(std::clamp(bump, 0.f, 1.f)), 1.5));   // v0.26: gentler (50%: 1.4 dB)
            c.lowCut.highpass(fs, 22.0, 0.6);
            const double cut = 20000.0 * std::pow(0.25, std::pow(double(std::clamp(hf, 0.f, 1.f)), 1.6));   // 20 kHz .. 5 kHz (v0.26: 50% is 13.8 kHz)
            c.hf1.lowpass(fs, cut, 0.6); c.hf2.lowpass(fs, cut * 1.3, 0.55);
            c.hiss.highpass(fs, 900.0, 0.5);
        }
        wowDepth = std::pow(std::clamp(wow, 0.f, 1.f), 2.f);   // v0.26: faint until past halfway
        hissLevel = 0.004f * std::pow(std::clamp(hiss, 0.f, 1.f), 3.f);
        targetMix = std::clamp(mix, 0.f, 1.f);
    }

    bool active() const { return targetMix > 0.0005f || inMix > 0.f; }

    void process(float& l, float& r) {
        // switching the machine in or out fades over 20 ms (it adds 3 ms of delay)
        const float inTarget = targetMix > 0.0005f ? 1.f : 0.f;
        if (inMix != inTarget) {
            const float step = float(1.0 / (0.02 * fs));
            inMix = inTarget > inMix ? std::min(inTarget, inMix + step) : std::max(inTarget, inMix - step);
        }
        if (inMix <= 0.f) return;
        mixS += (targetMix - mixS) * 0.002f;

        // transport: slow wandering wow plus faster flutter
        if (--driftCount <= 0) { driftT = rng.bi(); driftCount = int(fs * 0.25); }
        drift += (driftT - drift) * float(4.0 / fs);
        const double wowHz = 0.55 * (1.0 + 0.3 * drift), flutHz = 9.3;
        wowPh += wowHz / fs; if (wowPh >= 1.0) wowPh -= 1.0;
        flutPh += flutHz / fs; if (flutPh >= 1.0) flutPh -= 1.0;
        // depths as pitch deviation: wow up to 0.35 %, flutter up to 0.06 %
        const double wowA = wowDepth * 0.0035 / (6.2831853 * wowHz) * fs;
        const double flutA = wowDepth * 0.0006 / (6.2831853 * flutHz) * fs;
        const double d = base + wowA * std::sin(6.2831853 * wowPh) * (0.8 + 0.2 * drift)
                       + flutA * std::sin(6.2831853 * flutPh);

        float* io[2] = { &l, &r };
        for (int k = 0; k < 2; ++k) {
            auto& c = ch[size_t(k)];
            const float dry = *io[k];
            float u[2], q[4];
            c.up.process(dry, u[0], u[1]);
            c.up2.process(u[0], q[0], q[1]);
            c.up2.process(u[1], q[2], q[3]);
            for (auto& v : q) {
                const float e = c.emph.pre.process(v);
                v = c.emph.post.process(c.sat.process(e * g, b) * comp);
            }
            u[0] = c.down2.process(q); u[1] = c.down2.process(q + 2);
            float y = c.down.process(u);
            y = c.bump.process(y);
            y = c.lowCut.process(y);
            y = c.hf2.process(c.hf1.process(y));
            // the transport delay: the tape path and the dry path both pass through it
            const size_t n = c.line.size();
            c.line[c.w] = y;
            c.dline[c.w] = dry;
            const double rp = double(c.w) - d + double(n) * 4.0;
            const size_t i0 = size_t(rp) % n, i1 = (i0 + 1) % n;
            const float fr = float(rp - std::floor(rp));
            float wet = c.line[i0] + (c.line[i1] - c.line[i0]) * fr;
            const float dryD = c.dline[(c.w + n - size_t(base) - size_t(osLatency)) % n];
            wet += c.hiss.process(rng.bi()) * hissLevel;
            const float o = wet - c.dcX + dcR * c.dcY; c.dcX = wet; c.dcY = o;
            c.w = (c.w + 1) % n;
            const float tapeOut = dryD + (o - dryD) * mixS;
            *io[k] = dry + (tapeOut - dry) * inMix;
        }
    }

private:
    struct Channel {
        tape::Emphasis emph;
        tape::Saturator sat;
        tape::Upsampler2<63> up;     // 1x -> 2x
        tape::Upsampler2<33> up2;    // 2x -> 4x (only has to keep images off the 2x band)
        Decimator<2, 33> down2;      // 4x -> 2x
        Decimator<2, 63> down;       // 2x -> 1x
        tape::Biquad bump, lowCut, hf1, hf2, hiss;
        std::vector<float> line;
        std::vector<float> dline;
        size_t w = 0;
        float dcX = 0.f, dcY = 0.f;
    };
    std::array<Channel, 2> ch;
    double fs = 48000.0, base = 144.0, wowPh = 0.0, flutPh = 0.0;
    int osLatency = 39;
    float g = 1.f, b = 0.f, comp = 1.f, wowDepth = 0.f, hissLevel = 0.f, targetMix = 0.f, mixS = 0.f, inMix = 0.f, dcR = 0.999f;
    float drift = 0.f, driftT = 0.f;
    int driftCount = 0;
    bool configured = false;
    float pDrive = -1.f, pBias = -1.f, pBump = -1.f, pHf = -1.f, pWow = -1.f, pHiss = -1.f, pMix = -1.f;
    Rng rng { 0x7A9Eu };
};

} // namespace drums

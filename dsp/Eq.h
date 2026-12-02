#pragma once
// EQ (v0.26).
//
// TrackEq: three bands on every track (low shelf, a sweepable mid, high
// shelf), after the track's filter and before its effect sends. Gentle,
// broad curves: it is for fitting tracks together, not surgery.
//
// MasterEq: the start of the master chain, before the bus compressor: a low
// cut, low and high shelves, and two mid bands with their own width.
//
// The bands are the usual second-order designs (RBJ's cookbook), run in
// double precision so low shelves stay clean at high sample rates. Settings
// glide (about 20 ms) so turning a knob never steps or clicks, and an EQ with
// every band at 0 dB (and the low cut off) is skipped entirely.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace drums {
namespace eq {

constexpr double kPi = 3.14159265358979323846;

struct Coeffs {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    // magnitude in dB at f Hz (for the curves on screen)
    double magnitudeDb(double fs, double f) const {
        const double w = 2.0 * kPi * f / fs;
        const std::complex<double> z1 = std::polar(1.0, -w), z2 = z1 * z1;
        const auto h = (b0 + b1 * z1 + b2 * z2) / (1.0 + a1 * z1 + a2 * z2);
        return 20.0 * std::log10(std::max(1e-12, std::abs(h)));
    }

    static Coeffs normalised(double b0, double b1, double b2, double a0, double a1, double a2) {
        return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
    }
    static double clampF(double fs, double f) { return std::clamp(f, 10.0, 0.45 * fs); }

    static Coeffs peak(double fs, double f, double q, double db) {
        const double A = std::pow(10.0, db / 40.0), w = 2.0 * kPi * clampF(fs, f) / fs, al = std::sin(w) / (2.0 * q), c = std::cos(w);
        return normalised(1.0 + al * A, -2.0 * c, 1.0 - al * A, 1.0 + al / A, -2.0 * c, 1.0 - al / A);
    }
    // shelves with slope S = 0.8: a broad, gentle step, with only a hint of overshoot
    static Coeffs lowShelf(double fs, double f, double db) {
        const double A = std::pow(10.0, db / 40.0), w = 2.0 * kPi * clampF(fs, f) / fs, c = std::cos(w), s = std::sin(w);
        const double al = s / 2.0 * std::sqrt((A + 1.0 / A) * (1.0 / 0.8 - 1.0) + 2.0), r = 2.0 * std::sqrt(A) * al;
        return normalised(A * ((A + 1.0) - (A - 1.0) * c + r), 2.0 * A * ((A - 1.0) - (A + 1.0) * c), A * ((A + 1.0) - (A - 1.0) * c - r),
                          (A + 1.0) + (A - 1.0) * c + r, -2.0 * ((A - 1.0) + (A + 1.0) * c), (A + 1.0) + (A - 1.0) * c - r);
    }
    static Coeffs highShelf(double fs, double f, double db) {
        const double A = std::pow(10.0, db / 40.0), w = 2.0 * kPi * clampF(fs, f) / fs, c = std::cos(w), s = std::sin(w);
        const double al = s / 2.0 * std::sqrt((A + 1.0 / A) * (1.0 / 0.8 - 1.0) + 2.0), r = 2.0 * std::sqrt(A) * al;
        return normalised(A * ((A + 1.0) + (A - 1.0) * c + r), -2.0 * A * ((A - 1.0) + (A + 1.0) * c), A * ((A + 1.0) + (A - 1.0) * c - r),
                          (A + 1.0) - (A - 1.0) * c + r, 2.0 * ((A - 1.0) - (A + 1.0) * c), (A + 1.0) - (A - 1.0) * c - r);
    }
    static Coeffs highPass(double fs, double f, double q) {
        const double w = 2.0 * kPi * clampF(fs, f) / fs, al = std::sin(w) / (2.0 * q), c = std::cos(w);
        return normalised((1.0 + c) / 2.0, -(1.0 + c), (1.0 + c) / 2.0, 1.0 + al, -2.0 * c, 1.0 - al);
    }
};

struct Biquad {
    Coeffs k;
    double z1 = 0.0, z2 = 0.0;
    void reset() { z1 = z2 = 0.0; }
    float process(float xf) {
        const double x = xf, y = k.b0 * x + z1;
        z1 = k.b1 * x - k.a1 * y + z2;
        z2 = k.b2 * x - k.a2 * y;
        return float(y);
    }
};

// One setting that glides: gains in dB, frequencies on a log scale.
struct Glide {
    double cur = 0.0, target = 0.0;
    void snap(double v) { cur = target = v; }
    bool step(double k) {   // true while it moves
        if (cur == target) return false;
        cur += (target - cur) * k;
        if (std::abs(target - cur) < 1e-4) cur = target;
        return true;
    }
};

// The mid band's width: a fixed, musical Q.
constexpr double kTrackMidQ = 0.9;

} // namespace eq

// ---------------------------------------------------------------------------
class TrackEq {
public:
    enum { LoGain, LoFreq, MidGain, MidFreq, HiGain, HiFreq, NumParams };

    void prepare(double sampleRate) {
        fs = sampleRate;
        glideK = 1.0 - std::exp(-16.0 / (0.02 * fs));   // updated every 16 samples
        for (auto& b : bands) b.reset();
        primed = false;
    }
    // gains -12..12 dB; frequencies in Hz
    void set(const float* p) {
        const double t[NumParams] = { p[LoGain], std::log(std::max(1.f, p[LoFreq])), p[MidGain], std::log(std::max(1.f, p[MidFreq])),
                                      p[HiGain], std::log(std::max(1.f, p[HiFreq])) };
        for (int i = 0; i < NumParams; ++i) { if (primed) g[size_t(i)].target = t[i]; else g[size_t(i)].snap(t[i]); }
        if (!primed) { primed = true; design(); }
    }
    // flat and staying flat: nothing to do
    bool active() const {
        for (int i : { LoGain, MidGain, HiGain }) if (g[size_t(i)].cur != 0.0 || g[size_t(i)].target != 0.0) return true;
        return false;
    }
    float process(float x) {
        if (++count >= 16) {
            count = 0;
            bool moved = false;
            for (auto& v : g) moved |= v.step(glideK);
            if (moved) design();
        }
        for (auto& b : bands) x = b.process(x);
        return x;
    }
    // the settings' response, for drawing (no state)
    static double responseDb(double fs, const float* p, double f) {
        return eq::Coeffs::lowShelf(fs, p[LoFreq], p[LoGain]).magnitudeDb(fs, f)
             + eq::Coeffs::peak(fs, p[MidFreq], eq::kTrackMidQ, p[MidGain]).magnitudeDb(fs, f)
             + eq::Coeffs::highShelf(fs, p[HiFreq], p[HiGain]).magnitudeDb(fs, f);
    }

private:
    void design() {
        bands[0].k = eq::Coeffs::lowShelf(fs, std::exp(g[LoFreq].cur), g[LoGain].cur);
        bands[1].k = eq::Coeffs::peak(fs, std::exp(g[MidFreq].cur), eq::kTrackMidQ, g[MidGain].cur);
        bands[2].k = eq::Coeffs::highShelf(fs, std::exp(g[HiFreq].cur), g[HiGain].cur);
    }
    double fs = 48000.0, glideK = 0.05;
    std::array<eq::Glide, NumParams> g {};
    std::array<eq::Biquad, 3> bands {};
    int count = 0;
    bool primed = false;
};

// ---------------------------------------------------------------------------
class MasterEq {
public:
    enum { LowCut, LoGain, LoFreq, M1Gain, M1Freq, M1Width, M2Gain, M2Freq, M2Width, HiGain, HiFreq, NumParams };
    static constexpr float kLowCutOff = 10.f;   // Low Cut at (or under) this: off

    void prepare(double sampleRate) {
        fs = sampleRate;
        glideK = 1.0 - std::exp(-16.0 / (0.02 * fs));
        for (auto& c : ch) for (auto& b : c) b.reset();
        primed = false;
    }
    void set(const float* p) {
        double t[NumParams];
        for (int i = 0; i < NumParams; ++i) t[i] = p[i];
        for (int i : { LowCut, LoFreq, M1Freq, M2Freq, HiFreq }) t[i] = std::log(std::max(1.0, t[i]));
        for (int i = 0; i < NumParams; ++i) { if (primed) g[size_t(i)].target = t[i]; else g[size_t(i)].snap(t[i]); }
        cutOn = p[LowCut] > kLowCutOff + 0.05f;
        if (!primed) { primed = true; design(); }
    }
    bool active() const {
        if (cutOn || cutWas) return true;
        for (int i : { LoGain, M1Gain, M2Gain, HiGain }) if (g[size_t(i)].cur != 0.0 || g[size_t(i)].target != 0.0) return true;
        return false;
    }
    void process(float& l, float& r) {
        if (++count >= 16) {
            count = 0;
            bool moved = false;
            for (auto& v : g) moved |= v.step(glideK);
            if (moved || cutOn != cutWas) design();
        }
        for (int c = 0; c < 2; ++c) {
            float x = c == 0 ? l : r;
            auto& b = ch[size_t(c)];
            if (cutWas) x = b[1].process(b[0].process(x));   // 24 dB/octave
            for (size_t i = 2; i < b.size(); ++i) x = b[i].process(x);
            (c == 0 ? l : r) = x;
        }
    }
    // width 0..1: narrow (Q 3) to broad (Q 0.4)
    static double widthToQ(double w) { return 3.0 * std::pow(0.4 / 3.0, std::clamp(w, 0.0, 1.0)); }
    static double responseDb(double fs, const float* p, double f) {
        double db = 0.0;
        if (p[LowCut] > kLowCutOff + 0.05f) db += 2.0 * eq::Coeffs::highPass(fs, p[LowCut], 0.707).magnitudeDb(fs, f);
        db += eq::Coeffs::lowShelf(fs, p[LoFreq], p[LoGain]).magnitudeDb(fs, f);
        db += eq::Coeffs::peak(fs, p[M1Freq], widthToQ(p[M1Width]), p[M1Gain]).magnitudeDb(fs, f);
        db += eq::Coeffs::peak(fs, p[M2Freq], widthToQ(p[M2Width]), p[M2Gain]).magnitudeDb(fs, f);
        db += eq::Coeffs::highShelf(fs, p[HiFreq], p[HiGain]).magnitudeDb(fs, f);
        return db;
    }

private:
    void design() {
        if (cutOn && !cutWas) for (auto& c : ch) { c[0].reset(); c[1].reset(); }
        cutWas = cutOn;
        const auto hp = eq::Coeffs::highPass(fs, std::exp(g[LowCut].cur), 0.707);
        const auto ls = eq::Coeffs::lowShelf(fs, std::exp(g[LoFreq].cur), g[LoGain].cur);
        const auto p1 = eq::Coeffs::peak(fs, std::exp(g[M1Freq].cur), widthToQ(g[M1Width].cur), g[M1Gain].cur);
        const auto p2 = eq::Coeffs::peak(fs, std::exp(g[M2Freq].cur), widthToQ(g[M2Width].cur), g[M2Gain].cur);
        const auto hs = eq::Coeffs::highShelf(fs, std::exp(g[HiFreq].cur), g[HiGain].cur);
        for (auto& c : ch) { c[0].k = hp; c[1].k = hp; c[2].k = ls; c[3].k = p1; c[4].k = p2; c[5].k = hs; }
    }
    double fs = 48000.0, glideK = 0.05;
    std::array<eq::Glide, NumParams> g {};
    std::array<std::array<eq::Biquad, 6>, 2> ch {};
    int count = 0;
    bool primed = false, cutOn = false, cutWas = false;
};

} // namespace drums

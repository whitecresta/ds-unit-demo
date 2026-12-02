#pragma once
// Loudness and true-peak measurement (v0.24), after ITU-R BS.1770 and EBU R128.
//
// TruePeakDetector: the peak between samples as well as on them, from a 4x
// oversampled copy (a 48-tap interpolator, as BS.1770's annex describes).
// It answers six samples late: each call reports the stretch from sample t-6
// up to sample t-5, the sample itself and the three points between.
//
// LoudnessMeter: K-weighting (the standard's two filters, designed for any
// sample rate), then:
//   momentary: the last 400 ms
//   short-term: the last 3 s
//   integrated: since the last reset, from 400 ms blocks every 100 ms, gated
//               at -70 LUFS and then at 10 LU below the level of what passed
// and the highest true peak since the last reset.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace drums {

// (M_PI isn't standard C++: MSVC lacks it)
inline constexpr double kLoudnessPi = 3.14159265358979323846;

class TruePeakDetector {
public:
    static constexpr int kDelay = 6;                 // samples late
    static constexpr int kTaps = 12;                 // per phase (48 in all)
    TruePeakDetector() { design(); reset(); }
    void reset() { hist.fill(0.f); pos = 0; }
    // the peak (absolute) from sample t-6 to t-5; oversampled only when wantTrue
    float process(float x, bool wantTrue = true) {
        hist[size_t(pos)] = hist[size_t(pos + kTaps)] = x;   // (a doubled ring: reads never wrap)
        const float* h = &hist[size_t(pos + 1)];             // h[0] oldest .. h[kTaps-1] newest
        if (++pos >= kTaps) pos = 0;
        float pk = std::abs(h[kTaps - 1 - kDelay]);          // the sample t-6
        if (!wantTrue) return pk;
        for (int k = 0; k < 4; ++k) {
            float y = 0.f;
            for (int j = 0; j < kTaps; ++j) y += coef[size_t(k)][size_t(j)] * h[kTaps - 1 - j];
            pk = std::max(pk, std::abs(y));
        }
        return pk;
    }
private:
    void design() {
        // windowed sinc at 4x, cut at the original Nyquist; centre 23.5 (of 0..47)
        constexpr int N = 4 * kTaps;
        const double c = 0.5 * double(N - 1);
        auto bessel0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 25; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
        const double beta = 5.0;
        for (int k = 0; k < 4; ++k) {
            double sum = 0;
            for (int j = 0; j < kTaps; ++j) {
                const double n = double(4 * j + k) - c, u = n / 4.0;
                const double sinc = std::abs(u) < 1e-12 ? 1.0 : std::sin(kLoudnessPi * u) / (kLoudnessPi * u);
                const double r = n / (c + 0.5);
                const double w = bessel0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / bessel0(beta);
                coef[size_t(k)][size_t(j)] = float(sinc * w);
                sum += sinc * w;
            }
            for (auto& v : coef[size_t(k)]) v = float(double(v) / sum);   // each phase passes DC at 1
        }
        // phase k is the signal at t - 5.875 + k / 4: the four points between samples t-6 and t-5
    }
    std::array<std::array<float, kTaps>, 4> coef {};
    std::array<float, 2 * kTaps> hist {};
    int pos = 0;
};

class LoudnessMeter {
public:
    void prepare(double rate) {
        fs = rate;
        designK();
        subLen = std::max(1, int(std::lround(0.1 * rate)));
        reset();
    }
    void reset() {
        for (auto& s : st) s = {};
        subs.fill(0.0); nSubs = 0; subPos = 0; acc = 0.0; accN = 0;
        resetIntegrated();
        tpL.reset(); tpR.reset();
        mom = shortT = -200.0;
    }
    // Reset: integrated loudness and the highest true peak start again
    void resetIntegrated() {
        std::fill(binCount.begin(), binCount.end(), 0u);
        std::fill(binEnergy.begin(), binEnergy.end(), 0.0);
        integ = -200.0; tpMax = 0.f; blocks = 0;
    }
    void process(const float* L, const float* R, int n) {
        for (int i = 0; i < n; ++i) {
            const double l = kweight(0, L[i]), r = kweight(1, R ? R[i] : L[i]);
            acc += l * l + r * r;
            tpMax = std::max({ tpMax, tpL.process(L[i]), tpR.process(R ? R[i] : L[i]) });
            if (++accN >= subLen) endSub();
        }
    }
    double momentaryLufs() const { return mom; }
    double shortTermLufs() const { return shortT; }
    double integratedLufs() const { return integ; }   // -200 until there is something above the gate
    float truePeakMaxDb() const { return 20.f * std::log10(std::max(1e-10f, tpMax)); }
    int64_t gatedBlocks() const { return blocks; }
    static double lufs(double meanSquare) { return meanSquare > 0.0 ? -0.691 + 10.0 * std::log10(meanSquare) : -200.0; }

private:
    struct Biquad { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };
    struct State { double z[2][2] {}; };   // per stage: two states (transposed direct form II)
    void designK() {
        // the standard's two filters for any sample rate (as libebur128 derives them; at 48 kHz
        // these give the coefficients printed in BS.1770)
        // stage 1: the head's high shelf (+4 dB above about 1.7 kHz)
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan(kLoudnessPi * f0 / fs), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            k1.b0 = (Vh + Vb * K / Q + K * K) / a0;
            k1.b1 = 2.0 * (K * K - Vh) / a0;
            k1.b2 = (Vh - Vb * K / Q + K * K) / a0;
            k1.a1 = 2.0 * (K * K - 1.0) / a0;
            k1.a2 = (1.0 - K / Q + K * K) / a0;
        }
        // stage 2: the RLB high-pass (about 38 Hz), numerator 1, -2, 1
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan(kLoudnessPi * f0 / fs), a0 = 1.0 + K / Q + K * K;
            k2.b0 = 1; k2.b1 = -2; k2.b2 = 1;
            k2.a1 = 2.0 * (K * K - 1.0) / a0;
            k2.a2 = (1.0 - K / Q + K * K) / a0;
        }
    }
    static double run(const Biquad& b, double* z, double x) {
        const double y = b.b0 * x + z[0];
        z[0] = b.b1 * x - b.a1 * y + z[1];
        z[1] = b.b2 * x - b.a2 * y;
        return y;
    }
    double kweight(int ch, float x) {
        auto& s = st[size_t(ch)];
        return run(k2, s.z[1], run(k1, s.z[0], double(x)));
    }
    void endSub() {
        subs[size_t(subPos)] = acc / double(subLen);
        subPos = (subPos + 1) % int(subs.size());
        nSubs = std::min(nSubs + 1, int(subs.size()));
        acc = 0.0; accN = 0;
        auto meanOf = [&](int count) {
            double e = 0.0; const int c = std::min(count, nSubs);
            for (int k = 1; k <= c; ++k) e += subs[size_t((subPos - k + int(subs.size())) % int(subs.size()))];
            return c > 0 ? e / double(c) : 0.0;
        };
        mom = lufs(meanOf(4));
        shortT = lufs(meanOf(30));
        if (nSubs >= 4) addBlock(meanOf(4));   // a 400 ms block every 100 ms (75% overlap)
    }
    static constexpr double kLo = -70.0, kStep = 0.05;
    static constexpr int kBins = 1700;   // -70 .. +15 LUFS
    void addBlock(double e) {
        const double l = lufs(e);
        if (l < kLo) return;   // the absolute gate
        const int b = std::clamp(int((l - kLo) / kStep), 0, kBins - 1);
        ++binCount[size_t(b)]; binEnergy[size_t(b)] += e; ++blocks;
        // the relative gate: 10 LU below the level of everything above -70
        double sumE = 0.0; uint64_t cnt = 0;
        for (int i = 0; i < kBins; ++i) { sumE += binEnergy[size_t(i)]; cnt += binCount[size_t(i)]; }
        const double rel = lufs(sumE / double(cnt)) - 10.0;
        const int from = std::clamp(int(std::ceil((rel - kLo) / kStep)), 0, kBins);
        sumE = 0.0; cnt = 0;
        for (int i = from; i < kBins; ++i) { sumE += binEnergy[size_t(i)]; cnt += binCount[size_t(i)]; }
        integ = cnt ? lufs(sumE / double(cnt)) : -200.0;
    }

    double fs = 48000.0;
    Biquad k1, k2;
    std::array<State, 2> st {};
    std::array<double, 30> subs {};
    int nSubs = 0, subPos = 0, subLen = 4800, accN = 0;
    double acc = 0.0, mom = -200.0, shortT = -200.0, integ = -200.0;
    std::vector<uint32_t> binCount = std::vector<uint32_t>(kBins, 0u);
    std::vector<double> binEnergy = std::vector<double>(kBins, 0.0);
    int64_t blocks = 0;
    TruePeakDetector tpL, tpR;
    float tpMax = 0.f;
};

} // namespace drums

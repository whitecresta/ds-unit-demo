// Checks the OTA cascade (dsp/Ladder.h, OtaCascade) against its circuit
// equations integrated finely (RK4 at 16 times the rate): tuning,
// self-oscillation (bounded by the feedback diodes), harmonics, the even
// harmonics its bias brings, and cost. Compares the transistor ladder.
//   test_ota

#include "../dsp/Ladder.h"

#include <chrono>
#include <functional>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace drums;

namespace {

constexpr double kFs = 176400.0;   // a voice's rate at 44.1 kHz (the lowest it runs at)
constexpr int kRefOs = 16;

// Band-limited sawtooth (additive, to 20 kHz), as a table read with cubic interpolation.
struct BlSaw {
    std::vector<double> t;
    double hz;
    explicit BlSaw(double f) : hz(f) {
        const int n = 8192;
        t.resize(size_t(n + 3));
        const int harm = int(20000.0 / f);
        for (int i = 0; i < n + 3; ++i) {
            const double ph = 2.0 * M_PI * double(i - 1) / n;
            double v = 0.0;
            for (int h = 1; h <= harm; ++h) v += std::sin(h * ph) / h;
            t[size_t(i)] = v * (2.0 / M_PI);
        }
    }
    double at(double sec) const {
        double p = sec * hz; p -= std::floor(p);
        const double x = p * 8192.0;
        const int i = int(x); const double f = x - i;
        const double a = t[size_t(i)], b = t[size_t(i + 1)], c = t[size_t(i + 2)], d = t[size_t(i + 3)];
        return b + 0.5 * f * (c - a + f * (2.0 * a - 5.0 * b + 4.0 * c - d + f * (3.0 * (b - c) + d - a)));
    }
};

// The circuit equations, RK4.
struct Reference {
    double y[4] {}, wc = 0, k = 0, h = 0;
    void set(double hz, double fb, double rate) { wc = 2.0 * M_PI * hz; k = fb; h = 1.0 / rate; }
    static double f(double v) {
        const double b = OtaCascade::kBias, tb = std::tanh(b);
        return (std::tanh(v + b) - tb) / (1.0 - tb * tb);
    }
    void deriv(const double* v, double x, double* d) const {
        const double Vd = OtaCascade::kDiode;
        d[0] = wc * f(x - Vd * std::tanh(k * v[3] / Vd) - v[0]);
        d[1] = wc * f(v[0] - v[1]);
        d[2] = wc * f(v[1] - v[2]);
        d[3] = wc * f(v[2] - v[3]);
    }
    void step(double x0, double x1) {   // input at the start and end of the step
        double k1[4], k2[4], k3[4], k4[4], v[4];
        const double xm = 0.5 * (x0 + x1);
        deriv(y, x0, k1);
        for (int i = 0; i < 4; ++i) v[i] = y[i] + 0.5 * h * k1[i];
        deriv(v, xm, k2);
        for (int i = 0; i < 4; ++i) v[i] = y[i] + 0.5 * h * k2[i];
        deriv(v, xm, k3);
        for (int i = 0; i < 4; ++i) v[i] = y[i] + h * k3[i];
        deriv(v, x1, k4);
        for (int i = 0; i < 4; ++i) y[i] += h / 6.0 * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
    }
};

// Huovilainen (DAFx-04): Euler, one-pole stages with tanh, a half-sample delay
// in the feedback. Without his tuning table (it is near-exact at these rates).
struct Huovilainen {
    float y[4] {}, w[4] {}, g = 0, k = 0, last = 0;
    void set(float hz, float fb, double rate) { g = float(1.0 - std::exp(-2.0 * M_PI * hz / rate)); k = fb; }
    float process(float x) {
        const float fb = 0.5f * (y[3] + last); last = y[3];
        y[0] += g * (std::tanh(x - k * fb) - w[0]); w[0] = std::tanh(y[0]);
        y[1] += g * (w[0] - w[1]); w[1] = std::tanh(y[1]);
        y[2] += g * (w[1] - w[2]); w[2] = std::tanh(y[2]);
        y[3] += g * (w[2] - std::tanh(y[3])); w[3] = std::tanh(y[3]);
        return y[3];
    }
};

using Signal = std::function<double(double)>;

std::vector<double> runRef(double hz, double k, double secs, const std::function<double(double)>& in) {
    Reference r; r.set(hz, k, kFs * kRefOs);
    const int n = int(secs * kFs);
    std::vector<double> out(static_cast<size_t>(n));
    double prev = in(0.0);
    for (int i = 0; i < n; ++i) {
        for (int j = 1; j <= kRefOs; ++j) {
            const double t = (double(i) + double(j) / kRefOs) / kFs;
            const double x = in(t);
            r.step(prev, x); prev = x;
        }
        out[size_t(i)] = r.y[3];
    }
    return out;
}
template <class F>
std::vector<double> runModel(F& f, double secs, const std::function<double(double)>& in) {
    const int n = int(secs * kFs);
    std::vector<double> out(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) out[size_t(i)] = f.process(float(in(double(i + 1) / kFs)));
    return out;
}

// Amplitude of harmonic h of f0 over [a, b) (Goertzel with a Hann window).
double harmonic(const std::vector<double>& x, size_t a, size_t b, double hz) {
    const double w = 2.0 * M_PI * hz / kFs, ww = 2.0 * M_PI / double(b - a);
    double re = 0, im = 0, wsum = 0;
    double c = 1, s = 0, cw = 1, sw = 0;                       // rotating phasors for the tone and the window
    const double dc = std::cos(w), ds = std::sin(w), dcw = std::cos(ww), dsw = std::sin(ww);
    for (size_t i = a; i < b; ++i) {
        const double win = 0.5 - 0.5 * cw;
        re += x[i] * win * c; im -= x[i] * win * s; wsum += win;
        const double c2 = c * dc - s * ds; s = s * dc + c * ds; c = c2;
        const double cw2 = cw * dcw - sw * dsw; sw = sw * dcw + cw * dsw; cw = cw2;
    }
    return 2.0 * std::sqrt(re * re + im * im) / wsum;
}

// Frequency of the largest peak of the spectrum of x (zero-padded FFT-free search: golden scan).
double peakHz(const std::vector<double>& x, double lo, double hi) {
    double best = 0, bestHz = lo;
    for (double f = lo; f <= hi; f *= 1.004) {
        const double m = harmonic(x, 0, x.size(), f);
        if (m > best) { best = m; bestHz = f; }
    }
    const double c = bestHz;
    for (double f = c / 1.005; f <= c * 1.005; f *= 1.0001) {   // refine to a fifth of a cent
        const double m = harmonic(x, 0, x.size(), f);
        if (m > best) { best = m; bestHz = f; }
    }
    return bestHz;
}

// Steady oscillation: frequency from zero crossings, and RMS, over the last half.
void oscillation(const std::vector<double>& x, double& hz, double& rms) {
    const size_t a = x.size() / 2;
    int cross = 0; double first = -1, lastc = -1; double sum = 0;
    for (size_t i = a + 1; i < x.size(); ++i) {
        sum += x[i] * x[i];
        if (x[i - 1] < 0 && x[i] >= 0) {
            const double t = double(i - 1) + x[i - 1] / (x[i - 1] - x[i]);
            if (first < 0) first = t; else ++cross;
            lastc = t;
        }
    }
    hz = cross > 0 ? kFs * cross / (lastc - first) : 0.0;
    rms = std::sqrt(sum / double(x.size() - a));
}

double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

} // namespace

int main(int argc, char** argv) {
    const bool compare = argc > 1 && std::strcmp(argv[1], "--compare") == 0;
    int failures = 0;
    auto check = [&](bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++failures; };

    // 1. tuning: the resonant peak of a small impulse, k = 3.6 (linear)
    std::printf("Tuning (resonant peak, k = 3.6, small signal), cents from the circuit:\n");
    std::printf("  %8s %10s %10s %10s %10s\n", "cutoff", "circuit", "ZDF", "ZDF x2", "ladder");
    double worstTune = 0;
    for (double hz : { 100.0, 500.0, 2000.0, 6000.0, 12000.0, 18000.0 }) {
        auto imp = [](double t) { return t <= 1.0 / kFs + 1e-12 ? 1e-4 : 0.0; };
        auto ref = runRef(hz, 3.6, 0.25, imp);
        OtaCascade l2; l2.setSampleRate(kFs); l2.set(float(hz), 3.6f);
        OtaCascade l1 = l2; l1.iterations = 2;
        Ladder hv; hv.setSampleRate(kFs); hv.set(float(hz), 3.6f);
        auto a = runModel(l2, 0.25, imp), b = runModel(l1, 0.25, imp), c = runModel(hv, 0.25, imp);
        const double pr = peakHz(ref, hz * 0.7, hz * 1.3);
        const double p2 = peakHz(a, hz * 0.7, hz * 1.3), p1 = peakHz(b, hz * 0.7, hz * 1.3), ph = peakHz(c, hz * 0.7, hz * 1.3);
        std::printf("  %8.0f %10.1f %+10.1f %+10.1f %+10.1f\n", hz, pr, cents(p2, pr), cents(p1, pr), cents(ph, pr));
        worstTune = std::max(worstTune, std::abs(cents(p2, pr)));
    }
    check(worstTune < 5.0, "OTA cascade tuned within 5 cents of the circuit to 18 kHz");

    // 2. self-oscillation: k = 4.3, started by a small kick
    std::printf("Self-oscillation (k = 4.3): frequency in cents and level in dB from the circuit:\n");
    double worstOscHz = 0, worstOscDb = 0;
    for (double hz : { 220.0, 1000.0, 4000.0, 10000.0 }) {
        auto kick = [](double t) { return t <= 1.0 / kFs + 1e-12 ? 0.05 : 0.0; };
        auto ref = runRef(hz, 4.3, 0.4, kick);
        OtaCascade l2; l2.setSampleRate(kFs); l2.set(float(hz), 4.3f);
        Ladder hv; hv.setSampleRate(kFs); hv.set(float(hz), 4.3f);
        auto a = runModel(l2, 0.4, kick), c = runModel(hv, 0.4, kick);
        double fr, rr, fa, ra, fc, rc;
        oscillation(ref, fr, rr); oscillation(a, fa, ra); oscillation(c, fc, rc);
        std::printf("  %8.0f Hz: circuit %8.1f Hz %.3f rms | ZDF %+6.1f ct %+5.2f dB | ladder %+6.1f ct %+5.2f dB\n",
                    hz, fr, rr, cents(fa, fr), 20 * std::log10(ra / rr), cents(fc, fr), 20 * std::log10(rc / rr));
        worstOscHz = std::max(worstOscHz, std::abs(cents(fa, fr)));
        worstOscDb = std::max(worstOscDb, std::abs(20 * std::log10(ra / rr)));
    }
    check(worstOscHz < 8.0 && worstOscDb < 0.3, "OTA cascade self-oscillates at the circuit's pitch and level");

    // 3. harmonics: a 110 Hz saw at three levels into 1 kHz, k = 2.5
    std::printf("Harmonics (110 Hz saw into 1 kHz, k = 2.5): RMS error of H1..H10, %% of H1:\n");
    BlSaw saw(110.0);
    double worstH = 0;
    for (double amp : { 0.5, 2.0, 6.0 }) {
        auto in = [&](double t) { return amp * saw.at(t); };
        auto ref = runRef(1000.0, 2.5, 0.3, in);
        OtaCascade l2; l2.setSampleRate(kFs); l2.set(1000.f, 2.5f);
        OtaCascade l1 = l2; l1.iterations = 2;
        OtaCascade l0 = l2; l0.extrapolate = false;
        Ladder hv; hv.setSampleRate(kFs); hv.set(1000.f, 2.5f);
        auto a = runModel(l2, 0.3, in), b = runModel(l1, 0.3, in), c = runModel(hv, 0.3, in), d = runModel(l0, 0.3, in);
        const size_t s0 = size_t(0.1 * kFs), s1 = size_t(0.3 * kFs) - 1;
        double ea = 0, eb = 0, ec = 0, ed = 0, h1 = harmonic(ref, s0, s1, 110.0);
        for (int h = 1; h <= 10; ++h) {
            const double r = harmonic(ref, s0, s1, 110.0 * h);
            ea += std::pow(harmonic(a, s0, s1, 110.0 * h) - r, 2);
            eb += std::pow(harmonic(b, s0, s1, 110.0 * h) - r, 2);
            ec += std::pow(harmonic(c, s0, s1, 110.0 * h) - r, 2);
            ed += std::pow(harmonic(d, s0, s1, 110.0 * h) - r, 2);
        }
        ed = 100 * std::sqrt(ed / 10) / h1;
        ea = 100 * std::sqrt(ea / 10) / h1; eb = 100 * std::sqrt(eb / 10) / h1; ec = 100 * std::sqrt(ec / 10) / h1;
        std::printf("  level %.1f: ZDF %.4f%%  ZDF x2 %.4f%%  ZDF (no extrapolation) %.4f%%  ladder %.3f%%\n", amp, ea, eb, ed, ec);
        worstH = std::max(worstH, ea);
    }
    check(worstH < 0.05, "OTA cascade's harmonics within 0.05% of the circuit at every drive");
    {   // a hard case: a loud 55 Hz square into 3 kHz near self-oscillation
        BlSaw a(55.0);
        auto in = [&](double t) { return 6.0 * (a.at(t) - a.at(t + 0.5 / 55.0)); };
        auto ref = runRef(3000.0, 3.9, 0.3, in);
        OtaCascade l; l.setSampleRate(kFs); l.set(3000.f, 3.9f);
        auto m = runModel(l, 0.3, in);
        const size_t s0 = size_t(0.1 * kFs), s1 = size_t(0.3 * kFs) - 1;
        double e = 0, h1 = harmonic(ref, s0, s1, 55.0);
        for (int h = 1; h <= 60; ++h) e += std::pow(harmonic(m, s0, s1, 55.0 * h) - harmonic(ref, s0, s1, 55.0 * h), 2);
        e = 100 * std::sqrt(e / 60) / h1;
        std::printf("  loud square into 3 kHz, k = 3.9: H1..H60 error %.4f%% of H1\n", e);
        check(e < 0.1, "OTA cascade holds up driven hard near self-oscillation");
    }

    // 3b. the bias brings even harmonics; the transistor ladder (symmetric) has none
    {
        auto sine = [](double t) { return 1.0 * std::sin(2.0 * M_PI * 200.0 * t); };
        OtaCascade o; o.setSampleRate(kFs); o.set(2000.f, 1.f);
        Ladder l; l.setSampleRate(kFs); l.set(2000.f, 1.f);
        auto a = runModel(o, 0.3, sine), b = runModel(l, 0.3, sine);
        const size_t s0 = size_t(0.1 * kFs), s1 = size_t(0.3 * kFs) - 1;
        const double ho = harmonic(a, s0, s1, 400.0) / harmonic(a, s0, s1, 200.0), hl = harmonic(b, s0, s1, 400.0) / harmonic(b, s0, s1, 200.0);
        const double h3o = harmonic(a, s0, s1, 600.0) / harmonic(a, s0, s1, 200.0), h3l = harmonic(b, s0, s1, 600.0) / harmonic(b, s0, s1, 200.0);
        std::printf("Even harmonics (200 Hz sine at full level into 2 kHz): H2 %.3f%% OTA, %.4f%% ladder; H3 %.3f%% OTA, %.3f%% ladder\n",
                    100 * ho, 100 * hl, 100 * h3o, 100 * h3l);
        check(ho > 0.0002 && hl < 0.0001, "the OTA's bias adds a 2nd harmonic the ladder doesn't have");
    }

    // 4. cost
    {
        OtaCascade l2; l2.setSampleRate(kFs); l2.set(800.f, 3.f); l2.iterations = 1;
        OtaCascade l1 = l2; l1.iterations = 2;
        Ladder hv; hv.setSampleRate(kFs); hv.set(800.f, 3.f);
        const int n = 4000000;
        std::vector<float> in(static_cast<size_t>(n));
        Rng r(7); for (auto& v : in) v = 2.f * r.bi();
        auto time = [&](auto& f) {
            float acc = 0; const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i) acc += f.process(in[size_t(i)]);
            const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / n;
            return std::make_pair(ns, acc);
        };
        auto [n2, a2] = time(l2); auto [n1, a1] = time(l1); auto [nh, ah] = time(hv);
        std::printf("Cost per sample: ZDF (one solve, cutoffs below ~2.5 kHz) %.1f ns, ZDF x2 %.1f ns, transistor ladder %.1f ns  [%g]\n", n2, n1, nh, double(a2 + a1 + ah) * 0);
        std::printf("  a 4x-oversampled voice at 48 kHz: the OTA cascade is %.2f%% of one core\n", n2 * 192000.0 / 1e9 * 100.0);
    }
    (void)compare;
    std::printf(failures ? "%d FAILED\n" : "all OTA checks passed\n", failures);
    return failures ? 1 : 0;
}

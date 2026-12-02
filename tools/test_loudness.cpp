// Checks for the loudness meter and the limiter's v0.24 additions
// (dsp/Loudness.h, dsp/Effects.h): readings against the reference cases of
// EBU Tech 3341 (a 1 kHz tone at -23 dBFS reads -23 LUFS; the gates; the
// windows), true peak between samples, and the limiter's True Peak, Auto
// release and Clip.
//   test_loudness

#include "Effects.h"
#include "Loudness.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace drums;
static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++failures; } else std::printf("ok:   %s\n", m); } while (0)

static std::vector<float> tone(double fs, double hz, double dbfs, double secs, double phase = 0.0) {
    std::vector<float> x(size_t(secs * fs));
    const double a = std::pow(10.0, dbfs / 20.0);
    for (size_t i = 0; i < x.size(); ++i) x[i] = float(a * std::sin(2.0 * M_PI * hz * double(i) / fs + phase));
    return x;
}
static void feed(LoudnessMeter& m, const std::vector<float>& x) { m.process(x.data(), x.data(), int(x.size())); }
// the true peak of a signal, from a 32x band-limited reconstruction (the reference)
static double truePeakRef(const std::vector<float>& x, size_t from, size_t to) {
    double pk = 0.0;
    for (size_t i = from; i < to; ++i)
        for (int k = 0; k < 32; ++k) {
            const double tt = double(i) + k / 32.0;
            double y = 0.0;
            for (long j = long(i) - 64; j <= long(i) + 64; ++j) {
                if (j < 0 || j >= long(x.size())) continue;
                const double u = tt - double(j);
                const double w = 0.5 + 0.5 * std::cos(M_PI * u / 65.0);
                y += x[size_t(j)] * (std::abs(u) < 1e-12 ? 1.0 : std::sin(M_PI * u) / (M_PI * u)) * w;
            }
            pk = std::max(pk, std::abs(y));
        }
    return pk;
}
static double db(double v) { return 20.0 * std::log10(std::max(1e-12, v)); }

int main() {
    std::printf("Loudness (EBU Tech 3341 cases)\n");
    for (double fs : { 44100.0, 48000.0, 96000.0 }) {
        LoudnessMeter m; m.prepare(fs);
        feed(m, tone(fs, 1000.0, -23.0, 20.0));
        char t[160]; std::snprintf(t, sizeof t, "a 1 kHz tone at -23 dBFS in both channels reads -23.0 LUFS at %.1f kHz (M %.2f, S %.2f, I %.2f)",
                                   fs / 1000.0, m.momentaryLufs(), m.shortTermLufs(), m.integratedLufs());
        CHECK(std::abs(m.integratedLufs() + 23.0) < 0.1 && std::abs(m.momentaryLufs() + 23.0) < 0.1 && std::abs(m.shortTermLufs() + 23.0) < 0.1, t);
    }
    {
        const double fs = 48000.0;
        LoudnessMeter m; m.prepare(fs);
        feed(m, tone(fs, 1000.0, -36.0, 10.0)); feed(m, tone(fs, 1000.0, -23.0, 60.0)); feed(m, tone(fs, 1000.0, -36.0, 10.0));
        char t[160]; std::snprintf(t, sizeof t, "Tech 3341 case 3: -36, -23, -36 dBFS (10, 60, 10 s) reads -23.0 (the relative gate leaves the quiet parts out): %.2f", m.integratedLufs());
        CHECK(std::abs(m.integratedLufs() + 23.0) < 0.1, t);
        LoudnessMeter g; g.prepare(fs);
        feed(g, tone(fs, 1000.0, -26.0, 20.0)); feed(g, tone(fs, 1000.0, -20.0, 20.1)); feed(g, tone(fs, 1000.0, -26.0, 20.0));
        std::snprintf(t, sizeof t, "Tech 3341 case 4: -26, -20, -26 dBFS reads -23.0: %.2f", g.integratedLufs());
        CHECK(std::abs(g.integratedLufs() + 23.0) < 0.1, t);
        LoudnessMeter s; s.prepare(fs);
        feed(s, tone(fs, 1000.0, -23.0, 10.0)); std::vector<float> silence(size_t(10 * fs), 0.f); feed(s, silence);
        std::snprintf(t, sizeof t, "silence below the -70 gate doesn't pull integrated down: %.2f", s.integratedLufs());
        CHECK(std::abs(s.integratedLufs() + 23.0) < 0.1, t);
        CHECK(s.momentaryLufs() < -100 && s.shortTermLufs() < -100, "momentary and short-term fall to nothing in silence");
        LoudnessMeter w; w.prepare(fs);
        feed(w, tone(fs, 1000.0, -30.0, 5.0)); feed(w, tone(fs, 1000.0, -20.0, 1.0));
        std::snprintf(t, sizeof t, "a 1 s step up of 10 dB: momentary (400 ms) has it all (%.2f, -20.0), short-term (3 s) a third of it in power (%.2f, -23.98)", w.momentaryLufs(), w.shortTermLufs());
        CHECK(std::abs(w.momentaryLufs() + 20.0) < 0.1 && std::abs(w.shortTermLufs() + 23.98) < 0.1, t);
        // weighting: low bass counts for less, the top for more (the K curve)
        LoudnessMeter lo; lo.prepare(fs); feed(lo, tone(fs, 30.0, -23.0, 5.0));
        LoudnessMeter hi; hi.prepare(fs); feed(hi, tone(fs, 8000.0, -23.0, 5.0));
        std::snprintf(t, sizeof t, "the K weighting: 30 Hz reads %.1f, 8 kHz %.1f (a 1 kHz tone -23.0; the curve is about -9 and +3.3 dB there)", lo.integratedLufs(), hi.integratedLufs());
        CHECK(lo.integratedLufs() < -30.0 && lo.integratedLufs() > -34.0 && hi.integratedLufs() > -20.2 && hi.integratedLufs() < -19.2, t);
        // reset
        m.resetIntegrated();
        CHECK(m.integratedLufs() < -100 && m.truePeakMaxDb() < -100, "Reset clears integrated and the highest true peak");
    }
    std::printf("True peak\n");
    {
        const double fs = 48000.0;
        // a quarter of the sample rate at 45 degrees: every sample lands 3 dB under the real peak
        auto x = tone(fs, fs / 4.0, 0.0, 1.0, M_PI / 4.0);
        float sp = 0.f; for (float v : x) sp = std::max(sp, std::abs(v));
        LoudnessMeter m; m.prepare(fs); feed(m, x);
        char t[160]; std::snprintf(t, sizeof t, "12 kHz at 45 degrees: samples peak at %.2f dBFS, the true peak reads %.2f dBTP (really 0.00)", db(sp), m.truePeakMaxDb());
        CHECK(db(sp) < -2.9 && std::abs(m.truePeakMaxDb()) < 0.5, t);
        double worst = 0.0;
        for (double hz : { 997.0, 5000.0, 10000.0, 15000.0, 18000.0 }) {
            auto y = tone(fs, hz, -6.0, 0.5, 0.3);
            LoudnessMeter q; q.prepare(fs); feed(q, y);
            worst = std::max(worst, std::abs(double(q.truePeakMaxDb()) + 6.0));
        }
        std::snprintf(t, sizeof t, "tones up to 18 kHz at -6 dBFS read within %.2f dB of -6 dBTP", worst);
        CHECK(worst < 0.6, t);
    }
    std::printf("The limiter: True Peak, Auto release, Clip\n");
    {
        const double fs = 48000.0;
        auto x = tone(fs, fs / 4.0, 0.0, 0.5, M_PI / 4.0);   // sample peaks -3 dB, true peak 0 dB
        auto run = [&](bool tp) {
            Limiter l; l.prepare(fs);
            Limiter::Settings st; st.on = true; st.gainDb = 6.f; st.ceilingDb = -1.f; st.truePeak = tp; st.autoRelease = false;
            l.set(st);
            std::vector<float> y(x.size());
            for (size_t i = 0; i < x.size(); ++i) { float a = x[i], b = x[i]; l.process(a, b); y[i] = a; }
            return truePeakRef(y, 4000, 4400);
        };
        const double off = db(run(false)), on = db(run(true));
        char t[200]; std::snprintf(t, sizeof t, "12 kHz at 45 degrees, +6 dB into a -1 dB ceiling: true peak out %.2f dBTP with True Peak off, %.2f with it on", off, on);
        CHECK(off > 0.5 && on < -0.8, t);
        // Auto release: a brief peak comes back fast, sustained limiting slowly
        auto recover = [&](bool autoRel, double burstSecs) {
            Limiter l; l.prepare(fs);
            Limiter::Settings st; st.on = true; st.ceilingDb = -12.f; st.autoRelease = autoRel; st.truePeak = false; st.releaseMs = 80.f;
            l.set(st);
            const int burst = int(burstSecs * fs), lat = l.latency();
            const float quiet = 0.1f;   // -20 dB: under the ceiling
            for (int i = 0; i < burst + int(3.0 * fs); ++i) {
                const float v = (i < burst ? 1.f : quiet) * (i % 2 ? 1.f : -1.f) * (i < burst ? 1.f : 1.f);
                float a = std::abs(v), b = a; l.process(a, b);
                if (i > burst + lat && a > quiet * 0.891f) return double(i - burst - lat) / fs * 1000.0;   // back to within 1 dB
            }
            return 9999.0;
        };
        const double aShort = recover(true, 0.005), aLong = recover(true, 2.0), mShort = recover(false, 0.005), mLong = recover(false, 2.0);
        std::snprintf(t, sizeof t, "back within 1 dB: Auto after a 5 ms peak %.0f ms, after 2 s of limiting %.0f ms; Manual 80 ms: %.0f and %.0f ms", aShort, aLong, mShort, mLong);
        CHECK(aShort < 0.6 * mShort && aLong > 2.0 * mLong, t);
        // a low bass held over the ceiling: the gain holds between cycles instead of following them (no distortion)
        for (bool autoRel : { false, true }) {
            double worst = 0.0;
            for (double hz : { 35.0, 45.0, 60.0, 90.0 }) {
                Limiter l; l.prepare(fs);
                Limiter::Settings st; st.on = true; st.gainDb = 12.f; st.ceilingDb = -1.f; st.autoRelease = autoRel; st.truePeak = true;
                l.set(st);
                const int N = int(fs * 2); std::vector<float> y(static_cast<size_t>(N));
                for (int i = 0; i < N; ++i) { float a = float(0.89 * std::sin(2 * M_PI * hz * i / fs)), b = a; l.process(a, b); y[size_t(i)] = a; }
                auto mag = [&](double f) { double re = 0, im = 0; const int a0 = N / 2, n = N / 2;
                    for (int i = a0; i < N; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * (i - a0) / n); re += w * y[size_t(i)] * std::cos(2 * M_PI * f * i / fs); im += w * y[size_t(i)] * std::sin(2 * M_PI * f * i / fs); }
                    return std::sqrt(re * re + im * im); };
                double h = 0; for (int k = 2; k <= 15; ++k) h += std::pow(mag(hz * k), 2.0);
                worst = std::max(worst, 100.0 * std::sqrt(h) / mag(hz));
            }
            std::snprintf(t, sizeof t, "%s: a 35-90 Hz bass 12 dB over the ceiling comes out clean (distortion at most %.2f%%)", autoRel ? "Auto" : "Manual", worst);
            CHECK(worst < 0.1, t);
        }
        // Clip: shaves the peaks first, so the limiter works less; the output still keeps to the ceiling
        Rng r(4);
        std::vector<float> drums(size_t(2.0 * fs));
        for (size_t i = 0; i < drums.size(); ++i) {   // short clicks on a steady bed
            const double ph = double(i % 12000) / fs;
            drums[i] = float(0.15 * std::sin(2 * M_PI * 55.0 * double(i) / fs) + 0.9 * std::exp(-ph / 0.003) * r.bi());
        }
        auto limitWith = [&](float clip, float& grDb, float& top) {
            Limiter l; l.prepare(fs);
            Limiter::Settings st; st.on = true; st.gainDb = 6.f; st.ceilingDb = -1.f; st.clip = clip; st.truePeak = false;
            l.set(st);
            top = 0.f; grDb = 0.f;
            for (float v : drums) { float a = v, b = v; l.process(a, b); top = std::max(top, std::abs(a)); grDb = std::min(grDb, l.takeReductionDb()); }
        };
        float gr0, gr1, top0, top1;
        limitWith(0.f, gr0, top0); limitWith(1.f, gr1, top1);
        std::snprintf(t, sizeof t, "Clip 100%%: the limiter's most reduction %.1f dB (without Clip %.1f dB), output peak %.2f dB", gr1, gr0, db(top1));
        CHECK(gr1 > gr0 + 2.f && top1 <= std::pow(10.f, -1.f / 20.f) + 1e-6f, t);
        // Clip leaves quiet material alone (under half the ceiling)
        Limiter l; l.prepare(fs);
        Limiter::Settings st; st.on = true; st.clip = 1.f; st.ceilingDb = -1.f; st.truePeak = false; l.set(st);
        auto q = tone(fs, 440.0, -9.0, 0.2);
        bool same = true; const int lat = l.latency();
        for (size_t i = 0; i < q.size(); ++i) { float a = q[i], b = q[i]; l.process(a, b); if (i >= size_t(lat)) same = same && std::abs(a - q[i - size_t(lat)]) < 1e-6f; }
        CHECK(same, "Clip leaves anything 6 dB under the ceiling untouched");
    }
    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}

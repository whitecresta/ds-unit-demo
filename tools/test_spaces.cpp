// Checks for v0.23's chorus, reverb types and delay types (dsp/Spaces.h): the
// chorus's measured rates and delay ranges, its stereo and mono modes and its
// hiss; Hall and Plate's decay times, levels, stability and switching, Hall
// unchanged with Motion and Age at zero; each delay type's timing, repeats,
// level, stability and switching, Digital unchanged with Motion and Age at zero,
// the Bucket darker as it gets longer, Tape's Time change bending the pitch.

#include "Spaces.h"
#include "denormals.h"

#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

using namespace drums;

static int failures = 0;
#define CHECK(cond, msg) do { if (cond) std::printf("ok:   %s\n", msg); else { std::printf("FAIL: %s\n", msg); ++failures; } } while (0)

static constexpr double FS = 48000.0;

// RT60 from the Schroeder backward integral of the impulse response, fitted -5 to -25 dB
static double rt60(const std::vector<float>& h) {
    std::vector<double> e(h.size() + 1, 0.0);
    for (size_t i = h.size(); i-- > 0;) e[i] = e[i + 1] + double(h[i]) * h[i];
    if (e[0] <= 0.0) return 0.0;
    double t5 = -1, t25 = -1;
    for (size_t i = 0; i < h.size(); ++i) {
        const double db = 10.0 * std::log10(std::max(e[i] / e[0], 1e-30));
        if (t5 < 0 && db <= -5.0) t5 = double(i) / FS;
        if (t25 < 0 && db <= -25.0) { t25 = double(i) / FS; break; }
    }
    return t25 > t5 && t5 >= 0 ? 3.0 * (t25 - t5) : 0.0;
}

struct Settings { int type = 0; float decay = 2.f, pre = 10.f, size = 0.6f, damp = 7000.f, lowcut = 100.f, character = 0.f, motion = 0.f; };
#include "Effects.h"

static std::vector<float> impulse(const Settings& s, double seconds, std::vector<float>* right = nullptr) {
    ReverbSet r; r.prepare(FS);
    r.set(s.type, s.decay, s.pre, s.size, s.damp, s.lowcut, s.character, s.motion);
    const int n = int(seconds * FS);
    std::vector<float> L(static_cast<size_t>(n)), R(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        if ((i & 255) == 0) r.set(s.type, s.decay, s.pre, s.size, s.damp, s.lowcut, s.character, s.motion);
        float l, rr; const float x = i == 0 ? 1.f : 0.f;
        r.process(x, x, l, rr);
        L[size_t(i)] = 0.5f * (l + rr); R[size_t(i)] = rr;
    }
    if (right) *right = R;
    return L;
}

static double rms(const std::vector<float>& v, size_t from, size_t to) {
    double e = 0; for (size_t i = from; i < to && i < v.size(); ++i) e += double(v[i]) * v[i];
    return std::sqrt(e / double(std::max<size_t>(1, std::min(to, v.size()) - from)));
}

int main() {
    flushDenormals();
    std::printf("The chorus\n");
    {
        BbdChorus c; c.prepare(FS); c.set(BbdChorus::One, 0.5f, 0.5f, 0.f, 0.8f);
        float lo = 1e9f, hi = -1e9f, opposite = 0.f;
        double tMin1 = -1, tMin2 = -1; float prevD = 0, prevPrevD = 0;
        for (int i = 0; i < int(6.0 * FS); ++i) {
            float l, r; c.process(0.f, 0.f, l, r);
            const float d = c.delayMs(0);
            if (i > int(0.2 * FS)) { lo = std::min(lo, d); hi = std::max(hi, d); opposite = std::max(opposite, std::abs((c.delayMs(0) - 3.505f) + (c.delayMs(1) - 3.505f))); }
            if (i > 2 && prevD < prevPrevD && prevD <= d) { if (tMin1 < 0) tMin1 = i / FS; else if (tMin2 < 0) tMin2 = i / FS; }
            prevPrevD = prevD; prevD = d;
        }
        const double rate = tMin2 > tMin1 ? 1.0 / (tMin2 - tMin1) : 0.0;
        char m[200]; std::snprintf(m, sizeof m, "mode I sweeps %.2f to %.2f ms at %.3f Hz (measured: 1.66 to 5.35 ms, 0.513 Hz)", lo, hi, rate);
        CHECK(std::abs(lo - 1.66f) < 0.03f && std::abs(hi - 5.35f) < 0.03f && std::abs(rate - 0.513) < 0.01, m);
        CHECK(opposite < 0.02f, "the right line moves opposite the left");

        // the signal really comes out at that delay: a click in, the delayed copy out
        BbdChorus d; d.prepare(FS); d.set(BbdChorus::Two, 0.5f, 0.5f, 0.f, 0.8f);
        for (int i = 0; i < int(0.7 * FS); ++i) { float l, r; d.process(0.f, 0.f, l, r); }
        const float expect = d.delayMs(0);
        int at = -1; float best = 0.f;
        for (int i = 0; i < int(0.02 * FS); ++i) {
            float l, r; d.process(i == 0 ? 1.f : 0.f, 0.f, l, r);
            if (i > 2 && std::abs(l) > best) { best = std::abs(l); at = i; }
        }
        std::snprintf(m, sizeof m, "a click comes back %.2f ms later (the line is at %.2f ms; the filters add a little)", at / FS * 1000.0, expect);
        CHECK(at > 0 && std::abs(at / FS * 1000.0 - expect) < 0.25, m);

        // I+II: fast, shallow and mono
        BbdChorus b; b.prepare(FS); b.set(BbdChorus::Both, 0.5f, 0.5f, 0.f, 0.8f);
        Rng rng(7); double el = 0, er = 0, elr = 0; lo = 1e9f; hi = -1e9f; int crossings = 0; float prev = 0.f;
        for (int i = 0; i < int(3.0 * FS); ++i) {
            const float x = 0.3f * rng.bi();
            float l, r; b.process(x, x, l, r);
            if (i > int(0.3 * FS)) {
                el += double(l) * l; er += double(r) * r; elr += double(l) * r;
                const float dd = b.delayMs(0); lo = std::min(lo, dd); hi = std::max(hi, dd);
                const float cen = dd - 3.5f; if (prev < 0.f && cen >= 0.f) ++crossings; prev = cen;
            }
        }
        const double corr = elr / std::sqrt(el * er);
        const double fast = crossings / 2.7;
        std::snprintf(m, sizeof m, "I+II: %.2f to %.2f ms at %.2f Hz, left and right %.4f alike (mono)", lo, hi, fast, corr);
        CHECK(std::abs(lo - 3.3f) < 0.02f && std::abs(hi - 3.7f) < 0.02f && std::abs(fast - 9.75) < 0.5 && corr > 0.999, m);

        // stereo modes really are stereo
        BbdChorus s2; s2.prepare(FS); s2.set(BbdChorus::Two, 0.5f, 0.5f, 0.f, 0.8f);
        el = er = elr = 0;
        for (int i = 0; i < int(3.0 * FS); ++i) {
            const float x = 0.3f * rng.bi();
            float l, r; s2.process(x, x, l, r);
            if (i > int(0.3 * FS)) { el += double(l) * l; er += double(r) * r; elr += double(l) * r; }
        }
        std::snprintf(m, sizeof m, "mode II is wide: left and right only %.2f alike", elr / std::sqrt(el * er));
        CHECK(elr / std::sqrt(el * er) < 0.9, m);

        // hiss: there while it's used, gone when it isn't
        BbdChorus h; h.prepare(FS); h.set(BbdChorus::One, 0.5f, 0.5f, 1.f, 0.8f);
        double during = 0, after = 0; int nd = 0, na = 0;
        for (int i = 0; i < int(14.0 * FS); ++i) {
            const bool playing = i < int(1.0 * FS);
            const float x = playing && (i % 4800) < 10 ? 0.5f : 0.f;   // clicks, so the hiss shows between them
            float l, r; h.process(x, x, l, r);
            if (i > int(0.5 * FS) && i < int(1.0 * FS) && (i % 4800) > 2000) { during += double(l) * l; ++nd; }
            if (i > int(13.0 * FS)) { after += double(l) * l; ++na; }
        }
        const double dDb = 10 * std::log10(during / nd + 1e-30), aDb = 10 * std::log10(after / na + 1e-30);
        std::snprintf(m, sizeof m, "Hiss: %.0f dBFS while it plays, %.0f dBFS 12 s after it stops", dDb, aDb);
        CHECK(dDb > -75 && dDb < -45 && aDb < -100, m);
    }

    std::printf("\nThe reverb types\n");
    const char* names[] = { "Hall", "Plate" };
    {
        // Hall with Motion and Age at zero is the old reverb, sample for sample
        Reverb a, b; a.prepare(FS); b.prepare(FS);
        a.set(2.f, 10.f, 0.6f, 7000.f, 100.f); b.set(2.f, 10.f, 0.6f, 7000.f, 100.f); b.setCharacter(0.f, 0.f);
        bool same = true; Rng rng(3);
        for (int i = 0; i < 48000; ++i) {
            const float x = i < 4800 ? 0.3f * rng.bi() : 0.f;
            float l1, r1, l2, r2; a.process(x, x, l1, r1); b.process(x, x, l2, r2);
            same = same && l1 == l2 && r1 == r2;
        }
        CHECK(same, "Hall with Motion and Age at zero is the reverb of older versions, sample for sample");

        for (int t = 0; t < 2; ++t)
            for (float decay : { 1.f, 3.f }) {
                Settings s; s.type = t; s.decay = decay; s.motion = 0.3f;
                const auto h = impulse(s, decay * 2.5 + 0.5);
                const double got = rt60(h);
                char m[160]; std::snprintf(m, sizeof m, "%s: Decay %.0f s gives %.2f s", names[t], decay, got);
                CHECK(got > decay * 0.7 && got < decay * 1.35, m);
            }
        {   // the plate is dense at once: how much of the first 50 ms is energy, not gaps
            Settings s; s.type = 1;
            const auto h = impulse(s, 0.3);
            int busy = 0; const int a = int(0.01 * FS), b = int(0.06 * FS);
            double peak = 0; for (int i = a; i < b; ++i) peak = std::max(peak, double(std::abs(h[size_t(i)])));
            for (int i = a; i < b; ++i) if (std::abs(h[size_t(i)]) > peak * 0.05) ++busy;
            char m[160]; std::snprintf(m, sizeof m, "Plate: dense from the start (%.0f%% of its first 50 ms is above -26 dB of the peak)", 100.0 * busy / (b - a));
            CHECK(busy > (b - a) / 4, m);
        }

        // levels: hits (short bursts, a clap's worth, four to a second), the same in, about the same out
        double ref = 0;
        for (int t = 0; t < 2; ++t) {
            ReverbSet r; r.prepare(FS); r.set(t, 2.f, 10.f, 0.6f, 7000.f, 100.f, 0.f, 0.3f);
            Rng rng(11); std::vector<float> o(size_t(FS * 3.0));
            for (size_t i = 0; i < o.size(); ++i) {
                const size_t ph = i % size_t(FS * 0.25);
                const float x = i < size_t(FS * 1.0) && ph < size_t(FS * 0.03) ? 0.5f * rng.bi() * (1.f - float(ph) / float(FS * 0.03)) : 0.f;
                float l, rr; r.process(x, x, l, rr); o[i] = 0.5f * (l + rr);
            }
            const double lv = 20 * std::log10(rms(o, 0, o.size()) + 1e-12);
            if (t == 0) ref = lv;
            char m[160]; std::snprintf(m, sizeof m, "%s comes out at %.1f dB against Hall", names[t], lv - ref);
            CHECK(std::abs(lv - ref) < 2.0, m);
        }

        char m[200];
        for (int t = 0; t < 2; ++t) {   // nothing runs away, even pushed
            ReverbSet r; r.prepare(FS); r.set(t, 20.f, 0.f, 1.f, 20000.f, 20.f, 1.f, 1.f);
            Rng rng(5); float peak = 0.f; bool finite = true;
            for (int i = 0; i < int(14 * FS); ++i) {
                const float x = i < int(2 * FS) ? rng.bi() : 0.f;
                float l, rr; r.process(x, x, l, rr);
                finite = finite && std::isfinite(l) && std::isfinite(rr);
                if (i > int(2 * FS)) peak = std::max(peak, std::max(std::abs(l), std::abs(rr)));
            }
            std::snprintf(m, sizeof m, "%s, pushed (20 s, everything up, full-scale noise): stays finite, %.2f peak in the tail", names[t], peak);
            CHECK(finite && peak < 4.f, m);
        }
        {   // switching type mid-tail: a crossfade, no click
            ReverbSet r; r.prepare(FS); r.set(0, 3.f, 10.f, 0.6f, 7000.f, 100.f, 0.f, 0.3f);
            Rng rng(9); float prev = 0.f, jump = 0.f, typical = 0.f;
            for (int i = 0; i < int(2 * FS); ++i) {
                if (i == int(1 * FS)) r.set(1, 3.f, 10.f, 0.6f, 7000.f, 100.f, 0.f, 0.3f);
                const float x = i < int(0.5 * FS) ? 0.2f * rng.bi() : 0.f;
                float l, rr; r.process(x, x, l, rr);
                const float dlt = std::abs(l - prev); prev = l;
                if (i > int(0.9 * FS) && i < int(0.99 * FS)) typical = std::max(typical, dlt);
                if (i >= int(1 * FS) && i < int(1.05 * FS)) jump = std::max(jump, dlt);
            }
            std::snprintf(m, sizeof m, "changing type mid-tail crossfades (largest step %.4f, %.4f just before)", jump, typical);
            CHECK(jump < typical * 2.f + 1e-4f, m);
        }
        for (int t = 0; t < 2; ++t) {
            ReverbSet r; r.prepare(FS); r.set(t, 2.f, 10.f, 0.6f, 7000.f, 100.f, 0.5f, 0.5f);
            Rng rng(1); float sink = 0.f;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < int(10 * FS); ++i) { float l, rr; const float x = 0.1f * rng.bi(); r.process(x, x, l, rr); sink += l; }
            const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("      %s: %.2f%% of one core at 48 kHz%s\n", names[t], sec / 10.0 * 100.0, sink == 12345.f ? "!" : "");
        }
    }

    std::printf("\nThe delay types\n");
    const char* dnames[] = { "Digital", "Tape", "Bucket" };
    {
        char m[200];
        // Digital with Motion and Age at zero is the old delay, sample for sample
        {
            StereoDelay a; DigitalDelay b; a.prepare(FS); b.prepare(FS);
            DelaySettings d; d.time = 0.3f; d.feedback = 0.6f; d.pingPong = 0.7f; d.lowcut = 250.f; d.highcut = 6000.f;
            a.set(d.time, d.feedback, d.pingPong, d.lowcut, d.highcut); b.set(d);
            bool same = true; Rng rng(4);
            for (int i = 0; i < int(3 * FS); ++i) {
                const float x = i < 2400 ? 0.4f * rng.bi() : 0.f;
                float l1, r1, l2, r2; a.process(x, x, l1, r1); b.process(x, x, l2, r2);
                // (to within rounding: an ARM Mac's compiler fuses a multiply and an add into one
                // step where it can, so two routes to the same sum can differ in the last bit)
                same = same && std::abs(l1 - l2) < 1e-5f && std::abs(r1 - r2) < 1e-5f;
            }
            CHECK(same, "Digital with Motion and Age at zero is the delay of older versions, sample for sample");
        }
        // timing: a click, and its first repeat where it should be
        auto firstEcho = [&](int type, float time, float* level, std::vector<float>* outv = nullptr) {
            DelaySet ds; ds.prepare(FS);
            DelaySettings d; d.time = time; d.feedback = 0.f; d.pingPong = 0.f; d.lowcut = 20.f; d.highcut = 20000.f; d.motion = 0.f;
            ds.set(type, d);
            const int n = int((time + 0.2) * FS);
            std::vector<float> o(static_cast<size_t>(n));
            for (int i = 0; i < n; ++i) {
                float x = 0.f;
                if (i < 48) x = 0.5f * std::sin(kTwoPi * float(i) / 48.f) * std::sin(kPi * float(i) / 48.f);   // a 1 kHz blip
                float l, r; ds.process(x, x, l, r); o[size_t(i)] = l;
            }
            double best = 0; int at = 0;
            for (int i = 100; i < n; ++i) { const double e = std::abs(o[size_t(i)]); if (e > best) { best = e; at = i; } }
            if (level) *level = float(best);
            if (outv) *outv = o;
            return at / FS;
        };
        float lv[3];
        for (int t = 0; t < 3; ++t) {
            const double got = firstEcho(t, 0.25f, &lv[t]);
            std::snprintf(m, sizeof m, "%s: a 250 ms delay repeats at %.1f ms, at %.1f dB", dnames[t], got * 1000.0, 20 * std::log10(lv[t] / 0.5f));
            CHECK(std::abs(got - 0.2505) < 0.003, m);
        }
        CHECK(std::abs(20 * std::log10(lv[1] / lv[0])) < 3.0 && std::abs(20 * std::log10(lv[2] / lv[0])) < 3.0, "the three types repeat at about the same level");

        // the Bucket: longer is darker
        auto brightness = [&](float time) {
            std::vector<float> o;
            DelaySet ds; ds.prepare(FS);
            DelaySettings d; d.time = time; d.feedback = 0.f; d.pingPong = 0.f; d.lowcut = 20.f; d.highcut = 20000.f;
            ds.set(2, d);
            Rng rng(2); const int n = int((time + 0.15) * FS);
            double hiE = 0, all = 0; OnePole lp; lp.setCutoff(2000.f, FS);
            for (int i = 0; i < n; ++i) {
                const float x = i < int(0.1 * FS) ? 0.3f * rng.bi() : 0.f;
                float l, r; ds.process(x, x, l, r);
                const float lo = lp.lp(l);
                if (i > int(time * FS)) { hiE += double(l - lo) * (l - lo); all += double(l) * l; }
            }
            return hiE / (all + 1e-30);
        };
        const double shortB = brightness(0.08f), longB = brightness(0.28f);
        std::snprintf(m, sizeof m, "Bucket: %.0f%% of the repeat above 2 kHz at 80 ms, %.0f%% at 280 ms", shortB * 100, longB * 100);
        CHECK(longB < shortB * 0.5, m);

        // repeats die away with Feedback below full, and nothing runs away at full
        for (int t = 0; t < 3; ++t) {
            DelaySet ds; ds.prepare(FS);
            DelaySettings d; d.time = 0.12f; d.feedback = 1.f; d.pingPong = 1.f; d.character = 1.f; d.motion = 1.f; d.lowcut = 20.f; d.highcut = 20000.f;
            ds.set(t, d);
            Rng rng(6); float peak = 0.f; bool finite = true;
            for (int i = 0; i < int(20 * FS); ++i) {
                const float x = i < int(0.5 * FS) ? rng.bi() : 0.f;
                float l, r; ds.process(x, x, l, r);
                finite = finite && std::isfinite(l) && std::isfinite(r);
                peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
            }
            std::snprintf(m, sizeof m, "%s at full Feedback with everything up: stays finite, %.2f peak over 20 s", dnames[t], peak);
            CHECK(finite && peak < 4.f, m);
        }
        // Tape: changing the time bends the pitch of what's already on the tape
        {
            DelaySet ds; ds.prepare(FS);
            DelaySettings d; d.time = 0.4f; d.feedback = 0.f; d.pingPong = 0.f; d.lowcut = 20.f; d.highcut = 20000.f;
            ds.set(1, d);
            std::vector<float> o;
            for (int i = 0; i < int(0.8 * FS); ++i) {
                if (i == int(0.45 * FS)) { d.time = 0.2f; ds.set(1, d); }
                const float x = i < int(0.4 * FS) ? 0.3f * std::sin(kTwoPi * 1000.f * float(i) / float(FS)) : 0.f;
                float l, r; ds.process(x, x, l, r); o.push_back(l);
            }
            // count zero crossings in a window while the tape speeds up
            int zc = 0; for (int i = int(0.47 * FS); i < int(0.57 * FS); ++i) if ((o[size_t(i - 1)] < 0.f) != (o[size_t(i)] < 0.f)) ++zc;
            const double hz = zc / 2.0 / 0.1;
            std::snprintf(m, sizeof m, "Tape: halving Time while it plays sends a 1 kHz repeat up to %.0f Hz as the tape speeds up", hz);
            CHECK(hz > 1150.0, m);
        }
        // switching type: a crossfade
        {
            DelaySet ds; ds.prepare(FS);
            DelaySettings d; d.time = 0.2f; d.feedback = 0.7f;
            ds.set(0, d);
            Rng rng(9); float prev = 0.f, jump = 0.f, typical = 0.f;
            for (int i = 0; i < int(2 * FS); ++i) {
                if (i == int(1 * FS)) ds.set(2, d);
                const float x = i < int(0.3 * FS) ? 0.2f * rng.bi() : 0.f;
                float l, r; ds.process(x, x, l, r);
                const float dlt = std::abs(l - prev); prev = l;
                if (i > int(0.8 * FS) && i < int(0.99 * FS)) typical = std::max(typical, dlt);
                if (i >= int(1 * FS) && i < int(1.05 * FS)) jump = std::max(jump, dlt);
            }
            std::snprintf(m, sizeof m, "changing the delay's type crossfades (largest step %.4f, %.4f just before)", jump, typical);
            CHECK(jump < typical * 2.f + 1e-4f, m);
        }
        for (int t = 0; t < 3; ++t) {
            DelaySet ds; ds.prepare(FS); DelaySettings d; d.character = 0.5f; d.motion = 0.5f; ds.set(t, d);
            Rng rng(1); float sink = 0.f;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < int(10 * FS); ++i) { float l, r; const float x = 0.1f * rng.bi(); ds.process(x, x, l, r); sink += l; }
            const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("      %s delay: %.2f%% of one core at 48 kHz%s\n", dnames[t], sec / 10.0 * 100.0, sink == 12345.f ? "!" : "");
        }
        {
            BbdChorus c; c.prepare(FS); c.set(BbdChorus::Two, 0.5f, 0.5f, 0.3f, 0.8f);
            Rng rng(1); float sink = 0.f;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < int(10 * FS); ++i) { float l, r; const float x = 0.1f * rng.bi(); c.process(x, x, l, r); sink += l; }
            const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("      Chorus: %.2f%% of one core at 48 kHz%s\n", sec / 10.0 * 100.0, sink == 12345.f ? "!" : "");
        }
    }

    std::printf("\n%s\n", failures ? (std::to_string(failures) + " FAILED").c_str() : "all passed");
    return failures ? 1 : 0;
}

// Checks for the FM Synth machine (dsp/FmSynth.h, v0.24): pitch, what Ratio,
// Brightness and Feedback do to the spectrum, velocity and key scaling, the
// modulation envelope, every algorithm, Vintage, and in the kit: chords on a
// trig, poly keys released one by one, voice stealing without clicks, and cost.
//   test_fmsynth

#include "Kit.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace drums;
static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++failures; } else std::printf("ok:   %s\n", m); } while (0)
static constexpr double FS = 192000.0, SR = 48000.0;

static double mag(const std::vector<float>& x, double fs, double hz, double a, double b) {
    double re = 0, im = 0; const size_t i0 = size_t(a * fs), i1 = std::min(x.size(), size_t(b * fs));
    for (size_t i = i0; i < i1; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * double(i - i0) / double(i1 - i0)); const double ph = 2 * M_PI * hz * double(i) / fs; re += w * x[i] * std::cos(ph); im += w * x[i] * std::sin(ph); }
    return 2.0 * std::sqrt(re * re + im * im) / double(i1 - i0);
}
static double rmsOf(const std::vector<float>& x, size_t a, size_t b) { double e = 0; b = std::min(b, x.size()); for (size_t i = a; i < b; ++i) e += double(x[i]) * x[i]; return std::sqrt(e / double(std::max<size_t>(1, b - a))); }
static double db(double v) { return 20.0 * std::log10(v + 1e-12); }
static bool finite(const std::vector<float>& x) { for (float v : x) if (!std::isfinite(v)) return false; return true; }
static float peakOf(const std::vector<float>& x) { float p = 0; for (float v : x) p = std::max(p, std::abs(v)); return p; }
static double hzOf(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }

static float ratioKnob(float r) { for (int i = 0; i < NumFmRatios; ++i) if (std::abs(fmRatios()[size_t(i)] - r) < 1e-3f) return float(i) / float(NumFmRatios - 1); return 0.f; }
//                       Note  Ratio  Bright Pluck  Sus   Fb    Detune Decay
static std::vector<float> P(float note = 60, float ratio = 1, float bright = 0, float pluck = 4000, float sus = 1,
                            float fb = 0, float detune = 0, float decay = 12000) {
    return { note, ratioKnob(ratio), bright, pluck, sus, fb, detune, decay };
}
static std::vector<float> play(const std::vector<float>& p, double secs, int algo = FmStack, float vel = 1.f, int vintage = 0, float attack = 0.f) {
    FmSynthCore c; c.setSampleRate(FS); Rng r(3);
    c.fmSet.algo = algo; c.fmSet.vintage = vintage; c.fmSet.attackMs = attack;
    c.start(vel, p.data(), 0.f, r);
    std::vector<float> x(size_t(secs * FS)); for (auto& v : x) v = c.tick();
    return x;
}
// the spectral centroid over harmonics 1..24, in harmonics (1: a pure sine)
static double brightness(const std::vector<float>& x, double f0, double a, double b) {
    double num = 0, den = 0;
    for (int k = 1; k <= 24; ++k) { const double m = std::pow(mag(x, FS, f0 * k, a, b), 2.0); num += k * m; den += m; }
    return num / (den + 1e-30);
}
static int slotIdx(DrumKit& k, const char* id) { for (int s = 0; s < k.numSlots(); ++s) if (k.slotDef(s).id == id) return s; return -1; }

int main() {
    const double c4 = hzOf(60);
    std::printf("Pitch and spectrum\n");
    {
        auto x = play(P(), 0.5);
        double best = 0, bestHz = 0;
        for (double f = c4 - 4; f < c4 + 4; f += 0.01) { const double m = mag(x, FS, f, 0.1, 0.5); if (m > best) { best = m; bestHz = f; } }
        std::printf("      C4 plays at %.2f Hz (%.2f)\n", bestHz, c4);
        CHECK(std::abs(1200.0 * std::log2(bestHz / c4)) < 2.0, "Note C4 plays 261.63 Hz (within 2 cents)");
        CHECK(brightness(x, c4, 0.1, 0.5) < 1.001, "Brightness 0: a pure sine");
    }
    {
        double prev = 0; bool rising = true;
        for (float b : { 0.2f, 0.4f, 0.6f, 0.8f }) {
            auto x = play(P(60, 1, b), 0.5);
            const double h = brightness(x, c4, 0.1, 0.5);
            std::printf("      Brightness %.0f%%: centre of the spectrum at harmonic %.2f\n", b * 100, h);
            rising = rising && h > prev; prev = h;
        }
        CHECK(rising, "more Brightness, more harmonics");
        auto x = play(P(60, 1, 0.6f), 0.5);
        const double harm = mag(x, FS, 2 * c4, 0.1, 0.5) + mag(x, FS, 3 * c4, 0.1, 0.5);
        const double between = mag(x, FS, 1.5 * c4, 0.1, 0.5) + mag(x, FS, 2.5 * c4, 0.1, 0.5);
        CHECK(between < 0.01 * harm, "Ratio 1: only harmonics (nothing between them)");
        auto bell = play(P(60, 1.41f, 0.6f), 0.5);
        const double side = mag(bell, FS, 2.41 * c4, 0.1, 0.5), h2 = mag(bell, FS, 2 * c4, 0.1, 0.5);
        std::printf("      Ratio 1.41: at 2.41 f %.4f, at 2 f %.4f\n", side, h2);
        CHECK(side > 10 * h2, "Ratio 1.41: inharmonic partials (a bell)");
        auto half = play(P(60, 0.5f, 0.6f), 0.5);
        CHECK(mag(half, FS, 0.5 * c4, 0.1, 0.5) > 0.02, "Ratio 0.5: a partial an octave below the note");
    }
    {   // Feedback, on the additive algorithm's first operator (heard directly)
        auto saw = play(P(60, 1, 0, 4000, 1, 0.8f), 0.5, FmAdditive);
        auto sqr = play(P(60, 1, 0, 4000, 1, -0.8f), 0.5, FmAdditive);
        const double s1 = mag(saw, FS, c4, 0.1, 0.5), s2 = mag(saw, FS, 2 * c4, 0.1, 0.5), s3 = mag(saw, FS, 3 * c4, 0.1, 0.5);
        const double q1 = mag(sqr, FS, c4, 0.1, 0.5), q2 = mag(sqr, FS, 2 * c4, 0.1, 0.5), q3 = mag(sqr, FS, 3 * c4, 0.1, 0.5);
        std::printf("      Feedback +80%%: H2/H1 %.3f H3/H1 %.3f;  -80%%: H2/H1 %.4f H3/H1 %.3f\n", s2 / s1, s3 / s1, q2 / q1, q3 / q1);
        CHECK(s2 / s1 > 0.25 && s3 / s1 > 0.1 && s3 < s2, "Feedback towards Saw: every harmonic, falling away (saw-like)");
        CHECK(q2 / q1 < 0.01 && q3 / q1 > 0.1, "Feedback towards Square: odd harmonics only (square-like)");
        bool ok = true;
        for (float f : { -1.f, 1.f }) for (int a = 0; a < NumFmAlgos; ++a) {
            auto x = play(P(36, 14, 1, 4000, 1, f), 0.4, a);
            ok = ok && finite(x) && peakOf(x) < 2.f;
        }
        CHECK(ok, "full Feedback and Brightness at the highest ratio stay finite and bounded on every algorithm");
    }
    std::printf("Envelopes, velocity, keys\n");
    {
        auto soft = play(P(60, 1, 0.5f), 0.5, FmStack, 0.3f), hard = play(P(60, 1, 0.5f), 0.5, FmStack, 1.f);
        const double bs = brightness(soft, c4, 0.1, 0.5), bh = brightness(hard, c4, 0.1, 0.5);
        std::printf("      velocity 30%%: %.3f, 100%%: %.3f\n", bs, bh);
        CHECK(bh > 1.25 * bs, "harder notes are brighter, not just louder");
        auto plk = play(P(60, 1, 0.6f, 80, 0), 0.6), held = play(P(60, 1, 0.6f, 80, 0.6f), 0.6);
        const double early = brightness(plk, c4, 0.0, 0.02), late = brightness(plk, c4, 0.4, 0.6), lateHeld = brightness(held, c4, 0.4, 0.6);
        std::printf("      Pluck 80 ms: brightness %.3f at the start, %.4f later; with Sustain 60%% %.3f later\n", early, late, lateHeld);
        CHECK(late < 1.01 && early > 1.5, "Pluck: the modulation falls away (the tone goes pure)");
        CHECK(lateHeld > 1.3, "Sustain: the modulation settles at its end level");
        auto lo = play(P(48, 1, 0, 4000, 1, 0, 0, 1000), 1.0), hi = play(P(84, 1, 0, 4000, 1, 0, 0, 1000), 1.0);
        const double dl = db(rmsOf(lo, size_t(0.6 * FS), size_t(0.7 * FS)) / rmsOf(lo, size_t(0.01 * FS), size_t(0.05 * FS)));
        const double dh = db(rmsOf(hi, size_t(0.6 * FS), size_t(0.7 * FS)) / rmsOf(hi, size_t(0.01 * FS), size_t(0.05 * FS)));
        std::printf("      after 0.6 s: C3 %.1f dB, C6 %.1f dB\n", dl, dh);
        CHECK(dh < dl - 10, "higher notes decay faster");
        auto slow = play(P(), 0.8, FmStack, 1.f, 0, 400.f);
        CHECK(rmsOf(slow, 0, size_t(0.03 * FS)) < 0.3 * rmsOf(slow, size_t(0.5 * FS), size_t(0.6 * FS)), "Attack 400 ms: the note swells in");
    }
    std::printf("Algorithms and Vintage\n");
    {
        double lo = 1e9, hi = 0;
        for (int a = 0; a < NumFmAlgos; ++a) {
            auto x = play(P(60, 1, 0.45f, 600, 0.3f), 0.6, a);
            const double r = rmsOf(x, size_t(0.05 * FS), size_t(0.3 * FS));
            std::printf("      %-13s %.1f dB\n", bassParams()[FmAlgoParam].choices[size_t(a)].c_str(), db(r));
            lo = std::min(lo, r); hi = std::max(hi, r);
            CHECK(finite(x), "the algorithm plays finite audio");
        }
        CHECK(db(hi / lo) < 6.0, "the six algorithms are within 6 dB of each other");
        auto clean = play(P(60, 3, 0.5f, 600, 0.3f), 0.5, FmPairs), old = play(P(60, 3, 0.5f, 600, 0.3f), 0.5, FmPairs, 1.f, 1);
        const double lc = db(rmsOf(clean, size_t(0.05 * FS), size_t(0.4 * FS))), lv = db(rmsOf(old, size_t(0.05 * FS), size_t(0.4 * FS)));
        double diff = 0; for (size_t i = 0; i < clean.size(); ++i) diff += std::pow(double(clean[i] - old[i]), 2.0);
        std::printf("      Clean %.2f dB, Vintage %.2f dB\n", lc, lv);
        CHECK(std::abs(lc - lv) < 1.5 && diff > 1e-3, "Vintage changes the sound, not the level");
        // above the original's Nyquist (24.5 kHz), Vintage folds the partials back down
        auto hiC = play(P(96, 3, 0.8f), 0.3, FmStack), hiV = play(P(96, 3, 0.8f), 0.3, FmStack, 1.f, 1);
        double fc = 0, fv = 0;
        for (double f = 500; f < 2000; f += 37) { fc += mag(hiC, FS, f, 0.05, 0.3); fv += mag(hiV, FS, f, 0.05, 0.3); }
        std::printf("      C7, partials folded below the note: Clean %.5f, Vintage %.5f\n", fc, fv);
        CHECK(fv > 3 * fc, "Vintage aliases like a 49 kHz converter");
    }
    std::printf("The kit: chords, keys, stealing\n");
    {
        DrumKit kit; kit.prepare(SR); kit.setTempo(120);
        const int u = slotIdx(kit, "u1");
        const auto& d = kit.slotDef(u);
        const int m = fmSynthMachineIndex(d);
        CHECK(m == int(d.machines.size()) - 3 && bassOtaMachineIndex(d) == m - 1, "FM Synth comes after Bass OTA, before Poly and Wave (older choices keep their meaning)");
        kit.useMachine(u, m);
        CHECK(kit.playsNotes(u), "a utility track with the FM Synth plays notes");
        auto* v = kit.slotValues(u); const size_t c0 = d.params.size() - NumCommon;
        for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) v[c0 + size_t(c)] = 0.f;
        auto norm = [&](int i, float real) { return machineToNorm(*machineSpec(d, m, i), real); };
        v[FmSynthCore::Bright] = 0.f; v[FmSynthCore::Decay] = norm(FmSynthCore::Decay, 3000.f); v[FmSynthCore::Detune] = 0.f; v[FmSynthCore::Note] = norm(0, 60.f);
        std::vector<float> L(size_t(0.25 * SR)), R(L.size());
        auto render = [&] { std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f); kit.render(L.data(), R.data(), int(L.size())); };
        auto sr = [&](double hz) { return mag(L, SR, hz, 0.05, 0.25); };
        kit.trigger(u, 0.9f); render();
        const double single = rmsOf(L, size_t(0.05 * SR), L.size());
        CHECK(sr(c4) > 0.02 && sr(hzOf(63)) < 0.002, "Chord Note: a trig plays one note");
        kit.stopAll(); render();
        kit.arpValues(u)[ArpChord] = 3.f;   // Minor
        kit.trigger(u, 0.9f); render();
        const double chord = rmsOf(L, size_t(0.05 * SR), L.size());
        std::printf("      C minor: C %.3f, Eb %.3f, G %.3f, E %.4f; level %+.1f dB against one note\n", sr(c4), sr(hzOf(63)), sr(hzOf(67)), sr(hzOf(64)), db(chord / single));
        CHECK(sr(c4) > 0.01 && sr(hzOf(63)) > 0.01 && sr(hzOf(67)) > 0.01 && sr(hzOf(64)) < 0.002, "Chord Minor: a trig plays C, Eb and G at once");
        CHECK(std::abs(db(chord / single)) < 3.0, "a chord is about as loud as one note");
        kit.stopAll(); render();
        kit.arpValues(u)[ArpChord] = 0.f;
        // keys: each its own note, released one by one
        kit.noteOn(u, 60, 0.9f); kit.noteOn(u, 67, 0.9f); render();
        CHECK(sr(c4) > 0.01 && sr(hzOf(67)) > 0.01, "two keys held: both sound");
        kit.noteOff(u, 60); render(); render();
        std::printf("      C let go: C %.4f, G %.3f\n", sr(c4), sr(hzOf(67)));
        CHECK(sr(c4) < 0.05 * sr(hzOf(67)), "letting one key go releases that note only");
        kit.noteOff(u, 67); render(); render(); render(); render(); render(); render(); render(); render();
        CHECK(rmsOf(L, 0, L.size()) < 1e-4, "letting every key go: silence");
        // one key, Chord Major: the chord, released together
        kit.arpValues(u)[ArpChord] = 4.f;
        kit.noteOn(u, 60, 0.9f); render();
        CHECK(sr(hzOf(64)) > 0.01 && sr(hzOf(67)) > 0.01, "a key with Chord Major plays the chord");
        kit.noteOff(u, 60); for (int i = 0; i < 8; ++i) render();
        CHECK(rmsOf(L, 0, L.size()) < 1e-4, "and letting it go releases the whole chord");
        kit.arpValues(u)[ArpChord] = 0.f;
        // v0.29: a step's own chord (F major 7 voiced up from the trig's C: C E G B) plays instead of the track's Chord
        {
            kit.arpValues(u)[ArpChord] = 3.f;   // Minor, which the step's chord overrides
            const int8_t own[MaxStepChord] = { 4, 7, 11, 0, 0 };
            kit.trigger(u, 0.9f, nullptr, 0.f, false, false, own); render();
            std::printf("      a step's chord C E G B: C %.3f, E %.3f, G %.3f, B %.3f, Eb %.4f\n", sr(c4), sr(hzOf(64)), sr(hzOf(67)), sr(hzOf(71)), sr(hzOf(63)));
            CHECK(sr(c4) > 0.01 && sr(hzOf(64)) > 0.01 && sr(hzOf(67)) > 0.01 && sr(hzOf(71)) > 0.01 && sr(hzOf(63)) < 0.002,
                  "a step's own chord plays its notes, not the track's Chord");
            // a tie with the same notes leaves them ringing; with others it plays them
            kit.trigger(u, 0.9f, nullptr, 0.f, true, false, own); render();
            CHECK(sr(hzOf(71)) > 0.005 && sr(hzOf(63)) < 0.002, "a tied step with the same chord lets it ring on");
            kit.stopAll(); render();
            // Triad in key, A minor: the trig on C plays C E G, on B plays B D F
            kit.setKey(9, 1);
            kit.arpValues(u)[ArpChord] = float(ArpChordTriadInKey);
            kit.trigger(u, 0.9f); render();
            CHECK(sr(hzOf(64)) > 0.01 && sr(hzOf(67)) > 0.01 && sr(hzOf(63)) < 0.002, "Triad in key (A minor): on C it plays C E G");
            kit.stopAll(); render();
            v[FmSynthCore::Note] = norm(0, 59.f);
            kit.trigger(u, 0.9f); render();
            CHECK(sr(hzOf(62)) > 0.01 && sr(hzOf(65)) > 0.01 && sr(hzOf(66)) < 0.002, "Triad in key (A minor): on B it plays B D F, a diminished chord");
            kit.stopAll(); render();
            v[FmSynthCore::Note] = norm(0, 60.f);
            kit.setKey(0, 0);
            kit.arpValues(u)[ArpChord] = 0.f;
        }
        // stealing: eight quick notes, at most six sound, no clicks
        kit.stopAll(); render();
        std::vector<float> all;
        for (int i = 0; i < 10; ++i) {
            kit.noteOn(u, 48 + 2 * i, 0.9f);
            std::vector<float> l(size_t(0.03 * SR)), r(l.size());
            kit.render(l.data(), r.data(), int(l.size()));
            all.insert(all.end(), l.begin(), l.end());
        }
        float jump = 0; for (size_t i = 1; i < all.size(); ++i) jump = std::max(jump, std::abs(all[i] - all[i - 1]));
        std::printf("      ten keys held: largest sample step %.4f (peak %.3f)\n", jump, peakOf(all));
        CHECK(finite(all) && jump < 0.12f, "stealing notes past six doesn't click");
        for (int i = 0; i < 10; ++i) kit.noteOff(u, 48 + 2 * i);
        // the arp plays through the FM Synth too
        kit.stopAll(); render();
        kit.arpValues(u)[ArpMode] = 1.f; kit.arpValues(u)[ArpChord] = 4.f;
        kit.setTransport(false, 0.0, 0.0);
        kit.trigger(u, 0.9f); for (int i = 0; i < 4; ++i) render();
        CHECK(kit.arpNotesPlayed(u) >= 4, "the arp runs on the FM Synth");
    }
    std::printf("Cost\n");
    {
        FmSynthCore c; c.setSampleRate(FS); Rng r(5); c.fmSet.algo = FmStack;
        for (int n = 0; n < 6; ++n) { auto p = P(48 + 3 * float(n), 3, 0.7f, 4000, 0.5f, 0.4f, 8); if (n == 0) c.start(1.f, p.data(), 0.f, r); else c.retrigger(1.f, p.data(), 0.f, r); }
        const int N = int(FS * 2.0);
        float acc = 0;
        // the best of three: a shared CI machine can stall for a moment, a slow voice is slow every time
        double secs = 1e9;
        for (int run = 0; run < 3; ++run) {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < N; ++i) acc += c.tick();
            secs = std::min(secs, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        }
        std::printf("      six notes, 2 s at 192 kHz in %.1f ms (%.1f%% of real time, best of 3) [%g]\n", secs * 1000.0, secs / 2.0 * 100.0, double(acc) * 0.0);
        CHECK(secs / 2.0 < 0.08, "six notes cost under 8% of real time");
    }
    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}

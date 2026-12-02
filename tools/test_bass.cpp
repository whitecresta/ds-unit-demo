// Checks for the Bass machine (dsp/Bass.h), its OTA model (v0.21) and the
// Filter page's Ladder and OTA types:
// pitch, the six waveforms' harmonics, glide, legato, key release, clickless
// retriggers, the mixer drive, MIDI key handling in the kit, and cost.
//   test_bass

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
static double rmsOf(const std::vector<float>& x, size_t a, size_t b) { double e = 0; for (size_t i = a; i < b && i < x.size(); ++i) e += double(x[i]) * x[i]; return std::sqrt(e / double(b - a)); }
static double db(double v) { return 20.0 * std::log10(v + 1e-12); }
static bool finite(const std::vector<float>& x) { for (float v : x) if (!std::isfinite(v)) return false; return true; }

//                       Note  Wave  Detune Cutoff  Res  Contour Decay  Glide
static std::vector<float> P(float note = 36, float wave = 0.4f, float detune = 0, float cutoff = 12000, float res = 0,
                            float contour = 0, float decay = 3000, float glide = 0) {
    return { note, wave, detune, cutoff, res, contour, decay, glide };
}
static std::vector<float> run(BassCore& c, double secs) {
    std::vector<float> x(size_t(secs * FS)); for (auto& v : x) v = c.tick(); return x;
}
static int slotIdx(DrumKit& k, const char* id) { for (int s = 0; s < k.numSlots(); ++s) if (k.slotDef(s).id == id) return s; return -1; }

int main() {
    std::printf("Pitch and waveforms\n");
    {
        BassCore c; c.setSampleRate(FS); Rng r(1);
        auto p = P(); c.start(1.f, p.data(), 0.f, r);
        auto x = run(c, 0.6);
        // the fundamental of C2 (65.41 Hz): the strongest bin near it
        double best = 0, bestHz = 0;
        for (double f = 60.0; f < 71.0; f += 0.01) { const double m = mag(x, FS, f, 0.1, 0.6); if (m > best) { best = m; bestHz = f; } }
        std::printf("      C2 plays at %.2f Hz (65.41)\n", bestHz);
        CHECK(std::abs(1200.0 * std::log2(bestHz / 65.406)) < 3.0, "Note C2 plays 65.41 Hz (within 3 cents)");
    }
    {
        struct W { float wave; const char* name; double h2, h3; double tol; };
        // expected H2/H1 and H3/H1 of the ideal shapes
        const W waves[] = { { 0.0f, "triangle", 0.0, 1.0 / 9.0, 0.04 }, { 0.4f, "saw", 0.5, 1.0 / 3.0, 0.04 },
                            { 0.6f, "square", 0.0, 1.0 / 3.0, 0.04 },
                            { 0.8f, "35% pulse", std::abs(std::sin(2 * M_PI * 0.35)) / (2 * std::abs(std::sin(M_PI * 0.35))),
                                                 std::abs(std::sin(3 * M_PI * 0.35)) / (3 * std::abs(std::sin(M_PI * 0.35))), 0.04 },
                            { 1.0f, "15% pulse", std::abs(std::sin(2 * M_PI * 0.15)) / (2 * std::abs(std::sin(M_PI * 0.15))),
                                                 std::abs(std::sin(3 * M_PI * 0.15)) / (3 * std::abs(std::sin(M_PI * 0.15))), 0.04 } };
        for (const auto& w : waves) {
            BassCore c; c.setSampleRate(FS); Rng r(2);
            auto p = P(36, w.wave, 0, 16000); c.start(1.f, p.data(), 0.f, r);
            c.drive = 0.f;
            auto x = run(c, 0.5);
            const double f0 = 65.406, h1 = mag(x, FS, f0, 0.1, 0.5), h2 = mag(x, FS, 2 * f0, 0.1, 0.5) / h1, h3 = mag(x, FS, 3 * f0, 0.1, 0.5) / h1;
            std::printf("      %-10s H2/H1 %.3f (%.3f)  H3/H1 %.3f (%.3f)\n", w.name, h2, w.h2, h3, w.h3);
            char m[96]; std::snprintf(m, sizeof m, "%s has the shape's harmonics", w.name);
            CHECK(std::abs(h2 - w.h2) < w.tol && std::abs(h3 - w.h3) < w.tol, m);
        }
        // the shark tooth sits between the triangle and the saw
        BassCore c; c.setSampleRate(FS); Rng r(2);
        auto p = P(36, 0.2f, 0, 16000); c.start(1.f, p.data(), 0.f, r);
        auto x = run(c, 0.5);
        const double h1 = mag(x, FS, 65.406, 0.1, 0.5), h2 = mag(x, FS, 130.81, 0.1, 0.5) / h1;
        std::printf("      shark      H2/H1 %.3f\n", h2);
        CHECK(h2 > 0.08 && h2 < 0.5, "the shark tooth adds even harmonics to the triangle, fewer than the saw");
    }

    std::printf("Filter, drive and resonance\n");
    {
        auto level = [](float drive, float res, float cutoff = 600.f) {
            BassCore c; c.setSampleRate(FS); Rng r(3);
            auto p = P(36, 0.4f, 0, cutoff, res); c.start(1.f, p.data(), 0.f, r);
            c.drive = drive;
            auto x = run(c, 0.5);
            return std::make_pair(rmsOf(x, size_t(0.1 * FS), x.size()), mag(x, FS, 65.406 * 9, 0.1, 0.5) / mag(x, FS, 65.406, 0.1, 0.5));
        };
        const auto d0 = level(0.f, 0.3f), d5 = level(0.5f, 0.3f), d1 = level(1.f, 0.3f);
        std::printf("      level %+.1f / %+.1f / %+.1f dB at drive 0 / 0.5 / 1\n", db(d0.first), db(d5.first), db(d1.first));
        CHECK(db(d1.first) - db(d0.first) < 9.0 && db(d1.first) - db(d0.first) > -3.0, "drive keeps the level within a few dB");
        // overload: a triangle (odd harmonics at 1/n^2) picks up harmonics of its own
        auto thd = [](float drive) {
            BassCore c; c.setSampleRate(FS); Rng r(3);
            auto p = P(36, 0.f, 0, 3000, 0.f); c.start(1.f, p.data(), 0.f, r);
            c.drive = drive;
            auto x = run(c, 0.5);
            const double h1 = mag(x, FS, 65.406, 0.1, 0.5);
            double e = 0; for (int h = 3; h <= 15; h += 2) { const double v = mag(x, FS, 65.406 * h, 0.1, 0.5) / h1 - 1.0 / (h * h); e += v * v; }
            return std::sqrt(e);
        };
        const double t0 = thd(0.f), t1 = thd(1.f);
        std::printf("      triangle's added harmonics: %.4f at drive 0, %.4f at full drive\n", t0, t1);
        CHECK(t1 > 4.0 * t0 && t1 > 0.02, "drive overloads the ladder's input: a triangle gains harmonics");
        CHECK(db(d0.first) > -24.0 && db(d0.first) < -6.0, "a plain note sits between -24 and -6 dB RMS");
        const auto r0 = level(0.2f, 0.f), r1 = level(0.2f, 0.9f);
        std::printf("      level at resonance 0 / 0.9: %+.1f / %+.1f dB\n", db(r0.first), db(r1.first));
        CHECK(std::abs(db(r1.first) - db(r0.first)) < 6.0, "resonance costs no more than 6 dB (half the bass is given back)");

        // full resonance self-oscillates and stays bounded with the oscillator silent (Wave on a near-silent input)
        BassCore c; c.setSampleRate(FS); Rng r(4);
        auto p = P(36, 0.4f, 0, 1000, 1.f); c.start(1.f, p.data(), 0.f, r);
        c.drive = 1.f;
        auto x = run(c, 1.0);
        float pk = 0; for (float v : x) pk = std::max(pk, std::abs(v));
        std::printf("      full resonance, full drive: peak %.2f\n", pk);
        CHECK(finite(x) && pk < 4.f, "full resonance at full drive stays finite and bounded");
    }

    std::printf("Contours, glide, legato and release\n");
    {
        // filter contour opens then closes: brightness falls over the note
        BassCore c; c.setSampleRate(FS); Rng r(5);
        auto p = P(36, 0.4f, 0, 150, 0.3f, 0.8f, 300); c.start(1.f, p.data(), 0.f, r);
        auto x = run(c, 0.6);
        const double early = mag(x, FS, 65.406 * 8, 0.005, 0.05) / mag(x, FS, 65.406, 0.005, 0.05);
        const double late = mag(x, FS, 65.406 * 8, 0.4, 0.55) / mag(x, FS, 65.406, 0.4, 0.55);
        std::printf("      H8/H1 early %.3f, late %.4f\n", early, late);
        CHECK(early > 5.0 * late, "Contour opens the filter at the start of the note");
    }
    {
        BassCore c; c.setSampleRate(FS); Rng r(6);
        auto p = P(36); c.start(1.f, p.data(), 0.f, r);
        run(c, 0.1);
        auto q = P(48, 0.4f, 0, 12000, 0, 0, 3000, 200.f);
        c.retrigger(1.f, q.data(), 0.f, r);
        std::vector<float> pitch; for (int i = 0; i < int(0.4 * FS); ++i) { c.tick(); if (i % 192 == 0) pitch.push_back(c.pitchNow()); }
        const float at100 = pitch[100], at200 = pitch[200], at400 = pitch.back();
        std::printf("      glide C2 to C3 over 200 ms: %.2f, %.2f, %.2f semitones at 100, 200, 400 ms\n", at100, at200, at400);
        CHECK(at100 > 42.f && at100 < 47.f && at200 > 47.f && at400 > 47.95f, "Glide slides like an RC lag (about 95% of the way in the Glide time)");
    }
    {
        BassCore c; c.setSampleRate(FS); Rng r(7);
        auto p = P(36, 0.4f, 0, 12000, 0, 0, 300); c.start(1.f, p.data(), 0.f, r);
        run(c, 0.15);
        const float before = c.ampEnv();
        auto q = P(43, 0.4f, 0, 12000, 0, 0, 300); c.legato(1.f, q.data(), 0.f);
        run(c, 0.01);
        std::printf("      legato: loudness contour %.3f before, %.3f just after\n", before, c.ampEnv());
        CHECK(c.ampEnv() < before && std::abs(c.pitchNow() - 43.f) < 0.01f, "legato moves the pitch without starting the contours again");
        c.release();
        int n = 0; while (c.active && n < int(FS)) { c.tick(); ++n; }
        std::printf("      released key: silent after %.0f ms\n", 1000.0 * n / FS);
        CHECK(n < int(0.08 * FS), "a released key ends the note within 80 ms");
    }
    {
        // a new note mid-note: the contours start from where they are, so no click
        BassCore c; c.setSampleRate(FS); Rng r(8);
        auto p = P(36, 0.0f, 0, 400, 0.2f, 0.3f, 400); c.start(1.f, p.data(), 0.f, r);
        auto a = run(c, 0.2);
        c.retrigger(1.f, p.data(), 0.f, r);
        auto b = run(c, 0.01);
        // the first step after it is no bigger than the 1 ms attack's own steps
        float jump = std::abs(b[0] - a.back()), ramp = 0;
        for (size_t i = 1; i < 192; ++i) ramp = std::max(ramp, std::abs(b[i] - b[i - 1]));
        std::printf("      retrigger step %.5f; the attack's largest step %.5f\n", jump, ramp);
        CHECK(jump < 1.5f * ramp, "a retrigger mid-note does not click (the oscillators and contours carry on)");
    }

    std::printf("The kit: MIDI keys and the Ladder filter type\n");
    {
        DrumKit kit; kit.prepare(SR); kit.setTempo(120);
        const int u = slotIdx(kit, "u1");
        const int bm = bassMachineIndex(kit.slotDef(u));
        CHECK(bm == int(kit.slotDef(u).machines.size()) - 5 && bassOtaMachineIndex(kit.slotDef(u)) == bm + 1,
              "Bass and Bass OTA come after the older machines on a utility track, before the FM Synth, Poly and Wave (older choices keep their meaning)");
        kit.useMachine(u, bm);
        kit.slotValues(u)[BassCore::Decay] = 1.f;   // the longest decay, so the notes are still there to measure
        CHECK(kit.playsNotes(u) && !kit.playsNotes(slotIdx(kit, "bd")), "a utility track with the Bass plays notes; a drum track does not");
        std::vector<float> L(size_t(0.1 * SR)), R(L.size());
        auto render = [&] { std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f); kit.render(L.data(), R.data(), int(L.size())); };
        kit.noteOn(u, 40, 0.9f); render();
        const double e1 = rmsOf(L, 0, L.size());
        kit.noteOn(u, 47, 0.9f); render();    // held: legato to B2
        kit.noteOff(u, 47); render();          // back to E2, still sounding
        const double e3 = rmsOf(L, L.size() / 2, L.size());
        const double atE = mag(L, SR, 82.41, 0.02, 0.1), atB = mag(L, SR, 123.47, 0.02, 0.1);
        kit.noteOff(u, 40);
        render(); render();
        const double e4 = rmsOf(L, L.size() / 2, L.size());
        std::printf("      E2 %.1f dB; back to E2 after B2 %.1f dB (E2 %.4f, B2 %.4f); all keys up %.1f dB\n", db(e1), db(e3), atE, atB, db(e4));
        CHECK(e1 > 0.01 && e3 > 0.3 * e1 && atE > 3.0 * atB && e4 < 0.01 * e1, "keys: legato back to a held key, silence once every key is up");
    }
    {
        auto kick = [](int ftype, float cutoff) {
            DrumKit kit; kit.prepare(SR);
            const int s = slotIdx(kit, "oh");
            auto* v = kit.slotValues(s); const size_t c0 = kit.slotDef(s).params.size() - NumCommon;
            for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) v[c0 + size_t(c)] = 0.f;
            v[c0 + FilterType] = float(ftype); v[c0 + Cutoff] = cutoff; v[c0 + Resonance] = 0.5f;
            std::vector<float> L(size_t(0.5 * SR)), R(L.size());
            kit.trigger(s, 1.f); kit.render(L.data(), R.data(), int(L.size()));
            return L;
        };
        const auto off = kick(0, 2000), lad = kick(4, 2500), lp = kick(1, 2500);
        // energy above 1 kHz (the click): the ladder's 24 dB takes more than the 12 dB low-pass
        auto hf = [](const std::vector<float>& x) { double e = 0, z = 0; for (size_t i = 1; i < x.size(); ++i) { const double d = x[i] - x[i - 1]; e += d * d; z += double(x[i]) * x[i]; } return e / (z + 1e-12); };
        std::printf("      open hat brightness (derivative energy ratio): off %.5f, low-pass %.5f, ladder %.5f\n", hf(off), hf(lp), hf(lad));
        CHECK(finite(lad) && hf(lad) < hf(lp) && hf(lp) < hf(off), "the Filter page's Ladder is a steeper low-pass than its 12 dB one");
    }

    std::printf("The OTA model\n");
    {
        auto make = [](std::vector<float> p, BassOtaSettings set = {}, float drive = 0.f) {
            auto c = std::make_unique<BassOtaCore>(); c->setSampleRate(FS); Rng r(11);
            c->ota = set; c->drive = drive; c->start(1.f, p.data(), 0.f, r); return c;
        };
        auto runC = [](BassOtaCore& c, double secs) { std::vector<float> x(size_t(secs * FS)); for (auto& v : x) v = c.tick(); return x; };
        const double f0 = 65.406;
        // Wave: saw, then saw and pulse, then pulse (at 50%, a square)
        auto c1 = make(P(36, 0.f, 0.f, 16000)); auto saw = runC(*c1, 0.5);
        auto c2 = make(P(36, 1.f, 0.f, 16000)); auto sq = runC(*c2, 0.5);
        const double sh2 = mag(saw, FS, 2 * f0, 0.1, 0.5) / mag(saw, FS, f0, 0.1, 0.5), qh2 = mag(sq, FS, 2 * f0, 0.1, 0.5) / mag(sq, FS, f0, 0.1, 0.5);
        const double qh3 = mag(sq, FS, 3 * f0, 0.1, 0.5) / mag(sq, FS, f0, 0.1, 0.5);
        std::printf("      saw H2/H1 %.3f; pulse at 50%% H2/H1 %.3f, H3/H1 %.3f\n", sh2, qh2, qh3);
        CHECK(std::abs(sh2 - 0.5) < 0.04 && qh2 < 0.02 && std::abs(qh3 - 1.0 / 3.0) < 0.04, "OTA Wave goes from the saw to the pulse");

        // the sub: locked to the oscillator, one or two octaves down, or the 25% pulse
        auto subOf = [&](int type) {
            BassOtaSettings set; set.subType = type;
            auto c = make(P(36, 0.f, 1.f, 16000), set);
            auto x = runC(*c, 1.0);
            return std::array<double, 3> { mag(x, FS, f0 / 4, 0.2, 1.0), mag(x, FS, f0 / 2, 0.2, 1.0), mag(x, FS, f0, 0.2, 1.0) };
        };
        const auto s1 = subOf(SubOneOctave), s2 = subOf(SubTwoOctaves), s3 = subOf(SubTwoPulse);
        std::printf("      level at f/4, f/2 (relative to f): -1 oct %.3f %.3f; -2 oct %.3f %.3f; -2 pulse %.3f %.3f\n",
                    s1[0] / s1[2], s1[1] / s1[2], s2[0] / s2[2], s2[1] / s2[2], s3[0] / s3[2], s3[1] / s3[2]);
        CHECK(s1[1] > 0.5 * s1[2] && s1[0] < 0.01 * s1[2], "the -1 oct sub sits an octave down");
        CHECK(s2[0] > 0.5 * s2[2] && s2[1] < 0.02 * s2[2], "the -2 oct sub sits two octaves down (a square: no octave-down partial)");
        CHECK(s3[0] > 0.3 * s3[2] && s3[1] > 0.5 * s3[0], "the -2 pulse sub has two octaves down and a strong octave down too");
        {   // locked to the oscillator: its partial lands exactly on f/2, no drift between them
            BassOtaSettings set; auto c = make(P(36, 0.f, 1.f, 16000), set); auto x = runC(*c, 2.0);
            double best = 0, bestHz = 0;
            for (double f = 32.0; f < 33.4; f += 0.002) { const double m = mag(x, FS, f, 0.2, 2.0); if (m > best) { best = m; bestHz = f; } }
            std::printf("      -1 oct sub at %.3f Hz (half of 65.406: 32.703)\n", bestHz);
            CHECK(std::abs(bestHz - f0 / 2) < 0.01, "the sub is phase-locked to the oscillator");
        }
        // PWM: from the envelope (narrow at the attack, opening as it decays), and from the LFO
        {
            BassOtaSettings set; set.width = 1.f; set.pwm = PwmEnv;
            auto c = make(P(36, 1.f, 0.f, 16000, 0, 0, 300), set);
            runC(*c, 0.002); const float early = c->pulseWidth();
            runC(*c, 0.6); const float late = c->pulseWidth();
            BassOtaSettings man; man.width = 0.5f;
            auto m = make(P(36, 1.f, 0.f, 16000), man); runC(*m, 0.01);
            BassOtaSettings lfo; lfo.width = 1.f; lfo.pwm = PwmLfo; lfo.lfo = -1.f;
            auto l = make(P(36, 1.f, 0.f, 16000), lfo); runC(*l, 0.01); const float lo = l->pulseWidth();
            l->ota.lfo = 1.f; runC(*l, 0.01); const float hi = l->pulseWidth();
            std::printf("      PWM: env %.2f -> %.2f; manual 50%% width knob %.3f; LFO %.2f .. %.2f\n", early, late, m->pulseWidth(), lo, hi);
            CHECK(early < 0.08f && late > 0.45f && std::abs(m->pulseWidth() - 0.275f) < 0.01f && lo > 0.49f && hi < 0.06f,
                  "Width sets the pulse width, or how far the envelope or LFO moves it");
        }
        // one envelope: the amp follows Decay, as on the 101 (the Ladder model's lasts 2.5 times longer)
        {
            auto o = make(P(36, 0.f, 0.f, 16000, 0, 0, 300)); auto xo = runC(*o, 0.5);
            BassCore lc; lc.setSampleRate(FS); Rng r(11); auto pl = P(36, 0.4f, 0, 16000, 0, 0, 300); lc.start(1.f, pl.data(), 0.f, r);
            auto xl = run(lc, 0.5);
            const double dO = db(rmsOf(xo, size_t(0.28 * FS), size_t(0.30 * FS))) - db(rmsOf(xo, size_t(0.01 * FS), size_t(0.03 * FS)));
            const double dL = db(rmsOf(xl, size_t(0.28 * FS), size_t(0.30 * FS))) - db(rmsOf(xl, size_t(0.01 * FS), size_t(0.03 * FS)));
            std::printf("      level 0.3 s into a 300 ms Decay: OTA %.1f dB, Ladder %.1f dB\n", dO, dL);
            CHECK(dO < -40.0 && dL > -30.0, "the OTA model's single envelope shapes the level with Decay");
        }
        // levels match the Ladder model's closely enough to flip between them
        {
            auto o = make(P(36, 0.35f, 0.6f, 420, 0.3f, 0.45f, 350)); auto xo = runC(*o, 0.3);
            BassCore lc; lc.setSampleRate(FS); Rng r(11); auto pl = P(36, 0.4f, 0, 420, 0.3f, 0.45f, 350); lc.start(1.f, pl.data(), 0.f, r);
            auto xl = run(lc, 0.3);
            const double lo = db(rmsOf(xo, 0, size_t(0.05 * FS))), ll = db(rmsOf(xl, 0, size_t(0.05 * FS)));   // the first 50 ms (the OTA's envelope is shorter)
            std::printf("      default sound: OTA %.1f dB, Ladder %.1f dB RMS\n", lo, ll);
            CHECK(std::abs(lo - ll) < 4.0, "the two models' default sounds are within 4 dB");
        }
        // full resonance, full drive: bounded
        {
            auto o = make(P(36, 0.5f, 1.f, 1000, 1.f, 1.f, 3000), {}, 1.f); auto x = runC(*o, 1.0);
            float pk = 0; for (float v : x) pk = std::max(pk, std::abs(v));
            CHECK(finite(x) && pk < 4.f, "OTA model at full resonance and drive stays finite and bounded");
        }
    }
    {   // Auto glide in the kit: trigs jump, unless Glide is locked; held keys slide
        auto pitchAfterSecondNote = [](int mode) {   // 0: plain trigs, 1: second trig locks Glide, 2: legato keys
            DrumKit kit; kit.prepare(SR);
            int u = -1; for (int s2 = 0; s2 < kit.numSlots(); ++s2) if (kit.slotDef(s2).id == "u1") u = s2;
            const int m = bassOtaMachineIndex(kit.slotDef(u));
            kit.useMachine(u, m);
            auto* v = kit.slotValues(u); const size_t c0 = kit.slotDef(u).params.size() - NumCommon;
            for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) v[c0 + size_t(c)] = 0.f;
            const auto& d = kit.slotDef(u);
            auto norm = [&](int i, float real) { return machineToNorm(*machineSpec(d, m, i), real); };
            v[BassOtaCore::Wave] = 0.f; v[BassOtaCore::Sub] = 0.f; v[BassOtaCore::Cutoff] = norm(BassOtaCore::Cutoff, 150.f);
            v[BassOtaCore::Contour] = 0.f; v[BassOtaCore::Resonance] = 0.f; v[BassOtaCore::Decay] = 1.f;
            v[BassOtaCore::Glide] = norm(BassOtaCore::Glide, 300.f);
            std::vector<float> L(size_t(0.2 * SR)), R(L.size());
            std::array<float, kMaxSoundParams> locks; locks.fill(kUnlocked);
            if (mode == 2) { kit.noteOn(u, 36, 0.9f); } else { locks[0] = norm(0, 36.f); kit.trigger(u, 0.9f, locks.data()); }
            kit.render(L.data(), R.data(), int(L.size()));
            std::fill(L.begin(), L.end(), 0.f);
            if (mode == 2) kit.noteOn(u, 48, 0.9f);
            else { locks[0] = norm(0, 48.f); if (mode == 1) locks[BassOtaCore::Glide] = norm(BassOtaCore::Glide, 300.f); kit.trigger(u, 0.9f, locks.data()); }
            kit.render(L.data(), R.data(), int(L.size()));
            // frequency from zero crossings, 20 to 60 ms after the second note
            int n = 0; for (size_t i = size_t(0.02 * SR) + 1; i < size_t(0.06 * SR); ++i) if (L[i - 1] < 0.f && L[i] >= 0.f) ++n;
            return n / 0.04;
        };
        const double jump = pitchAfterSecondNote(0), locked = pitchAfterSecondNote(1), legato = pitchAfterSecondNote(2);
        std::printf("      OTA, Glide 300 ms, C2 then C3: %.0f Hz with plain trigs, %.0f with Glide locked, %.0f with held keys (C3 = 131)\n", jump, locked, legato);
        CHECK(jump > 115.0 && locked < 105.0 && legato < 105.0, "OTA glides like the 101's Auto: overlapping notes and Glide locks slide, plain trigs jump");
    }
    {
        auto hat = [](int ftype) {
            DrumKit kit; kit.prepare(SR);
            int s2 = -1; for (int i = 0; i < kit.numSlots(); ++i) if (kit.slotDef(i).id == "oh") s2 = i;
            auto* v = kit.slotValues(s2); const size_t c0 = kit.slotDef(s2).params.size() - NumCommon;
            for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) v[c0 + size_t(c)] = 0.f;
            v[c0 + FilterType] = float(ftype); v[c0 + Cutoff] = 2500.f; v[c0 + Resonance] = 0.5f;
            std::vector<float> L(size_t(0.5 * SR)), R(L.size());
            kit.trigger(s2, 1.f); kit.render(L.data(), R.data(), int(L.size()));
            return L;
        };
        auto hf = [](const std::vector<float>& x) { double e = 0, z = 0; for (size_t i = 1; i < x.size(); ++i) { const double d = x[i] - x[i - 1]; e += d * d; z += double(x[i]) * x[i]; } return e / (z + 1e-12); };
        const auto ot = hat(5), lp = hat(1);
        std::printf("      open hat brightness: low-pass %.5f, OTA %.5f\n", hf(lp), hf(ot));
        CHECK(finite(ot) && hf(ot) < hf(lp), "the Filter page's OTA is a steeper low-pass than its 12 dB one");
    }

    std::printf("Cost\n");
    {
        BassCore c; c.setSampleRate(FS); Rng r(9);
        auto p = P(36, 0.6f, 8, 300, 0.6f, 0.6f, 400); c.start(1.f, p.data(), 0.6f, r);
        c.drive = 0.4f;
        const int n = int(FS * 4);
        float acc = 0; const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) { acc += c.tick(); if (i % 24000 == 0) c.retrigger(1.f, p.data(), 0.6f, r); }
        const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / n;
        std::printf("      %.1f ns per 192 kHz sample: one Bass voice is %.2f%% of a core  [%g]\n", ns, ns * FS / 1e7, double(acc) * 0);
        CHECK(ns * FS / 1e7 < 5.0, "one Bass voice costs under 5% of a core");
    }

    std::printf(failures ? "%d FAILED\n" : "all bass checks passed\n", failures);
    return failures ? 1 : 0;
}

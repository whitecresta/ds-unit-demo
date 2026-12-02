// LFO checks: sync, modes, fade, per-hit and continuous destinations, locks;
// and (v0.38) two LFOs with three destinations each, free speeds, LFO 2 on LFO 1.
// Also renders the demo pattern with a few LFOs.
//   g++ -std=c++17 -O2 -I../dsp test_lfo.cpp -o test_lfo && ./test_lfo ../renders

#include "DemoPattern.h"
#include "Kit.h"
#include "Sequencer.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include "denormals.h"

using namespace drums;
static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++failures; } else std::printf("ok:   %s\n", m); } while (0)
static constexpr double SR = 48000.0;

static int slotIdx(const char* id) { return demo::slotIndex(id); }
static int pIdx(const char* s, const char* p) { return demo::paramIndex(s, p); }
static void setLfo(DrumKit& k, const char* slot, float rate, float wave, float depth, const char* dest, float mode,
                   float phase = 0.f, float fade = 0.f) {
    float* v = k.slotValues(slotIdx(slot));
    v[pIdx(slot, "lfo_rate")] = rate; v[pIdx(slot, "lfo_wave")] = wave; v[pIdx(slot, "lfo_depth")] = depth;
    v[pIdx(slot, "lfo_dest")] = float(pIdx(slot, dest) + 1); v[pIdx(slot, "lfo_mode")] = mode;
    v[pIdx(slot, "lfo_phase")] = phase; v[pIdx(slot, "lfo_fade")] = fade;
}
// render n samples with the transport running from song position q
static void run(DrumKit& k, int n, double& q, bool running = true) {
    std::vector<float> L(static_cast<size_t>(n)), R(L.size());
    const double qps = 120.0 / 60.0 / SR;
    k.setTransport(running, q, qps);
    k.render(L.data(), R.data(), n);
    q += qps * n;
}
static double settledPitch(const std::vector<float>& x, size_t a, size_t b) {
    std::vector<size_t> zc; for (size_t i = a + 1; i < b; ++i) if (x[i - 1] < 0 && x[i] >= 0) zc.push_back(i);
    return zc.size() > 2 ? SR / (double(zc.back() - zc.front()) / double(zc.size() - 1)) : 0.0;
}

int main(int argc, char** argv) {
    flushDenormals();
    const std::string dir = argc > 1 ? argv[1] : ".";
    const int oh = slotIdx("oh"), bd = slotIdx("bd");
    const int qpb = int(SR * 60.0 / 120.0);   // samples per quarter note at 120 bpm

    // 1. Free mode follows the song position: a 1-bar sine peaks on beat 2, troughs on beat 4.
    {
        DrumKit k; k.prepare(SR); k.setTempo(120.0);
        setLfo(k, "oh", 4, 1, 1.f, "cutoff", 0);
        double q = 0; run(k, qpb, q);
        const float atBeat2 = k.lfoOutput(oh);
        run(k, 2 * qpb, q);
        const float atBeat4 = k.lfoOutput(oh);
        double q2 = 2.0; DrumKit j; j.prepare(SR); j.setTempo(120.0); setLfo(j, "oh", 4, 1, 1.f, "cutoff", 0);
        run(j, qpb, q2);   // start elsewhere in the song: same position, same value
        CHECK(std::abs(atBeat2 - 1.f) < 0.01f && std::abs(atBeat4 + 1.f) < 0.01f && std::abs(j.lfoOutput(oh) + 1.f) < 0.01f,
              "free LFO is locked to the song position (1-bar sine: +1 on beat 2, -1 on beat 4, wherever playback starts)");
    }
    // 2. Trig mode restarts at the start phase on each hit; One-shot holds its end value.
    {
        DrumKit k; k.prepare(SR); k.setTempo(120.0);
        setLfo(k, "oh", 6, 3, 1.f, "cutoff", 1, 0.5f);   // 1/4 saw, Trig, phase 180 deg (saw starts at 0)
        double q = 0; run(k, 1234, q);
        k.trigger(oh, 1.f);
        const float atHit = k.lfoOutput(oh);
        run(k, qpb / 2, q);
        CHECK(std::abs(atHit) < 0.01f && std::abs(k.lfoOutput(oh) - 1.f) < 0.02f, "Trig restarts at the start phase; half a cycle later the saw is at its top");
        setLfo(k, "oh", 6, 5, 1.f, "cutoff", 3);          // 1/4 ramp, One-shot
        k.trigger(oh, 1.f); run(k, 3 * qpb, q);
        const float endVal = k.lfoOutput(oh);
        run(k, qpb, q);
        CHECK(endVal < 0.01f && k.lfoOutput(oh) < 0.01f, "One-shot runs once and stays at its end value");
    }
    // 3. Hold: constant between hits.
    {
        DrumKit k; k.prepare(SR); k.setTempo(120.0);
        setLfo(k, "oh", 10, 1, 1.f, "cutoff", 2);         // fast sine, Hold
        double q = 0; run(k, 777, q);
        k.trigger(oh, 1.f); const float a = k.lfoOutput(oh);
        run(k, qpb + 1000, q); const float b = k.lfoOutput(oh);   // not a whole number of cycles
        k.trigger(oh, 1.f); run(k, 10, q); const float c = k.lfoOutput(oh);
        CHECK(a == b && std::abs(c - a) > 1e-4f, "Hold keeps the value sampled at the hit until the next hit");
    }
    // 3b. An LFO on Tune moves the pitch while a hit rings (synth and sample machines alike).
    {
        auto range = [](const std::vector<double>& f) {
            double lo = 1e9, hi = 0; for (double v : f) if (v > 0) { lo = std::min(lo, v); hi = std::max(hi, v); }
            return hi > 0 ? hi / lo : 0.0;
        };
        for (const char* what : { "Analog tom", "Sample (a sine)" }) {
            const bool smp = what[0] == 'S';
            DrumKit k; k.fxValues()[Circuit] = 0.f; k.prepare(SR); k.setTempo(120.0);
            const char* id = smp ? "u1" : "lt";
            const int slot = slotIdx(id);
            if (smp) {
                std::vector<float> sine(size_t(2 * SR)); for (size_t i = 0; i < sine.size(); ++i) sine[i] = 0.5f * float(std::sin(2.0 * 3.14159265358979 * 220.0 * double(i) / SR));
                k.setSample(slot, SampleData::fromMono(sine.data(), int(sine.size()), SR));
            }
            setLfo(k, id, 8, 1, 0.f, "m1", 1);   // 1/8 sine, Trig
            if (smp) k.slotValues(slot)[pIdx(id, "m7")] = 1.f;   // hold: forever
            else k.slotValues(slot)[pIdx(id, "m5")] = 1.f;       // longest decay
            auto ring = [&](float depth) {
                k.slotValues(slot)[pIdx(id, "lfo_depth")] = depth;
                std::vector<float> L(size_t(1.0 * SR)), R(L.size()); double q = 0;
                k.setTransport(false, q, 120.0 / 60.0 / SR);
                k.trigger(slot, 1.f); k.render(L.data(), R.data(), int(L.size()));
                std::vector<double> f; for (int w = 0; w < 10; ++w) f.push_back(settledPitch(L, size_t((0.2 + w * 0.05) * SR), size_t((0.25 + w * 0.05) * SR)));
                return f;
            };
            const auto flat = ring(0.f), wob = ring(0.3f);
            std::printf("      %s pitch over 0.2-0.7 s: steady %.3f, with the LFO %.3f (highest / lowest)\n", what, range(flat), range(wob));
            CHECK(range(wob) > 1.08 && range(flat) < 1.03, (std::string("an LFO on Tune moves the pitch while the hit rings: ") + what).c_str());
        }
    }
    // 4. Fade in grows from nothing.
    {
        DrumKit k; k.prepare(SR); k.setTempo(120.0);
        setLfo(k, "oh", 10, 2, 1.f, "cutoff", 1, 0.f, -0.5f);   // 1/16 square, Trig, fade in over 2 cycles
        double q = 0; k.trigger(oh, 1.f); run(k, 50, q);
        const float early = std::abs(k.lfoOutput(oh));
        run(k, qpb, q);
        CHECK(early < 0.05f && std::abs(k.lfoOutput(oh)) > 0.99f, "fade in starts at zero and reaches full depth");
    }
    // 5. Per-hit destination: kick Decay follows a slow triangle, hit by hit
    //    (pitch is continuous now: see 3b).
    {
        DrumKit k; k.fxValues()[Circuit] = 0.f; k.fxValues()[SnareBuzz] = 0.f; k.prepare(SR); k.setTempo(120.0);
        setLfo(k, "bd", 4, 0, 0.3f, "m5", 0);          // 1-bar triangle, Free, on Decay
        std::vector<float> L(size_t(4 * qpb)), R(L.size());
        const double qps = 120.0 / 60.0 / SR;
        std::vector<double> len;
        for (int b = 0; b < 4; ++b) {
            k.setTransport(true, b * 1.0, qps);
            k.trigger(bd, 1.f);
            k.render(&L[size_t(b * qpb)], &R[size_t(b * qpb)], qpb);
            float pk = 0; for (int i = 0; i < qpb; ++i) pk = std::max(pk, std::abs(L[size_t(b * qpb + i)]));
            int last = 0; for (int i = 0; i < qpb; ++i) if (std::abs(L[size_t(b * qpb + i)]) > pk * 0.03f) last = i;
            len.push_back(last * 1000.0 / SR);
        }
        std::printf("      kick length per beat: %.0f %.0f %.0f %.0f ms\n", len[0], len[1], len[2], len[3]);
        CHECK(len[1] > len[0] * 1.15 && len[3] < len[0] * 0.87 && std::abs(len[2] - len[0]) < len[0] * 0.05,
              "an LFO on kick Decay changes each hit's length, following the triangle");
    }
    // 6. Continuous destination: an open hat's cutoff moves during one long hit.
    {
        DrumKit k; k.fxValues()[Circuit] = 0.f; k.fxValues()[SnareBuzz] = 0.f; k.prepare(SR); k.setTempo(120.0);
        k.slotValues(oh)[pIdx("oh", "ftype")] = 1.f; k.slotValues(oh)[pIdx("oh", "cutoff")] = 3000.f;
        k.slotValues(oh)[pIdx("oh", "decay")] = demo::knobValue("oh", "decay", 2000.f);
        setLfo(k, "oh", 8, 2, -1.f, "cutoff", 1);        // 1/8 square, Trig, full negative depth
        std::vector<float> L(static_cast<size_t>(qpb)), R(L.size());
        k.setTransport(true, 0.0, 120.0 / 60.0 / SR); k.trigger(oh, 1.f); k.render(L.data(), R.data(), qpb);
        auto e = [&](size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += L[i] * L[i]; return 10 * std::log10(s / double(b - a)); };
        // 1/8 at 120 bpm = 250 ms per cycle: first half closed (negative), second half open
        const double closed = e(2400, 4800), open = e(8400, 10800);
        std::printf("      open hat with square LFO on cutoff: closed half %.1f dB, open half %.1f dB\n", closed, open);
        CHECK(open > closed + 6.0, "an LFO on filter cutoff moves it during a hit");
    }
    // 7. A lock on LFO Depth applies to its hit only.
    {
        DrumKit k; k.fxValues()[Circuit] = 0.f; k.fxValues()[SnareBuzz] = 0.f; k.prepare(SR); k.setTempo(120.0);
        setLfo(k, "bd", 4, 2, 0.f, "tune", 1);            // square, Trig, depth 0 on the knob
        std::array<float, kMaxSoundParams> locks; locks.fill(kUnlocked); locks[size_t(pIdx("bd", "lfo_depth"))] = 0.5f;
        std::vector<float> L(size_t(2 * qpb)), R(L.size());
        k.trigger(bd, 1.f, locks.data()); k.render(L.data(), R.data(), qpb);
        k.trigger(bd, 1.f);              k.render(&L[size_t(qpb)], &R[size_t(qpb)], qpb);
        const double a = settledPitch(L, 9600, 19200), b = settledPitch(L, size_t(qpb) + 9600, size_t(qpb) + 19200);
        CHECK(a > b + 10 && std::abs(b - 54.0) < 2.5, ("locked LFO depth moves only its own hit (" + std::to_string(int(a)) + " Hz vs "
              + std::to_string(int(b)) + " Hz)").c_str());
    }

    // ---- v0.38: two LFOs, three destinations each, free speeds, LFO 2 on LFO 1 ----
    auto setP = [](DrumKit& k, const char* slot, const char* id, float v) { k.slotValues(slotIdx(slot))[pIdx(slot, id)] = v; };
    // how far right the open hat sits in two windows (positive: right)
    auto balance = [](const std::vector<float>& L, const std::vector<float>& R, size_t a, size_t b) {
        double l = 0, r = 0; for (size_t i = a; i < b; ++i) { l += double(L[i]) * L[i]; r += double(R[i]) * R[i]; }
        return 10.0 * std::log10((r + 1e-12) / (l + 1e-12));
    };
    auto longHat = [&](DrumKit& k) {
        k.prepare(SR); k.setTempo(120.0); k.fxValues()[Circuit] = 0.f;
        setP(k, "oh", "decay", demo::knobValue("oh", "decay", 2000.f));
    };
    auto renderHat = [&](DrumKit& k, std::vector<float>& L, std::vector<float>& R) {
        L.assign(size_t(qpb), 0.f); R.assign(L.size(), 0.f);
        k.setTransport(true, 0.0, 120.0 / 60.0 / SR); k.trigger(oh, 1.f); k.render(L.data(), R.data(), qpb);
    };
    // 9. LFO 1 moves three things at once: a 1/8 square (Trig) pans hard right then left, and turns it down
    {
        DrumKit k; longHat(k);
        setLfo(k, "oh", 8, 2, 0.f, "cutoff", 1);   // row 1: depth 0
        setP(k, "oh", "lfo_dest2", float(pIdx("oh", "pan") + 1)); setP(k, "oh", "lfo_depth2", 1.f);
        setP(k, "oh", "lfo_dest3", float(pIdx("oh", "level") + 1)); setP(k, "oh", "lfo_depth3", -0.4f);
        std::vector<float> L, R; renderHat(k, L, R);
        const double first = balance(L, R, 2400, 4800), second = balance(L, R, 8400, 10800);
        auto e = [&](size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += double(L[i]) * L[i] + double(R[i]) * R[i]; return 10 * std::log10(s / double(b - a)); };
        DrumKit plain; longHat(plain); std::vector<float> L0, R0; renderHat(plain, L0, R0);
        auto e0 = [&](size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += double(L0[i]) * L0[i] + double(R0[i]) * R0[i]; return 10 * std::log10(s / double(b - a)); };
        std::printf("      three routes: balance %.1f dB then %.1f dB; level %.1f dB under the plain hat\n", first, second, e0(2400, 4800) - e(2400, 4800));
        CHECK(first > 10.0 && second < -10.0, "LFO 1's second destination pans the hat right, then left");
        CHECK(e0(2400, 4800) - e(2400, 4800) > 3.0, "and its third turns it down at the same time");
    }
    // 10. LFO 2 on its own does the same
    {
        DrumKit k; longHat(k);
        setP(k, "oh", "lfo2_rate", 8.f); setP(k, "oh", "lfo2_wave", 2.f); setP(k, "oh", "lfo2_mode", 1.f);
        setP(k, "oh", "lfo2_dest", float(pIdx("oh", "pan") + 1 + kLfo2Extra)); setP(k, "oh", "lfo2_depth", 1.f);
        std::vector<float> L, R; renderHat(k, L, R);
        const double first = balance(L, R, 2400, 4800), second = balance(L, R, 8400, 10800);
        CHECK(first > 10.0 && second < -10.0, "LFO 2 moves a knob by itself (the pan, right then left)");
        // both LFOs on the pan add up: two halves make one whole
        DrumKit two; longHat(two);
        setLfo(two, "oh", 8, 2, 0.5f, "pan", 1);
        setP(two, "oh", "lfo2_rate", 8.f); setP(two, "oh", "lfo2_wave", 2.f); setP(two, "oh", "lfo2_mode", 1.f);
        setP(two, "oh", "lfo2_dest", float(pIdx("oh", "pan") + 1 + kLfo2Extra)); setP(two, "oh", "lfo2_depth", 0.5f);
        std::vector<float> L2, R2; renderHat(two, L2, R2);
        double diff = 0; for (size_t i = 0; i < L.size(); ++i) diff = std::max(diff, double(std::abs(L[i] - L2[i])) + std::abs(R[i] - R2[i]));
        CHECK(diff < 1e-3, "two LFOs on one knob add up");
    }
    // 11. Free speed: 4 Hz is 4 Hz at any tempo, and doesn't follow the song position
    {
        auto posAfter = [&](double tempo, double q0) {
            DrumKit k; k.prepare(SR); k.setTempo(tempo);
            setLfo(k, "oh", 4, 1, 1.f, "cutoff", 0);
            setP(k, "oh", "lfo_sync", 1.f); setP(k, "oh", "lfo_hz", 4.f);
            std::vector<float> L(size_t(SR / 16)), R(L.size());
            k.setTransport(true, q0, tempo / 60.0 / SR); k.render(L.data(), R.data(), int(L.size()));
            return k.lfoPosition(oh);
        };
        const float a = posAfter(120.0, 0.0), b = posAfter(73.0, 0.0), c = posAfter(120.0, 6.0);
        std::printf("      4 Hz after 1/16 s: %.3f (120 bpm), %.3f (73 bpm), %.3f (started mid-song)\n", a, b, c);
        CHECK(std::abs(a - 0.25f) < 0.01f && std::abs(b - 0.25f) < 0.01f && std::abs(c - 0.25f) < 0.01f,
              "Free: the speed is in Hz, the same at any tempo and wherever the song starts");
    }
    // 12. LFO 2 pushes LFO 1's speed (two octaves at full) and scales its depth
    {
        auto lfo1 = [&](float speedDepth, float depthDepth, float& out) {
            DrumKit k; k.prepare(SR); k.setTempo(120.0);
            setLfo(k, "oh", 4, 1, 1.f, "cutoff", 0);
            setP(k, "oh", "lfo_sync", 1.f); setP(k, "oh", "lfo_hz", 1.f);
            setP(k, "oh", "lfo2_wave", 2.f); setP(k, "oh", "lfo2_sync", 1.f); setP(k, "oh", "lfo2_hz", 0.1f);   // a slow square: +1 for 5 s
            setP(k, "oh", "lfo2_dest", 1.f); setP(k, "oh", "lfo2_depth", speedDepth);    // LFO 1 Speed
            setP(k, "oh", "lfo2_dest2", 2.f); setP(k, "oh", "lfo2_depth2", depthDepth);  // LFO 1 Depth
            std::vector<float> L(size_t(SR / 10)), R(L.size());
            k.setTransport(true, 0.0, 120.0 / 60.0 / SR); k.render(L.data(), R.data(), int(L.size()));
            out = k.lfoOutput(oh, 0);
            return k.lfoPosition(oh, 0);
        };
        float o0, o1, o2, o3;
        const float plain = lfo1(0.f, 0.f, o0), fast = lfo1(1.f, 0.f, o1), slow = lfo1(-1.f, 0.f, o2);
        lfo1(0.f, -1.f, o3);
        std::printf("      LFO 1 at 1 Hz after 0.1 s: %.3f, pushed %.3f, held back %.3f; output %.2f, depth taken away %.2f\n", plain, fast, slow, o0, o3);
        CHECK(std::abs(plain - 0.1f) < 0.01f && std::abs(fast - 0.4f) < 0.01f && std::abs(slow - 0.025f) < 0.01f,
              "LFO 2 on LFO 1 Speed: up to 4x faster or slower");
        CHECK(std::abs(o0) > 0.5f && std::abs(o3) < 1e-4f, "LFO 2 on LFO 1 Depth: turns LFO 1 down, here to nothing");
    }
    // 13. On a keyboard machine an LFO keeps moving the sound through a held note (Wave's Position)
    {
        DrumKit k; k.prepare(SR); k.setTempo(120.0); k.fxValues()[Circuit] = 0.f;
        const int u = slotIdx("u1");
        const auto& d = k.slotDef(u);
        k.useMachine(u, waveMachineIndex(d));
        float* v = k.slotValues(u); const size_t c0 = d.params.size() - NumCommon;
        for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) v[c0 + size_t(c)] = 0.f;
        const auto& m = d.machines[size_t(waveMachineIndex(d))];
        v[0] = machineToNorm(m.params[0], 57.f); v[1] = 0.5f; v[2] = 0.f; v[3] = machineToNorm(m.params[3], 0.f);
        v[4] = 1.f; v[5] = 0.f; v[6] = machineToNorm(m.params[6], 16.f); v[7] = machineToNorm(m.params[7], 200.f);
        for (size_t b = 0; b < bassParams().size(); ++b) {
            if (bassParams()[b].id == "wave_table") k.bassValues(u)[b] = 1.f;   // Analog: a sine at 0, a narrow pulse at the end
            if (bassParams()[b].id == "wave_hit") k.bassValues(u)[b] = 0.f;
        }
        setLfo(k, "u1", 6, 2, 1.f, "m2", 1);   // a 1/4 square on Position (Trig): +1 then -1
        std::vector<float> L(static_cast<size_t>(qpb)), R(L.size());
        k.setTransport(true, 0.0, 120.0 / 60.0 / SR); k.trigger(u, 0.9f); k.render(L.data(), R.data(), qpb);
        auto harm = [&](size_t a, size_t b) {   // energy at harmonics 3..9 against the fundamental
            auto mag = [&](double hz) { double re = 0, im = 0; for (size_t i = a; i < b; ++i) { re += L[i] * std::cos(2 * 3.14159265358979 * hz * double(i) / SR); im += L[i] * std::sin(2 * 3.14159265358979 * hz * double(i) / SR); } return re * re + im * im; };
            double h = 0; for (int n = 3; n <= 9; ++n) h += mag(220.0 * n);
            return 10.0 * std::log10(h / (mag(220.0) + 1e-12));
        };
        const double first = harm(1200, 10800), second = harm(13200, 22800);
        std::printf("      Wave under a square LFO on Position: harmonics %.1f dB, then %.1f dB, in one note\n", first, second);
        CHECK(first > second + 20.0, "an LFO on Wave's Position changes the sound while the note rings");
    }

    // Demo render: hats through a slow filter sweep, auto-panned open hat,
    // subtly random kick tuning, and a snare whose reverb send rises each bar.
    {
        DrumKit k; k.prepare(SR); k.setMasterDb(-3.f); k.setTempo(120.0);
        float* ch = k.slotValues(slotIdx("ch"));
        ch[pIdx("ch", "ftype")] = 1.f; ch[pIdx("ch", "cutoff")] = 5000.f; ch[pIdx("ch", "res")] = 0.35f;
        setLfo(k, "ch", 2, 1, -0.7f, "cutoff", 0);        // 4-bar sine on the closed hat's filter
        setLfo(k, "oh", 4, 0, 1.f, "pan", 0);             // auto-pan the open hat
        setLfo(k, "bd", 6, 6, 0.06f, "tune", 2);          // random, held per hit: each kick a touch different
        setLfo(k, "sd", 4, 3, 0.6f, "reverb", 0);         // snare reverb rises through each bar
        seq::Engine e; demo::load(e.state().patterns[0]);
        std::vector<seq::Event> ev; ev.reserve(2048);
        const double pps = 120.0 / 60.0 / SR;
        const size_t N = size_t(8 * 4 / pps + 2.5 * SR);
        std::vector<float> L(N), R(N);
        e.start(0.0);
        for (size_t pos = 0; pos < N; pos += 512) {
            const int n = int(std::min<size_t>(512, N - pos));
            const double ppq = double(pos) * pps;
            ev.clear();
            if (ppq < 32.0) { e.fill.store(int(ppq / 4.0) % 4 == 3); e.process(ppq, pps, n, ev); }
            int done = 0;
            auto seg = [&](int upto) { if (upto > done) { k.setTransport(true, ppq + done * pps, pps);
                k.render(&L[pos + size_t(done)], &R[pos + size_t(done)], upto - done); done = upto; } };
            for (auto& x : ev) { seg(x.offset); k.trigger(x.track, x.vel, x.step ? x.step->locks : nullptr, x.accent ? 0.5f : 0.f); }
            seg(n);
        }
        bool ok = true; float pk = 0; for (size_t i = 0; i < N; ++i) { ok &= std::isfinite(L[i]) && std::isfinite(R[i]); pk = std::max({ pk, std::abs(L[i]), std::abs(R[i]) }); }
        CHECK(ok && pk <= 1.f, "LFO demo renders cleanly");
        FILE* f = std::fopen((dir + "/lfo_demo.wav").c_str(), "wb");
        auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
        const uint32_t n = uint32_t(N), bytes = n * 6;
        std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2);
        u32(uint32_t(SR)); u32(uint32_t(SR) * 6); u16(6); u16(24); std::fwrite("data", 1, 4, f); u32(bytes);
        for (uint32_t i = 0; i < n; ++i) for (float sm : { L[i], R[i] }) {
            const int32_t v = int32_t(std::lround(std::clamp(sm, -1.f, 1.f) * 8388607.0));
            const uint8_t b3[3] = { uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16) }; std::fwrite(b3, 1, 3, f); }
        std::fclose(f);
    }
    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}

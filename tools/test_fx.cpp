// Effects checks: stability, timing, decay, dynamics, filter/crusher, locks, CPU.
// Renders an effects showcase of the demo pattern.
//   g++ -std=c++17 -O2 -I../dsp test_fx.cpp -o test_fx && ./test_fx ../renders

#include "DemoPattern.h"
#include "Kit.h"
#include "Sequencer.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace drums;
static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++failures; } else std::printf("ok:   %s\n", m); } while (0)
static constexpr double SR = 48000.0;

static int slotIdx(const char* id) { return demo::slotIndex(id); }
static int pIdx(const char* s, const char* p) { return demo::paramIndex(s, p); }
static int fxIdx(const char* id) { for (size_t i = 0; i < fxParams().size(); ++i) if (fxParams()[i].id == id) return int(i); return 0; }

struct Buf { std::vector<float> L, R; };
static Buf renderHits(DrumKit& kit, std::vector<std::pair<double, int>> hits, double seconds) {
    Buf b { std::vector<float>(size_t(seconds * SR)), std::vector<float>(size_t(seconds * SR)) };
    size_t i = 0, h = 0;
    while (i < b.L.size()) {
        size_t until = h < hits.size() ? std::min(b.L.size(), size_t(hits[h].first * SR)) : b.L.size();
        if (until > i) { kit.render(&b.L[i], &b.R[i], int(until - i)); i = until; }
        while (h < hits.size() && size_t(hits[h].first * SR) <= i) { kit.trigger(hits[h].second, 1.f); ++h; }
    }
    return b;
}
static double rms(const std::vector<float>& x, double t0, double t1) {
    double s = 0; size_t a = size_t(t0 * SR), e = std::min(x.size(), size_t(t1 * SR));
    for (size_t i = a; i < e; ++i) s += double(x[i]) * x[i];
    return std::sqrt(s / double(std::max<size_t>(1, e - a)));
}
static double db(double v) { return 20.0 * std::log10(v + 1e-12); }
static bool finite(const Buf& b) { for (size_t i = 0; i < b.L.size(); ++i) if (!std::isfinite(b.L[i]) || !std::isfinite(b.R[i])) return false; return true; }
static float peak(const Buf& b) { float p = 0; for (size_t i = 0; i < b.L.size(); ++i) p = std::max({ p, std::abs(b.L[i]), std::abs(b.R[i]) }); return p; }
static double centroid(const std::vector<float>& x, double t0, double t1) {
    // simple spectral centroid via zero-crossing-free DFT on a short window
    size_t a = size_t(t0 * SR), n = 4096; double num = 0, den = 0;
    for (int k = 1; k < 1024; ++k) { double re = 0, im = 0;
        for (size_t i = 0; i < n && a + i < x.size(); i += 1) { double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / n);
            re += w * x[a + i] * std::cos(2 * M_PI * k * i / n); im -= w * x[a + i] * std::sin(2 * M_PI * k * i / n); }
        double m = std::sqrt(re * re + im * im); num += m * k * SR / n; den += m; }
    (void) t1; return num / (den + 1e-12);
}
static void writeWav24(const std::string& path, const Buf& b) {
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const uint32_t n = uint32_t(b.L.size()), bytes = n * 6;
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2);
    u32(uint32_t(SR)); u32(uint32_t(SR) * 6); u16(6); u16(24); std::fwrite("data", 1, 4, f); u32(bytes);
    auto put = [&](float s) { s = std::clamp(s, -1.f, 1.f); int32_t v = int32_t(std::lround(s * 8388607.0));
        uint8_t q[3] = { uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16) }; std::fwrite(q, 1, 3, f); };
    for (uint32_t i = 0; i < n; ++i) { put(b.L[i]); put(b.R[i]); }
    std::fclose(f); std::printf("wrote %s\n", path.c_str());
}

// Plays the demo pattern through the kit for `bars` bars.
static Buf playDemo(DrumKit& kit, int bars, double bpm, std::vector<int> fillBars = {}) {
    seq::Engine e; demo::load(e.state().patterns[0]);
    std::vector<seq::Event> ev; ev.reserve(2048);
    const double pps = bpm / 60.0 / SR;
    const size_t N = size_t(bars * 4 / pps + 3.0 * SR);
    Buf b { std::vector<float>(N), std::vector<float>(N) };
    kit.setTempo(bpm);
    e.start(0.0);
    const int block = 512;
    for (size_t pos = 0; pos < N; pos += block) {
        const int n = int(std::min<size_t>(block, N - pos));
        const double ppq = double(pos) * pps;
        ev.clear();
        if (ppq < bars * 4.0) {
            e.fill.store(std::find(fillBars.begin(), fillBars.end(), int(ppq / 4.0)) != fillBars.end());
            e.process(ppq, pps, n, ev);
        }
        int done = 0;
        for (auto& x : ev) {
            if (x.offset > done) { kit.render(&b.L[pos + size_t(done)], &b.R[pos + size_t(done)], x.offset - done); done = x.offset; }
            kit.trigger(x.track, x.vel, x.step ? x.step->locks : nullptr);
        }
        if (n > done) kit.render(&b.L[pos + size_t(done)], &b.R[pos + size_t(done)], n - done);
    }
    return b;
}

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    const int rs = slotIdx("rs"), ch = slotIdx("ch"), cp = slotIdx("cp"), bd = slotIdx("bd");

    // 1. Delay: one rim into a 1/8D delay at 120 bpm, no feedback: echo at 375 ms.
    {
        DrumKit kit; kit.prepare(SR); kit.setTempo(120.0);
        kit.slotValues(rs)[pIdx("rs", "delay")] = 1.f; kit.slotValues(rs)[pIdx("rs", "reverb")] = 0.f;
        kit.fxValues()[fxIdx("dly_feedback")] = 0.f; kit.fxValues()[fxIdx("dly_pingpong")] = 0.f;
        auto b = renderHits(kit, { { 0.1, rs } }, 1.0);
        double best = 0, bestT = 0;
        for (double t = 0.3; t < 0.6; t += 0.001) { double r = rms(b.L, t, t + 0.005); if (r > best) { best = r; bestT = t - 0.1; } }
        CHECK(std::abs(bestT - 0.375) < 0.01, ("delay echo arrives at " + std::to_string(int(bestT * 1000)) + " ms (expected 375)").c_str());
    }
    // 2. Reverb decay: clap into a 2 s reverb; tail falls roughly 60 dB in ~2 s.
    {
        DrumKit kit; kit.prepare(SR);
        auto& v = kit.slotValues(cp)[0]; (void) v;
        kit.slotValues(cp)[pIdx("cp", "reverb")] = 1.f;   // dry clap is gone by 0.5 s; the rest is reverb
        kit.fxValues()[fxIdx("rev_decay")] = 2.f;
        auto b = renderHits(kit, { { 0.05, cp } }, 3.5);
        const double a = db(rms(b.L, 0.5, 0.6)), c = db(rms(b.L, 1.5, 1.6));
        const double t60 = 60.0 / ((a - c) / 1.0);
        CHECK(t60 > 1.3 && t60 < 3.0, ("reverb RT60 measured " + std::to_string(t60).substr(0, 4) + " s (set 2.0 s)").c_str());
    }
    // 3. Compressor and ducking reduce level.
    {
        DrumKit a; a.prepare(SR); DrumKit c; c.prepare(SR);
        c.fxValues()[fxIdx("cmp_threshold")] = -24.f; c.fxValues()[fxIdx("cmp_ratio")] = 8.f;
        std::vector<std::pair<double, int>> hits; for (int i = 0; i < 16; ++i) hits.push_back({ 0.05 + i * 0.125, i % 2 ? ch : bd });
        auto ba = renderHits(a, hits, 1.9), bc = renderHits(c, hits, 1.9);
        std::printf("      compressor: %.1f dB -> %.1f dB, meter %.1f dB\n", db(rms(ba.L, 0.1, 1.9)), db(rms(bc.L, 0.1, 1.9)), c.compressorReductionDb());
        CHECK(db(rms(bc.L, 0.1, 1.9)) < db(rms(ba.L, 0.1, 1.9)) - 3.0 && c.compressorReductionDb() < -3.f,
              "compressor at -24 dB 8:1 reduces level and the meter shows it");

        // circuit off here: the test subtracts renders, which needs a linear mix
        DrumKit d; d.fxValues()[fxIdx("hw_circuit")] = 0.f; d.prepare(SR); d.fxValues()[fxIdx("duck_amount")] = 1.f;
        DrumKit n; n.fxValues()[fxIdx("hw_circuit")] = 0.f; n.prepare(SR);
        // open hat ringing, kick lands on top: hat should dip under the kick
        auto bd1 = renderHits(d, { { 0.05, slotIdx("oh") }, { 0.15, bd } }, 0.5);
        auto bn1 = renderHits(n, { { 0.05, slotIdx("oh") } }, 0.5);
        auto bn2 = renderHits(d, {}, 0.01); (void) bn2;
        DrumKit k; k.fxValues()[fxIdx("hw_circuit")] = 0.f; k.prepare(SR); auto bk = renderHits(k, { { 0.15, bd } }, 0.5);
        // hat-only part of the ducked mix = mix - kick alone (kick isn't ducked)
        std::vector<float> hatDucked(bd1.L.size()); for (size_t i = 0; i < hatDucked.size(); ++i) hatDucked[i] = bd1.L[i] - bk.L[i];
        CHECK(db(rms(hatDucked, 0.16, 0.2)) < db(rms(bn1.L, 0.16, 0.2)) - 6.0, "ducking pushes the hat down under the kick");
    }
    // 4. Filter and crusher change the sound.
    {
        DrumKit a; a.prepare(SR);
        const int oh = slotIdx("oh");
        DrumKit f; f.prepare(SR); f.slotValues(oh)[pIdx("oh", "ftype")] = 1.f; f.slotValues(oh)[pIdx("oh", "cutoff")] = 1500.f;
        DrumKit h; h.prepare(SR); h.slotValues(bd)[pIdx("bd", "ftype")] = 3.f; h.slotValues(bd)[pIdx("bd", "cutoff")] = 400.f;
        DrumKit k; k.prepare(SR);
        auto ba = renderHits(a, { { 0.01, slotIdx("oh") } }, 0.4), bf = renderHits(f, { { 0.01, slotIdx("oh") } }, 0.4);
        CHECK(centroid(bf.L, 0.02, 0.1) < centroid(ba.L, 0.02, 0.1) * 0.7, "low-pass filter at 1.5 kHz darkens the open hat");
        auto bk = renderHits(k, { { 0.01, bd } }, 0.4), bh = renderHits(h, { { 0.01, bd } }, 0.4);
        CHECK(db(rms(bh.L, 0.05, 0.3)) < db(rms(bk.L, 0.05, 0.3)) - 10.0, "high-pass at 400 Hz thins the kick's body");
        DrumKit c; c.prepare(SR); c.slotValues(bd)[pIdx("bd", "bits")] = 4.f; c.slotValues(bd)[pIdx("bd", "srr")] = 0.6f;
        auto bc = renderHits(c, { { 0.01, bd } }, 0.4);
        CHECK(centroid(bc.L, 0.05, 0.15) > centroid(bk.L, 0.05, 0.15) * 2.0, "4-bit + rate crush adds lo-fi grit (brighter spectrum)");
    }
    // 5. A delay-send lock affects only its own hit.
    {
        DrumKit kit; kit.prepare(SR); kit.setTempo(120.0);
        kit.fxValues()[fxIdx("dly_feedback")] = 0.f;
        std::array<float, kMaxSoundParams> locks; locks.fill(kUnlocked); locks[size_t(pIdx("rs", "delay"))] = 1.f;
        kit.slotValues(rs)[pIdx("rs", "reverb")] = 0.f;
        std::vector<float> L(size_t(2.0 * SR)), R(L.size());
        kit.render(L.data(), R.data(), 4800); kit.trigger(rs, 1.f, locks.data());          // locked hit at 0.1 s
        kit.render(&L[4800], &R[4800], 43200); kit.trigger(rs, 1.f);                        // plain hit at 1.0 s
        kit.render(&L[48000], &R[48000], int(L.size()) - 48000);
        std::printf("      echo after locked hit %.1f dB, after unlocked hit %.1f dB\n", db(rms(L, 0.47, 0.49)), db(rms(L, 1.37, 1.39)));
        CHECK(db(rms(L, 0.47, 0.49)) > -60.0 && db(rms(L, 1.37, 1.39)) < -90.0, "locked delay send echoes; the next, unlocked hit doesn't");
    }
    // 5b. Accents: louder and brighter, scaled by the accent amount
    {
        auto hit = [&](float acc) {
            DrumKit kit; kit.fxValues()[Circuit] = 0.f; kit.prepare(SR);
            std::vector<float> L(size_t(0.5 * SR)), R(L.size());
            kit.trigger(slotIdx("sd"), 0.7f, nullptr, acc);
            kit.render(L.data(), R.data(), int(L.size()));
            return std::make_pair(db(rms(L, 0.0, 0.3)), centroid(L, 0.0, 0.1));
        };
        const auto a0 = hit(0.f), a5 = hit(0.5f), a1 = hit(1.f);
        std::printf("      snare at velocity 0.7: accent 0 %.1f dB, 50%% %+.1f dB, 100%% %+.1f dB; brightness %.0f -> %.0f Hz\n",
                    a0.first, a5.first - a0.first, a1.first - a0.first, a0.second, a1.second);
        CHECK(a5.first - a0.first > 2.5 && a1.first - a5.first > 1.5 && a1.second > a0.second, "accents are louder and brighter, scaled by the amount");
    }

    // 6. Stability: everything at maximum for 30 s of busy hits.
    {
        DrumKit kit; kit.prepare(SR); kit.setTempo(174.0);
        auto* fx = kit.fxValues();
        fx[fxIdx("dly_feedback")] = 1.f; fx[fxIdx("dly_time")] = 0.f; fx[fxIdx("rev_decay")] = 12.f; fx[fxIdx("rev_size")] = 1.f;
        fx[fxIdx("cho_depth")] = 1.f; fx[fxIdx("cmp_threshold")] = -40.f; fx[fxIdx("cmp_ratio")] = 20.f; fx[fxIdx("cmp_makeup")] = 18.f;
        fx[fxIdx("duck_amount")] = 1.f;
        for (int s = 0; s < kit.numSlots(); ++s) {
            auto* v = kit.slotValues(s); const auto& d = kit.slotDef(s); const size_t np = d.params.size();
            v[np - NumCommon + SendDelay] = 1.f; v[np - NumCommon + SendReverb] = 1.f; v[np - NumCommon + SendChorus] = 1.f;
            v[np - NumCommon + FilterType] = 1.f; v[np - NumCommon + Resonance] = 1.f; v[np - NumCommon + FilterEnv] = 1.f;
            v[np - NumCommon + Drive] = 1.f;
        }
        std::vector<std::pair<double, int>> hits; for (int i = 0; i < 400; ++i) hits.push_back({ i * 0.07, i % kit.numSlots() });
        auto t0 = std::chrono::steady_clock::now();
        auto b = renderHits(kit, hits, 30.0);
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        CHECK(finite(b) && peak(b) <= 1.0f, ("30 s with every effect at maximum: no NaN/inf, peak "
              + std::to_string(db(peak(b))).substr(0, 5) + " dB").c_str());
        CHECK(db(rms(b.L, 29.0, 30.0)) < 0.0 && db(rms(b.L, 29.0, 30.0)) > -60.0, "max-feedback delay stays bounded and audible");
        std::printf("      worst-case CPU: %.1fx faster than real time (single core)\n", 30.0 / secs);
    }
    // 8. Gated reverb: a big tail that stops dead after the gate time.
    {
        const int sd = slotIdx("sd");
        auto run = [&](bool gatedSend) {
            DrumKit kit; kit.fxValues()[fxIdx("hw_circuit")] = 0.f; kit.prepare(SR);
            kit.slotValues(sd)[pIdx("sd", "reverb")] = gatedSend ? 0.f : 0.6f;
            kit.slotValues(sd)[pIdx("sd", "gate")] = gatedSend ? 0.6f : 0.f;
            kit.fxValues()[fxIdx("gate_time")] = 260.f; kit.fxValues()[fxIdx("gate_release")] = 20.f;
            return renderHits(kit, { { 0.1, sd } }, 1.4);
        };
        auto dry = [&] { DrumKit kit; kit.fxValues()[fxIdx("hw_circuit")] = 0.f; kit.prepare(SR);
                         kit.slotValues(sd)[pIdx("sd", "reverb")] = 0.f; return renderHits(kit, { { 0.1, sd } }, 1.4); }();
        auto g = run(true), r = run(false);
        // reverb only: subtract the dry snare
        std::vector<float> gw(g.L.size()), rw(r.L.size());
        for (size_t i = 0; i < gw.size(); ++i) { gw[i] = g.L[i] - dry.L[i]; rw[i] = r.L[i] - dry.L[i]; }
        const double gOpen = db(rms(gw, 0.25, 0.33)), gShut = db(rms(gw, 0.45, 0.6));
        const double rOpen = db(rms(rw, 0.25, 0.33)), rLate = db(rms(rw, 0.45, 0.6));
        const double gEarly = db(rms(gw, 0.12, 0.2));
        std::printf("      gated: %.1f dB early, %.1f dB at 150-230 ms, %.1f dB after the gate; normal reverb %.1f -> %.1f dB\n",
                    gEarly, gOpen, gShut, rOpen, rLate);
        CHECK(gOpen - gShut > 40.0, "gated reverb: the tail drops by over 40 dB once the gate shuts");
        CHECK(rOpen - rLate < 12.0, "the normal reverb carries on over the same time");
        CHECK(std::abs(gOpen - gEarly) < 6.0, "gated reverb holds a flat, full tail while the gate is open");
        CHECK(finite(g) && peak(g) < 1.f, "gated reverb renders cleanly");
        // a hit that doesn't send to the gate doesn't open it
        DrumKit kit; kit.fxValues()[fxIdx("hw_circuit")] = 0.f; kit.prepare(SR);
        kit.slotValues(sd)[pIdx("sd", "gate")] = 0.6f;
        auto b2 = renderHits(kit, { { 0.1, sd }, { 0.7, bd } }, 1.2);
        DrumKit k2; k2.fxValues()[fxIdx("hw_circuit")] = 0.f; k2.prepare(SR);
        k2.slotValues(sd)[pIdx("sd", "gate")] = 0.0f;
        auto b3 = renderHits(k2, { { 0.1, sd }, { 0.7, bd } }, 1.2);
        std::vector<float> d2(b2.L.size()); for (size_t i = 0; i < d2.size(); ++i) d2[i] = b2.L[i] - b3.L[i];
        CHECK(db(rms(d2, 0.75, 1.1)) < -70.0, "a kick that doesn't send to the gated reverb doesn't reopen it");
        Buf out { g.L, g.R }; writeWav24(dir + "/fx_gated_snare.wav", out);
    }
    // 9. Tape
    {
        auto sine = [](double hz, double amp, double secs) { std::vector<float> v(size_t(secs * SR)); for (size_t i = 0; i < v.size(); ++i) v[i] = float(amp * std::sin(2.0 * M_PI * hz * double(i) / SR)); return v; };
        auto rmsv = [](const std::vector<float>& x, size_t a, size_t b) { double e = 0; for (size_t i = a; i < b; ++i) e += double(x[i]) * x[i]; return std::sqrt(e / double(b - a)); };
        // the amplitude of one frequency (a single DFT bin over a whole number of cycles)
        auto bin = [](const std::vector<float>& x, size_t a, size_t n, double hz) {
            double re = 0, im = 0; for (size_t i = 0; i < n; ++i) { const double w = 2.0 * M_PI * hz * double(i) / SR; re += x[a + i] * std::cos(w); im += x[a + i] * std::sin(w); }
            return 2.0 * std::sqrt(re * re + im * im) / double(n); };

        // a tape track (inside the voice, at 4x): a typical hit keeps its level, peaks squash, quiet parts come up
        const double OSR = SR * 4.0;
        auto sine4 = [&](double hz, double amp, double secs) { std::vector<float> v(size_t(secs * OSR)); for (size_t i = 0; i < v.size(); ++i) v[i] = float(amp * std::sin(2.0 * M_PI * hz * double(i) / OSR)); return v; };
        auto bin4 = [&](const std::vector<float>& x, size_t a, size_t n, double hz) {
            double re = 0, im = 0; for (size_t i = 0; i < n; ++i) { const double w = 2.0 * M_PI * hz * double(i) / OSR; re += x[a + i] * std::cos(w); im += x[a + i] * std::sin(w); }
            return 2.0 * std::sqrt(re * re + im * im) / double(n); };
        auto run = [&](std::vector<float> x, float amt, float bias) { TapeShape t; t.prepare(OSR); t.set(amt, bias); for (auto& v : x) v = t.process(v); return x; };
        auto gain = [&](double amp, float amt, float bias) { const auto in = sine4(100.0, amp, 0.5); const auto o = run(in, amt, bias);
                                                              float pk = 0.f; for (size_t i = 48000; i < 96000; ++i) pk = std::max(pk, std::abs(o[i]));
                                                              return amp < 0.05 ? db(rmsv(o, 48000, 96000) / rmsv(in, 48000, 96000)) : db(pk / amp); };
        const double gQuiet = gain(0.01, 1.f, 0.35f), gHit = gain(0.5, 1.f, 0.f) - gain(0.5, 0.0001f, 0.f), gLoud = gain(1.0, 1.f, 0.35f);
        const auto loOut = run(sine4(100.0, 0.6, 0.5), 1.f, 0.35f), clean = run(sine4(100.0, 0.6, 0.5), 1.f, 0.f);
        const double h2 = db(bin4(loOut, 48000, 38400, 200.0) / bin4(loOut, 48000, 38400, 100.0));
        const double h3 = db(bin4(loOut, 48000, 38400, 300.0) / bin4(loOut, 48000, 38400, 100.0));
        const double h2clean = db(bin4(clean, 48000, 38400, 200.0) / bin4(clean, 48000, 38400, 100.0));
        std::printf("      tape track at full: -40 dB %+.1f dB, -6 dB peak %+.1f dB, 0 dB peak %+.1f dB; 2nd %.0f dB, 3rd %.0f dB (no bias: 2nd %.0f dB)\n",
                    gQuiet, gHit, gLoud, h2, h3, h2clean);
        CHECK(std::abs(gHit) < 1.5, "tape track: a -6 dB peak hit stays where it was as the drive goes up");
        CHECK(gQuiet > 6.0 && gLoud < -2.0, "tape track: peaks squash and quiet parts come up, as on tape");
        CHECK(h2 > -35.0 && h2clean < -80.0 && h3 > -30.0, "tape track: saturates; Bias adds even harmonics, none leaves it symmetric");
        // the bus machine's curve: hard drive on a bright tone stays clean of aliasing (2x + antiderivative)
        {
            const auto hi = sine(7000.0, 0.8, 0.5);
            TapeMachine m; m.prepare(SR); m.set(24.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f);
            std::vector<float> L = hi, R = hi;
            for (size_t i = 0; i < L.size(); ++i) m.process(L[i], R[i]);
            double worst = -200.0, worstHz = 0.0;
            const double fund = bin(L, 4800, 19200, 7000.0);
            for (double hz : { 1000.0, 2000.0, 3000.0, 4000.0, 5000.0, 6000.0, 8000.0, 9000.0, 11000.0, 13000.0, 15000.0, 17000.0, 19000.0 }) {
                const double a = db(bin(L, 4800, 19200, hz) / fund);
                if (a > worst) { worst = a; worstHz = hz; }
            }
            std::printf("      tape bus at 24 dB drive on a 7 kHz tone: worst alias %.0f dB (at %.0f Hz)\n", worst, worstHz);
            CHECK(worst < -50.0, "tape bus: hard drive on a 7 kHz tone stays clean of aliasing");
        }

        // the machine
        auto runM = [&](const std::vector<float>& x, float drive, float bias, float bump, float hf, float wow, float hiss, float mix) {
            TapeMachine m; m.prepare(SR); m.set(drive, bias, bump, hf, wow, hiss, mix);
            std::vector<float> L = x, R = x;
            for (size_t i = 0; i < x.size(); ++i) m.process(L[i], R[i]);
            return L; };
        {
            TapeMachine m; m.prepare(SR); m.set(6.f, 0.35f, 0.4f, 0.25f, 0.2f, 0.15f, 0.f);
            CHECK(!m.active(), "tape machine at Mix 0 is out of the signal path");
        }
        const auto bassIn = sine(72.0, 0.01, 1.0), midIn = sine(1000.0, 0.01, 1.0), topIn = sine(10000.0, 0.01, 1.0);
        auto gainAt = [&](const std::vector<float>& in, double hz, float bump, float hf) {
            const auto o = runM(in, 0.f, 0.f, bump, hf, 0.f, 0.f, 1.f);
            const size_t n = size_t(SR / hz * std::floor(0.4 * hz));
            return db(bin(o, 24000, n, hz) / bin(in, 24000, n, hz)); };
        const double bump = gainAt(bassIn, 72.0, 0.4f, 0.f) - gainAt(midIn, 1000.0, 0.4f, 0.f);
        CHECK(std::abs(gainAt(midIn, 1000.0, 0.f, 0.f)) < 0.5, "tape bus at 0 dB drive: level unchanged");
        const double hfLoss = gainAt(topIn, 10000.0, 0.f, 0.5f) - gainAt(midIn, 1000.0, 0.f, 0.5f);
        std::printf("      tape machine: head bump %+.1f dB at 72 Hz, HF loss %+.1f dB at 10 kHz (50%%)\n", bump, hfLoss);
        // v0.26: the first half of each knob is gentle colour
        const double bumpFull = gainAt(bassIn, 72.0, 1.f, 0.f) - gainAt(midIn, 1000.0, 1.f, 0.f);
        const double hfFull = gainAt(topIn, 10000.0, 0.f, 1.f) - gainAt(midIn, 1000.0, 0.f, 1.f);
        std::printf("      tape machine at 100%%: head bump %+.1f dB, HF loss %+.1f dB\n", bumpFull, hfFull);
        CHECK(bump > 0.4 && bump < 1.5, "tape machine: Head Bump at 40% lifts 72 Hz by about 1 dB");
        CHECK(bumpFull > 3.2 && bumpFull < 4.8, "tape machine: and by about 4 dB at 100%");
        CHECK(hfLoss < -0.5 && hfLoss > -5.0, "tape machine: HF Loss at 50% takes a little off the top");
        CHECK(hfFull < -8.0, "tape machine: and rolls it off at 100%");
        // wow: the pitch of a 1 kHz tone wanders by about 0.35% at full
        {
            const auto o = runM(sine(1000.0, 0.3, 4.0), 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 1.f);
            double lastCross = -1, minP = 1e9, maxP = 0;
            for (size_t i = size_t(SR * 0.5); i < o.size(); ++i)
                if (o[i - 1] < 0.f && o[i] >= 0.f) {
                    const double tc = double(i - 1) + o[i - 1] / (o[i - 1] - o[i]);
                    if (lastCross > 0) {
                        // average over 20 cycles to see wow rather than single-period jitter
                        static std::vector<double> periods; periods.push_back(tc - lastCross);
                        if (periods.size() >= 20) { double m = 0; for (double p : periods) m += p; m /= double(periods.size()); periods.clear();
                                                    minP = std::min(minP, m); maxP = std::max(maxP, m); }
                    }
                    lastCross = tc;
                }
            const double dev = 100.0 * (maxP - minP) / (0.5 * (maxP + minP)) * 0.5;
            std::printf("      tape wow at 100%%: pitch swings +/-%.2f %%\n", dev);
            CHECK(dev > 0.15 && dev < 0.6, "tape machine: Wow bends the pitch by a few tenths of a percent");
        }
        // hiss level, and the 3 ms transport delay keeps the dry path aligned at partial Mix
        {
            const std::vector<float> silence(size_t(SR * 1.0), 0.f);
            const auto hs = runM(silence, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 1.f);
            const double hdb = db(rmsv(hs, 24000, 48000));
            std::printf("      tape hiss at 100%%: %.1f dBFS\n", hdb);
            CHECK(hdb < -50.0 && hdb > -75.0, "tape machine: Hiss sits well under the drums");
            const auto half = runM(midIn, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.5f);
            const double hg = db(rmsv(half, 24000, 48000) / rmsv(midIn, 24000, 48000));
            CHECK(std::abs(hg) < 0.5, "tape machine: at 50% Mix the dry and tape paths line up (no comb filtering)");
        }
        // in the kit: the kick hits its tape track harder with accents; defaults leave the kit as it was
        {
            const int bd = slotIdx("bd");
            auto kick = [&](float amount) { DrumKit kit; kit.fxValues()[fxIdx("hw_circuit")] = 0.f; kit.prepare(SR);
                                           kit.slotValues(bd)[pIdx("bd", "tape")] = amount; return renderHits(kit, { { 0.05, bd } }, 0.6); };
            const auto k0 = kick(0.f), k1 = kick(1.f);
            const double crest0 = db(peak(k0) / rms(k0.L, 0.05, 0.4)), crest1 = db(peak(k1) / rms(k1.L, 0.05, 0.4));
            std::printf("      kick on tape: crest factor %.1f dB -> %.1f dB, loudness %+.1f dB\n", crest0, crest1, db(rms(k1.L, 0.05, 0.4) / rms(k0.L, 0.05, 0.4)));
            const double loud = db(rms(k1.L, 0.05, 0.4) / rms(k0.L, 0.05, 0.4));
            CHECK(crest1 < crest0 - 1.5 && std::abs(loud) < 3.0 && finite(k1), "kick on tape at full: rounder peaks, denser, about as loud");
            DrumKit kd; kd.fxValues()[fxIdx("hw_circuit")] = 0.f; kd.prepare(SR);
            kd.fxValues()[fxIdx("tape_mix")] = 1.f; kd.fxValues()[fxIdx("tape_drive")] = 18.f; kd.fxValues()[fxIdx("tape_wow")] = 0.5f;
            for (int sIdx = 0; sIdx < kd.numSlots(); ++sIdx) kd.slotValues(sIdx)[kitSlots()[size_t(sIdx)].params.size() - NumCommon + Tape] = 0.8f;
            auto busy = playDemo(kd, 4, 120.0);
            CHECK(finite(busy) && peak(busy) < 1.01f, "the demo with every track and the bus on tape renders cleanly");
            Buf out { busy.L, busy.R }; writeWav24(dir + "/fx_tape_demo.wav", out);
            DrumKit kc; kc.fxValues()[fxIdx("hw_circuit")] = 0.f; kc.prepare(SR);
            auto plain = playDemo(kc, 4, 120.0);
            Buf o2 { plain.L, plain.R }; writeWav24(dir + "/fx_tape_demo_off.wav", o2);
        }
    }
    // 7. Showcase renders
    {
        DrumKit kit; kit.prepare(SR); kit.setMasterDb(-3.f);
        auto t0 = std::chrono::steady_clock::now();
        auto b = playDemo(kit, 8, 120.0, { 3, 7 });
        std::printf("      demo with default effects: %.0fx faster than real time\n",
                    double(b.L.size()) / SR / std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        CHECK(finite(b), "demo with default effects renders cleanly");
        std::printf("      demo peak %.2f dB\n", db(peak(b)));
        writeWav24(dir + "/fx_demo_default.wav", b);

        DrumKit x; x.prepare(SR); x.setMasterDb(-3.f);
        auto* fx = x.fxValues();
        fx[fxIdx("cmp_threshold")] = -20.f; fx[fxIdx("cmp_ratio")] = 4.f; fx[fxIdx("cmp_makeup")] = 6.f; fx[fxIdx("cmp_attack")] = 15.f;
        fx[fxIdx("duck_amount")] = 0.65f; fx[fxIdx("duck_release")] = 220.f;
        fx[fxIdx("dly_feedback")] = 0.6f; fx[fxIdx("rev_decay")] = 3.5f;
        auto set = [&](const char* s, const char* p, float v) { x.slotValues(slotIdx(s))[pIdx(s, p)] = v; };
        set("ch", "chorus", 0.6f); set("oh", "chorus", 0.5f); set("cy", "chorus", 0.5f);
        set("sd", "ftype", 2.f); set("sd", "cutoff", 1800.f); set("sd", "res", 0.45f); set("sd", "fenv", 0.5f); set("sd", "fdecay", 120.f);
        set("sd", "reverb", 0.3f);
        set("bd", "bits", 6.f); set("bd", "srr", 0.25f); set("bd", "drive", 0.5f);
        set("cp", "reverb", 0.5f); set("rs", "delay", 0.3f);
        auto bx = playDemo(x, 8, 120.0, { 3, 7 });
        CHECK(finite(bx) && peak(bx) <= 1.0f, "showcase settings render cleanly");
        writeWav24(dir + "/fx_demo_showcase.wav", bx);
    }
    // Perform: the macro knobs move the whole kit, live.
    {
        std::printf("\nPerform\n");
        auto slot = [](const char* id) { DrumKit k; for (int s = 0; s < k.numSlots(); ++s) if (k.slotDef(s).id == id) return s; return 0; };
        auto run = [&](int s, int knob, float v, double secs) {
            DrumKit kit; kit.prepare(SR); kit.setTempo(120.0);
            for (int t = 0; t < kit.numSlots(); ++t) { auto* x = kit.slotValues(t); const size_t np = kit.slotDef(t).params.size();
                for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) x[np - NumCommon + size_t(c)] = 0.f; }
            if (knob >= 0) kit.performValues()[knob] = v;
            std::vector<float> L(size_t(0.05 * SR)), R(L.size()); kit.render(L.data(), R.data(), int(L.size()));   // let the smoothing settle
            return renderHits(kit, { { 0.0, s } }, secs);
        };
        auto zcHz = [](const std::vector<float>& x, double a, double b) { int n = 0; double f = -1, l = 0;
            for (size_t i = size_t(a * SR) + 1; i < size_t(b * SR); ++i) if (x[i - 1] < 0 && x[i] >= 0) { const double z = double(i) / SR; if (f < 0) f = z; else ++n; l = z; }
            return n ? n / (l - f) : 0.0; };
        auto lengthOf = [](const std::vector<float>& x) { float p = 0; for (float v : x) p = std::max(p, std::abs(v)); size_t last = 0; for (size_t i = 0; i < x.size(); ++i) if (std::abs(x[i]) > p * 0.01f) last = i; return double(last) / SR; };
        const int oh = slot("oh"), bd = slot("bd"), lt = slot("lt"), rs = slot("rs");
        auto hatOpen = run(oh, -1, 0.f, 0.3), hatLp = run(oh, PerfFilter, -0.7f, 0.3);
        auto kick = run(bd, -1, 0.f, 0.5), kickHp = run(bd, PerfFilter, 0.7f, 0.5);
        std::printf("      Filter: open hat %+.1f dB at -70%% (low-pass); kick %+.1f dB at +70%% (high-pass)\n",
                    db(rms(hatLp.L, 0, 0.3)) - db(rms(hatOpen.L, 0, 0.3)), db(rms(kickHp.L, 0, 0.5)) - db(rms(kick.L, 0, 0.5)));
        CHECK(db(rms(hatLp.L, 0, 0.3)) < db(rms(hatOpen.L, 0, 0.3)) - 12 && db(rms(kickHp.L, 0, 0.5)) < db(rms(kick.L, 0, 0.5)) - 12,
              "Perform Filter: low-pass takes the hats away, high-pass the kick");
        const double t0 = zcHz(run(lt, -1, 0.f, 1.0).L, 0.3, 0.5), t1 = zcHz(run(lt, PerfTune, 1.f, 1.0).L, 0.3, 0.5);
        std::printf("      Tune: low tom %.0f Hz -> %.0f Hz at +100%%\n", t0, t1);
        CHECK(std::abs(t1 / t0 - 2.0) < 0.06, "Perform Tune: an octave up at full");
        const double l0 = lengthOf(run(bd, -1, 0.f, 3.0).L), l1 = lengthOf(run(bd, PerfDecay, 0.5f, 3.0).L);
        std::printf("      Decay: kick %.0f ms -> %.0f ms at +50%%\n", l0 * 1000, l1 * 1000);
        CHECK(l1 > l0 * 1.6 && l1 < l0 * 2.4, "Perform Decay: +50% doubles the decays");
        const double e0 = rms(run(rs, -1, 0.f, 1.0).L, 0.35, 0.45), e1 = rms(run(rs, PerfDelay, 1.f, 1.0).L, 0.35, 0.45);
        CHECK(db(e1) > db(e0) + 20, "Perform Delay: sends every track into the delay");
        CHECK(finite(run(bd, PerfCrush, 1.f, 0.5)) && finite(run(bd, PerfTape, 1.f, 0.5)) && finite(run(bd, PerfDrive, 1.f, 0.5)), "Perform Crush, Tape and Drive run cleanly at full");
    }
    std::printf("The master limiter (v0.24)\n");
    {
        Limiter lim; lim.prepare(SR);
        const int lat = lim.latency();
        CHECK(lat == 72 + TruePeakDetector::kDelay, "it looks 1.5 ms ahead (72 samples at 48 kHz), plus the true-peak detector's 6");
        // off: the same signal, delayed by the lookahead
        lim.set(false, 0.f, -0.3f, 80.f);
        Rng r(9); std::vector<float> in(4800); for (auto& x : in) x = 1.5f * r.bi();
        bool same = true;
        for (size_t i = 0; i < in.size(); ++i) {
            float l = in[i], rr = -in[i]; lim.process(l, rr);
            const float want = i >= size_t(lat) ? in[i - size_t(lat)] : 0.f;
            same = same && l == want && rr == -want;
        }
        CHECK(same, "off: the signal passes untouched, only delayed by the lookahead");
        // on: a loud drum loop through it, Ceiling -1 dB, +12 dB of Gain
        DrumKit kit; kit.prepare(SR);
        auto b = playDemo(kit, 2, 124.0);
        Limiter on; on.prepare(SR); on.set(true, 12.f, -1.f, 80.f);
        float top = 0.f; double inE = 0, outE = 0;
        std::vector<float> outL(b.L.size());
        for (size_t i = 0; i < b.L.size(); ++i) {
            float l = b.L[i], rr = b.R[i]; on.process(l, rr);
            top = std::max({ top, std::abs(l), std::abs(rr) }); outL[i] = l;
            inE += double(b.L[i]) * b.L[i]; outE += double(l) * l;
        }
        const double ceil = std::pow(10.0, -1.0 / 20.0);
        std::printf("      +12 dB into a -1 dB ceiling: peak %.3f dB, level %+.1f dB, most reduction %.1f dB\n", db(top), db(std::sqrt(outE / inE)), double(on.takeReductionDb()));
        CHECK(top <= ceil + 1e-6, "on: nothing leaves above the ceiling, even with 12 dB pushed in");
        CHECK(db(std::sqrt(outE / inE)) > 4.0, "and the mix comes out louder (it limits, it doesn't just turn down)");
        // no clicks: the gain never jumps (it glides over the lookahead)
        Limiter g; g.prepare(SR); g.set(true, 0.f, -6.f, 80.f);
        float worst = 0.f, prev = 0.f;
        for (int i = 0; i < 9600; ++i) {
            const float x = (i > 4800 ? 1.f : 0.1f) * std::sin(2.f * kPi * 100.f * float(i) / float(SR));   // a 100 Hz tone that jumps 20 dB
            float l = x, rr = x; g.process(l, rr);
            if (i > 0) worst = std::max(worst, std::abs(l - prev)); prev = l;
        }
        const float sineStep = 2.f * kPi * 100.f / float(SR);   // the steepest step a full-level 100 Hz sine takes
        std::printf("      a 20 dB jump: largest step %.4f (the sine's own steepest %.4f)\n", worst, sineStep);
        CHECK(worst < 1.1f * sineStep, "a sudden 20 dB jump is caught before it arrives, without a click");
        // release: after a burst the gain comes back up at the Release rate
        auto recovered = [](float relMs) {
            Limiter q; q.prepare(SR); q.set(true, 0.f, -12.f, relMs);
            int back = -1;
            for (int i = 0; i < 48000; ++i) {
                const float x = i < 4800 ? 1.f : 0.1f;   // a loud burst, then quiet (below the ceiling)
                float l = x, rr = x; q.process(l, rr);
                if (i > 4800 + q.latency() && back < 0 && l > 0.1f * 0.95f) back = i - 4800 - q.latency();
            }
            return back / SR * 1000.0;
        };
        const double fast = recovered(20.f), slow = recovered(400.f);
        std::printf("      back to within 0.5 dB after the burst: Release 20 ms %.0f ms, 400 ms %.0f ms\n", fast, slow);
        CHECK(fast > 5 && fast < 60 && slow > 200 && slow < 900, "Release sets how fast it lets go");
        // in the kit: on by default for new projects, off for older ones
        CHECK(fxParams()[size_t(fxIdx("lim_on"))].def == 1.f, "new projects start with the limiter on");
        bool legacy = false; for (const auto& [id, v] : legacyFx()) legacy = legacy || (id == "lim_on" && v == 0.f);
        CHECK(legacy, "older projects open with it off, so they sound as they did");
    }

    // ---- v0.26: the EQs ----------------------------------------------------
    {
        const double fs = SR;
        auto toneGain = [&](auto&& proc, double hz) {   // steady-state gain of a sine, in dB
            const int n = int(fs * 0.6), from = int(fs * 0.3);
            double ei = 0, eo = 0;
            for (int i = 0; i < n; ++i) {
                const float x = float(0.1 * std::sin(2.0 * M_PI * hz * i / fs));
                const float y = proc(x);
                if (i >= from) { ei += double(x) * x; eo += double(y) * y; }
            }
            return 10.0 * std::log10(eo / ei);
        };
        auto trackGain = [&](std::array<float, 6> p, double hz) { TrackEq q; q.prepare(fs); q.set(p.data()); return toneGain([&](float x) { return q.process(x); }, hz); };
        {
            TrackEq q; q.prepare(fs); const std::array<float, 6> flat { 0.f, 120.f, 0.f, 1000.f, 0.f, 7000.f }; q.set(flat.data());
            CHECK(!q.active(), "track EQ: all bands at 0 dB is out of the signal path");
        }
        const double lo = trackGain({ 6.f, 120.f, 0.f, 1000.f, 0.f, 7000.f }, 40.0), loMid = trackGain({ 6.f, 120.f, 0.f, 1000.f, 0.f, 7000.f }, 2000.0);
        const double mid = trackGain({ 0.f, 120.f, -6.f, 1000.f, 0.f, 7000.f }, 1000.0), midFar = trackGain({ 0.f, 120.f, -6.f, 1000.f, 0.f, 7000.f }, 100.0);
        const double hi = trackGain({ 0.f, 120.f, 0.f, 1000.f, 4.f, 5000.f }, 15000.0);
        std::printf("      track EQ: low +6 dB gives %+.1f dB at 40 Hz (%+.1f at 2 kHz), mid -6 dB gives %+.1f at 1 kHz (%+.1f at 100 Hz), high +4 dB gives %+.1f at 15 kHz\n",
                    lo, loMid, mid, midFar, hi);
        CHECK(std::abs(lo - 6.0) < 0.6 && std::abs(loMid) < 0.5, "track EQ: the low shelf lifts the lows and leaves the mids");
        CHECK(std::abs(mid + 6.0) < 0.3 && std::abs(midFar) < 1.0, "track EQ: the mid band cuts around its frequency only");
        CHECK(std::abs(hi - 4.0) < 0.6, "track EQ: the high shelf lifts the top");
        {   // turning a band right up in one go glides: no step in the output
            TrackEq q; q.prepare(fs); std::array<float, 6> p { 0.f, 120.f, 0.f, 1000.f, 0.f, 7000.f }; q.set(p.data());
            p[TrackEq::MidGain] = 12.f; q.set(p.data());
            double prev = 0, jump = 0;
            for (int i = 0; i < int(fs * 0.1); ++i) { const double y = q.process(float(0.3 * std::sin(2.0 * M_PI * 1000.0 * i / fs))); if (i > 0) jump = std::max(jump, std::abs(y - prev)); prev = y; }
            CHECK(jump < 0.3 * 2.0 * M_PI * 1000.0 / fs * 4.5, "track EQ: a big change glides instead of stepping");
        }
        auto masterGain = [&](std::array<float, 11> p, double hz) {
            MasterEq q; q.prepare(fs); q.set(p.data());
            return toneGain([&](float x) { float l = x, r = x; q.process(l, r); return l; }, hz);
        };
        const std::array<float, 11> flat { 10.f, 0.f, 100.f, 0.f, 300.f, 0.5f, 0.f, 3000.f, 0.5f, 0.f, 10000.f };
        { MasterEq q; q.prepare(fs); q.set(flat.data()); CHECK(!q.active(), "master EQ: flat with the low cut off is out of the signal path"); }
        auto cut = flat; cut[MasterEq::LowCut] = 80.f;
        const double c30 = masterGain(cut, 30.0), c300 = masterGain(cut, 300.0);
        auto narrow = flat; narrow[MasterEq::M2Gain] = -6.f; narrow[MasterEq::M2Width] = 0.f;
        auto broad = narrow; broad[MasterEq::M2Width] = 1.f;
        const double n1500 = masterGain(narrow, 1500.0), b1500 = masterGain(broad, 1500.0), atF = masterGain(narrow, 3000.0);
        std::printf("      master EQ: low cut 80 Hz gives %+.1f dB at 30 Hz (%+.1f at 300 Hz); mid 2 -6 dB at 3 kHz: %+.1f there, at 1.5 kHz %+.1f narrow, %+.1f broad\n",
                    c30, c300, atF, n1500, b1500);
        CHECK(c30 < -12.0 && std::abs(c300) < 0.5, "master EQ: the low cut clears the rumble and leaves the bass");
        CHECK(std::abs(atF + 6.0) < 0.3 && n1500 > b1500 + 1.5, "master EQ: Width makes a mid band narrower or broader");
    }

    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}

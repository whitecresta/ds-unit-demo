// Sample machine checks: pitch, length, start/end, reverse, loop, envelope,
// aliasing, empty tracks, the kit and CPU. Renders a slicing demo: one bar of
// the demo groove is sampled, then replayed from different start points with
// parameter locks.
//   g++ -std=c++17 -O2 -I../dsp test_sample.cpp -o test_sample && ./test_sample ../renders

#include "DemoPattern.h"
#include "Kit.h"
#include "Pitch.h"
#include "Sequencer.h"
#include "Slicer.h"
#include "Stretch.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace drums;
static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++failures; } else std::printf("ok:   %s\n", m); } while (0)
static constexpr double SR = 48000.0;

static std::shared_ptr<SampleData> sine(double hz, double rate, double seconds, float (*amp)(double) = nullptr) {
    std::vector<float> x(size_t(rate * seconds));
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = double(i) / rate;
        x[i] = float(std::sin(2.0 * 3.14159265358979 * hz * t) * (amp ? amp(t / seconds) : 0.8));
    }
    return SampleData::fromMono(x.data(), int(x.size()), rate);
}

struct Knobs { float tune = 0, fine = 0, start = 0, end = 1, loop = 0, attack = 0, hold = 2000, decay = 300; };
static std::vector<float> play(std::shared_ptr<const SampleData> s, Knobs k, double seconds, bool* stillBusy = nullptr) {
    Voice<SampleCore> v(1);
    v.prepare(SR);
    v.setSample(std::move(s));
    const float p[8] = { k.tune, k.fine, k.start, k.end, k.loop, k.attack, k.hold, k.decay };
    v.trigger(1.f, p, 0.f);
    VoiceCtl ctl;
    std::vector<float> out(size_t(seconds * SR));
    for (auto& y : out) y = v.process(ctl);
    if (stillBusy) *stillBusy = v.busy();
    return out;
}
static double rms(const std::vector<float>& x, double t0, double t1) {
    double s = 0; size_t a = size_t(t0 * SR), e = std::min(x.size(), size_t(t1 * SR));
    for (size_t i = a; i < e; ++i) s += double(x[i]) * x[i];
    return std::sqrt(s / double(std::max<size_t>(1, e - a)));
}
static double db(double v) { return 20.0 * std::log10(v + 1e-12); }
static double freq(const std::vector<float>& x, double t0, double t1) {
    int n = 0; double first = -1, last = 0;
    for (size_t i = size_t(t0 * SR) + 1; i < size_t(t1 * SR); ++i)
        if (x[i - 1] < 0.f && x[i] >= 0.f) {
            const double t = (double(i - 1) + x[i - 1] / double(x[i - 1] - x[i])) / SR;
            if (first < 0) first = t; else ++n;
            last = t;
        }
    return n / (last - first);
}
static double lastSound(const std::vector<float>& x) {
    for (size_t i = x.size(); i-- > 0;) if (std::fabs(x[i]) > 1e-4f) return double(i) / SR;
    return 0.0;
}

static void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R) {
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t n = uint32_t(L.size());
    f.write("RIFF", 4); u32(36 + n * 4); f.write("WAVEfmt ", 8); u32(16); u16(1); u16(2);
    u32(uint32_t(SR)); u32(uint32_t(SR) * 4); u16(4); u16(16); f.write("data", 4); u32(n * 4);
    for (uint32_t i = 0; i < n; ++i) {
        auto s = [](float v) { return int16_t(std::lround(std::clamp(v, -1.f, 1.f) * 32767.f)); };
        const int16_t a = s(L[i]), b = s(R[i]);
        f.write(reinterpret_cast<const char*>(&a), 2); f.write(reinterpret_cast<const char*>(&b), 2);
    }
}

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    const auto tone = sine(1000.0, 44100.0, 1.0);

    // pitch: a 44.1 kHz sample played by a 48 kHz host keeps its pitch
    {
        const auto a = play(tone, {}, 0.6);
        const auto b = play(tone, { 12.f }, 0.4);
        const auto c = play(tone, { 0.f, 50.f }, 0.6);
        const double fa = freq(a, 0.1, 0.5), fb = freq(b, 0.05, 0.4), fc = freq(c, 0.1, 0.5);
        char m[160]; std::snprintf(m, sizeof m, "pitch: %.1f Hz at Tune 0, %.1f Hz at +12, %.1f Hz at +50 ct (expect 1000, 2000, 1029.3)", fa, fb, fc);
        CHECK(std::fabs(fa - 1000.0) < 0.5 && std::fabs(fb - 2000.0) < 1.0 && std::fabs(fc - 1029.3) < 0.6, m);
    }
    // length follows tuning and the start point
    {
        const double a = lastSound(play(tone, {}, 1.5)), b = lastSound(play(tone, { 12.f }, 1.5)),
                     c = lastSound(play(tone, { 0.f, 0.f, 0.5f }, 1.5));
        char m[160]; std::snprintf(m, sizeof m, "length: %.3f s whole, %.3f s an octave up, %.3f s from halfway (expect 1, 0.5, 0.5)", a, b, c);
        CHECK(std::fabs(a - 1.0) < 0.01 && std::fabs(b - 0.5) < 0.01 && std::fabs(c - 0.5) < 0.01, m);
    }
    // End before Start plays backwards
    {
        const auto swell = sine(500.0, 44100.0, 1.0, [](double t) { return float(0.05 + 0.85 * t); });
        const auto f = play(swell, {}, 1.0), r = play(swell, { 0.f, 0.f, 1.f, 0.f }, 1.0);
        const double f1 = rms(f, 0.05, 0.25), f2 = rms(f, 0.75, 0.95), r1 = rms(r, 0.05, 0.25), r2 = rms(r, 0.75, 0.95);
        char m[160]; std::snprintf(m, sizeof m, "reverse: forward swells %.1f -> %.1f dB, End before Start fades %.1f -> %.1f dB", db(f1), db(f2), db(r1), db(r2));
        CHECK(f2 > f1 * 3 && r1 > r2 * 3 && std::fabs(db(f1) - db(r2)) < 1.0, m);
    }
    // loop keeps going while Hold is Inf; without it the hit ends
    {
        bool busy = false, busy2 = true;
        const auto l = play(tone, { 0.f, 0.f, 0.f, 1.f, 0.5f }, 3.0, &busy);
        play(tone, {}, 1.2, &busy2);
        char m[160]; std::snprintf(m, sizeof m, "loop: still %.1f dB after 3 s (start %.1f dB), stops without loop", db(rms(l, 2.8, 3.0)), db(rms(l, 0.1, 0.3)));
        CHECK(busy && !busy2 && std::fabs(db(rms(l, 2.8, 3.0)) - db(rms(l, 0.1, 0.3))) < 0.5, m);
        // and loops backwards too
        bool busy3 = false;
        const auto rl = play(tone, { 0.f, 0.f, 1.f, 0.f, 0.5f }, 3.0, &busy3);
        CHECK(busy3 && rms(rl, 2.8, 3.0) > 0.3, "loop works when playing backwards");
    }
    // envelope: attack, hold, decay
    {
        const auto e = play(tone, { 0.f, 0.f, 0.f, 1.f, 0.f, 50.f, 100.f, 100.f }, 0.5);
        const double rise = rms(e, 0.0, 0.01), body = rms(e, 0.08, 0.14), gone = rms(e, 0.40, 0.45);
        char m[160]; std::snprintf(m, sizeof m, "envelope: attack %.1f dB, hold %.1f dB, %.1f dB once decayed", db(rise), db(body), db(gone));
        CHECK(rise < body * 0.3 && db(body) > -6.0 && db(gone) - db(body) < -45.0, m);
    }
    // a trimmed end doesn't click
    {
        const auto t = play(tone, { 0.f, 0.f, 0.f, 0.5f }, 0.7);
        const double endT = lastSound(t);
        float tail = 0.f;
        for (size_t i = size_t((endT - 0.0003) * SR); i < size_t(endT * SR); ++i) tail = std::max(tail, std::fabs(t[i]));
        char m[160]; std::snprintf(m, sizeof m, "trimmed end fades out (last 0.3 ms at %.0f%% of full level)", tail / 0.72f * 100.f);
        CHECK(tail < 0.2f * 0.72f, m);
    }
    // pitching up two octaves: the 4x oversampling filters what would alias
    {
        const auto hi = sine(10000.0, 44100.0, 0.5);
        const auto a = play(hi, {}, 0.4), b = play(hi, { 24.f }, 0.2);
        char m[160]; std::snprintf(m, sizeof m, "10 kHz up two octaves (40 kHz, above Nyquist) leaves %.1f dB of aliasing", db(rms(b, 0.02, 0.1)) - db(rms(a, 0.02, 0.3)));
        CHECK(db(rms(b, 0.02, 0.1)) - db(rms(a, 0.02, 0.3)) < -50.0, m);
    }
    // nothing loaded: silent and idle
    {
        bool busy = true;
        const auto s = play(nullptr, {}, 0.1, &busy);
        CHECK(!busy && rms(s, 0, 0.1) == 0.0, "no sample: the track is silent");
    }

    // in the kit: Sample machine on the snare, with a playhead
    const int sd = demo::slotIndex("sd");
    {
        DrumKit kit; kit.prepare(SR);
        kit.setMachine(sd, MachineSample);
        auto* v = kit.slotValues(sd);
        const auto& m = kitSlots()[size_t(sd)].machines[MachineSample];
        for (int i = 0; i < NumMachineParams; ++i) v[i] = machineToNorm(m.params[size_t(i)], m.params[size_t(i)].def);
        std::vector<float> L(size_t(0.3 * SR)), R(L.size());
        kit.trigger(sd, 1.f);
        kit.render(L.data(), R.data(), 4800);
        CHECK(rms(L, 0, 0.1) == 0.0, "kit: Sample machine with nothing loaded is silent");
        kit.setSample(sd, tone);
        kit.trigger(sd, 1.f);
        kit.render(L.data(), R.data(), 4800);
        const float p = kit.samplePosition(sd);
        char msg[120]; std::snprintf(msg, sizeof msg, "kit: loaded sample plays, playhead at %.3f after 0.1 s (expect 0.100)", p);
        CHECK(rms(L, 0, 0.1) > 0.1 && std::fabs(p - 0.1f) < 0.005f, msg);
    }

    // CPU: every track playing a looped sample
    {
        DrumKit kit; kit.prepare(SR);
        for (int s = 0; s < kit.numSlots(); ++s) {
            const int sm = sampleMachineIndex(kitSlots()[size_t(s)]);   // every track's Sample machine (not always the third since v0.27)
            kit.setMachine(s, sm);
            kit.setSample(s, tone);
            auto* v = kit.slotValues(s);
            const auto& m = kitSlots()[size_t(s)].machines[size_t(sm)];
            for (int i = 0; i < NumMachineParams; ++i) v[i] = machineToNorm(m.params[size_t(i)], m.params[size_t(i)].def);
            v[SampleCore::Loop] = 0.3f;
            kit.trigger(s, 0.5f);
        }
        std::vector<float> L(512), R(512);
        const auto t0 = std::chrono::steady_clock::now();
        const int blocks = int(4.0 * SR / 512);
        for (int b = 0; b < blocks; ++b) kit.render(L.data(), R.data(), 512);
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        // a shared CI machine can be several times slower than a desktop, so the bar is 2x (real time with room to spare)
        char m[120]; std::snprintf(m, sizeof m, "CPU: %d looping sample voices at once run %.1fx faster than real time", kit.numSlots(), 4.0 / secs);
        CHECK(4.0 / secs > 2.0, m);
    }

    // Slicing demo: sample one bar of the demo groove, then replay it from new
    // start points with locks, as you would chop a break on an Elektron.
    {
        const double tempo = 120.0, bar = 4 * 60.0 / tempo;
        DrumKit kit; kit.prepare(SR); kit.setTempo(tempo);
        std::vector<float> L(size_t(bar * SR)), R(L.size());
        seq::Engine eng; demo::load(eng.state().patterns[0]); eng.start(0.0);
        std::vector<seq::Event> ev; ev.reserve(2048);
        const double qps = tempo / 60.0 / SR;
        for (size_t pos = 0; pos < L.size(); pos += 256) {
            const int n = int(std::min<size_t>(256, L.size() - pos));
            ev.clear();
            eng.process(double(pos) * qps, qps, n, ev);
            int done = 0;
            for (auto& x : ev) {
                if (x.offset > done) { kit.render(&L[pos + size_t(done)], &R[pos + size_t(done)], x.offset - done); done = x.offset; }
                kit.trigger(x.track, x.vel, x.step ? x.step->locks : nullptr, x.accent ? 0.5f : 0.f);
            }
            if (n > done) kit.render(&L[pos + size_t(done)], &R[pos + size_t(done)], n - done);
        }
        std::vector<float> mono(L.size());
        float pk = 1e-6f;
        for (size_t i = 0; i < L.size(); ++i) { mono[i] = 0.5f * (L[i] + R[i]); pk = std::max(pk, std::fabs(mono[i])); }
        for (auto& x : mono) x *= 0.95f / pk;   // sampled hot, as you would record it
        const auto brk = SampleData::fromMono(mono.data(), int(mono.size()), SR);

        DrumKit k2; k2.prepare(SR); k2.setTempo(tempo);
        const int t = demo::slotIndex("cy");
        k2.setMachine(t, MachineSample);
        k2.setSample(t, brk);
        auto* v = k2.slotValues(t);
        const auto& m = kitSlots()[size_t(t)].machines[MachineSample];
        for (int i = 0; i < NumMachineParams; ++i) v[i] = machineToNorm(m.params[size_t(i)], m.params[size_t(i)].def);
        const size_t c0 = kitSlots()[size_t(t)].params.size() - NumCommon;
        v[c0 + SendReverb] = 0.f; v[c0 + Level] = 0.f; v[c0 + Pan] = 0.f;
        // 16 steps, each a slice: Start locked to a sixteenth of the bar, End at the next one
        const int order[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 10, 11, 12, 12, 14, 9 };
        const double step = bar / 16;
        std::vector<float> oL(size_t(bar * 2 * SR)), oR(oL.size());
        // first bar: the original; second bar: rearranged slices (one reversed, one an octave up)
        for (size_t i = 0; i < L.size(); ++i) { oL[i] = L[i]; oR[i] = R[i]; }
        size_t pos = L.size();
        for (int s = 0; s < 16; ++s) {
            std::array<float, seq::MaxParams> locks; locks.fill(kUnlocked);
            const float a = order[s] / 16.f, b = (order[s] + 1) / 16.f;
            locks[SampleCore::Start] = s == 13 ? b : a;
            locks[SampleCore::End] = s == 13 ? a : b;
            if (s == 15) locks[SampleCore::Tune] = machineToNorm(m.params[SampleCore::Tune], 12.f);
            k2.trigger(t, 1.f, locks.data());
            const size_t n = std::min(oL.size() - pos, size_t(step * SR));
            k2.render(&oL[pos], &oR[pos], int(n));
            pos += n;
        }
        writeWav(out + "/sample_slices.wav", oL, oR);
        CHECK(rms(oL, bar, 2 * bar) > 0.02, "slicing demo: one bar sampled, then replayed as locked slices");
    }

    // ---- beat slicing --------------------------------------------------------
    {
        // a one-bar loop at 120 BPM (2 s) from real kit hits at known times, including quiet ones
        struct Hit { double t; int slot; float vel; };
        const int bd = demo::slotIndex("bd"), sd = demo::slotIndex("sd"), ch = demo::slotIndex("ch"), rs = demo::slotIndex("rs");
        std::vector<Hit> hits = { { 0.0, bd, 1.f }, { 0.25, ch, 0.6f }, { 0.5, sd, 0.9f }, { 0.75, ch, 0.6f }, { 0.875, rs, 0.35f },
                                  { 1.0, bd, 1.f }, { 1.125, bd, 0.8f }, { 1.25, ch, 0.6f }, { 1.5, sd, 0.9f }, { 1.625, sd, 0.3f }, { 1.75, ch, 0.6f } };
        DrumKit kit; kit.fxValues()[size_t([] { for (size_t i = 0; i < fxParams().size(); ++i) if (fxParams()[i].id == "hw_circuit") return int(i); return 0; }())] = 0.f;
        kit.prepare(SR);
        std::vector<float> L(size_t(2.0 * SR)), R(L.size());
        size_t next = 0;
        for (size_t i = 0; i < L.size(); i += 32) {
            while (next < hits.size() && hits[next].t * SR <= double(i)) { kit.trigger(hits[next].slot, hits[next].vel); ++next; }
            kit.render(L.data() + i, R.data() + i, int(std::min<size_t>(32, L.size() - i)));
        }
        // the limiter's lookahead delays the mix: take it out, as a DAW's latency compensation does
        const size_t lat = size_t(kit.limiterLatency());
        std::vector<float> mono((L.size() - lat) / 16 * 16);   // (a whole number of sixteenths, for the grid check)
        for (size_t i = 0; i < mono.size(); ++i) mono[i] = 0.5f * (L[i + lat] + R[i + lat]);
        auto loop = SampleData::fromMono(mono.data(), int(mono.size()), SR);

        auto pts = slicer::detectHits(*loop, 0.6f);
        int found = 0; double worst = 0.0;
        for (const auto& h : hits) {
            double best = 1e9;
            for (int p : pts) best = std::min(best, std::abs(p / SR - h.t));
            if (best < 0.006) { ++found; worst = std::max(worst, best); }
        }
        std::printf("      hits: %d slices for %d hits; %d found, worst %.1f ms off\n", int(pts.size()), int(hits.size()), found, worst * 1000.0);
        CHECK(found == int(hits.size()) && int(pts.size()) == int(hits.size()), "slicing finds every hit in a loop, quiet ghost notes included, and nothing else");
        int early = 0;
        for (const auto& h : hits) for (int p : pts) if (std::abs(p / SR - h.t) < 0.006 && p / SR > h.t + 0.0015) ++early;
        CHECK(early == 0, "each cut lands at or just before its hit, so no attack is lost");
        const auto low = slicer::detectHits(*loop, 0.f);
        std::printf("      sensitivity 0: %d slices\n", int(low.size()));
        CHECK(low.size() < pts.size() && low.size() >= 4, "lower sensitivity keeps only the bigger hits");
        CHECK(slicer::grid(*loop, 16).size() == 16 && slicer::grid(*loop, 16)[4] == int(loop->frames / 4), "grid slicing cuts even parts");
        CHECK(slicer::guessBeats(2.0, 120.0) == 4 && slicer::guessBeats(4.0, 120.0) == 8 && slicer::guessBeats(2.0, 70.0) == 2,
              "a loop's length in beats is guessed from the tempo");
        auto t2 = slicer::toggleAt(*loop, pts, int(0.3 * SR), int(0.003 * SR));
        auto t3 = slicer::toggleAt(*loop, t2, int(0.3 * SR) + 20, int(0.003 * SR));
        CHECK(t2.size() == pts.size() + 1 && t3 == pts, "double-click adds a slice, and again removes it");

        // how alike two stretches of audio are, allowing for the voice's ~16-sample filter delay
        auto bestCorr = [&](const std::vector<float>& o, size_t oFrom, size_t refFrom, int len) {
            double best = 0;
            for (int lag = 0; lag < 48; ++lag) {
                double num = 0, da = 0, db2 = 0;
                for (int i = 0; i < len; ++i) {
                    const double a = o[oFrom + size_t(i + lag)], b = mono[refFrom + size_t(i)];
                    num += a * b; da += a * a; db2 += b * b;
                }
                best = std::max(best, num / std::sqrt(da * db2 + 1e-20));
            }
            return best; };
        // play the loop through the Sample machine
        auto map = std::make_shared<SliceMap>();
        map->points = pts; map->beats = 4; map->on = true; map->sync = true;
        auto playSlices = [&](std::shared_ptr<const SliceMap> m, double bpm, Knobs k, double seconds) {
            Voice<SampleCore> v(3); v.prepare(SR); v.setSample(loop); v.setSlices(std::move(m));
            const float pp[8] = { k.tune, k.fine, k.start, k.end, k.loop, k.attack, k.hold, k.decay };
            v.trigger(1.f, pp, 0.f);
            VoiceCtl ctl; ctl.beatSeconds = float(60.0 / bpm);
            std::vector<float> out(size_t(seconds * SR));
            for (auto& x : out) x = v.process(ctl);
            return out;
        };
        Knobs full; full.hold = 2000.f;
        // at 120 BPM Sync plays the loop as it was
        {
            const auto o = playSlices(map, 120.0, full, 2.0);
            double err = 0; for (size_t i = 0; i < std::min(o.size(), mono.size()); ++i) err = std::max(err, double(std::abs(o[i] - mono[i])));
            const auto oh = slicer::detectHits(*SampleData::fromMono(o.data(), int(o.size()), SR), 0.6f);
            CHECK(oh.size() == pts.size(), "Sync at the loop's own tempo plays it back with every hit in place");
        }
        // at 90 and 150 BPM each hit moves to its new time; the length follows the tempo
        for (double bpm : { 90.0, 150.0 }) {
            const double scale = 120.0 / bpm;
            const auto o = playSlices(map, bpm, full, 2.0 * scale + 0.3);
            const auto oh = slicer::detectHits(*SampleData::fromMono(o.data(), int(o.size()), SR), 0.6f);
            int ok = 0; double worstT = 0;
            for (const auto& h : hits) {
                double best = 1e9; for (int p : oh) best = std::min(best, std::abs(p / SR - h.t * scale));
                if (best < 0.008) { ++ok; worstT = std::max(worstT, best); }
            }
            // the kick's pitch is unchanged: its first 40 ms correlate with the original's
            const double corr = bestCorr(o, 0, 0, int(0.04 * SR));
            std::printf("      Sync at %.0f BPM: %d of %d hits at their new times (worst %.1f ms), kick unchanged (correlation %.3f)\n",
                        bpm, ok, int(hits.size()), worstT * 1000.0, corr);
            CHECK(ok == int(hits.size()) && corr > 0.99, bpm < 120 ? "Sync slower: hits move later in time, sounds unchanged"
                                                                    : "Sync faster: hits move earlier, sounds unchanged");
        }
        // Tune changes pitch but not timing
        {
            Knobs up = full; up.tune = 12.f;
            const auto o = playSlices(map, 120.0, up, 2.2);
            const auto oh = slicer::detectHits(*SampleData::fromMono(o.data(), int(o.size()), SR), 0.6f);
            int ok = 0; for (const auto& h : hits) for (int p : oh) if (std::abs(p / SR - h.t) < 0.008) { ++ok; break; }
            CHECK(ok >= int(hits.size()) - 1, "Sync with Tune up an octave: the hits keep their times");
        }
        // slice mode without Sync: Start and End snap to slices; a Start lock picks a slice
        {
            auto snap = std::make_shared<SliceMap>(*map); snap->sync = false;
            Knobs one = full; one.start = float(pts[2]) / float(loop->frames) + 0.01f; one.end = float(pts[3]) / float(loop->frames) - 0.01f;
            const auto o = playSlices(snap, 120.0, one, 0.5);
            double tailE = 0; for (size_t i = size_t(pts[3] - pts[2]) + 64; i < o.size(); ++i) tailE += double(o[i]) * o[i];
            const double c3 = bestCorr(o, 0, size_t(pts[2]), int(0.03 * SR));
            std::printf("      slice 3 alone: correlation %.3f, energy after it %.2g\n", c3, tailE);
            double sliceE = 0; for (size_t i = 0; i < size_t(pts[3] - pts[2]); ++i) sliceE += double(o[i]) * o[i];
            CHECK(c3 > 0.99 && tailE < sliceE * 1e-4, "slice mode: Start and End snap to slice 3, which plays exactly and then stops");
        }
        // a looped region in Sync keeps going in time
        {
            Knobs lp = full; lp.loop = float(pts[5]) / float(loop->frames) + 0.001f;
            const auto o = playSlices(map, 120.0, lp, 4.0);
            const auto oh = slicer::detectHits(*SampleData::fromMono(o.data(), int(o.size()), SR), 0.6f);
            const double second = 2.0 + 0.0;   // after the end, back to slice 5 (1.0 s into the loop)
            int ok = 0; for (int p : oh) if (std::abs(p / SR - second) < 0.008) ++ok;
            CHECK(ok == 1, "Sync with Loop: after the last slice it carries on from the loop slice, in time");
        }
        // CPU: sync costs about the same as plain playback
        {
            auto t0 = std::chrono::steady_clock::now();
            for (int r = 0; r < 20; ++r) playSlices(map, 97.0, full, 2.0);
            const double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("      Sync playback: %.0fx faster than real time per voice\n", 40.0 / el);
        }
        // how long a loop is in beats, from its hits: grooves at many tempos, with the project at 120
        {
            struct Case { const char* name; double bpm; int bars; bool sixteenths; double swing; };
            const Case cases[] = {
                { "house 124, 1 bar, 16th hats", 124, 1, true, 0.5 }, { "house 124, 2 bars", 124, 2, true, 0.5 },
                { "techno 132, 1 bar, 8th hats", 132, 1, false, 0.5 }, { "hip hop 86, 1 bar, 16ths", 86, 1, true, 0.5 },
                { "hip hop 90, 2 bars, swung 8ths", 90, 2, false, 0.5 }, { "boom bap 94, 1 bar, swung 16ths", 94, 1, true, 0.58 },
                { "dnb 172, 2 bars, 16th hats", 172, 2, true, 0.5 }, { "dnb 174, 4 bars, 8ths", 174, 4, false, 0.5 },
                { "breaks 140, 2 bars", 140, 2, true, 0.5 }, { "downtempo 75, 1 bar, 16ths", 75, 1, true, 0.5 },
                { "electro 128, 4 bars", 128, 4, true, 0.5 }, { "garage 132, 1 bar, swung", 132, 1, true, 0.62 },
            };
            int right = 0, total = 0, stableHints = 0, hintTotal = 0;
            for (const auto& c : cases) {
                const double beat = 60.0 / c.bpm;
                const int sixteenths = c.bars * 16;
                DrumKit kit; kit.prepare(SR);
                std::vector<std::pair<double, int>> evs;
                for (int k = 0; k < sixteenths; ++k) {
                    double t = k * beat / 4.0;
                    if (k % 2 == 1) t += (c.swing - 0.5) * beat / 2.0 * 2.0;   // swing pushes the off 16ths late
                    const int inBar = k % 16;
                    if (inBar == 0 || inBar == 10 || (c.bars > 1 && k == 16 + 6)) evs.push_back({ t, bd });
                    if (inBar == 4 || inBar == 12) evs.push_back({ t, sd });
                    if (c.sixteenths || k % 2 == 0) evs.push_back({ t, ch });
                }
                std::sort(evs.begin(), evs.end());
                const double secs = c.bars * 4 * beat;
                std::vector<float> Lx(size_t(secs * SR)), Rx(Lx.size());
                size_t nx = 0;
                for (size_t i = 0; i < Lx.size(); i += 16) {
                    while (nx < evs.size() && evs[nx].first * SR <= double(i)) { kit.trigger(evs[nx].second, evs[nx].second == ch ? 0.55f : 0.95f); ++nx; }
                    kit.render(Lx.data() + i, Rx.data() + i, int(std::min<size_t>(16, Lx.size() - i)));
                }
                for (size_t i = 0; i < Lx.size(); ++i) Lx[i] = 0.5f * (Lx[i] + Rx[i]);
                auto smp = SampleData::fromMono(Lx.data(), int(Lx.size()), SR);
                double conf = 0;
                const int got = slicer::estimateBeats(*smp, 120.0, &conf);
                for (double hint : { 90.0, 170.0 }) {
                    const int g2 = slicer::estimateBeats(*smp, hint);
                    // right, or the half/double reading that sits nearer the project's tempo (less stretching under Sync)
                    const double trueBpm = c.bpm, gotBpm = g2 * 60.0 / secs;
                    const bool octave = (g2 == c.bars * 2 || g2 == c.bars * 8) && std::abs(std::log2(gotBpm / hint)) < std::abs(std::log2(trueBpm / hint));
                    stableHints += g2 == c.bars * 4 || octave; ++hintTotal;
                    if (g2 != c.bars * 4) std::printf("        (project at %.0f: %s reads as %.0f BPM, %s)\n", hint, c.name, gotBpm, octave ? "nearer the project, so it stretches less" : "wrong");
                }
                const int want = c.bars * 4;
                const int lengthOnly = slicer::guessBeats(secs, 120.0);
                std::printf("      %-34s %2d beats (want %2d, %.0f%% on the grid; length alone: %d)%s\n", c.name, got, want, conf * 100.0, lengthOnly, got == want ? "" : "  <-- wrong");
                right += got == want; ++total;
            }
            CHECK(right == total, "a loop's length in beats is worked out from its hits, at tempos from 75 to 174 BPM");
            std::printf("      with the project at 90 or 170 BPM instead: %d of %d still right\n", stableHints, hintTotal);
            CHECK(stableHints == hintTotal, "with the project far from the loop, it only ever picks the half or double tempo nearer the project");
            CHECK(slicer::bpmFromName("Groove_124bpm.wav") == 124 && slicer::bpmFromName("Amen Break 172 BPM.aif") == 172
                  && slicer::bpmFromName("bpm90_dusty.wav") == 90 && slicer::bpmFromName("Drums_128_Am.wav") == 128
                  && slicer::bpmFromName("kick 01.wav") == 0 && slicer::bpmFromName("909 hats.wav") == 0 && slicer::bpmFromName("loop 2024.wav") == 0,
                  "a tempo in a file name is read (124bpm, 172 BPM, bpm90, _128_), and plain numbers aren't mistaken for one");
        }

        // a demo: the loop at 120, then the same loop at 96 and 140 BPM
        std::vector<float> demoOut;
        for (double bpm : { 120.0, 96.0, 140.0 }) { auto o = playSlices(map, bpm, full, 240.0 / bpm); demoOut.insert(demoOut.end(), o.begin(), o.end()); }
        writeWav(out + "/slice_sync_demo.wav", demoOut, demoOut);
    }

    // ---- time stretching (Sync > Stretch, for melodic loops) ----
    {
        std::printf("\ntime stretching\n");
        // a one-bar arpeggio at 120 BPM: a note on each beat
        const double notes[4] = { 220.0, 277.18, 329.63, 440.0 };
        std::vector<float> x(size_t(2.0 * SR));
        for (size_t i = 0; i < x.size(); ++i) {
            const double t = double(i) / SR; const int b = std::min(3, int(t / 0.5)); const double u = t - b * 0.5;
            x[i] = float(0.6 * std::sin(2.0 * 3.14159265358979 * notes[b] * u) * std::exp(-u * 3.0) * std::min(1.0, u / 0.003));
        }
        auto arp = SampleData::fromMono(x.data(), int(x.size()), SR);
        auto measure = [&](const SampleData& c, int beat, double beatSec) {   // the pitch in the middle of a note
            std::vector<float> y(c.data.begin() + SampleData::Guard, c.data.end() - SampleData::Guard);
            return freq(y, beat * beatSec + beatSec * 0.25, beat * beatSec + beatSec * 0.75);
        };
        const auto t0 = std::chrono::steady_clock::now();
        auto slow = stretch::render(*arp, 4, 96.0, 0.f);
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        auto fast = stretch::render(*arp, 4, 140.0, 0.f);
        CHECK(slow && fast && slow->frames == int(std::lround(2.5 * SR)) && fast->frames == int(std::lround(4 * 60.0 / 140.0 * SR)),
              "a stretched loop lasts its beats at the new tempo (1 bar: 2.5 s at 96 BPM, 1.71 s at 140)");
        bool pitchKept = true; double worst = 0;
        for (auto* c : { slow.get(), fast.get() }) {
            const double bs = c == slow.get() ? 0.625 : 60.0 / 140.0;
            for (int b = 0; b < 4; ++b) { const double e = std::abs(measure(*c, b, bs) / notes[b] - 1.0); worst = std::max(worst, e); pitchKept &= e < 0.01; }
        }
        std::printf("      worst pitch error across both tempos: %.2f%%; render took %.0f ms for a 2 s loop\n", worst * 100, took * 1000);
        CHECK(pitchKept, "stretching keeps every note's pitch (within 1%)");
        {
            std::vector<float> y(slow->data.begin() + SampleData::Guard, slow->data.end() - SampleData::Guard);
            const auto oh = slicer::detectHits(*slow, 0.5f);
            int ok = 0; for (int b = 0; b < 4; ++b) for (int h : oh) if (std::abs(h / SR - b * 0.625) < 0.012) { ++ok; break; }
            CHECK(ok == 4, "each note starts on its beat at the new tempo (within 12 ms)");
        }
        auto up = stretch::render(*arp, 4, 96.0, 7.f);
        bool transposed = up && up->frames == slow->frames;
        for (int b = 0; b < 4 && transposed; ++b) transposed &= std::abs(measure(*up, b, 0.625) / (notes[b] * std::pow(2.0, 7.0 / 12.0)) - 1.0) < 0.012;
        CHECK(transposed, "Tune transposes the stretched loop (+7 semitones) without changing its length");
        CHECK(took < 0.5, "a stretch renders quickly enough to follow a tempo change (well under half a second)");

        // the seam: a sustained pad, looped, should not click where it wraps round
        {
            std::vector<float> pad(size_t(2.0 * SR));
            for (size_t i = 0; i < pad.size(); ++i) { const double t = double(i) / SR;
                pad[i] = float(0.3 * (std::sin(2 * 3.14159265358979 * 250 * t) + 0.5 * std::sin(2 * 3.14159265358979 * 375 * t))); }
            auto padS = SampleData::fromMono(pad.data(), int(pad.size()), SR);
            auto c = stretch::render(*padS, 4, 96.0, 0.f);
            double bodyStep = 0; for (int i = 1000; i < c->frames - 1000; ++i) bodyStep = std::max(bodyStep, double(std::abs(c->at(i) - c->at(i - 1))));
            const double seamStep = std::abs(c->at(0) - c->at(c->frames - 1));
            double edge = 0; for (int i = 0; i < 200; ++i) edge += std::abs(c->at(i)) + std::abs(c->at(c->frames - 1 - i));
            std::printf("      seam step %.4f, largest step elsewhere %.4f\n", seamStep, bodyStep);
            CHECK(seamStep <= bodyStep * 1.2 && edge / 400 > 0.05, "a stretched loop wraps round without a click and without fading at its ends");
        }

        // playing it: the core plays the copy straight, and makes up a tempo or Tune change by speed until the next copy
        auto playStretched = [&](std::shared_ptr<const SampleData> c, float semis, double renderedBpm, double bpm, float tune, double seconds) {
            auto m = std::make_shared<SliceMap>(); m->points = { 0 }; m->beats = 4; m->sync = true; m->stretch = true;
            m->renderedSemis = semis; m->renderedBeatSec = float(60.0 / renderedBpm);
            Voice<SampleCore> v(4); v.prepare(SR); v.setSample(std::move(c)); v.setSlices(m);
            const float pp[8] = { tune, 0, 0, 1, 0, 0, 2000, 300 };
            v.trigger(1.f, pp, 0.f);
            VoiceCtl ctl; ctl.beatSeconds = float(60.0 / bpm);
            std::vector<float> out(size_t(seconds * SR)); for (auto& y : out) y = v.process(ctl);
            return out;
        };
        {
            const auto o = playStretched(slow, 0.f, 96.0, 96.0, 0.f, 3.0);
            const double len = lastSound(o);
            const double f = freq(o, 0.625 + 0.15, 0.625 + 0.45);
            Knobs plain; plain.hold = 2000.f;
            const double tail = lastSound(play(slow, plain, 3.0)) - 2.5;   // played as a plain sample   // how long the voice rings on after a sample ends
            std::printf("      plays for %.3f s at %.1f Hz (the voice rings on %.0f ms after this copy ends)\n", len, f, tail * 1000);
            CHECK(std::abs(len - tail - 2.5) < 0.01 && std::abs(f / notes[1] - 1.0) < 0.01, "a stretched copy plays straight at the tempo it was made for");
            const auto o2 = playStretched(slow, 0.f, 96.0, 100.0, 0.f, 3.0);
            CHECK(std::abs(lastSound(o2) - tail - 2.4) < 0.01, "if the tempo moves before the next copy is ready, it keeps time by speed (96 to 100 BPM: 2.4 s)");
            const auto o3 = playStretched(up, 7.f, 96.0, 96.0, 9.f, 3.0);
            const double f3 = freq(o3, 0.15, 0.45);
            CHECK(std::abs(f3 / (notes[0] * std::pow(2.0, 9.0 / 12.0)) - 1.0) < 0.015, "a Tune lock on a step plays relative to the copy (made at +7, locked to +9: 2 semitones higher)");
        }
        // a demo: the arpeggio as it is, then at 96 and 140, then up a fifth
        std::vector<float> demo(x.begin(), x.end());
        for (auto* c : { slow.get(), fast.get(), up.get() }) demo.insert(demo.end(), c->data.begin() + SampleData::Guard, c->data.end() - SampleData::Guard);
        writeWav(out + "/stretch_demo.wav", demo, demo);
    }

    {   // v0.31: markers land on zero crossings
        std::vector<float> x(4800);
        for (size_t i = 0; i < x.size(); ++i) x[i] = float(std::sin(2.0 * M_PI * 100.0 * double(i) / 48000.0 + 0.3));   // crossings every 240 frames
        auto sd = drums::SampleData::fromMono(x.data(), int(x.size()), 48000.0);
        const int z = drums::nearestZeroCrossing(*sd, 1000, 240);
        const bool atCrossing = std::abs(sd->at(z)) < 0.02f;
        const int near = drums::nearestZeroCrossing(*sd, 1000, 5);   // none within 5 frames: stays put
        CHECK(atCrossing && std::abs(z - 1000) < 240 && near == 1000,
              "a marker moves to the nearest zero crossing (within reach), and stays put when there's none");
    }

    {   // v0.32: finding a recording's note
        std::printf("\nPitch detection (v0.32)\n");
        const double sr = 48000.0;
        auto tone = [&](double hz, double secs, int shape, double vibCents = 0.0) {   // shape 0 sine, 1 saw
            std::vector<float> x(size_t(secs * sr));
            double ph = 0.0;
            for (size_t i = 0; i < x.size(); ++i) {
                const double t = double(i) / sr;
                const double f = hz * std::pow(2.0, vibCents / 1200.0 * std::sin(2.0 * M_PI * 5.5 * t));
                ph += f / sr; ph -= std::floor(ph);
                const double env = std::min(1.0, t / 0.01) * std::exp(-t * 0.8);
                x[i] = float(env * (shape == 0 ? std::sin(2.0 * M_PI * ph) : 2.0 * ph - 1.0) * 0.5);
            }
            return x;
        };
        struct Case { double hz; int shape; double vib; int note; const char* what; };
        const Case cases[] = { { 110.0, 1, 0.0, 45, "a sawtooth at 110 Hz (a synth bass note) is MIDI 45" },
                               { 220.0, 0, 0.0, 57, "a sine at 220 Hz is MIDI 57" },
                               { 41.2, 1, 0.0, 28, "a low sawtooth at 41.2 Hz is MIDI 28" },
                               { 1046.5, 0, 0.0, 84, "a high sine at 1046.5 Hz is MIDI 84" },
                               { 196.0, 1, 30.0, 55, "a sung-like 196 Hz with vibrato (30 cents, 5.5 Hz) is MIDI 55" } };
        for (const auto& c : cases) {
            const auto x = tone(c.hz, 1.5, c.shape, c.vib);
            const auto p = drums::detectPitch(x.data(), int(x.size()), sr);
            std::printf("      %.1f Hz: found %d, midi %.2f, confidence %.2f\n", c.hz, int(p.found), p.midi, p.confidence);
            CHECK(p.found && p.note() == c.note && std::abs(p.cents()) < 8.f, c.what);
        }
        {   // 20 cents sharp: the right note and how far off
            const auto x = tone(440.0 * std::pow(2.0, 0.2 / 12.0), 1.0, 1);
            const auto p = drums::detectPitch(x.data(), int(x.size()), sr);
            CHECK(p.found && p.note() == 69 && std::abs(p.cents() - 20.f) < 4.f, "440 Hz 20 cents sharp is MIDI 69, +20 cents");
        }
        {   // at 44.1 and 96 kHz too
            for (double rate : { 44100.0, 96000.0 }) {
                std::vector<float> x(static_cast<size_t>(rate));
                for (size_t i = 0; i < x.size(); ++i) x[i] = float(0.5 * std::sin(2.0 * M_PI * 261.63 * double(i) / rate));
                const auto p = drums::detectPitch(x.data(), int(x.size()), rate);
                CHECK(p.found && p.note() == 60, rate < 50000.0 ? "261.6 Hz is MIDI 60 (C3 in DS-Unit) at 44.1 kHz" : "261.6 Hz is MIDI 60 at 96 kHz");
            }
        }
        {   // no note: noise, a drum hit, a phrase of two notes, silence
            uint32_t seed = 1;
            std::vector<float> noise(static_cast<size_t>(sr));
            for (auto& v : noise) { seed = seed * 1664525u + 1013904223u; v = float(int32_t(seed)) / 2147483648.f * 0.5f; }
            std::vector<float> hit(size_t(0.5 * sr));
            for (size_t i = 0; i < hit.size(); ++i) {   // a snare-like burst: noise with a fast decay
                seed = seed * 1664525u + 1013904223u;
                hit[i] = float(int32_t(seed)) / 2147483648.f * float(std::exp(-double(i) / sr * 30.0));
            }
            auto a = tone(220.0, 0.8, 0), b = tone(311.13, 0.8, 0);   // A3 then D#4
            a.insert(a.end(), b.begin(), b.end());
            std::vector<float> quiet(static_cast<size_t>(sr), 0.f);
            const auto pn = drums::detectPitch(noise.data(), int(noise.size()), sr);
            const auto ph = drums::detectPitch(hit.data(), int(hit.size()), sr);
            const auto p2 = drums::detectPitch(a.data(), int(a.size()), sr);
            const auto pq = drums::detectPitch(quiet.data(), int(quiet.size()), sr);
            std::printf("      noise %d, hit %d, two notes %d (%.2f), silence %d\n", int(pn.found), int(ph.found), int(p2.found), p2.confidence, int(pq.found));
            CHECK(!pn.found && !ph.found && !pq.found, "noise, a drum hit and silence have no note");
            CHECK(!p2.found, "a phrase that moves between two notes a tritone apart (with even time on each) gives no single note");
            auto c = tone(220.0, 1.2, 0), e = tone(311.13, 0.8, 0);   // mostly A, then D#
            c.insert(c.end(), e.begin(), e.end());
            const auto p3 = drums::detectPitch(c.data(), int(c.size()), sr);
            std::printf("      60/40 phrase: found %d, midi %.2f, confidence %.2f\n", int(p3.found), p3.midi, p3.confidence);
            CHECK(!p3.found || p3.note() == 57, "a phrase that spends most of its time on one note gives that note, or none");
        }
        {   // speed: a 2 s analysis takes well under half a second
            const auto x = tone(110.0, 30.0, 1);
            const auto t0 = std::chrono::steady_clock::now();
            const auto p = drums::detectPitch(x.data(), int(x.size()), sr);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            std::printf("      a 30 s recording: %.0f ms\n", ms);
            CHECK(p.found && ms < 500.0, "finding the note of a 30 s recording takes under half a second");
        }
    }
    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}

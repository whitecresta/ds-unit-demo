// A/B renders for the hardware character: Circuit amounts and compressor
// Character (Glue to Smash). Each set is loudness-matched so you hear flavour,
// not volume. Also renders a slow Glue-to-Smash sweep (not matched: that one
// shows how level-consistent the knob is on its own).
//   g++ -std=c++17 -O2 -I../dsp render_character.cpp -o render_character && ./render_character ../renders

#include "DemoPattern.h"
#include "Kit.h"
#include "Sequencer.h"

#include <cstdio>
#include <functional>
#include <string>
#include <vector>
#include "denormals.h"

using namespace drums;
static constexpr double SR = 48000.0;
struct Buf { std::vector<float> L, R; };

static void writeWav24(const std::string& path, const Buf& b) {
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const uint32_t n = uint32_t(b.L.size()), bytes = n * 6;
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2);
    u32(uint32_t(SR)); u32(uint32_t(SR) * 6); u16(6); u16(24); std::fwrite("data", 1, 4, f); u32(bytes);
    auto put = [&](float s) { s = std::clamp(s, -1.f, 1.f); int32_t v = int32_t(std::lround(s * 8388607.0));
        uint8_t q[3] = { uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16) }; std::fwrite(q, 1, 3, f); };
    for (uint32_t i = 0; i < n; ++i) { put(b.L[i]); put(b.R[i]); }
    std::fclose(f);
}

static double rmsDb(const Buf& b) { double s = 0; for (size_t i = 0; i < b.L.size(); ++i) s += 0.5 * (b.L[i] * b.L[i] + b.R[i] * b.R[i]);
    return 10.0 * std::log10(s / double(b.L.size()) + 1e-20); }
static double peakDb(const Buf& b) { float p = 0; for (size_t i = 0; i < b.L.size(); ++i) p = std::max({ p, std::abs(b.L[i]), std::abs(b.R[i]) }); return 20.0 * std::log10(p + 1e-12); }
static bool finite(const Buf& b) { for (size_t i = 0; i < b.L.size(); ++i) if (!std::isfinite(b.L[i]) || !std::isfinite(b.R[i])) return false; return true; }
static void gain(Buf& b, double db) { const float g = float(std::pow(10.0, db / 20.0)); for (auto& x : b.L) x *= g; for (auto& x : b.R) x *= g; }
// share of energy above 5 kHz (one-pole split): a rough "brightness" figure
static double hfShare(const Buf& b) { double lo = 0, all = 0; float z = 0; const float a = std::exp(-2.f * 3.14159265f * 5000.f / float(SR));
    for (float x : b.L) { z = x + a * (z - x); lo += double(z) * z; all += double(x) * x; } return 10.0 * std::log10((all - lo) / all + 1e-12); }

static Buf playDemo(int bars, double bpm, const std::function<void(DrumKit&, double bar)>& setup) {
    DrumKit kit; setup(kit, 0.0); kit.prepare(SR); kit.setMasterDb(-3.f); kit.setTempo(bpm);
    seq::Engine e; demo::load(e.state().patterns[0]);
    std::vector<seq::Event> ev; ev.reserve(2048);
    const double pps = bpm / 60.0 / SR;
    const size_t N = size_t(bars * 4 / pps + 2.5 * SR);
    Buf b { std::vector<float>(N), std::vector<float>(N) };
    e.start(0.0);
    for (size_t pos = 0; pos < N; pos += 512) {
        const int n = int(std::min<size_t>(512, N - pos));
        const double ppq = double(pos) * pps;
        setup(kit, ppq / 4.0);
        ev.clear();
        if (ppq < bars * 4.0) { e.fill.store(int(ppq / 4.0) % 4 == 3); e.process(ppq, pps, n, ev); }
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
    flushDenormals();   // flush denormals, as the plugin does
    const std::string dir = argc > 1 ? argv[1] : ".";
    int failures = 0;

    // ---- Circuit: off, half, full (noise off), loudness-matched to "off"
    std::printf("Circuit (demo pattern, 8 bars)\n");
    double ref = 0;
    for (float c : { 0.f, 0.5f, 1.f }) {
        auto b = playDemo(8, 120.0, [c](DrumKit& k, double) { k.fxValues()[Circuit] = c; k.fxValues()[Noise] = 0.f; });
        const double r = rmsDb(b);
        if (c == 0.f) ref = r;
        std::printf("  circuit %3.0f%%: level %+.1f dB vs off, peak %.1f dB, HF share %.1f dB\n", c * 100, r - ref, peakDb(b), hfShare(b));
        if (!finite(b)) { std::printf("  FAIL: not finite\n"); ++failures; }
        gain(b, ref - r);
        writeWav24(dir + "/circuit_" + std::to_string(int(c * 100)) + ".wav", b);
    }

    // ---- Compressor character, loudness-matched to Glue
    std::printf("Compressor (threshold -22 dB, 4:1, 8 ms, 120 ms; circuit 50%%)\n");
    const auto comp = [](float ch) -> std::function<void(DrumKit&, double)> {
        return [ch](DrumKit& k, double) {
            auto* f = k.fxValues();
            f[Circuit] = 0.5f; f[Noise] = 0.f;
            f[CmpThreshold] = -22.f; f[CmpRatio] = 4.f; f[CmpAttack] = 8.f; f[CmpRelease] = 120.f; f[CmpMakeup] = 6.f;
            f[CmpCharacter] = ch;
        };
    };
    for (float ch : { 0.f, 0.5f, 1.f }) {
        auto b = playDemo(8, 120.0, comp(ch));
        const double r = rmsDb(b);
        if (ch == 0.f) ref = r;
        std::printf("  character %-10s: level %+.1f dB vs Glue (before matching), crest %.1f dB, HF share %.1f dB\n",
                    ch == 0.f ? "Glue" : (ch == 1.f ? "Smash" : "50%"), r - ref, peakDb(b) - r, hfShare(b));
        if (!finite(b)) { std::printf("  FAIL: not finite\n"); ++failures; }
        gain(b, ref - r);
        writeWav24(dir + std::string("/comp_") + (ch == 0.f ? "glue" : (ch == 1.f ? "smash" : "middle")) + ".wav", b);
    }

    // ---- Slow sweep, Glue to Smash over 16 bars (not level-matched)
    auto sweep = playDemo(16, 120.0, [&comp](DrumKit& k, double bar) {
        comp(0.f)(k, bar);
        k.fxValues()[CmpCharacter] = float(std::clamp(bar / 15.0, 0.0, 1.0));
    });
    std::printf("  sweep: peak %.1f dB; level first 2 bars vs last 2 bars: ", peakDb(sweep));
    Buf a { { sweep.L.begin(), sweep.L.begin() + long(4 * SR) }, { sweep.R.begin(), sweep.R.begin() + long(4 * SR) } };
    Buf z { { sweep.L.begin() + long(28 * SR), sweep.L.begin() + long(32 * SR) }, { sweep.R.begin() + long(28 * SR), sweep.R.begin() + long(32 * SR) } };
    std::printf("%+.1f dB\n", rmsDb(z) - rmsDb(a));
    if (!finite(sweep)) { std::printf("  FAIL: not finite\n"); ++failures; }
    writeWav24(dir + "/comp_sweep_glue_to_smash.wav", sweep);

    std::printf(failures ? "%d FAILED\n" : "all renders clean\n", failures);
    return failures;
}

// FM drums, v0.11 against v0.12 (burst, transient, glide):
//   fm_rework_before_after.wav  each track's v0.11 FM default, then the new one,
//                               kick, snare, toms, clap, rim and cowbell
// and prints, for each, the brightness of the attack (first 15 ms) and of the
// body (60 to 200 ms), and how much of the body's energy is overtones
// (above 2.5 x the drum's pitch). A drum should go from bright to plain; a
// struck bit of metal stays bright.
//   g++ -std=c++17 -O2 -I../dsp render_fm_rework.cpp -o render_fm_rework && ./render_fm_rework ../renders

#include "Kit.h"
#include "DemoPattern.h"
#include "LegacyCores.h"

#include <complex>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace drums;
static constexpr double SR = 48000.0;

static void writeWav(const std::string& path, const std::vector<float>& x) {
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    const uint32_t n = uint32_t(x.size());
    f.write("RIFF", 4); u32(36 + n * 4); f.write("WAVEfmt ", 8); u32(16); u16(1); u16(2);
    u32(uint32_t(SR)); u32(uint32_t(SR) * 4); u16(4); u16(16); f.write("data", 4); u32(n * 4);
    for (float v : x) {
        const int16_t s = int16_t(std::lround(std::clamp(v, -1.f, 1.f) * 32767.f));
        f.write(reinterpret_cast<const char*>(&s), 2); f.write(reinterpret_cast<const char*>(&s), 2);
    }
    std::printf("wrote %s (%.1f s)\n", path.c_str(), x.size() / SR);
}

template <class C> static std::vector<float> hit(const float* p, double seconds, float vel = 0.9f) {
    Voice<C> v(5); v.prepare(SR); v.trigger(vel, p, 0.f);
    VoiceCtl c; c.drive = 0.2f;
    std::vector<float> o(size_t(seconds * SR)); for (auto& y : o) y = v.process(c) * 0.7f;
    return o;
}

static std::vector<double> spectrum(const std::vector<float>& x, size_t from, size_t len, size_t N = 8192) {
    std::vector<std::complex<double>> a(N);
    for (size_t i = 0; i < len && i < N; ++i)
        a[i] = (from + i < x.size() ? x[from + i] : 0.f) * (0.5 - 0.5 * std::cos(2 * 3.14159265358979 * i / (len - 1)));
    for (size_t i = 1, j = 0; i < N; ++i) { size_t bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
    for (size_t l = 2; l <= N; l <<= 1) {
        const auto w = std::polar(1.0, -2 * 3.14159265358979 / double(l));
        for (size_t i = 0; i < N; i += l) { std::complex<double> u(1); for (size_t k = 0; k < l / 2; ++k) { auto t = a[i + k + l / 2] * u; a[i + k + l / 2] = a[i + k] - t; a[i + k] += t; u *= w; } }
    }
    std::vector<double> m(N / 2); for (size_t k = 0; k < N / 2; ++k) m[k] = std::norm(a[k]);
    return m;
}
static double centroid(const std::vector<double>& m) {
    double num = 0, den = 0; for (size_t k = 1; k < m.size(); ++k) { num += std::sqrt(m[k]) * k * SR / (2.0 * m.size()); den += std::sqrt(m[k]); }
    return den > 0 ? num / den : 0;
}
static double overtones(const std::vector<double>& m, double f0) {
    double hi = 0, all = 0; for (size_t k = 1; k < m.size(); ++k) { const double f = k * SR / (2.0 * m.size()); all += m[k]; if (f > 2.5 * f0) hi += m[k]; }
    return all > 0 ? hi / all : 0;
}
static void report(const char* what, const std::vector<float>& x, double f0) {
    const auto early = spectrum(x, 0, size_t(0.015 * SR)), late = spectrum(x, size_t(0.06 * SR), size_t(0.14 * SR));
    std::printf("  %-18s attack %6.0f Hz   body %6.0f Hz   body overtones %5.1f%%\n", what, centroid(early), centroid(late), 100 * overtones(late, f0));
}
static std::vector<float> defaults(const char* id) {
    const auto& m = kitSlots()[size_t(demo::slotIndex(id))].machines[MachineFm];
    std::vector<float> v(8, 0.f);
    for (size_t i = 0; i < m.params.size(); ++i) v[i] = m.params[i].def;
    return v;
}
static void add(std::vector<float>& out, const std::vector<float>& x, double gap) {
    out.insert(out.end(), x.begin(), x.end()); out.insert(out.end(), size_t(gap * SR), 0.f);
}

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    std::vector<float> o;
    auto pair = [&](const char* name, auto oldTag, auto newTag, const float* oldP, const char* id, double len, double f0) {
        using O = decltype(oldTag); using N = decltype(newTag);
        const auto a = hit<O>(oldP, len), b = hit<N>(defaults(id).data(), len);
        report((std::string(name) + " before").c_str(), a, f0);
        report((std::string(name) + " after").c_str(), b, f0);
        add(o, a, 0.25); add(o, b, 0.7);
    };
    const float bd[8] = { 52, 30, 28, 0.4f, 0.3f, 0.08f, 30, 420 };
    const float sd[8] = { 200, 0.35f, 0.5f, 0.7f, 0.65f, 0.75f, 120, 180 };
    const float lt[8] = { 92, 10, 0.2f, 0.1f, 0.15f, 0.03f, 10, 520 }, mt[8] = { 132, 10, 0.2f, 0.1f, 0.15f, 0.03f, 10, 460 },
                ht[8] = { 190, 10, 0.2f, 0.1f, 0.15f, 0.03f, 10, 400 };
    const float cp[8] = { 1200, 9, 4, 0.4f, 0.15f, 7, 200, 0.6f };
    const float rs[8] = { 600, 1, 0.3f, 0.5f, 0.5f, 0.6f, 2, 45 }, cb[8] = { 560, 1.48f, 0.5f, 0.45f, 0, 0.2f, 0, 280 };
    pair("Kick", legacy::FmKickCore11 {}, FmKickCore {}, bd, "bd", 0.9, 52);
    pair("Snare", legacy::FmSnareCore11 {}, FmSnareCore {}, sd, "sd", 0.5, 200);
    pair("Low Tom", legacy::FmTomCore11 {}, FmTomCore {}, lt, "lt", 0.7, 92);
    pair("Mid Tom", legacy::FmTomCore11 {}, FmTomCore {}, mt, "mt", 0.7, 132);
    pair("High Tom", legacy::FmTomCore11 {}, FmTomCore {}, ht, "ht", 0.6, 190);
    pair("Clap", legacy::FmClapCore11 {}, FmClapCore {}, cp, "cp", 0.5, 300);
    pair("Rim", legacy::FmPercCore11 {}, FmPercCore {}, rs, "rs", 0.25, 600);
    pair("Cowbell", legacy::FmPercCore11 {}, FmPercCore {}, cb, "cb", 0.5, 560);
    writeWav(dir + "/fm_rework_before_after.wav", o);

    // the snare's head alone, and the old starting points that were most "metal"
    std::printf("\n  heads and the most metallic starting points:\n");
    {
        float a[8] = { 200, 0.35f, 0.5f, 0.f, 0.65f, 0.f, 120, 180 };
        auto n = defaults("sd"); n[3] = 0.f; n[5] = 0.f;
        report("Snare head before", hit<legacy::FmSnareCore11>(a, 0.4), 200);
        report("Snare head after", hit<FmSnareCore>(n.data(), 0.4), 200);
        float th[8] = { 255, 0.7f, 0.6f, 0.f, 0.8f, 0.f, 70, 95 };
        auto tn = kitSlots()[1].machines[MachineFm].starts[2].v; tn[3] = 0.f; tn[5] = 0.f;
        report("Tight head before", hit<legacy::FmSnareCore11>(th, 0.4), 255);
        report("Tight head after", hit<FmSnareCore>(tn.data(), 0.4), 255);
    }
    const float thudOld[8] = { 62, 12, 14, 0.25f, 0.6f, 0.05f, 0, 190 }, rumbleOld[8] = { 41, 32, 60, 0.15f, 0.55f, 0.45f, 220, 1700 };
    report("Kick Thud before", hit<legacy::FmKickCore11>(thudOld, 0.5), 62);
    report("Kick Thud after", hit<FmKickCore>(kitSlots()[0].machines[MachineFm].starts[2].v.data(), 0.5), 60);
    report("Kick Rumble before", hit<legacy::FmKickCore11>(rumbleOld, 0.9), 41);
    report("Kick Rumble after", hit<FmKickCore>(kitSlots()[0].machines[MachineFm].starts[3].v.data(), 0.9), 41);
    const int mtI = demo::slotIndex("mt");
    const float skinOld[8] = { 132, 8, 0.55f, 0.3f, 0.3f, 0.08f, 0, 368 }, metalOld[8] = { 132, 5, 0.6f, 0.8f, 0.25f, 0.1f, 0, 414 };
    report("Tom Skin before", hit<legacy::FmTomCore11>(skinOld, 0.6), 132);
    report("Tom Skin after", hit<FmTomCore>(kitSlots()[size_t(mtI)].machines[MachineFm].starts[1].v.data(), 0.6), 132);
    report("Tom Metal before", hit<legacy::FmTomCore11>(metalOld, 0.6), 132);
    report("Tom Metal after", hit<FmTomCore>(kitSlots()[size_t(mtI)].machines[MachineFm].starts[3].v.data(), 0.6), 132);

    // velocity: the same kick and snare at 30%, 60% and 100%
    std::vector<float> v;
    for (const char* id : { "bd", "sd", "mt" })
        for (float vel : { 0.3f, 0.6f, 1.f }) {
            const auto p = defaults(id);
            const auto x = std::string(id) == "bd" ? hit<FmKickCore>(p.data(), 0.5, vel)
                         : std::string(id) == "sd" ? hit<FmSnareCore>(p.data(), 0.35, vel) : hit<FmTomCore>(p.data(), 0.45, vel);
            add(v, x, 0.1);
        }
    writeWav(dir + "/fm_rework_velocity.wav", v);
    return 0;
}

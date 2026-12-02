// Analog kit, v0.9 against v0.10:
//   analog_before_after.wav  each changed sound, old then new: low, mid and high
//                            tom; closed and open hat; cymbal; clap; rim
//   analog_velocity.wav      snare, closed hat, rim, clap and tom at velocities
//                            30%, 60% and 100% (harder hits are now brighter)
//   analog_buzz_choke.wav    a kick and tom groove with Snare Buzz off, then
//                            on; then an open hat cut off by the closed hat
//                            with Choke at 2 ms, 25 ms and 120 ms
//   g++ -std=c++17 -O2 -I../dsp render_analog.cpp -o render_analog && ./render_analog ../renders

#include "Kit.h"
#include "DemoPattern.h"
#include "LegacyCores.h"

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
    Voice<C> v(7); v.prepare(SR); v.trigger(vel, p, 0.f);
    VoiceCtl c; c.drive = 0.15f;
    std::vector<float> o(size_t(seconds * SR)); for (auto& y : o) y = v.process(c) * 0.6f;
    return o;
}
// the new defaults (real values) of a track's analog machine
static std::vector<float> defaults(const char* id) {
    const auto& m = kitSlots()[size_t(demo::slotIndex(id))].machines[MachineAnalog];
    std::vector<float> v(8, 0.f);
    for (size_t i = 0; i < m.params.size(); ++i) v[i] = m.params[i].def;
    return v;
}
static void add(std::vector<float>& out, const std::vector<float>& x, double gap) {
    out.insert(out.end(), x.begin(), x.end()); out.insert(out.end(), size_t(gap * SR), 0.f);
}
static void peak(const char* what, const std::vector<float>& x) {
    float p = 1e-9f; for (float v : x) p = std::max(p, std::abs(v));
    std::printf("  %-16s peak %6.1f dB\n", what, 20 * std::log10(p));
}

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";

    {   // before and after
        std::vector<float> o;
        const float lt[8] = { 95, 10, 70, 0, 600, 0.2f, 0.4f, 0.1f }, mt[8] = { 135, 10, 60, 0, 480, 0.2f, 0.45f, 0.1f },
                    ht[8] = { 190, 10, 50, 0, 400, 0.2f, 0.5f, 0.1f };
        for (auto [old, id] : { std::pair { lt, "lt" }, { mt, "mt" }, { ht, "ht" } }) {
            const auto a = hit<legacy::BodyCore09>(old, 0.8), b = hit<TomCore>(defaults(id).data(), 0.8);
            peak((std::string(id) + " old").c_str(), a); peak((std::string(id) + " new").c_str(), b);
            add(o, a, 0.2); add(o, b, 0.6);
        }
        const float ch[4] = { 0, 45, 0.7f, 0.25f }, oh[4] = { 0, 420, 0.7f, 0.25f }, cy[4] = { -3, 1600, 0.45f, 0.35f };
        for (int rep = 0; rep < 2; ++rep) { add(o, hit<legacy::MetalCore09>(ch, 0.15), 0.1); }
        o.insert(o.end(), size_t(0.2 * SR), 0.f);
        for (int rep = 0; rep < 2; ++rep) { add(o, hit<MetalCore>(defaults("ch").data(), 0.15), 0.1); }
        o.insert(o.end(), size_t(0.4 * SR), 0.f);
        add(o, hit<legacy::MetalCore09>(oh, 0.8), 0.2); add(o, hit<MetalCore>(defaults("oh").data(), 0.8), 0.6);
        add(o, hit<legacy::MetalCore09>(cy, 2.5), 0.3); add(o, hit<CymbalCore>(defaults("cy").data(), 2.5), 0.6);
        const float cp[5] = { 1150, 9, 4, 320, 0.55f }, rs[4] = { 480, 35, 0.55f, 0.4f };
        add(o, hit<legacy::ClapCore09>(cp, 0.6), 0.2); add(o, hit<ClapCore>(defaults("cp").data(), 0.6), 0.6);
        for (int rep = 0; rep < 2; ++rep) add(o, hit<legacy::RimCore09>(rs, 0.12), 0.08);
        o.insert(o.end(), size_t(0.2 * SR), 0.f);
        for (int rep = 0; rep < 2; ++rep) add(o, hit<RimCore>(defaults("rs").data(), 0.12), 0.08);
        writeWav(dir + "/analog_before_after.wav", o);
    }

    {   // velocity ladder
        std::vector<float> o;
        auto ladder = [&](auto tag, const char* id, double len) {
            using C = decltype(tag);
            const auto p = defaults(id);
            for (float v : { 0.3f, 0.6f, 1.f }) add(o, hit<C>(p.data(), len, v), 0.08);
            o.insert(o.end(), size_t(0.3 * SR), 0.f);
        };
        ladder(SnareCore {}, "sd", 0.3); ladder(MetalCore {}, "ch", 0.12); ladder(RimCore {}, "rs", 0.1);
        ladder(ClapCore {}, "cp", 0.35); ladder(TomCore {}, "mt", 0.4);
        writeWav(dir + "/analog_velocity.wav", o);
    }

    {   // snare buzz, then choke times
        std::vector<float> o;
        const double step = 60.0 / 120.0 / 4.0;   // sixteenths at 120 BPM
        for (float buzz : { 0.f, 0.8f }) {
            DrumKit k; k.prepare(SR); k.setMasterDb(-3.f);
            k.fxValues()[SnareBuzz] = buzz;
            const int bd = demo::slotIndex("bd"), lt = demo::slotIndex("lt"), mt = demo::slotIndex("mt");
            const int pat[16] = { bd, -1, -1, bd, -1, -1, bd, -1, mt, -1, lt, -1, bd, -1, lt, lt };
            std::vector<float> L(size_t(16 * step * SR)), R(L.size());
            for (int s = 0; s < 16; ++s) {
                if (pat[s] >= 0) k.trigger(pat[s], 0.9f);
                const size_t a = size_t(s * step * SR), n = size_t(step * SR);
                k.render(&L[a], &R[a], int(n));
            }
            for (size_t i = 0; i < L.size(); ++i) o.push_back(0.5f * (L[i] + R[i]));
            o.insert(o.end(), size_t(0.4 * SR), 0.f);
        }
        for (float chokeMs : { 2.f, 25.f, 120.f }) {
            DrumKit k; k.prepare(SR); k.setMasterDb(-3.f);
            const int oh = demo::slotIndex("oh"), ch = demo::slotIndex("ch");
            const auto& spec = kitSlots()[size_t(oh)].machines[MachineAnalog].params[MetalCore::Choke];
            k.slotValues(oh)[MetalCore::Choke] = machineToNorm(spec, chokeMs);
            std::vector<float> L(size_t(0.7 * SR)), R(L.size());
            k.trigger(oh, 0.9f);
            const size_t cut = size_t(0.22 * SR);
            k.render(L.data(), R.data(), int(cut));
            k.trigger(ch, 0.6f);
            k.render(&L[cut], &R[cut], int(L.size() - cut));
            for (size_t i = 0; i < L.size(); ++i) o.push_back(0.5f * (L[i] + R[i]));
            o.insert(o.end(), size_t(0.3 * SR), 0.f);
        }
        writeWav(dir + "/analog_buzz_choke.wav", o);
    }
    return 0;
}

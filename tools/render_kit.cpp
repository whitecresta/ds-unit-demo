// Offline renderer for the full kit: one-shots of every sound and a demo groove.
//
//   g++ -std=c++17 -O2 -I../dsp render_kit.cpp -o render_kit && ./render_kit ../renders

#include "Kit.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace drums;
static constexpr double SR = 48000.0;

static void writeWav24(const std::string& path, const std::vector<float>& L, const std::vector<float>& R) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::perror(path.c_str()); return; }
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const uint32_t n = static_cast<uint32_t>(L.size()), dataBytes = n * 6;
    std::fwrite("RIFF", 1, 4, f); u32(36 + dataBytes);
    std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2);
    u32(uint32_t(SR)); u32(uint32_t(SR) * 6); u16(6); u16(24);
    std::fwrite("data", 1, 4, f); u32(dataBytes);
    auto put = [&](float s) {
        s = std::clamp(s, -1.f, 1.f);
        const int32_t v = static_cast<int32_t>(std::lround(s * 8388607.0));
        const uint8_t b[3] = { uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16) };
        std::fwrite(b, 1, 3, f);
    };
    for (uint32_t i = 0; i < n; ++i) { put(L[i]); put(R[i]); }
    std::fclose(f);
    std::printf("wrote %s (%.2f s)\n", path.c_str(), n / SR);
}

struct Hit { double time; int slot; float vel; };

static void render(const std::vector<Hit>& hits, double seconds, const std::string& path) {
    DrumKit kit;
    kit.prepare(SR);
    kit.setMasterDb(-3.f);
    const size_t N = size_t(seconds * SR);
    std::vector<float> L(N, 0.f), R(N, 0.f);
    size_t i = 0, h = 0;
    while (i < N) {
        // render up to the next hit, sample-accurately
        size_t until = N;
        if (h < hits.size()) until = std::min(N, size_t(hits[h].time * SR));
        if (until > i) { kit.render(&L[i], &R[i], int(until - i)); i = until; }
        while (h < hits.size() && size_t(hits[h].time * SR) <= i) { kit.trigger(hits[h].slot, hits[h].vel); ++h; }
    }
    writeWav24(path, L, R);
}

static int slot(const char* id) {
    const auto& s = kitSlots();
    for (size_t i = 0; i < s.size(); ++i) if (s[i].id == id) return int(i);
    std::fprintf(stderr, "no slot %s\n", id); return -1;
}

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";

    // sanity: every machine's knob list matches its core, and fits the eight machine knobs
    for (const auto& d : kitSlots())
        for (const auto& m : d.machines) {
            int core = 0;
            switch (m.type) {
                case CoreType::Body: core = BodyCore::NumParams; break;
                case CoreType::Tom: core = TomCore::NumParams; break;
                case CoreType::Cymbal: core = CymbalCore::NumParams; break;
                case CoreType::Snare: core = SnareCore::NumParams; break;
                case CoreType::Rim: core = RimCore::NumParams; break;
                case CoreType::Clap: core = ClapCore::NumParams; break;
                case CoreType::Metal: core = MetalCore::NumParams; break;
                case CoreType::Cowbell: core = CowbellCore::NumParams; break;
                case CoreType::FmKick: core = FmKickCore::NumParams; break;
                case CoreType::FmTom: core = FmTomCore::NumParams; break;
                case CoreType::FmSnare: core = FmSnareCore::NumParams; break;
                case CoreType::FmMetal: core = FmMetalCore::NumParams; break;
                case CoreType::FmClap: core = FmClapCore::NumParams; break;
                case CoreType::FmPerc: core = FmPercCore::NumParams; break;
                case CoreType::Sample: core = SampleCore::NumParams; break;
            }
            if (int(m.params.size()) != core || core > NumMachineParams) { std::fprintf(stderr, "param mismatch in %s %s\n", d.id.c_str(), m.name.c_str()); return 1; }
            for (const auto& sp : m.starts)   // starting points stay inside each knob's range
                for (size_t i = 0; i < m.params.size(); ++i)
                    if (sp.v[i] < m.params[i].min || sp.v[i] > m.params[i].max) { std::fprintf(stderr, "start %s out of range on %s %s\n", sp.name.c_str(), d.id.c_str(), m.params[i].name.c_str()); return 1; }
        }

    // One-shots, all in one file with gaps: kick, snare, rim, clap, toms, hats, cymbal, cowbell.
    std::vector<Hit> shots;
    double t = 0.1;
    for (int s = 0; s < int(kitSlots().size()); ++s) {
        shots.push_back({ t, s, 1.f });
        t += (kitSlots()[s].id == "cy") ? 2.2 : (kitSlots()[s].id == "oh" ? 1.0 : 0.75);
    }
    render(shots, t + 0.5, dir + "/kit_oneshots.wav");

    // Demo groove: 4 bars of 16ths at 118 bpm, then a cymbal on the downbeat.
    const double step = 60.0 / 118.0 / 4.0;
    std::vector<Hit> g;
    auto at = [&](int bar, int st, const char* id, float v) { g.push_back({ 0.05 + (bar * 16 + st) * step, slot(id), v }); };
    for (int bar = 0; bar < 4; ++bar) {
        // kick
        for (int st : { 0, 6, 8 }) at(bar, st, "bd", st == 0 ? 1.f : 0.85f);
        if (bar % 2 == 1) at(bar, 11, "bd", 0.7f); else at(bar, 10, "bd", 0.75f);
        // snare, with a clap layered from bar 3
        at(bar, 4, "sd", 0.95f); at(bar, 12, "sd", 1.f);
        if (bar >= 2) { at(bar, 4, "cp", 0.8f); at(bar, 12, "cp", 0.9f); }
        // hats: 8ths with accents, open hat on the "and" of 4 (choked by the next closed hat)
        for (int st = 0; st < 16; st += 2) if (st != 14 || bar == 3) at(bar, st, "ch", (st % 4 == 0) ? 0.9f : 0.6f);
        if (bar == 1 || bar == 3) for (int st : { 3, 7, 11 }) at(bar, st, "ch", 0.4f);
        if (bar != 3) at(bar, 14, "oh", 0.8f);
        // rim and cowbell for colour
        if (bar % 2 == 1) { at(bar, 3, "rs", 0.8f); at(bar, 10, "rs", 0.6f); }
        if (bar == 2) { at(bar, 2, "cb", 0.8f); at(bar, 7, "cb", 0.6f); at(bar, 9, "cb", 0.7f); }
    }
    at(0, 0, "cy", 0.9f);
    // tom fill at the end of bar 4 (replaces the last snare)
    g.erase(std::remove_if(g.begin(), g.end(), [&](const Hit& h) {
        return h.slot == slot("sd") && h.time > 0.05 + (3 * 16 + 11) * step; }), g.end());
    at(3, 12, "ht", 0.9f); at(3, 13, "mt", 0.85f); at(3, 14, "lt", 0.9f); at(3, 15, "lt", 0.8f);
    at(4, 0, "bd", 1.f); at(4, 0, "cy", 1.f);
    std::sort(g.begin(), g.end(), [](const Hit& a, const Hit& b) { return a.time < b.time; });
    render(g, 0.05 + 64 * step + 2.5, dir + "/kit_demo_118bpm.wav");
    return 0;
}

// Renders v0.23's delay types, reverb types and chorus modes, for listening:
// a short techno loop through each delay type and each reverb type, and a bass
// line and hats through each chorus mode.
//
//   g++ -std=c++17 -O2 -I../dsp -I. render_spaces.cpp -o render_spaces && ./render_spaces ../renders

#include "Kit.h"
#include "denormals.h"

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
    std::printf("wrote %s\n", path.c_str());
}

static int slot(const char* id) {
    const auto& s = kitSlots();
    for (size_t i = 0; i < s.size(); ++i) if (s[i].id == id) return int(i);
    return -1;
}
static int common(int sl, int c) { return int(kitSlots()[size_t(sl)].params.size()) - NumCommon + c; }

struct Hit { double time; int slot; float vel; int note = -1; };

static void render(DrumKit& kit, const std::vector<Hit>& hits, double seconds, const std::string& path) {
    const size_t N = size_t(seconds * SR);
    std::vector<float> L(N, 0.f), R(N, 0.f);
    size_t i = 0, h = 0;
    while (i < N) {
        size_t until = N;
        if (h < hits.size()) until = std::min(N, size_t(hits[h].time * SR));
        if (until > i) { kit.render(&L[i], &R[i], int(until - i)); i = until; }
        while (h < hits.size() && size_t(hits[h].time * SR) <= i) {
            const auto& x = hits[h];
            if (x.note >= 0) {   // a Bass note: its Note knob, then the hit
                const auto* sp = machineSpec(kitSlots()[size_t(x.slot)], kit.machine(x.slot), 0);
                kit.slotValues(x.slot)[0] = machineToNorm(*sp, float(x.note));
            }
            kit.trigger(x.slot, x.vel);
            ++h;
        }
    }
    writeWav24(path, L, R);
}

int main(int argc, char** argv) {
    flushDenormals();
    const std::string dir = argc > 1 ? argv[1] : ".";
    const double step = 60.0 / 126.0 / 4.0;

    // the drum loop: kick on the floor, clap on 2 and 4, offbeat hats, a rim, then silence for the tail
    std::vector<Hit> loop;
    for (int bar = 0; bar < 2; ++bar)
        for (int st = 0; st < 16; ++st) {
            const double t = 0.05 + (bar * 16 + st) * step;
            if (st % 4 == 0) loop.push_back({ t, slot("bd"), 1.f });
            if (st == 4 || st == 12) loop.push_back({ t, slot("cp"), 0.9f });
            if (st % 4 == 2) loop.push_back({ t, slot("oh"), 0.6f });
            if (st == 7 || st == 13) loop.push_back({ t, slot("rs"), 0.7f });
        }
    loop.push_back({ 0.05 + 32 * step, slot("cp"), 1.f });   // one last clap, to hear the tail on its own
    const double loopLen = 0.05 + 32 * step + 3.0;

    struct Rev { const char* name; int type; float age, motion, size, decay; };
    const Rev revs[] = {
        { "reverb_1_hall",          0, 0.f,   0.3f, 0.6f, 2.8f },
        { "reverb_2_hall_80s",      0, 0.35f, 0.3f, 0.6f, 2.8f },
        { "reverb_3_plate",         1, 0.f,   0.3f, 0.6f, 2.2f },
        { "reverb_4_plate_70s",     1, 0.9f,  0.3f, 0.6f, 2.2f },
    };
    for (const auto& r : revs) {
        DrumKit kit; kit.prepare(SR); kit.setMasterDb(-3.f);
        float* fx = kit.fxValues();
        fx[RevType] = float(r.type); fx[RevCharacter] = r.age; fx[RevMotion] = r.motion; fx[RevSize] = r.size;
        fx[RevDecay] = r.decay; fx[RevLevel] = 0.8f;
        kit.slotValues(slot("cp"))[common(slot("cp"), SendReverb)] = 0.6f;
        kit.slotValues(slot("rs"))[common(slot("rs"), SendReverb)] = 0.5f;
        kit.slotValues(slot("oh"))[common(slot("oh"), SendReverb)] = 0.25f;
        render(kit, loop, loopLen, dir + "/" + r.name + ".wav");
    }

    struct Dly { const char* name; int type; float character, motion, time; };
    const Dly dlys[] = {
        { "delay_1_digital",        0, 0.f,  0.3f, 6.f },    // dotted 1/8
        { "delay_2_digital_80s",    0, 0.4f, 0.3f, 6.f },
        { "delay_3_tape",           1, 0.3f, 0.5f, 6.f },
        { "delay_4_tape_worn",      1, 0.9f, 1.f,  6.f },
        { "delay_5_bucket",         2, 0.3f, 0.3f, 6.f },
        { "delay_6_bucket_short",   2, 0.5f, 0.6f, 2.f },    // 1/16: brighter
    };
    for (const auto& d : dlys) {
        DrumKit kit; kit.prepare(SR); kit.setMasterDb(-3.f);
        kit.setTransport(false, 0.0, 126.0 / 60.0 / SR);
        float* fx = kit.fxValues();
        fx[DlyType] = float(d.type); fx[DlyCharacter] = d.character; fx[DlyMotion] = d.motion; fx[DlyTime] = d.time;
        fx[DlyFeedback] = 0.55f; fx[DlyLevel] = 0.8f;
        kit.slotValues(slot("cp"))[common(slot("cp"), SendDelay)] = 0.5f;
        kit.slotValues(slot("rs"))[common(slot("rs"), SendDelay)] = 0.7f;
        render(kit, loop, loopLen, dir + "/" + d.name + ".wav");
    }

    // the chorus: a bass line on a utility track (fully blended) and the hats
    const int u = slot("u1");
    std::vector<Hit> line;
    const int notes[] = { 36, 36, 48, 36, 39, 36, 46, 43 };
    for (int bar = 0; bar < 2; ++bar)
        for (int st = 0; st < 16; ++st) {
            const double t = 0.05 + (bar * 16 + st) * step;
            if (st % 2 == 0) line.push_back({ t, u, 0.8f, notes[(st / 2) % 8] });
            if (st % 4 == 2) line.push_back({ t, slot("ch"), 0.6f });
            if (st % 4 == 0) line.push_back({ t, slot("bd"), 0.9f });
        }
    const char* modes[] = { "chorus_0_clean", "chorus_1_I", "chorus_2_II", "chorus_3_I+II" };
    for (int m = 0; m < 4; ++m) {
        DrumKit kit; kit.prepare(SR); kit.setMasterDb(-3.f);
        kit.useMachine(u, bassMachineIndex(kitSlots()[size_t(u)]));
        float* fx = kit.fxValues();
        fx[ChoMode] = float(m); fx[ChoHiss] = 0.1f;
        kit.slotValues(u)[common(u, SendChorus)] = 1.f;
        kit.slotValues(slot("ch"))[common(slot("ch"), SendChorus)] = 0.6f;
        render(kit, line, 0.05 + 32 * step + 1.0, dir + "/" + modes[m] + ".wav");
    }
    return 0;
}

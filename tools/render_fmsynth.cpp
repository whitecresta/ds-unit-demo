// Renders the FM Synth's (v0.24) starting points for listening: each one as a
// short phrase at 124 BPM through the kit (with its default sends), chords on
// the trig where that is how the sound is used, plus the E.Piano Clean against
// Vintage and a feedback sweep from square to saw.
//
//   g++ -std=c++17 -O2 -I../dsp -I. render_fmsynth.cpp -o render_fmsynth && ./render_fmsynth ../renders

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

struct Ev { double beat; int note; float vel; };

static void render(const std::string& path, int start, int chord, const std::vector<Ev>& evs, double beats,
                   int vintage = 0, float fbOverride = -2.f, float reverb = 0.15f, float delay = 0.f) {
    flushDenormals();
    DrumKit kit; kit.prepare(SR); kit.setTempo(124);
    int u = -1; for (int s = 0; s < kit.numSlots(); ++s) if (kit.slotDef(s).id == "u1") u = s;
    const auto& d = kit.slotDef(u);
    const int m = fmSynthMachineIndex(d);
    kit.useMachine(u, m);
    const auto& st = d.machines[size_t(m)].starts[size_t(start)];
    auto* v = kit.slotValues(u);
    for (int i = 0; i < NumMachineParams; ++i) v[i] = machineToNorm(*machineSpec(d, m, i), st.v[size_t(i)]);
    if (fbOverride > -1.5f) v[FmSynthCore::Feedback] = machineToNorm(*machineSpec(d, m, FmSynthCore::Feedback), fbOverride);
    const size_t c0 = d.params.size() - NumCommon;
    v[c0 + SendReverb] = reverb; v[c0 + SendDelay] = delay; v[c0 + SendChorus] = 0.f; v[c0 + SendGate] = 0.f;
    kit.bassValues(u)[FmAlgoParam] = float(st.algo);
    kit.bassValues(u)[FmCharParam] = float(vintage);
    kit.arpValues(u)[ArpChord] = float(chord);
    const double spb = SR * 60.0 / 124.0;
    const size_t total = size_t(beats * spb);
    std::vector<float> L(total), R(total);
    std::array<float, kMaxSoundParams> locks;
    size_t pos = 0; size_t e = 0;
    while (pos < total) {
        size_t next = total;
        if (e < evs.size()) next = std::min(total, size_t(evs[e].beat * spb));
        if (next > pos) { kit.render(L.data() + pos, R.data() + pos, int(next - pos)); pos = next; }
        while (e < evs.size() && size_t(evs[e].beat * spb) <= pos) {
            locks.fill(kUnlocked);
            locks[0] = machineToNorm(*machineSpec(d, m, 0), float(evs[e].note));
            kit.trigger(u, evs[e].vel, locks.data());
            ++e;
        }
    }
    writeWav24(path, L, R);
}

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    // E.Piano: minor 7 chords, varied velocity (harder = brighter)
    std::vector<Ev> ep { { 0, 57, 0.7f }, { 1.5, 57, 0.5f }, { 2.5, 60, 0.9f }, { 4, 53, 0.75f }, { 5.5, 53, 0.45f }, { 6.5, 55, 1.f } };
    render(dir + "/fm_01_epiano.wav", 0, 5, ep, 9);
    render(dir + "/fm_02_epiano_vintage.wav", 0, 5, ep, 9, 1);
    // Bells: a slow line
    render(dir + "/fm_03_bells.wav", 1, 0, { { 0, 72, 0.8f }, { 1, 79, 0.7f }, { 2, 75, 0.8f }, { 3, 84, 0.6f }, { 4, 77, 0.9f } }, 9, 0, -2.f, 0.25f);
    // Bass: a 16th line
    std::vector<Ev> bass;
    const int line[16] = { 36, 0, 36, 48, 0, 36, 39, 0, 36, 0, 43, 36, 0, 46, 36, 0 };
    for (int bar = 0; bar < 2; ++bar) for (int i = 0; i < 16; ++i) if (line[i]) bass.push_back({ bar * 4 + i * 0.25, line[i], (i % 4 == 0) ? 1.f : 0.75f });
    render(dir + "/fm_04_bass.wav", 2, 0, bass, 8.5, 0, -2.f, 0.f);
    // Brass: minor stabs
    render(dir + "/fm_05_brass_stabs.wav", 3, 3, { { 0, 60, 0.9f }, { 0.75, 60, 0.8f }, { 1.5, 63, 0.9f }, { 2.5, 58, 0.85f }, { 4, 60, 1.f } }, 6.5);
    // Dub: minor 7 chord stabs on the offbeat, into the delay
    std::vector<Ev> dub;
    for (int b = 0; b < 8; ++b) dub.push_back({ b + 0.5, b < 4 ? 60 : 58, 0.8f });
    render(dir + "/fm_06_dub_chords.wav", 4, 5, dub, 10, 0, -2.f, 0.3f, 0.45f);
    // Mallet: a run
    std::vector<Ev> mal;
    const int run[8] = { 72, 75, 79, 82, 84, 82, 79, 75 };
    for (int i = 0; i < 16; ++i) mal.push_back({ i * 0.5, run[i % 8], 0.6f + 0.4f * float(i % 3 == 0) });
    render(dir + "/fm_07_mallet.wav", 5, 0, mal, 9);
    // Feedback: the bass with feedback from square to saw (one note per step)
    std::vector<Ev> one { { 0, 36, 0.9f } };
    for (int i = 0; i < 5; ++i) {
        const float fb = -1.f + 0.5f * float(i);
        char name[64]; std::snprintf(name, sizeof name, "/fm_08_feedback_%+.1f.wav", double(fb));
        render(dir + name, 2, 0, one, 2, 0, fb, 0.f);
    }
    return 0;
}

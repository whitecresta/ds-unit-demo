// FM machine renders:
//   fm_starts.wav        every track's four starting points, in kit order
//   before_after.wav     each track's v0.8 FM sound, then its new one; then the
//                        v0.8 analog snare and the new one
//   fm_demo_all_fm.wav   the demo pattern with every track on FM
//   fm_demo_mixed.wav    analog kick, the rest on FM
// and prints peak, length and brightness for each sound.
//   g++ -std=c++17 -O2 -I../dsp render_fm.cpp -o render_fm && ./render_fm ../renders

#include "DemoPattern.h"
#include "Kit.h"
#include "Sequencer.h"
#include "../tools/LegacyCores.h"

#include <complex>

#include <cstdio>
#include <string>
#include <map>
#include <vector>
#include "denormals.h"

using namespace drums;
static constexpr double SR = 48000.0;

static void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R) {
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const uint32_t n = uint32_t(L.size()), bytes = n * 6;
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2);
    u32(uint32_t(SR)); u32(uint32_t(SR) * 6); u16(6); u16(24); std::fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; ++i) for (float sm : { L[i], R[i] }) {
        const int32_t v = int32_t(std::lround(std::clamp(sm, -1.f, 1.f) * 8388607.0));
        const uint8_t b[3] = { uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16) }; std::fwrite(b, 1, 3, f); }
    std::fclose(f); std::printf("wrote %s\n", path.c_str());
}

// Switch a slot to a machine and load that machine's default knob values.
static void useMachine(DrumKit& k, int slot, int machine) {
    k.setMachine(slot, machine);
    const auto& d = kitSlots()[size_t(slot)];
    for (int i = 0; i < NumMachineParams; ++i)
        if (const auto* sp = machineSpec(d, machine, i)) k.slotValues(slot)[i] = machineToNorm(*sp, sp->def);
}

static void playDemo(DrumKit& k, int bars, const std::string& path) {
    seq::Engine e; demo::load(e.state().patterns[0]);
    std::vector<seq::Event> ev; ev.reserve(2048);
    const double pps = 120.0 / 60.0 / SR;
    const size_t N = size_t(bars * 4 / pps + 2.5 * SR);
    std::vector<float> L(N), R(N);
    e.start(0.0);
    for (size_t pos = 0; pos < N; pos += 512) {
        const int n = int(std::min<size_t>(512, N - pos));
        const double ppq = double(pos) * pps;
        ev.clear();
        if (ppq < bars * 4.0) { e.fill.store(int(ppq / 4.0) % 4 == 3); e.process(ppq, pps, n, ev); }
        int done = 0;
        for (auto& x : ev) {
            if (x.offset > done) { k.setTransport(true, ppq + done * pps, pps); k.render(&L[pos + size_t(done)], &R[pos + size_t(done)], x.offset - done); done = x.offset; }
            k.trigger(x.track, x.vel, x.step ? x.step->locks : nullptr, x.accent ? 0.5f : 0.f);
        }
        if (n > done) { k.setTransport(true, ppq + done * pps, pps); k.render(&L[pos + size_t(done)], &R[pos + size_t(done)], n - done); }
    }
    float pk = 0; bool ok = true;
    for (size_t i = 0; i < N; ++i) { pk = std::max({ pk, std::abs(L[i]), std::abs(R[i]) }); ok &= std::isfinite(L[i]) && std::isfinite(R[i]); }
    std::printf("  %s: peak %.1f dB%s\n", path.c_str(), 20 * std::log10(pk), ok ? "" : "  NOT FINITE");
    writeWav(path, L, R);
}

// brightness: spectral centroid of the first 85 ms (Hann window, FFT)
static double centroid(const std::vector<float>& x, size_t from) {
    const size_t N = 4096;
    std::vector<std::complex<double>> a(N);
    for (size_t i = 0; i < N; ++i) a[i] = (from + i < x.size() ? x[from + i] : 0.f) * (0.5 - 0.5 * std::cos(2 * 3.14159265358979 * i / (N - 1)));
    for (size_t i = 1, j = 0; i < N; ++i) { size_t bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= N; len <<= 1) {
        const auto w = std::polar(1.0, -2 * 3.14159265358979 / double(len));
        for (size_t i = 0; i < N; i += len) { std::complex<double> u(1); for (size_t k = 0; k < len / 2; ++k) { auto t = a[i + k + len / 2] * u; a[i + k + len / 2] = a[i + k] - t; a[i + k] += t; u *= w; } }
    }
    double num = 0, den = 0;
    for (size_t k = 1; k < N / 2; ++k) { const double m = std::abs(a[k]); num += m * k * SR / N; den += m; }
    return den > 0 ? num / den : 0;
}
struct Stats { float peak; double len, bright; };
static Stats measure(const std::vector<float>& x) {
    float pk = 1e-9f; for (float v : x) pk = std::max(pk, std::abs(v));
    size_t last = 0; for (size_t i = 0; i < x.size(); ++i) if (std::abs(x[i]) > pk * 0.01f) last = i;   // -40 dB point
    return { pk, double(last) / SR, centroid(x, 0) };
}

template <class C> static std::vector<float> oneVoice(const float* p, double seconds) {
    Voice<C> v(11); v.prepare(SR); v.trigger(1.f, p, 0.f);
    VoiceCtl c; c.drive = 0.2f;
    std::vector<float> o(size_t(seconds * SR)); for (auto& y : o) y = v.process(c) * 0.7f;
    return o;
}
static std::vector<float> newVoice(int slot, int machine, const std::array<float, NumMachineParams>& real, double seconds) {
    std::array<float, 64> vals {};
    const auto& d = kitSlots()[size_t(slot)];
    for (int i = 0; i < NumMachineParams; ++i) if (const auto* sp = machineSpec(d, machine, i)) vals[size_t(i)] = machineToNorm(*sp, real[size_t(i)]);
    const size_t c0 = d.params.size() - NumCommon; vals[c0 + Drive] = 0.2f;
    auto o = DrumKit::renderPreview(slot, machine, vals.data(), SR, seconds);
    for (auto& y : o) y *= 0.7f;
    return o;
}

int main(int argc, char** argv) {
    flushDenormals();
    const std::string dir = argc > 1 ? argv[1] : ".";
    const auto& slots = kitSlots();
    auto lenFor = [&](int s) { const auto& id = slots[size_t(s)].id; return id == "cy" ? 3.0 : (id == "oh" ? 1.2 : (id == "bd" ? 1.6 : 0.8)); };
    auto append = [](std::vector<float>& out, const std::vector<float>& x, double gap) {
        out.insert(out.end(), x.begin(), x.end()); out.insert(out.end(), size_t(gap * SR), 0.f); };

    // reference: the analog sounds' defaults
    for (int s = 0; s < int(slots.size()); ++s) {
        std::array<float, NumMachineParams> def {};
        const auto& m = slots[size_t(s)].machines[MachineAnalog];
        for (size_t i = 0; i < m.params.size(); ++i) def[i] = m.params[i].def;
        const auto k = measure(newVoice(s, MachineAnalog, def, lenFor(s)));
        std::printf("  analog %-11s peak %6.1f dB  length %5.2f s  brightness %5.0f Hz\n", slots[size_t(s)].name.c_str(), 20 * std::log10(k.peak), k.len, k.bright);
    }
    // every starting point on every track
    std::vector<float> all;
    for (int s = 0; s < int(slots.size()); ++s) {
        const auto& m = slots[size_t(s)].machines[MachineFm];
        for (const auto& st : m.starts) {
            auto x = newVoice(s, MachineFm, st.v, lenFor(s));
            const auto k = measure(x);
            std::printf("  %-11s %-8s peak %6.1f dB  length %5.2f s  brightness %5.0f Hz\n", slots[size_t(s)].name.c_str(), st.name.c_str(),
                        20 * std::log10(k.peak), k.len, k.bright);
            append(all, x, 0.15);
        }
        all.insert(all.end(), size_t(0.4 * SR), 0.f);
    }
    writeWav(dir + "/fm_starts.wav", all, all);

    // before and after: v0.8 FM defaults, then the new defaults
    const std::map<std::string, std::array<float, 8>> old = {
        { "bd", { 52, 30, 1.0f, 0.35f, 40, 0.1f, 380, 0.1f } }, { "sd", { 190, 8, 2.3f, 0.6f, 60, 0.45f, 200, 0.55f } },
        { "rs", { 520, 4, 3.5f, 0.5f, 25, 0.2f, 45, 0.2f } },   { "cp", { 1200, 0, 5.3f, 0.8f, 30, 0.7f, 140, 0.7f } },
        { "lt", { 95, 10, 2.f, 0.25f, 120, 0.05f, 500, 0.05f } }, { "mt", { 135, 10, 2.f, 0.25f, 120, 0.05f, 450, 0.05f } },
        { "ht", { 190, 10, 2.f, 0.25f, 120, 0.05f, 400, 0.05f } }, { "ch", { 420, 0, 3.47f, 0.9f, 40, 0.6f, 50, 0.35f } },
        { "oh", { 420, 0, 3.47f, 0.9f, 300, 0.6f, 450, 0.35f } }, { "cy", { 330, 0, 2.76f, 0.85f, 900, 0.55f, 1600, 0.3f } },
        { "cb", { 560, 0, 1.48f, 0.5f, 200, 0.1f, 260, 0.f } } };
    std::vector<float> ba;
    for (int s = 0; s < int(slots.size()); ++s) {
        append(ba, oneVoice<legacy::FmCore08>(old.at(slots[size_t(s)].id).data(), lenFor(s) * 0.8), 0.25);
        std::array<float, NumMachineParams> def {};
        const auto& m = slots[size_t(s)].machines[MachineFm];
        for (size_t i = 0; i < m.params.size(); ++i) def[i] = m.params[i].def;
        append(ba, newVoice(s, MachineFm, def, lenFor(s) * 0.8), 0.7);
    }
    {   // analog snare: v0.8, then the new one
        const float o[6] = { 185, 5, 160, 0.7f, 0.55f, 230 };
        append(ba, oneVoice<legacy::SnareCore08>(o, 0.6), 0.25);
        std::array<float, NumMachineParams> def {};
        const auto& m = slots[1].machines[MachineAnalog];
        for (size_t i = 0; i < m.params.size(); ++i) def[i] = m.params[i].def;
        append(ba, newVoice(1, MachineAnalog, def, 0.6), 0.5);
    }
    writeWav(dir + "/before_after.wav", ba, ba);

    { DrumKit k; k.prepare(SR); k.setMasterDb(-3.f); k.setTempo(120.0);
      for (int s = 0; s < int(slots.size()); ++s) useMachine(k, s, MachineFm);
      playDemo(k, 8, dir + "/fm_demo_all_fm.wav"); }
    { DrumKit k; k.prepare(SR); k.setMasterDb(-3.f); k.setTempo(120.0);
      for (const char* id : { "sd", "rs", "ch", "oh", "cy", "cb", "mt" }) useMachine(k, demo::slotIndex(id), MachineFm);
      playDemo(k, 8, dir + "/fm_demo_mixed.wav"); }
    return 0;
}

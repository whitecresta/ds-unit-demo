// Reference sounds: guards every synthesised machine against accidental change.
//
// Each drum track's Analog, FM and other synthesised machines are hit at two
// velocities from a fixed starting state, and measured: peak and early level,
// length, brightness and pitch. The numbers are compared with
// tests/reference_sounds.txt. A deliberate change to a sound is recorded by
// running with --update and saying in the change notes what changed and why.
//
//   test_reference <out dir> [reference file] [--update] [--dump dir]  (--dump writes each render as raw floats)

#include "Kit.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace drums;
static constexpr double SR = 48000.0;

struct Measure { double peak, early, len, cent, pitch; };

static std::vector<float> render(int slot, int machine, float vel) {
    DrumKit kit; kit.setUnitSeed(0x5EED1234u); kit.prepare(SR); kit.setTempo(120.0);
    auto* v = kit.slotValues(slot); const size_t np = kit.slotDef(slot).params.size();
    for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) v[np - NumCommon + size_t(c)] = 0.f;
    kit.useMachine(slot, machine);
    std::vector<float> L(size_t(2.5 * SR)), R(L.size());
    kit.fxValues()[LimOn] = 0.f;   // the references were made before the limiter (v0.24): its Off path, as older projects have
    kit.render(L.data(), R.data(), 480);
    kit.trigger(slot, vel);
    // the limiter's lookahead delays the mix (on or off): leave it out, as a DAW's latency compensation does
    std::vector<float> pre(size_t(kit.limiterLatency())), preR(pre.size());
    kit.render(pre.data(), preR.data(), int(pre.size()));
    kit.render(L.data(), R.data(), int(L.size()));
    for (size_t i = 0; i < L.size(); ++i) L[i] = 0.5f * (L[i] + R[i]);
    return L;
}

static Measure measure(const std::vector<float>& x) {
    Measure m {};
    float pk = 0.f; for (float v : x) pk = std::max(pk, std::abs(v));
    m.peak = 20.0 * std::log10(pk + 1e-9);
    double e = 0; const size_t n100 = size_t(0.1 * SR); for (size_t i = 0; i < n100; ++i) e += double(x[i]) * x[i];
    m.early = 10.0 * std::log10(e / double(n100) + 1e-18);
    for (size_t i = 0; i < x.size(); ++i) if (std::abs(x[i]) > pk * 0.01f) m.len = double(i) / SR * 1000.0;
    // brightness: zero-crossing rate (as a frequency) over the first 50 ms
    int zc = 0;
    for (size_t i = 1; i < size_t(0.05 * SR); ++i) if ((x[i - 1] < 0) != (x[i] < 0)) ++zc;
    m.cent = zc / 0.05 * 0.5;
    // pitch: zero-crossing rate 80-120 ms in
    // (only where the sound is still above -40 dB: crossings in near-silence mean nothing)
    float wpk = 0.f; for (size_t i = size_t(0.08 * SR); i < size_t(0.12 * SR); ++i) wpk = std::max(wpk, std::abs(x[i]));
    int c = 0; for (size_t i = size_t(0.08 * SR) + 1; i < size_t(0.12 * SR); ++i) if (x[i - 1] < 0 && x[i] >= 0) ++c;
    m.pitch = wpk > pk * 0.01f ? c / 0.04 : 0.0;
    return m;
}

int main(int argc, char** argv) {
    const std::string ref = argc > 2 && std::string(argv[2]).rfind("--", 0) != 0 ? argv[2] : "tests/reference_sounds.txt";
    bool update = false; std::string dump;
    for (int i = 1; i < argc; ++i) { if (std::string(argv[i]) == "--update") update = true; if (std::string(argv[i]) == "--dump" && i + 1 < argc) dump = argv[i + 1]; }

    std::map<std::string, Measure> got;
    std::vector<std::string> order;
    DrumKit probe; probe.prepare(SR);
    for (int s = 0; s < probe.numSlots(); ++s) {
        const auto& d = probe.slotDef(s);
        if (d.utility) continue;
        for (size_t m = 0; m < d.machines.size(); ++m) {
            if (d.machines[m].type == CoreType::Sample || !d.machines[m].origin.empty() || isKeysType(d.machines[m].type)) continue;   // borrowed voices and keyboard machines have tests of their own
            for (float vel : { 1.f, 0.5f }) {
                const std::string key = d.id + "/" + d.machines[m].name + "/" + (vel > 0.9f ? "v100" : "v50");
                const auto x = render(s, int(m), vel);
                got[key] = measure(x);
                if (!dump.empty()) { std::string fn = key; for (auto& ch : fn) if (ch == '/' || ch == ' ') ch = '_';
                    std::ofstream o(dump + "/" + fn + ".raw", std::ios::binary); o.write(reinterpret_cast<const char*>(x.data()), std::streamsize(x.size() * sizeof(float))); }
                order.push_back(key);
            }
        }
    }

    if (update) {
        std::ofstream f(ref);
        f << "# track/machine/velocity  peak dB  first-100ms dB  length ms (-40 dB)  brightness Hz  pitch Hz (80-120 ms)\n";
        for (const auto& k : order) { const auto& m = got[k]; char b[256];
            std::snprintf(b, sizeof b, "%s %.2f %.2f %.1f %.0f %.0f\n", k.c_str(), m.peak, m.early, m.len, m.cent, m.pitch); f << b; }
        std::printf("wrote %zu reference sounds to %s\n", order.size(), ref.c_str());
        return 0;
    }

    std::ifstream f(ref);
    if (!f) { std::printf("FAIL: no reference file %s (run with --update)\n", ref.c_str()); return 1; }
    std::map<std::string, Measure> want; std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream is(line); std::string k; Measure m {};
        is >> k >> m.peak >> m.early >> m.len >> m.cent >> m.pitch; want[k] = m;
    }
    int failures = 0;
    for (const auto& k : order) {
        const auto& g = got[k];
        auto it = want.find(k);
        if (it == want.end()) { std::printf("FAIL: %s is new (run with --update and note it)\n", k.c_str()); ++failures; continue; }
        const auto& w = it->second;
        std::string why;
        if (std::abs(g.peak - w.peak) > 0.5) why += " peak " + std::to_string(w.peak).substr(0, 6) + " -> " + std::to_string(g.peak).substr(0, 6) + " dB";
        if (std::abs(g.early - w.early) > 0.5) why += " level " + std::to_string(w.early).substr(0, 6) + " -> " + std::to_string(g.early).substr(0, 6) + " dB";
        if (std::abs(g.len - w.len) > std::max(3.0, w.len * 0.04)) why += " length " + std::to_string(int(w.len)) + " -> " + std::to_string(int(g.len)) + " ms";
        if (std::abs(g.cent - w.cent) > std::max(40.0, w.cent * 0.05)) why += " brightness " + std::to_string(int(w.cent)) + " -> " + std::to_string(int(g.cent)) + " Hz";
        if (std::abs(g.pitch - w.pitch) > std::max(30.0, w.pitch * 0.04)) why += " pitch " + std::to_string(int(w.pitch)) + " -> " + std::to_string(int(g.pitch)) + " Hz";
        if (!why.empty()) { std::printf("FAIL: %s changed:%s\n", k.c_str(), why.c_str()); ++failures; }
    }
    std::printf(failures ? "\n%d FAILED (if intended: run with --update and say what changed)\n" : "\nall passed (%d sounds as recorded)\n",
                failures ? failures : int(order.size()));
    return failures ? 1 : 0;
}

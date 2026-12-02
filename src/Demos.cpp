// Demo projects (v0.31): three projects built in code, in the Menu, to show
// what DS-Unit does in its first five minutes. Each starts from a new project.

#include "Demos.h"
#include "DemoPattern.h"
#include "Scales.h"

namespace demos {

juce::StringArray names() { return { "Sixteen tracks", "Strings and swell", "Arp in key" }; }

namespace {

struct Builder {
    DrumSynthProcessor& p;

    const drums::SlotDef& def(int t) const { return drums::kitSlots()[size_t(t)]; }
    void real(const juce::String& id, float v) {
        if (auto* prm = p.apvts.getParameter(id)) prm->setValueNotifyingHost(prm->convertTo0to1(v));
    }
    int machineOf(int t) const { return int(std::lround(p.apvts.getRawParameterValue(DrumSynthProcessor::machineId(def(t)))->load())); }
    void machine(int t, int m) { real(DrumSynthProcessor::machineId(def(t)), float(m)); p.syncMachines(); }
    // a machine knob, in its own units
    void knob(int t, int k, float v) {
        if (const auto* sp = drums::machineSpec(def(t), machineOf(t), k))
            real(juce::String(def(t).id) + "_m" + juce::String(k + 1), drums::machineToNorm(*sp, v));
    }
    void setting(int t, const char* id, float v) { real(juce::String(def(t).id) + "_" + id, v); }
    // a machine's starting point: its knobs, and its track settings (Poly) or algorithm (FM Synth)
    void start(int t, int s) {
        const auto& m = def(t).machines[size_t(machineOf(t))];
        const auto& st = m.starts[size_t(s)];
        for (int k = 0; k < drums::NumMachineParams; ++k) knob(t, k, st.v[size_t(k)]);
        if (st.algo >= 0) setting(t, "fm_algo", float(st.algo));
        for (const auto& [id, v] : st.settings) setting(t, id.c_str(), v);
    }
    // the Note lock for a note, on the track's machine
    float noteLock(int t, int note) const {
        const auto* sp = drums::machineSpec(def(t), machineOf(t), 0);
        return sp ? drums::machineToNorm(*sp, juce::jlimit(sp->min, sp->max, float(note))) : 0.5f;
    }
    // a trig with notes on it: the lowest is the step's own, the rest its chord
    static void notes(seq::Step& s, float lock, int root, std::vector<int> chord, int vel = 100) {
        s.resetTrig(); s.on = 1; s.vel = uint8_t(vel);
        s.locks[0] = lock;
        for (size_t i = 1; i < chord.size() && i <= size_t(seq::MaxChordNotes); ++i) s.chord[i - 1] = int8_t(chord[i] - root);
    }
    void key(int root, int scale) {
        p.apvts.state.setProperty("keyRoot", root, nullptr);
        p.apvts.state.setProperty("keyScale", scale, nullptr);
        p.setMusicalKey(root, scale);
    }
};

int track(const char* id) { return demo::slotIndex(id); }

// Track 12 to 16 are the five free tracks (11 to 15 counting from 0).
constexpr int T12 = 11, T13 = 12, T14 = 13, T15 = 14, T16 = 15;

// A minor, at 100 BPM: the drum groove, a Bass line, Poly strings, FM plucks
// and glassy Poly up top. Every track plays.
void sixteen(Builder& b)
{
    auto& p = b.p;
    b.real(DrumSynthProcessor::tempoId, 100.f);
    b.key(9, 1);   // A natural minor
    b.machine(T12, drums::bassMachineIndex(b.def(T12)));
    b.knob(T12, 3, 0.35f);   // the Bass: a little darker
    b.machine(T13, drums::polyMachineIndex(b.def(T13))); b.start(T13, 0);   // Strings
    b.knob(T13, drums::PolyCore::Hold, 16.f);
    b.real(juce::String(b.def(T13).id) + "_reverb", 0.3f);
    b.machine(T14, drums::fmSynthMachineIndex(b.def(T14))); b.start(T14, 5);   // Mallet
    b.real(juce::String(b.def(T14).id) + "_delay", 0.3f);
    b.machine(T15, drums::polyMachineIndex(b.def(T15))); b.start(T15, 7);   // Glass
    b.real(juce::String(b.def(T15).id) + "_reverb", 0.45f);
    b.machine(T16, drums::polyMachineIndex(b.def(T16))); b.start(T16, 5);   // Choir
    b.knob(T16, drums::PolyCore::Hold, 32.f / 2.f);
    b.real(juce::String(b.def(T16).id) + "_level", -9.f);
    b.real(juce::String(b.def(T16).id) + "_reverb", 0.4f);
    const std::vector<std::vector<int>> chords = { { 57, 60, 64 }, { 53, 57, 60 }, { 52, 55, 60 }, { 55, 59, 62 } };   // Am F C/E G
    const int bassRoots[] = { 45, 41, 48, 43 };
    const float l12[] = { b.noteLock(T12, 45), b.noteLock(T12, 41), b.noteLock(T12, 48), b.noteLock(T12, 43), b.noteLock(T12, 57), b.noteLock(T12, 53), b.noteLock(T12, 60), b.noteLock(T12, 55) };
    std::vector<float> l13; for (auto& c : chords) l13.push_back(b.noteLock(T13, c[0]));
    std::vector<float> l14(128); for (int n = 0; n < 128; ++n) l14[size_t(n)] = b.noteLock(T14, n);
    std::vector<float> l15(128); for (int n = 0; n < 128; ++n) l15[size_t(n)] = b.noteLock(T15, n);
    const float l16 = b.noteLock(T16, 64);
    p.editSequencer([&](seq::State& st) {
        auto& P = st.patterns[0];
        P.length = 64;
        for (int bar = 0; bar < 4; ++bar) {
            // the Bass: the root on the beat, the octave pushed on the "and" of two
            auto& B = P.tracks[T12]; B.length = 64;
            Builder::notes(B.steps[bar * 16 + 0], l12[bar], bassRoots[bar], { bassRoots[bar] }, 110);
            Builder::notes(B.steps[bar * 16 + 6], l12[4 + bar], bassRoots[bar] + 12, { bassRoots[bar] + 12 }, 80);
            Builder::notes(B.steps[bar * 16 + 8], l12[bar], bassRoots[bar], { bassRoots[bar] }, 100);
            Builder::notes(B.steps[bar * 16 + 14], l12[bar], bassRoots[bar], { bassRoots[bar] }, 70);
            // the strings: one chord a bar
            auto& S = P.tracks[T13]; S.length = 64;
            Builder::notes(S.steps[bar * 16], l13[size_t(bar)], chords[size_t(bar)][0], chords[size_t(bar)], 90);
            // the plucks: the chord broken up in eighths, an octave higher
            auto& F = P.tracks[T14]; F.length = 64;
            for (int k = 0; k < 8; ++k) {
                const int n = chords[size_t(bar)][size_t(k % 3)] + 12 + (k >= 6 ? 12 : 0);
                Builder::notes(F.steps[bar * 16 + k * 2], l14[size_t(n)], n, { n }, k % 2 ? 70 : 95);
            }
            // glass: a high note at the end of each bar
            auto& G = P.tracks[T15]; G.length = 64;
            const int g = chords[size_t(bar)][2] + 12;
            Builder::notes(G.steps[bar * 16 + 13], l15[size_t(g)], g, { g }, 80);
        }
        // the choir: one long note under the whole thing, then again half way
        auto& C = P.tracks[T16]; C.length = 64;
        Builder::notes(C.steps[0], l16, 64, { 64 }, 70);
        Builder::notes(C.steps[32], l16, 64, { 64 }, 70);
    });
    p.setCustomName(T16, "Choir");
}

// D minor, at 84 BPM: Brass Swell chords that bloom at different rates, Slow
// Strings underneath, and a soft kick and hat.
void strings(Builder& b)
{
    auto& p = b.p;
    b.real(DrumSynthProcessor::tempoId, 84.f);
    b.key(2, 1);   // D minor
    b.machine(T12, drums::polyMachineIndex(b.def(T12))); b.start(T12, 2);   // Brass Swell
    b.knob(T12, drums::PolyCore::Hold, 14.f);
    b.setting(T12, "poly_bend", 2.f); b.setting(T12, "poly_glide", 600.f);
    b.real(juce::String(b.def(T12).id) + "_reverb", 0.35f);
    b.machine(T13, drums::polyMachineIndex(b.def(T13))); b.start(T13, 1);   // Slow Strings
    b.knob(T13, drums::PolyCore::Hold, 16.f);
    b.real(juce::String(b.def(T13).id) + "_reverb", 0.4f);
    b.real(juce::String(b.def(T13).id) + "_level", -6.f);
    const std::vector<std::vector<int>> brass = { { 62, 65, 69 }, { 58, 62, 65 }, { 55, 58, 62, 65 }, { 57, 61, 64 } };   // Dm Bb Gm7 A
    const std::vector<std::vector<int>> low = { { 50, 57 }, { 46, 53 }, { 43, 50 }, { 45, 52 } };
    const float swell[] = { 0.4f, 0.9f, 0.55f, 1.f };
    const int swellK = drums::PolyCore::Swell;
    const auto* swellSpec = drums::machineSpec(b.def(T12), b.machineOf(T12), swellK);
    std::vector<float> lb, ll; for (auto& c : brass) lb.push_back(b.noteLock(T12, c[0])); for (auto& c : low) ll.push_back(b.noteLock(T13, c[0]));
    const float kickDecay = demo::knobValue("bd", "decay", 260.f);
    p.editSequencer([&](seq::State& st) {
        auto& P = st.patterns[0];
        P = seq::Pattern {};
        P.length = 64; P.swing = 50;
        for (int bar = 0; bar < 4; ++bar) {
            auto& B = P.tracks[T12]; B.length = 64;
            auto& s = B.steps[bar * 16];
            Builder::notes(s, lb[size_t(bar)], brass[size_t(bar)][0], brass[size_t(bar)], 95);
            if (swellSpec) s.locks[size_t(swellK)] = drums::machineToNorm(*swellSpec, swell[bar]);   // each chord blooms its own way
            auto& L = P.tracks[T13]; L.length = 64;
            Builder::notes(L.steps[bar * 16], ll[size_t(bar)], low[size_t(bar)][0], low[size_t(bar)], 80);
            auto& K = P.tracks[track("bd")]; K.length = 16;
            auto& H = P.tracks[track("ch")]; H.length = 16;
            if (bar == 0) {
                for (int k : { 0, 10 }) { K.steps[k].on = 1; K.steps[k].vel = uint8_t(k ? 80 : 105); K.steps[k].locks[size_t(demo::paramIndex("bd", "decay"))] = kickDecay; }
                for (int k : { 4, 12 }) { H.steps[k].on = 1; H.steps[k].vel = 60; }
            }
        }
    });
}

// A minor, at 110 BPM: the FM Synth arpeggiates 7th chords built from the key
// (one note a bar, A F C G: Am7 Fmaj7 Cmaj7 G7), over a Poly pad and the groove.
void arp(Builder& b)
{
    auto& p = b.p;
    b.real(DrumSynthProcessor::tempoId, 110.f);
    b.key(9, 1);
    b.machine(T12, drums::fmSynthMachineIndex(b.def(T12))); b.start(T12, 0);   // E.Piano
    b.setting(T12, "arp_mode", float(drums::ArpUp));
    b.setting(T12, "arp_rate", float(drums::ArpSixteenth));
    b.setting(T12, "arp_oct", 2.f);
    b.setting(T12, "arp_chord", float(drums::ArpChordSeventhInKey));
    b.real(juce::String(b.def(T12).id) + "_delay", 0.25f);
    b.machine(T13, drums::polyMachineIndex(b.def(T13))); b.start(T13, 4);   // Pad
    b.knob(T13, drums::PolyCore::Hold, 16.f);
    b.setting(T13, "arp_chord", float(drums::ArpChordTriadInKey));   // the pad's chords come from the key too
    b.real(juce::String(b.def(T13).id) + "_level", -8.f);
    const int roots[] = { 57, 53, 48, 55 };
    std::vector<float> la, lp; for (int r : roots) { la.push_back(b.noteLock(T12, r)); lp.push_back(b.noteLock(T13, r)); }
    p.editSequencer([&](seq::State& st) {
        auto& P = st.patterns[0];
        P.length = 64;
        for (int bar = 0; bar < 4; ++bar) {
            auto& A = P.tracks[T12]; A.length = 64;
            Builder::notes(A.steps[bar * 16], la[size_t(bar)], roots[bar], { roots[bar] }, 100);
            auto& D = P.tracks[T13]; D.length = 64;
            Builder::notes(D.steps[bar * 16], lp[size_t(bar)], roots[bar], { roots[bar] }, 80);
        }
    });
}

} // namespace

void load(DrumSynthProcessor& p, int which)
{
    p.newProject();
    Builder b { p };
    switch (which) {
        case 0: sixteen(b); break;
        case 1: strings(b); break;
        default: arp(b); break;
    }
    p.history().clear();
    p.markClean();
}

} // namespace demos

// Checks for the Bass's arpeggiator (dsp/Arp.h and the kit's arp): note
// orders, chords and octaves; notes on the song's grid with swing; gate and
// legato; trigs, held keys, latch, Trig rate; a pad press with the transport
// stopped ends after a bar.
//   test_arp

#include "Kit.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace drums;
static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++failures; } else std::printf("ok:   %s\n", m); } while (0)
static constexpr double SR = 48000.0;

static std::vector<int> take(Arp& a, int n) { Rng r(3); std::vector<int> v; for (int i = 0; i < n; ++i) v.push_back(a.next(r)); return v; }
static std::string str(const std::vector<int>& v) { std::string s; for (int x : v) s += std::to_string(x) + " "; return s; }

struct Rig {
    DrumKit kit; int u = -1; double ppq = 0.0, pps = 120.0 / 60.0 / SR; bool running = true;
    std::vector<std::pair<int, int>> notes;   // (sample, note)
    long sample = 0;
    std::vector<float> L;
    Rig() {
        kit.prepare(SR); kit.setTempo(120.0);
        for (int s = 0; s < kit.numSlots(); ++s) if (kit.slotDef(s).id == "u1") u = s;
        kit.useMachine(u, bassMachineIndex(kit.slotDef(u)));
        auto* v = kit.slotValues(u); const size_t c0 = kit.slotDef(u).params.size() - NumCommon;
        for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) v[c0 + size_t(c)] = 0.f;
    }
    void arp(float mode, float rate, float oct, float gate, float chord, float latch,
             float rests = 0.f, float accents = 0.f, float len = 16.f, float custom = 145.f) {
        float a[NumArpParams] = { mode, rate, oct, gate, chord, latch, rests, accents, len, custom }; kit.setArp(u, a);
    }
    void note(float n) { kit.slotValues(u)[BassCore::Note] = machineToNorm(*machineSpec(kit.slotDef(u), bassMachineIndex(kit.slotDef(u)), 0), n); }
    int counted = 0;
    void log() { if (kit.arpNotesPlayed(u) != counted) { counted = kit.arpNotesPlayed(u); notes.push_back({ int(sample), kit.arpLastNote(u) }); } }
    void trig(float vel = 0.9f) { kit.trigger(u, vel); log(); }
    void keyOn(int n) { kit.noteOn(u, n, 0.8f); log(); }
    // run for `secs`, a sample at a time where notes are counted
    void run(double secs, int block = 32) {
        const long end = sample + long(secs * SR);
        while (sample < end) {
            const int n = int(std::min<long>(block, end - sample));
            std::vector<float> l(static_cast<size_t>(n)), r(static_cast<size_t>(n));
            for (int i = 0; i < n; ++i) {
                kit.setTransport(running, ppq, pps);
                kit.render(&l[size_t(i)], &r[size_t(i)], 1);
                log();
                if (running) ppq += pps;
                ++sample;
            }
            L.insert(L.end(), l.begin(), l.end());
        }
    }
};

int main() {
    std::printf("Note orders, chords and octaves\n");
    {
        Arp a; const int root = 36;
        a.setPool(&root, 1); a.configure(ArpUp, 2, 3);   // minor, two octaves
        const auto up = take(a, 7);
        std::printf("      Up, C2 minor, 2 octaves: %s\n", str(up).c_str());
        CHECK(str(up) == "36 39 43 48 51 55 36 ", "Up plays the chord, then the next octave, then starts again");
        a.configure(ArpDown, 1, 3); a.restart();
        CHECK(str(take(a, 4)) == "43 39 36 43 ", "Down plays it top to bottom");
        a.configure(ArpUpDown, 2, 3); a.restart();
        const auto ud = take(a, 11);
        std::printf("      Up & Down: %s\n", str(ud).c_str());
        CHECK(str(ud) == "36 39 43 48 51 55 51 48 43 39 36 ", "Up & Down turns at the ends without playing them twice");
        const int keys[] = { 43, 36, 40 };
        a.setPool(keys, 3); a.configure(ArpOrder, 1, 0); a.restart();
        CHECK(str(take(a, 4)) == "43 36 40 43 ", "Order plays the keys as they were pressed");
        a.configure(ArpUp, 1, 0); a.restart();
        CHECK(str(take(a, 3)) == "36 40 43 ", "Up sorts the keys");
        a.setPool(keys, 3); a.configure(ArpRandom, 2, 0); a.restart();
        Rng r(9); int repeats = 0, last = -1; bool everyPass = true;
        for (int pass = 0; pass < 50; ++pass) {
            std::vector<int> seen;
            for (int i = 0; i < 6; ++i) { const int n = a.next(r); repeats += n == last; last = n; seen.push_back(n); }
            std::sort(seen.begin(), seen.end());
            everyPass = everyPass && str(seen) == "36 40 43 48 52 55 ";
        }
        CHECK(repeats == 0 && everyPass, "Random plays every note once a pass and never the same note twice running");
        const int one = 36;
        a.setPool(&one, 1); a.configure(ArpUp, 1, 9); a.restart();
        CHECK(str(take(a, 5)) == "36 39 43 46 50 ", "Minor 9 builds root, minor third, fifth, seventh, ninth");
    }

    std::printf("A chord of your own, and the pass the display draws\n");
    {
        Arp a; const int one = 36;
        a.setPool(&one, 1); a.configure(ArpUp, 1, ArpChordCustom, (1u << 0) | (1u << 7) | (1u << 10)); a.restart();
        CHECK(str(take(a, 4)) == "36 43 46 36 ", "Custom plays the keys picked on the keyboard (root, fifth, minor seventh)");
        a.configure(ArpUp, 1, ArpChordCustom, 0u);
        CHECK(str(take(a, 2)) == "36 36 ", "a Custom chord with no keys still plays the root");
        a.configure(ArpUpDown, 2, 3);
        int pass[64]; const int n = a.pass(pass, 64);
        std::vector<int> got(pass, pass + n);
        CHECK(str(got) == "36 39 43 48 51 55 51 48 43 39 ", "the display's pass matches what Up & Down plays");
    }

    std::printf("The rhythm row\n");
    {
        Rig r; r.note(36); r.arp(ArpUp, ArpSixteenth, 1, 0.5f, 3, 0, float((1 << 1) | (1 << 3)), 0.f, 4.f);
        r.kit.setTransport(true, 0.0, r.pps);
        r.trig();
        r.run(1.05);
        std::string s; bool times = true;
        for (size_t i = 0; i < r.notes.size(); ++i) { s += std::to_string(r.notes[i].second) + "@" + std::to_string(r.notes[i].first) + " "; times = times && r.notes[i].first == int(i) * 12000; }
        std::printf("      %s\n", s.c_str());
        CHECK(r.notes.size() == 5 && times && s.rfind("36@0 39@12000 43@24000 36@", 0) == 0,
              "rests skip their steps and don't use up notes (steps 2 and 4 rest in a 4-step row)");

        Rig l; l.note(36); l.arp(ArpUp, ArpSixteenth, 1, 0.5f, 3, 0, float(1 << 2), 0.f, 3.f);
        l.kit.setTransport(true, 0.0, l.pps);
        l.trig();
        l.run(0.74);   // six 16ths: steps 1 2 (rest) 1 2 (rest)
        CHECK(l.notes.size() == 4, "a 3-step row repeats every three steps");

        // accents: the same note, step 2 accented, louder
        Rig q; q.note(36); q.arp(ArpUp, ArpSixteenth, 1, 0.5f, 0, 0, 0.f, float(1 << 1), 16.f);
        q.kit.setTransport(true, 0.0, q.pps);
        q.trig(0.6f);
        q.run(0.5);
        auto peak = [&](int from, int to) { float p = 0.f; for (int i = from; i < to && i < int(q.L.size()); ++i) p = std::max(p, std::abs(q.L[size_t(i)])); return p; };
        const float plain = peak(0, 6000), acc = peak(6000, 12000), after = peak(12000, 18000);
        std::printf("      peaks: plain %.3f, accented %.3f, next %.3f\n", plain, acc, after);
        CHECK(acc > 1.12f * plain && acc > 1.12f * after, "an accented step plays louder than the steps around it");

        Rig t; t.note(36); t.arp(ArpUp, ArpTrig, 1, 0.5f, 3, 0, float(1 << 1), 0.f, 16.f);
        t.kit.setTransport(true, 0.0, t.pps);
        for (int i = 0; i < 4; ++i) { t.trig(); t.run(0.1); }
        std::vector<int> got; for (auto& nn : t.notes) got.push_back(nn.second);
        CHECK(str(got) == "36 39 43 ", "at Trig rate the rhythm row counts trigs: the second trig rests");
    }

    std::printf("On the grid\n");
    {
        Rig g; g.note(36); g.arp(ArpUp, ArpSixteenth, 1, 0.5f, 3, 0);
        g.kit.setTransport(true, 0.0, g.pps);
        g.trig();
        g.run(0.55);   // a bar is 2 s at 120; 0.55 s = four 16ths and a bit
        std::string s; bool onGrid = true;
        for (size_t i = 0; i < g.notes.size(); ++i) { s += std::to_string(g.notes[i].second) + "@" + std::to_string(g.notes[i].first) + " "; onGrid = onGrid && g.notes[i].first == int(i) * 6000; }
        std::printf("      %s\n", s.c_str());
        CHECK(g.notes.size() == 5 && onGrid && g.notes[3].second == 36, "a trig starts the arp at once, then a note every 16th, cycling the chord");

        Rig w; w.note(36); w.arp(ArpUp, ArpSixteenth, 1, 0.5f, 3, 0); w.kit.setSwing(66);
        w.kit.setTransport(true, 0.0, w.pps);
        w.trig();
        w.run(0.55);
        const int swingDelay = int(std::lround((2.0 * 0.66 - 1.0) * 6000.0));
        std::printf("      swing 66%%: notes at %d %d %d %d\n", w.notes[0].first, w.notes[1].first, w.notes[2].first, w.notes[3].first);
        CHECK(w.notes.size() >= 4 && w.notes[1].first == 6000 + swingDelay && w.notes[2].first == 12000 && w.notes[3].first == 18000 + swingDelay,
              "at 1/16 the arp swings with the pattern");

        // the trig lands a little late (micro timing): the first note plays at once, the next stays on the grid
        Rig m; m.note(36); m.arp(ArpUp, ArpEighth, 1, 0.5f, 3, 0);
        m.ppq = 0.1; m.kit.setTransport(true, m.ppq, m.pps);
        m.sample = long(std::lround(0.1 / m.pps));
        m.trig();
        m.run(0.6);
        std::printf("      a late start: notes at %d %d %d\n", m.notes[0].first, m.notes[1].first, m.notes[2].first);
        CHECK(m.notes[0].first == 2400 && m.notes[1].first == 12000 && m.notes[2].first == 24000, "a late start plays at once and then falls into the grid");
    }

    std::printf("Gate and legato\n");
    {
        auto gapLevel = [](float gate) {
            Rig g; g.note(36); g.arp(ArpUp, ArpEighth, 1, gate, 0, 0);
            g.kit.slotValues(g.u)[BassCore::Decay] = 1.f;   // long decay: the gate decides the length
            g.kit.setTransport(true, 0.0, g.pps);
            g.trig();
            g.run(1.0, 256);
            // the last 30 ms before each new note
            double e = 0; int n = 0;
            for (int k = 1; k < 4; ++k) for (int i = k * 12000 - 1440; i < k * 12000; ++i) { e += double(g.L[size_t(i)]) * g.L[size_t(i)]; ++n; }
            return std::sqrt(e / n);
        };
        const double shortG = gapLevel(0.25f), legato = gapLevel(1.05f);
        std::printf("      level just before each note: gate 25%% %.5f, legato %.4f\n", shortG, legato);
        CHECK(shortG < 0.05 * legato, "a short gate lets each note go; Legato ties them");
    }

    std::printf("Keys, latch and Trig rate\n");
    {
        Rig k; k.arp(ArpUp, ArpSixteenth, 1, 0.5f, 0, 0);
        k.kit.setTransport(true, 0.0, k.pps);
        k.keyOn(43); k.keyOn(36);
        k.run(0.4);
        const size_t held = k.notes.size();
        k.kit.noteOff(k.u, 43); k.kit.noteOff(k.u, 36);
        k.run(0.4);
        std::string s; for (auto& n : k.notes) s += std::to_string(n.second) + " ";
        std::printf("      two keys held: %s(%zu while held, %zu after)\n", s.c_str(), held, k.notes.size() - held);
        CHECK(held >= 4 && s.rfind("36 43 36 43", 0) == 0 && k.notes.size() == held && !k.kit.arpRunning(k.u),
              "held keys play the arp from the lowest (a chord's keys all count from the first note); letting go stops it");
        // a key added while it plays joins in without a jump back or a repeat
        Rig j; j.arp(ArpUp, ArpSixteenth, 1, 0.5f, 0, 0);
        j.kit.setTransport(true, 0.0, j.pps);
        j.keyOn(36); j.run(0.2);           // 36, 36 ...
        j.keyOn(48); j.run(0.13); j.keyOn(43); j.run(0.4);
        std::string js; for (auto& n : j.notes) js += std::to_string(n.second) + " ";
        std::printf("      keys added while playing: %s\n", js.c_str());
        bool noRepeat = true; for (size_t i = 1; i < j.notes.size(); ++i) noRepeat = noRepeat && (j.notes[i].second != j.notes[i - 1].second || j.notes[i].second == 36 && j.notes[i].first < 9600);
        CHECK(noRepeat, "keys added while the arp plays join the run in order");

        Rig l; l.arp(ArpUp, ArpSixteenth, 1, 0.5f, 3, 1);   // minor chord on each key, latched
        l.kit.setTransport(true, 0.0, l.pps);
        l.keyOn(36); l.kit.noteOff(l.u, 36);
        l.run(0.4);
        const bool latched = l.kit.arpRunning(l.u) && l.notes.size() >= 4;
        l.notes.clear();
        l.keyOn(41); l.kit.noteOff(l.u, 41);   // a new key after letting go: a new chord
        l.run(0.4);
        bool onlyF = !l.notes.empty(); for (auto& n : l.notes) onlyF = onlyF && (n.second == 41 || n.second == 44 || n.second == 48);
        CHECK(latched && onlyF, "Latch keeps it going after the keys are up; the next key replaces the chord (one finger plays a minor arp)");

        Rig t; t.note(36); t.arp(ArpUp, ArpTrig, 1, 0.5f, 3, 0);
        t.kit.setTransport(true, 0.0, t.pps);
        std::vector<int> got;
        for (int i = 0; i < 4; ++i) { t.kit.trigger(t.u, 0.9f); got.push_back(t.kit.arpLastNote(t.u)); t.run(0.25); }
        const int between = t.kit.arpNotesPlayed(t.u);
        std::printf("      Trig rate, four trigs: %s\n", str(got).c_str());
        CHECK(str(got) == "36 39 43 36 " && between == 4, "at Trig rate each trig plays the next note, and nothing plays between trigs");
    }

    std::printf("Ending\n");
    {
        Rig p; p.running = false; p.note(36); p.arp(ArpUp, ArpSixteenth, 1, 0.5f, 3, 0);
        p.kit.setTransport(false, 0.0, p.pps);
        p.trig();   // a pad press, transport stopped
        p.run(3.0, 256);
        std::printf("      a pad press while stopped: %zu notes, still running %d\n", p.notes.size(), int(p.kit.arpRunning(p.u)));
        CHECK(p.notes.size() == 16 && !p.kit.arpRunning(p.u), "a pad press with the transport stopped plays one bar of arp");

        Rig o; o.note(36); o.arp(ArpOff, ArpSixteenth, 1, 0.5f, 3, 0);
        o.kit.setTransport(true, 0.0, o.pps);
        o.trig();
        o.run(0.3);
        CHECK(o.notes.empty() && !o.kit.arpRunning(o.u), "with the arp off a trig just plays its note");

        Rig x; x.note(36); x.arp(ArpUp, ArpSixteenth, 1, 0.5f, 3, 0);
        x.kit.setTransport(true, 0.0, x.pps);
        x.trig();
        x.run(0.2);
        x.kit.stopAll();
        const size_t before = x.notes.size();
        x.run(0.5);
        CHECK(x.notes.size() == before && !x.kit.arpRunning(x.u), "Stop stops the arp");

        // the drum tracks have no arp: a kick is a kick
        DrumKit d; d.prepare(SR);
        float a[NumArpParams] = { float(ArpUp), float(ArpSixteenth), 1.f, 0.5f, 3.f, 0.f };
        d.setArp(0, a); d.setTransport(true, 0.0, 120.0 / 60.0 / SR);
        d.trigger(0, 1.f);
        CHECK(!d.arpRunning(0), "only the Bass arpeggiates");
    }
    // v0.29: chords built from the key and scale, and chord names
    {
        int iv[16];
        auto ivs = [&](int note, int n, int root, int scale) { const int k = scaleChordIntervals(note, n, root, scale, iv); return std::vector<int>(iv, iv + k); };
        CHECK(ivs(57, 3, 9, 1) == std::vector<int>({ 0, 3, 7 }) && ivs(53, 3, 9, 1) == std::vector<int>({ 0, 4, 7 })
              && ivs(55, 3, 9, 1) == std::vector<int>({ 0, 4, 7 }) && ivs(59, 3, 9, 1) == std::vector<int>({ 0, 3, 6 }),
              "triads in A minor: A minor, F major, G major, B diminished");
        CHECK(ivs(53, 4, 9, 1) == std::vector<int>({ 0, 4, 7, 11 }) && ivs(57, 4, 9, 1) == std::vector<int>({ 0, 3, 7, 10 }) && ivs(55, 4, 9, 1) == std::vector<int>({ 0, 4, 7, 10 }),
              "7ths in A minor: Fmaj7, Am7, G7");
        CHECK(ivs(58, 3, 9, 1) == std::vector<int>({ -1, 2, 6 }), "a note outside the scale builds from the nearest one in it (A# from A)");
        CHECK(ivs(64, 3, 0, 9) == std::vector<int>({ 0, 5, 10 }), "a pentatonic scale stacks every other note too (C major pentatonic, on E: E A D)");
        Arp a; const int one = 57;
        a.setPool(&one, 1); a.configure(ArpUp, 1, ArpChordTriadInKey, 1u, 9, 1); a.restart();
        Rng rng;
        const int n1 = a.next(rng), n2 = a.next(rng), n3 = a.next(rng);
        CHECK(n1 == 57 && n2 == 60 && n3 == 64, "the arp runs through a triad in key (A C E)");
        CHECK(chordName({ 57, 60, 64 }) == "Am" && chordName({ 52, 55, 60 }) == "C/E" && chordName({ 53, 57, 60, 64 }) == "Fmaj7"
              && chordName({ 55, 59, 62, 65 }) == "G7" && chordName({ 60, 61 }) == "C3+1" && chordName({ 62 }) == "D3" && chordName({ 59, 62, 65 }) == "Bdim",
              "chord names: Am, C/E, Fmaj7, G7, C3+1, D3, Bdim");
    }
    std::printf(failures ? "%d FAILED\n" : "all arp checks passed\n", failures);
    return failures ? 1 : 0;
}

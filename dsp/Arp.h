#pragma once
// The Bass machine's arpeggiator (v0.20): which note comes next.
//
// The notes come from a pool (held keys in the order they were pressed, or a
// trig's Note). Each note in the pool is built into a chord, the whole run is
// laid out across the octaves first (C E G, then C' E' G', and so on) and then
// read in the mode's order. Timing lives in the kit (Kit.h); this only says
// which note is next.

#include "Common.h"
#include "Scales.h"

#include <array>

namespace drums {

enum ArpParam { ArpMode, ArpRate, ArpOctaves, ArpGate, ArpChord, ArpLatch,
                ArpRests, ArpAccents, ArpLength, ArpCustom,   // v0.22: the rhythm row (bit masks, steps 0..15) and a chord of your own (semitone mask)
                NumArpParams };
enum ArpModeKind { ArpOff, ArpUp, ArpDown, ArpUpDown, ArpOrder, ArpRandom };
enum ArpRateKind { ArpQuarter, ArpEighth, ArpEighthT, ArpSixteenth, ArpSixteenthT, ArpThirtySecond, ArpTrig };

// Quarter notes per arp step (0: one step per trig).
inline double arpRateQuarters(int r) {
    static const double q[] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125, 0.0 };
    return q[std::clamp(r, 0, 6)];
}

struct ArpChordDef { const char* name; int n; int iv[5]; };
inline const ArpChordDef* arpChords() {
    static const ArpChordDef c[] = {
        { "Note",    1, { 0 } },
        { "Octave",  2, { 0, 12 } },
        { "Fifth",   2, { 0, 7 } },
        { "Minor",   3, { 0, 3, 7 } },
        { "Major",   3, { 0, 4, 7 } },
        { "Minor 7", 4, { 0, 3, 7, 10 } },
        { "Major 7", 4, { 0, 4, 7, 11 } },
        { "Dom 7",   4, { 0, 4, 7, 10 } },
        { "Sus 4",   3, { 0, 5, 7 } },
        { "Minor 9", 5, { 0, 3, 7, 10, 14 } },
    };
    return c;
}
constexpr int NumArpChords = 10;
constexpr int ArpChordCustom = NumArpChords;   // the Chord choice after the named ones: the keyboard's own chord
constexpr int ArpChordTriadInKey = ArpChordCustom + 1;    // v0.29: built from the project's scale
constexpr int ArpChordSeventhInKey = ArpChordCustom + 2;
constexpr int NumChordChoices = ArpChordCustom + 3;
constexpr int ArpCustomKeys = 13;              // root up to the octave: the keys for it

// A chord built from the project's key and scale on a note: every other note
// of the scale up from it (three for a triad, four for a 7th), so in A minor
// A plays A C E, F plays F A C and G plays G B D. A note outside the scale is
// built from the nearest note in it. Intervals in semitones above the note.
inline int scaleChordIntervals(int note, int notes, int keyRoot, int keyScale, int* out) {
    const auto& st = scaleAt(keyScale).steps;
    const int sz = int(st.size());
    const int snapped = snapToScale(note, keyRoot, keyScale);
    const int pc = (((snapped - keyRoot) % 12) + 12) % 12;
    int d = 0;
    for (int i = 0; i < sz; ++i) if (st[size_t(i)] == pc) d = i;
    for (int k = 0; k < notes; ++k) {
        const int deg = d + 2 * k;
        out[k] = 12 * (deg / sz) + st[size_t(deg % sz)] - st[size_t(d)] + (snapped - note);
    }
    return notes;
}

// A chord's intervals (semitones above the note; up to ArpCustomKeys of them).
// Also what a trig or a key plays at once on the FM Synth with the arp off.
// note, keyRoot and keyScale: for the chords built from the project's scale.
inline int chordIntervals(int chord, uint32_t custom, int* out, int note = 60, int keyRoot = 0, int keyScale = 0) {
    if (chord == ArpChordTriadInKey || chord == ArpChordSeventhInKey)
        return scaleChordIntervals(note, chord == ArpChordTriadInKey ? 3 : 4, keyRoot, keyScale, out);
    if (chord == ArpChordCustom) {
        int n = 0;
        for (int k = 0; k < ArpCustomKeys; ++k) if ((custom >> k) & 1u) out[n++] = k;
        if (n == 0) out[n++] = 0;
        return n;
    }
    const auto& ch = arpChords()[std::clamp(chord, 0, NumArpChords - 1)];
    for (int c = 0; c < ch.n; ++c) out[c] = ch.iv[c];
    return ch.n;
}

class Arp {
public:
    static constexpr int MaxPool = 16, MaxRun = 64;

    // The source notes, in the order they arrived.
    void setPool(const int* notes, int n) {
        poolN = std::clamp(n, 0, MaxPool);
        for (int i = 0; i < poolN; ++i) pool[size_t(i)] = notes[i];
        dirty = true;
    }
    void configure(int mode_, int octaves_, int chord_, uint32_t custom_ = 1u, int keyRoot_ = 0, int keyScale_ = 0) {
        if (mode_ != mode || octaves_ != octaves || chord_ != chord || custom_ != custom || keyRoot_ != keyRoot || keyScale_ != keyScale) {
            mode = mode_; octaves = octaves_; chord = chord_; custom = custom_; keyRoot = keyRoot_; keyScale = keyScale_; dirty = true;
        }
    }
    // the chord's intervals (semitones above the note), as configured, on the first note
    int intervals(int* out) const { return chordIntervals(chord, custom, out, poolN > 0 ? pool[0] : 60, keyRoot, keyScale); }
    void restart() { pos = 0; last = -1; bagLeft = 0; }
    bool empty() const { return poolN == 0; }

    // The next note, and move on.
    int next(Rng& rng) {
        if (dirty) build();
        if (runN == 0) return -1;
        if (mode == ArpRandom) {
            // a shuffled bag: every note once before any repeats, never the same twice in a row
            if (bagLeft == 0) {
                for (int i = 0; i < runN; ++i) bag[size_t(i)] = i;
                for (int i = runN - 1; i > 0; --i) std::swap(bag[size_t(i)], bag[size_t(int(rng.uni() * float(i + 1)) % (i + 1))]);
                if (runN > 1 && run[size_t(bag[size_t(runN - 1)])] == last) std::swap(bag[0], bag[size_t(runN - 1)]);
                bagLeft = runN;
            }
            last = run[size_t(bag[size_t(--bagLeft)])];
            return last;
        }
        const int len = seqLen();
        if (pos >= len) pos = 0;
        const int i = seqIndex(pos++);
        last = run[size_t(i)];
        return last;
    }

    // one pass of the run in playing order (Random: in pitch order), for the display
    int pass(int* out, int max) {
        if (dirty) build();
        const int n = std::min(max, seqLen());
        for (int p = 0; p < n; ++p) out[p] = run[size_t(mode == ArpRandom ? p : seqIndex(p))];
        return n;
    }
    // for tests: the run as laid out, and how long one pass is
    int runLength() { if (dirty) build(); return runN; }
    int passLength() { if (dirty) build(); return seqLen(); }

private:
    void build() {
        dirty = false;
        int base[MaxRun]; int nb = 0;
        int iv[ArpCustomKeys];
        for (int i = 0; i < poolN; ++i) {
            const int niv = chordIntervals(chord, custom, iv, pool[size_t(i)], keyRoot, keyScale);   // a chord in key differs note to note
            for (int c = 0; c < niv; ++c) {
                const int v = pool[size_t(i)] + iv[c];
                bool dup = false; for (int j = 0; j < nb; ++j) dup = dup || base[j] == v;
                if (!dup && nb < MaxRun) base[nb++] = v;
            }
        }
        if (mode != ArpOrder) std::sort(base, base + nb);   // Order keeps them as played
        runN = 0;
        for (int o = 0; o < std::clamp(octaves, 1, 4); ++o)
            for (int i = 0; i < nb && runN < MaxRun; ++i) run[size_t(runN++)] = base[i] + 12 * o;
        // carry on from the note just played: a key added mid-arp joins in without
        // the arp jumping back or playing a note twice
        pos = 0;
        if (last >= 0 && mode != ArpRandom)
            for (int p = 0; p < seqLen(); ++p)
                if (run[size_t(seqIndex(p))] == last) { pos = p + 1; break; }
        bagLeft = 0;
    }
    int seqLen() const {
        if (mode == ArpUpDown) return runN > 2 ? 2 * runN - 2 : runN;   // up, then down without repeating the ends
        return runN;
    }
    int seqIndex(int p) const {
        if (mode == ArpDown) return runN - 1 - p;
        if (mode == ArpUpDown && p >= runN) return 2 * runN - 2 - p;
        return p;
    }

    std::array<int, MaxPool> pool {};
    int poolN = 0;
    std::array<int, MaxRun> run {}, bag {};
    int runN = 0, pos = 0, last = -1, bagLeft = 0;
    int mode = ArpUp, octaves = 1, chord = 0, keyRoot = 0, keyScale = 0;
    uint32_t custom = 1u;
    bool dirty = true;
};

} // namespace drums

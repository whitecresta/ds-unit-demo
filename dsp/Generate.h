#pragma once
// Pattern generation: write a pattern in a style, Euclidean rhythms, mutate
// an existing pattern into a variation, and humanise it.
//
// Everything here edits seq::Pattern / seq::Track data in place and takes a
// seed, so the same settings and seed give the same result (the plugin picks
// a fresh seed each time). No JUCE: the plugin and the offline tests share it.
//
// Track order is the kit's: kick, snare, rim, clap, low/mid/high tom,
// closed hat, open hat, cymbal, cowbell.

#include "Common.h"
#include "Sequencer.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <cmath>
#include <string>
#include <vector>

namespace gen {

enum Track { BD, SD, RS, CP, LT, MT, HT, CH, OH, CY, CB, NumTracks };

// --------------------------------------------------------------------------
// Styles. Each track gets one bar of 16 characters:
//   X  always, strong        x  always
//   o  likely                +  sometimes        -  now and then
//   g  ghost (quiet, likely) .  never
// Density scales everything but X and x; Variation adds conditional trigs
// (so the pattern changes from loop to loop), quiet extras and fills.
struct Style {
    const char* name;
    int swing;                                  // 50..80 %
    std::array<const char*, NumTracks> bar;
};

inline const std::vector<Style>& styles() {
    static const std::vector<Style> s {
        { "Techno", 50, {{
            "X...x...X...x.-.",   // kick
            "...........g...-",   // snare
            "..-....-..-...-.",   // rim
            "....x.......x...",   // clap
            "..........-.....",   // low tom
            "......-.........",   // mid tom
            "................",   // high tom
            "-+.+-+.+-+.+-+.+",   // closed hat
            "..x...x...x...x.",   // open hat
            "-...............",   // cymbal
            "...-......-.....",   // cowbell
        }} },
        { "House", 56, {{
            "X...x...X...x...",
            "......g.......g.",
            "...-..-....-..-.",
            "....x.......x...",
            "................",
            "..........-.....",
            "................",
            "x.o.x.o.x.o.x.o+",
            "..x...x...x...x.",
            "-...............",
            "..-.......-...-.",
        }} },
        { "Electro", 50, {{
            "X.....x...o....-",
            "....x.......x...",
            "-.....-.....-...",
            "....-.......o...",
            "..........-..-..",
            ".......-........",
            "...-............",
            "x.x.x.x.x.x.x.x.",
            "..............-.",
            "................",
            "..-......-...-..",
        }} },
        { "Breaks", 52, {{
            "X.x.......o..-..",
            "....X..g.g..X..g",
            "...........-....",
            "............-...",
            "..............-.",
            "................",
            "................",
            "x+x+x+x+x+x+x+x+",
            "..............-.",
            "-...............",
            "................",
        }} },
        { "Hip Hop", 60, {{
            "X.....-x..x.....",
            "....X.......X...",
            "..g.....g.....g.",
            "....-.......-...",
            "................",
            "................",
            "................",
            "x.x.x.x.x.x.x.xo",
            "..............-.",
            "................",
            "................",
        }} },
        { "Garage", 64, {{
            "X.......-.x.....",
            "............-...",
            "..-..o..-.-..o..",
            "....X.......X...",
            "................",
            "..........-.....",
            "................",
            "..x.g.x.g.x.g.x.",
            "...........-..-.",
            "................",
            "................",
        }} },
        { "Jungle", 51, {{
            "X.........x..-..",
            "....X..g.g..X..g",
            "..........-.....",
            "................",
            "..............-.",
            ".............-..",
            "................",
            "x+x+x+x+x+x+x+x+",
            "......-.......-.",
            "-...............",
            "................",
        }} },
        { "Afro", 54, {{
            "X...x...X...x...",
            "................",
            "x..x..x...x.x...",   // the son clave on the rim
            "....+.......+...",
            "...o......-..o..",
            ".....+.o........",
            "..o.......o.....",
            "x+x+x+x+x+x+x+x+",
            "..-.......-.....",
            "................",
            "x.x.xx.x.x.xx.x.",
        }} },
    };
    return s;
}

struct StyleOptions {
    int style = 0;
    float density = 0.5f;     // 0..1
    float variation = 0.3f;   // 0..1
    int bars = 1;             // 1, 2 or 4
    uint32_t seed = 1;
};

namespace detail {
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed) : s(seed ? seed : 0x9E3779B9u) { for (int i = 0; i < 4; ++i) next(); }
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return float(next() >> 8) * (1.f / 16777216.f); }   // 0..1
    float bi() { return uni() * 2.f - 1.f; }
    int below(int n) { return n <= 1 ? 0 : int(next() % uint32_t(n)); }
    float gauss() { float a = 0.f; for (int i = 0; i < 4; ++i) a += uni(); return (a - 2.f) * 1.732f; }   // roughly unit variance
};

struct Cell { float p; int vel; bool core; bool ghost; };
inline Cell cell(char c) {
    switch (c) {
        case 'X': return { 1.f, 118, true, false };
        case 'x': return { 1.f, 100, true, false };
        case 'o': return { 0.75f, 88, false, false };
        case '+': return { 0.45f, 78, false, false };
        case '-': return { 0.18f, 80, false, false };
        case 'g': return { 0.55f, 42, false, true };
        default:  return { 0.f, 0, false, false };
    }
}

// Conditions that make a trig play on some loops and not others.
inline uint8_t varyCondition(Rng& r) {
    static const char* labels[] = { "50%", "67%", "75%", "33%", "1:2", "2:2", "3:4", "4:4", "Not 1st" };
    return seq::findCondition(labels[r.below(int(std::size(labels)))]);
}

inline void setTrig(seq::Step& s, int vel) {
    s.resetTrig();
    s.on = 1;
    s.vel = uint8_t(std::clamp(vel, 1, 127));
}
} // namespace detail

// Writes one track of the current style into P (its steps, length and speed).
inline void styleTrack(seq::Pattern& P, int track, const StyleOptions& o) {
    using namespace detail;
    if (track < 0 || track >= NumTracks) return;
    const auto& st = styles()[size_t(std::clamp(o.style, 0, int(styles().size()) - 1))];
    const int bars = std::clamp(o.bars, 1, 4);
    const float d = std::clamp(o.density, 0.f, 1.f), v = std::clamp(o.variation, 0.f, 1.f);
    Rng r(o.seed * 2654435761u + uint32_t(track) * 40503u + 17u);
    auto& T = P.tracks[track];
    for (auto& s : T.steps) s.resetTrig();
    T.length = uint8_t(16 * bars);
    T.scale = seq::kScale1x;
    const char* bar = st.bar[size_t(track)];
    const float scale = 0.25f + 1.5f * d;

    std::array<bool, 16> first {};      // bar 1's choices, which later bars mostly keep
    std::array<int, 16> firstVel {};
    for (int b = 0; b < bars; ++b)
        for (int k = 0; k < 16; ++k) {
            const Cell c = cell(bar[k]);
            if (c.p <= 0.f) continue;
            bool play;
            if (c.core) play = true;
            else if (b > 0 && r.uni() > v * 0.6f) play = first[size_t(k)];   // keep bar 1's choice
            else play = r.uni() < std::min(1.f, c.p * (c.ghost ? (0.4f + 1.2f * d) : scale));
            if (b == 0) first[size_t(k)] = play;
            if (!play) continue;
            int vel = c.vel + int(std::lround(r.bi() * (5.f + 9.f * v)));
            if (b > 0 && !c.core && r.uni() > v * 0.6f && firstVel[size_t(k)] > 0) vel = firstVel[size_t(k)];
            if (b == 0) firstVel[size_t(k)] = vel;
            auto& s = T.steps[b * 16 + k];
            setTrig(s, vel);
            // variation: some of the optional hits only play on some loops
            if (!c.core && r.uni() < v * 0.45f) s.cond = varyCondition(r);
        }

    // variation: a few quiet extras on the busy, light tracks
    if (track == SD || track == RS || track == CH)
        for (int k = 0; k < 16 * bars; ++k) {
            auto& s = T.steps[k];
            if (s.isOn() || r.uni() >= v * 0.07f * (0.5f + d)) continue;
            setTrig(s, 38 + r.below(18));
            s.cond = seq::findCondition("50%");
        }
}

// Writes the whole pattern in a style: every track, its length and swing,
// a fill at the end of longer patterns, and a fill for the Fill button.
inline void stylePattern(seq::Pattern& P, const StyleOptions& o) {
    using namespace detail;
    const auto& st = styles()[size_t(std::clamp(o.style, 0, int(styles().size()) - 1))];
    const int bars = std::clamp(o.bars, 1, 4);
    for (int t = 0; t < NumTracks; ++t) styleTrack(P, t, o);
    P.length = uint8_t(16 * bars);
    P.swing = uint8_t(st.swing);
    Rng r(o.seed ^ 0xF111F111u);
    const float v = std::clamp(o.variation, 0.f, 1.f);
    const int last = (bars - 1) * 16;

    auto put = [&](int track, int k, int vel, uint8_t cond) {
        auto& s = P.tracks[track].steps[last + k];
        if (cond != 0 && s.isOn()) return;   // Fill trigs don't replace the groove
        setTrig(s, vel); s.cond = cond;
    };
    auto clearBeat = [&](int track, int k) { P.tracks[track].steps[last + k].resetTrig(); };

    // a fill that plays while Fill is held: snare and toms in the last beat
    const uint8_t fillCond = seq::findCondition("Fill");
    const int kind = r.below(3);
    if (kind == 0)      { for (int k = 12; k < 16; ++k) put(SD, k, 64 + (k - 12) * 16, fillCond); }
    else if (kind == 1) { put(HT, 12, 100, fillCond); put(HT, 13, 92, fillCond); put(MT, 14, 100, fillCond); put(LT, 15, 110, fillCond); }
    else                { put(SD, 12, 96, fillCond); put(HT, 13, 96, fillCond); put(MT, 14, 100, fillCond); put(LT, 15, 112, fillCond); }

    // longer patterns: a real fill at the end of the last bar, more likely with Variation
    if (bars > 1 && r.uni() < 0.35f + 0.65f * v) {
        for (int k = 12; k < 16; ++k) { clearBeat(CH, k); clearBeat(OH, k); clearBeat(CP, k); }
        const int which = r.below(3);
        for (int k = 12; k < 16; ++k) {
            const int tr = which == 0 ? SD : which == 1 ? (k < 14 ? HT : k == 14 ? MT : LT) : (k % 2 ? SD : (k < 14 ? HT : LT));
            put(tr, k, 70 + (k - 12) * 14, 0);
        }
        if (which == 0) {   // the snare roll speeds up into the next bar
            auto& s = P.tracks[SD].steps[last + 15];
            s.retrig = 1; s.retrigRate = 4; s.retrigLen = 4; s.retrigFade = 20;
        }
        // and a crash to land on
        auto& c = P.tracks[CY].steps[0];
        if (!c.isOn()) { setTrig(c, 105); c.cond = seq::findCondition("Not 1st"); }
    }

    // an open hat cuts the closed hat off, so don't play both on one step
    for (int k = 0; k < 16 * bars; ++k)
        if (P.tracks[OH].steps[k].isOn() && P.tracks[CH].steps[k].isOn()) P.tracks[CH].steps[k].resetTrig();
}

// --------------------------------------------------------------------------
// Euclidean rhythm: `hits` spread as evenly as possible over `steps`, turned
// by `rotate` steps.
inline std::vector<bool> euclid(int hits, int steps, int rotate) {
    steps = std::clamp(steps, 1, seq::MaxSteps);
    hits = std::clamp(hits, 0, steps);
    std::vector<bool> base(static_cast<size_t>(steps)), out(static_cast<size_t>(steps));
    for (int i = 0; i < steps; ++i) base[size_t(i)] = (i * hits) % steps < hits;
    rotate = ((rotate % steps) + steps) % steps;
    for (int i = 0; i < steps; ++i) out[size_t(i)] = base[size_t((i + rotate) % steps)];
    return out;
}

// Applies a Euclidean rhythm to a track. Trigs that stay keep their settings
// and locks; new ones start plain. The track's length becomes `steps`.
inline void applyEuclid(seq::Track& T, int hits, int steps, int rotate) {
    const auto on = euclid(hits, steps, rotate);
    T.length = uint8_t(on.size());
    for (size_t i = 0; i < on.size(); ++i) {
        auto& s = T.steps[i];
        if (on[i] && !s.isOn()) detail::setTrig(s, 100);
        else if (!on[i] && s.isOn()) s.resetTrig();
    }
}

// --------------------------------------------------------------------------
// Mutate: a variation of a track. Strong hits on the beat stay where they are
// (unless Amount is very high); others may move a step, drop out, change
// level or become conditional; a few quiet hits appear. Empty tracks stay empty.
inline void mutate(seq::Track& T, float amount, uint32_t seed) {
    using namespace detail;
    amount = std::clamp(amount, 0.f, 1.f);
    const int len = std::clamp<int>(T.length, 1, seq::MaxSteps);
    int hits = 0;
    for (int k = 0; k < len; ++k) hits += T.steps[k].isOn();
    if (hits == 0 || amount <= 0.f) return;
    Rng r(seed);
    std::vector<bool> moved(size_t(len), false);
    for (int k = 0; k < len; ++k) {
        auto& s = T.steps[k];
        if (!s.isOn() || moved[size_t(k)]) continue;
        const bool anchor = (k % 4 == 0) && s.vel >= 84;
        if (anchor && amount < 0.85f) {
            s.vel = uint8_t(std::clamp(int(s.vel) + int(std::lround(r.bi() * 6.f * amount)), 1, 127));
            continue;
        }
        const float x = r.uni();
        if (x < amount * 0.22f && hits > 1) { s.resetTrig(); --hits; continue; }
        if (x < amount * 0.5f) {
            const int dir = r.uni() < 0.5f ? -1 : 1;
            const int to = ((k + dir * (1 + (r.uni() < 0.3f))) % len + len) % len;
            if (!T.steps[to].isOn()) {
                T.steps[to] = s; s.resetTrig(); moved[size_t(to)] = true;
                continue;
            }
        }
        s.vel = uint8_t(std::clamp(int(s.vel) + int(std::lround(r.bi() * 28.f * amount)), 1, 127));
        if (s.cond == 0 && r.uni() < amount * 0.25f) s.cond = varyCondition(r);
    }
    const float extra = amount * 0.12f * std::min(1.f, float(hits) / float(len) + 0.15f);
    for (int k = 0; k < len; ++k) {
        auto& s = T.steps[k];
        if (s.isOn() || moved[size_t(k)] || r.uni() >= extra) continue;
        setTrig(s, 40 + r.below(40));
        if (r.uni() < 0.5f) s.cond = varyCondition(r);
    }
}

// --------------------------------------------------------------------------
// Humanise: small random changes to level and timing. `tight` tracks (the
// kick) move half as much in time.
inline void humanise(seq::Track& T, float velocity, float timing, uint32_t seed, bool tight = false) {
    detail::Rng r(seed);
    velocity = std::clamp(velocity, 0.f, 1.f); timing = std::clamp(timing, 0.f, 1.f);
    const int len = std::clamp<int>(T.length, 1, seq::MaxSteps);
    for (int k = 0; k < len; ++k) {
        auto& s = T.steps[k];
        if (!s.isOn()) continue;
        s.vel = uint8_t(std::clamp(int(s.vel) + int(std::lround(r.gauss() * 12.f * velocity)), 1, 127));
        const float spread = 7.f * timing * (tight ? 0.5f : 1.f);
        s.micro = int8_t(std::clamp(int(s.micro) + int(std::lround(r.bi() * spread)), -23, 23));
    }
}

} // namespace gen

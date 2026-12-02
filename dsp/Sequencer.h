#pragma once
// Step sequencer modelled on Elektron's.
//
//   16 patterns, each with one track per sound.
//   Per track: length 1..64 steps, speed (scale) 1/8x..2x.
//   Per step (trig): velocity, micro timing (+/-23/384 of a bar, as on Elektron
//   boxes), trig condition, retrig (rate, length, velocity fade), parameter locks.
//   Per pattern: swing 50..80%, pattern length (when a queued pattern change happens).
//
// Timing is stateless with respect to song position: each block asks "which
// trigs fall between these two beat positions?", so DAW loops and jumps just work.
// Conditions keep a small amount of state per track (loop counter, last result).
//
// No JUCE here: the plugin and the offline renderer share this file.

#include "Common.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace seq {

constexpr int MaxTracks = 16, MaxSteps = 64, NumPatterns = 16, MaxParams = drums::kMaxSoundParams;   // 64 since v0.38 (32 before)

// --------------------------------------------------------------------------
// Trig conditions (the Elektron set)
enum class CondType : uint8_t { None, Fill, NotFill, Pre, NotPre, Nei, NotNei, First, NotFirst, Prob, AB };

struct Condition {
    CondType type;
    int a = 0, b = 0;
    float prob = 1.f;
    std::string label;
};

inline const std::vector<Condition>& conditions() {
    static const std::vector<Condition> list = [] {
        std::vector<Condition> v;
        v.push_back({ CondType::None, 0, 0, 1.f, "None" });
        v.push_back({ CondType::Fill, 0, 0, 1.f, "Fill" });
        v.push_back({ CondType::NotFill, 0, 0, 1.f, "Not Fill" });
        v.push_back({ CondType::Pre, 0, 0, 1.f, "Pre" });
        v.push_back({ CondType::NotPre, 0, 0, 1.f, "Not Pre" });
        v.push_back({ CondType::Nei, 0, 0, 1.f, "Nei" });
        v.push_back({ CondType::NotNei, 0, 0, 1.f, "Not Nei" });
        v.push_back({ CondType::First, 0, 0, 1.f, "1st" });
        v.push_back({ CondType::NotFirst, 0, 0, 1.f, "Not 1st" });
        for (int p : { 1, 2, 4, 6, 9, 13, 19, 25, 33, 41, 50, 59, 67, 75, 81, 87, 91, 94, 96, 98, 99 })
            v.push_back({ CondType::Prob, 0, 0, p / 100.f, std::to_string(p) + "%" });
        for (int b = 2; b <= 8; ++b)
            for (int a = 1; a <= b; ++a)
                v.push_back({ CondType::AB, a, b, 1.f, std::to_string(a) + ":" + std::to_string(b) });
        return v;
    }();
    return list;
}

inline uint8_t findCondition(const std::string& label) {
    const auto& c = conditions();
    for (size_t i = 0; i < c.size(); ++i) if (c[i].label == label) return static_cast<uint8_t>(i);
    return 0;
}

// --------------------------------------------------------------------------
struct Choice { const char* label; double value; };

// Retrig rate, in steps (a step is a 16th at 1x speed).
inline const std::array<Choice, 8>& retrigRates() {
    static const std::array<Choice, 8> r {{ { "1/8", 2.0 }, { "1/12", 4.0 / 3.0 }, { "1/16", 1.0 }, { "1/24", 2.0 / 3.0 },
                                            { "1/32", 0.5 }, { "1/48", 1.0 / 3.0 }, { "1/64", 0.25 }, { "1/96", 1.0 / 6.0 } }};
    return r;
}

// Track speed multiplier.
inline const std::array<Choice, 7>& scales() {
    static const std::array<Choice, 7> s {{ { "1/8x", 0.125 }, { "1/4x", 0.25 }, { "1/2x", 0.5 }, { "3/4x", 0.75 },
                                            { "1x", 1.0 }, { "3/2x", 1.5 }, { "2x", 2.0 } }};
    return s;
}
constexpr uint8_t kScale1x = 4;

// --------------------------------------------------------------------------
// Pattern data: plain fixed-size structs, so it can be saved as bytes and read
// by the audio thread without allocation.
// The structs are templates on the number of lockable params per sound, so
// older saved layouts can be read and converted (see upgrade() below).
// A step's chord (v0.29): up to five more notes, in semitones from the step's
// own note (0: none), kept in order. Older layouts have no room for one.
constexpr int MaxChordNotes = 5;   // the same as drums::MaxStepChord
template <int NC> struct ChordNotes {
    int8_t chord[NC] {};
    int chordSize() const { int n = 0; for (auto c : chord) n += c != 0 ? 1 : 0; return n; }
    void clearChord() { for (auto& c : chord) c = 0; }
};
template <class T, class = void> struct requiresChord : std::false_type {};
template <class T> struct requiresChord<T, std::void_t<decltype(std::declval<T>().chord)>> : std::true_type {};
template <> struct ChordNotes<0> {
    int chordSize() const { return 0; }
    void clearChord() {}
};

template <int NP, int NC = MaxChordNotes>
struct StepT : ChordNotes<NC> {
    uint8_t on = 0;             // bit 0: trig on; bit 1: accent; bit 2: tie (v0.28)
    uint8_t vel = 100;          // 1..127
    int8_t  micro = 0;          // -23..+23, in 1/384ths of a bar (24 per step)
    uint8_t cond = 0;           // index into conditions()
    uint8_t retrig = 0;         // 0 = off
    uint8_t retrigRate = 4;     // index into retrigRates() (1/32)
    uint8_t retrigLen = 4;      // in quarter steps: 1..64 = 0.25..16 steps
    int8_t  retrigFade = 0;     // -100..+100 % velocity change across the retrig
    float   locks[NP];          // kUnlocked where not locked

    StepT() { clearLocks(); }
    void clearLocks() { for (auto& l : locks) l = drums::kUnlocked; }
    bool accent() const { return (on & 2) != 0; }
    void setAccent(bool a) { on = uint8_t(a ? (on | 2) : (on & ~2)); }
    // a tied trig carries the note before it on: on a keyboard machine it plays
    // legato, moving to its note without starting the sound again (v0.28)
    bool tie() const { return (on & 4) != 0; }
    void setTie(bool t) { on = uint8_t(t ? (on | 4) : (on & ~4)); }
    bool hasLocks() const { for (float l : locks) if (drums::isLocked(l)) return true; return false; }
    void resetTrig() { const StepT d; *this = d; }
    bool isOn() const { return (on & 1) != 0; }
};

template <int NP, int NC = MaxChordNotes>
struct TrackT {
    uint8_t length = 16;        // 1..64
    uint8_t scale = kScale1x;
    StepT<NP, NC> steps[MaxSteps];
};

template <int NP, int NC = MaxChordNotes>
struct PatternT {
    TrackT<NP, NC> tracks[MaxTracks];
    uint8_t length = 16;        // pattern length: queued pattern changes happen at its end
    uint8_t swing = 50;         // 50..80 %
};

template <int NP, uint32_t Magic, uint32_t Version, int NC = MaxChordNotes>
struct StateT {
    static constexpr uint32_t kMagic = Magic;
    uint32_t magic = kMagic;
    uint32_t version = Version;
    PatternT<NP, NC> patterns[NumPatterns];
    uint8_t mutes[MaxTracks] {};    // per track: bit 0 mute, bit 1 solo

    bool muted(int t) const { return (mutes[t] & 1) != 0; }
    bool soloed(int t) const { return (mutes[t] & 2) != 0; }
    void setMuted(int t, bool m) { mutes[t] = uint8_t(m ? (mutes[t] | 1) : (mutes[t] & ~1)); }
    void setSoloed(int t, bool s) { mutes[t] = uint8_t(s ? (mutes[t] | 2) : (mutes[t] & ~2)); }
    bool anySolo() const { for (auto m : mutes) if (m & 2) return true; return false; }
    // Whether a track's trigs play: while anything is soloed, only soloed tracks play.
    bool audible(int t) const { return anySolo() ? soloed(t) : !muted(t); }
};

// How many steps at 1x a track takes to play through once, at its speed.
template <class TrackType>
inline int trackSpan(const TrackType& T) {
    const double sc = scales()[std::min<size_t>(T.scale, scales().size() - 1)].value;
    return int(std::ceil(std::clamp<int>(T.length, 1, MaxSteps) / sc - 1e-9));
}

// Lengthening a track past the pattern length takes the pattern length with it
// (up to 64), so song rows and queued changes wait for the whole track. A
// shorter pattern length set on purpose afterwards is kept.
template <class PatternType>
inline void fitPatternLength(PatternType& P, int t) {
    const int span = std::min(trackSpan(P.tracks[t]), MaxSteps);
    if (span > P.length) P.length = uint8_t(span);
}

// The longest track with any trigs, in steps at 1x (up to 64). Longer than
// the pattern length, a song row or a pattern change cuts that track short.
template <class PatternType>
inline int longestSpan(const PatternType& P) {
    int m = 0;
    for (const auto& T : P.tracks) {
        const int len = std::clamp<int>(T.length, 1, MaxSteps);
        bool any = false;
        for (int k = 0; k < len && !any; ++k) any = T.steps[size_t(k)].isOn();
        if (any) m = std::max(m, trackSpan(T));
    }
    return std::min(m, MaxSteps);
}
template <class PatternType>
inline bool cutShort(const PatternType& P) { return longestSpan(P) > P.length; }

// Current format (v0.38): 64 lockable params per sound (the first eight are
// the machine knobs, stored 0..1, then the common knobs) and a chord per step.
using Step    = StepT<MaxParams>;
using Track   = TrackT<MaxParams>;
using Pattern = PatternT<MaxParams>;
using State   = StateT<MaxParams, 0x44535136u /* "DSQ6" */, 6>;

namespace legacy {
// v0.3 and v0.4: 24 lockable params per sound, each sound's own knobs first.
using StateV2 = StateT<24, 0x44535132u /* "DSQ2" */, 2, 0>;
// v0.5 and v0.6: 32 params, but each sound's own knobs (in real units) first,
// then the common knobs.
using StateV3 = StateT<32, 0x44535133u /* "DSQ3" */, 3, 0>;
// v0.7 to v0.28: 32 params, without chords. The same size as StateV3.
using StateV4 = StateT<32, 0x44535134u /* "DSQ4" */, 4, 0>;
// v0.29 to v0.37: 32 params, with chords.
using StateV5 = StateT<32, 0x44535135u /* "DSQ5" */, 5>;
}

template <class A, class B> inline void copyChord(const A& a, B& b) {
    if constexpr (requiresChord<A>::value && requiresChord<B>::value)
        for (int i = 0; i < MaxChordNotes; ++i) b.chord[i] = a.chord[i];
}

// Convert an older layout. New params were added at the end of each sound's
// list, so existing lock indices keep their meaning; the new slots start unlocked.
template <class Old>
inline void upgrade(const Old& in, State& out) {
    for (int p = 0; p < NumPatterns; ++p) {
        auto& P = out.patterns[p]; const auto& O = in.patterns[p];
        P.length = O.length; P.swing = O.swing;
        for (int t = 0; t < MaxTracks; ++t) {
            auto& T = P.tracks[t]; const auto& OT = O.tracks[t];
            T.length = OT.length; T.scale = OT.scale;
            for (int k = 0; k < MaxSteps; ++k) {
                auto& S = T.steps[k]; const auto& OS = OT.steps[k];
                S.on = OS.on; S.vel = OS.vel; S.micro = OS.micro; S.cond = OS.cond;
                S.retrig = OS.retrig; S.retrigRate = OS.retrigRate; S.retrigLen = OS.retrigLen; S.retrigFade = OS.retrigFade;
                S.clearLocks(); S.clearChord();
                constexpr int n = int(sizeof(OS.locks) / sizeof(float)) < MaxParams ? int(sizeof(OS.locks) / sizeof(float)) : MaxParams;
                for (int i = 0; i < n; ++i) S.locks[i] = OS.locks[i];
                copyChord(OS, S);   // a layout with chords (v0.29 on): keep them
            }
        }
    }
    std::copy(std::begin(in.mutes), std::end(in.mutes), std::begin(out.mutes));
}

// --------------------------------------------------------------------------
// Song: a list of rows played in order. Each row plays one pattern a number of
// times, with its own track mutes. The song's position comes from the song
// position (bar 1 of the DAW is the start of row 1), so jumping around in the
// DAW lands in the right row.
struct SongRow {
    uint8_t pattern = 0;     // 0..15
    uint8_t repeats = 1;     // 1..64
    uint16_t mutes = 0;      // bit per track: muted in this row
};

struct Song {
    static constexpr int MaxRows = 128;
    SongRow rows[MaxRows] {};
    int numRows = 0;
    bool enabled = false;    // song mode on: patterns follow the song
    bool loop = true;        // after the last row, start again (off: silence)
};

// --------------------------------------------------------------------------
struct Event {
    int offset;          // sample offset in the block
    int track;
    float vel;           // 0..1
    const Step* step;    // for parameter locks (nullptr = none)
    bool accent = false;
};

class Engine {
public:
    Engine() : st(std::make_unique<State>()) {
        candidates.reserve(1024);
        for (auto& p : playhead) p.store(-1);
        for (auto& p : playPos) p.store(-1.f);
        for (auto& p : stepsPerSample) p.store(0.f);
    }

    State& state() { return *st; }
    const State& state() const { return *st; }
    Song& song() { return *sg; }
    const Song& song() const { return *sg; }

    // Length of a song row in steps (16ths at 1x), and where each row starts.
    int rowSteps(const SongRow& r) const {
        return std::max<int>(1, st->patterns[std::min<int>(r.pattern, NumPatterns - 1)].length) * std::clamp<int>(r.repeats, 1, 64);
    }
    int64_t songSteps() const { int64_t t = 0; for (int i = 0; i < sg->numRows; ++i) t += rowSteps(sg->rows[i]); return t; }
    int64_t rowStart(int row) const { int64_t t = 0; for (int i = 0; i < row && i < sg->numRows; ++i) t += rowSteps(sg->rows[i]); return t; }
    bool songActive() const { return sg->enabled && sg->numRows > 0; }

    std::atomic<int> songRow { -1 };      // row playing (-1: none)
    std::atomic<int> songRepeat { 0 };    // which repeat of that row

    void setNumTracks(int n) { numTracks = std::clamp(n, 1, MaxTracks); }

    std::atomic<int> current { 0 };   // playing (and edited) pattern
    std::atomic<int> queued { -1 };   // pattern waiting for the end of the current one
    std::atomic<bool> fill { false };
    std::array<std::atomic<int>, MaxTracks> playhead;   // step under the playhead, -1 when stopped
    // where each track's playhead is, in steps (with the fraction), at the end
    // of the last block, and how far it moves per sample: live recording (v0.28)
    std::array<std::atomic<float>, MaxTracks> playPos;
    std::array<std::atomic<float>, MaxTracks> stepsPerSample;

    // Call when the transport starts.
    void start(double ppq) {
        for (auto& r : rt) r = Runtime {};
        applyQueued();
        patOrigin = 0.0;   // patterns line up with bar 1
        lastMasterIter = masterIter(ppq * 4.0);
        lastSongRow = -2;
    }

    void stop() { for (auto& p : playhead) p.store(-1); for (auto& p : playPos) p.store(-1.f); songRow.store(-1); lastSongRow = -2; }
    // Trig conditions (1st, A:B, Pre...) count again from here, as if Play had just been pressed.
    void restartConditions() { resetCounters(); }

    // Fill `out` with trigs for a block of n samples starting at beat position ppq0.
    // ppqPerSample = tempo / 60 / sampleRate. Events are sorted by offset.
    //
    // A pattern change (queued, or the next song row) lands exactly on its
    // boundary: the outgoing pattern plays its trigs up to the boundary and the
    // incoming one from it, even when the boundary falls between two samples.
    // (Before v0.20 the outgoing pattern's span was rounded up to the next
    // sample, so it took the incoming pattern's first trig: at most tempos the
    // new pattern's downbeat played the old pattern's step 1 instead.)
    void process(double ppq0, double ppqPerSample, int n, std::vector<Event>& out) {
        if (n <= 0) return;
        if (songActive()) { processSong(ppq0, ppqPerSample, n, out); return; }
        if (lastSongRow != -2) { songRow.store(-1); lastSongRow = -2; patOrigin = 0.0; }
        const double ppq1 = ppq0 + ppqPerSample * n;
        const double g0 = ppq0 * 4.0;
        if (g0 < patOrigin - 1e-6) { patOrigin = 0.0; lastMasterIter = masterIter(g0); }   // the DAW jumped back
        if (queued.load() >= 0) {
            // Apply a queued pattern at the end of the current pattern. The new
            // pattern starts from its first step there.
            const int M = std::max<int>(1, st->patterns[current.load()].length);
            if (masterIter(g0) != lastMasterIter) {   // the boundary was the end of the last block
                patOrigin += double(masterIter(g0)) * M;
                applyQueued(); resetCounters();
                lastMasterIter = 0;
            } else {
                const double boundaryPpq = (patOrigin + double(masterIter(g0) + 1) * M) / 4.0;
                if (boundaryPpq < ppq1) {
                    setFrame();
                    generate(ppq0, boundaryPpq, ppq0, ppqPerSample, n, out);
                    patOrigin = boundaryPpq * 4.0;
                    applyQueued(); resetCounters();
                    setFrame();
                    generate(boundaryPpq, ppq1, ppq0, ppqPerSample, n, out);
                    lastMasterIter = masterIter((ppq1 - ppqPerSample) * 4.0);
                    return;
                }
            }
        }
        setFrame();
        generate(ppq0, ppq1, ppq0, ppqPerSample, n, out);
        // bar position of this block's last sample (not its end point, which may
        // already be the first sample of the next pattern loop)
        lastMasterIter = masterIter((ppq1 - ppqPerSample) * 4.0);
    }

private:
    // Where in the song a step position g (16ths from the start) is: the row,
    // the row's start, and its end. Returns false past the end of an unlooped
    // song (or before its start).
    bool locate(double g, int& row, double& start, double& end) const {
        const int64_t total = songSteps();
        if (total <= 0 || g < 0.0) return false;
        double base = 0.0, gm = g;
        if (sg->loop) { const double cycles = std::floor(g / double(total)); base = cycles * double(total); gm = g - base; }
        else if (g >= double(total)) return false;
        double s = 0.0;
        for (int i = 0; i < sg->numRows; ++i) {
            const double len = rowSteps(sg->rows[i]);
            if (gm < s + len || i == sg->numRows - 1) { row = i; start = base + s; end = base + s + len; return true; }
            s += len;
        }
        return false;
    }

    void processSong(double ppq0, double pps, int n, std::vector<Event>& out) {
        queued.store(-1);
        const double ppq1 = ppq0 + pps * n;
        double t = ppq0;          // where this block's next span starts (a row change may fall between samples)
        while (t < ppq1) {
            const double g = t * 4.0;
            int row = -1; double start = 0.0, end = 0.0;
            if (!locate(g + 1e-9, row, start, end)) {
                for (auto& p : playhead) p.store(-1);
                songRow.store(-1); lastSongRow = -1;
                if (g < 0.0) { t = 0.0; continue; }   // a count-in: the song starts on bar 1, maybe inside this block
                return;                                // past the end of an unlooped song
            }
            const SongRow& r = sg->rows[row];
            if (row != lastSongRow || start != lastRowStart) {
                current.store(std::min<int>(r.pattern, NumPatterns - 1));
                resetCounters();
                lastSongRow = row; lastRowStart = start;
                songRow.store(row);
            }
            const int plen = std::max<int>(1, st->patterns[current.load()].length);
            songRepeat.store(int(std::floor((g - start) / plen)));
            rowOrigin = start; rowMutes = r.mutes; minK = 0; endStep = end - start;
            const double spanEnd = std::min(ppq1, end / 4.0);   // the row's end, or the block's
            generate(t, spanEnd, ppq0, pps, n, out);
            t = spanEnd;
        }
    }

    struct Runtime {
        int64_t lastIter = std::numeric_limits<int64_t>::min();
        int count = 0;            // loops of this track since start (for 1st and A:B)
        bool lastCond = false;    // result of the last evaluated condition (for Pre / Nei)
        int64_t cacheK = std::numeric_limits<int64_t>::min();
        bool cacheOk = false;     // condition result for trig cacheK (shared by its retrigs)
    };

    struct Cand { int offset; int track; int64_t k; int j; int count; const Step* step; };

    static int64_t floorDiv(int64_t a, int64_t b) { int64_t q = a / b; if ((a % b != 0) && ((a < 0) != (b < 0))) --q; return q; }
    static int64_t mod(int64_t a, int64_t b) { int64_t m = a % b; return m < 0 ? m + b : m; }

    int64_t masterIter(double g) const {
        const int M = std::max<int>(1, st->patterns[current.load()].length);
        return static_cast<int64_t>(std::floor((g - patOrigin) / M));
    }

    void applyQueued() {
        const int q = queued.exchange(-1);
        if (q >= 0 && q < NumPatterns) current.store(q);
    }
    void resetCounters() { for (auto& r : rt) r = Runtime {}; }

    float rand01() { return rng.uni(); }

    bool evaluate(int t, const Step& s, int64_t k, int len) {
        Runtime& r = rt[size_t(t)];
        const int64_t iter = floorDiv(k, len);
        if (r.lastIter == std::numeric_limits<int64_t>::min()) { r.lastIter = iter; r.count = 0; }
        else if (iter != r.lastIter) { r.lastIter = iter; ++r.count; }

        const auto& c = conditions()[s.cond < conditions().size() ? s.cond : 0];
        bool res = true;
        switch (c.type) {
            case CondType::None:     return true;
            case CondType::Pre:      return r.lastCond;
            case CondType::NotPre:   return !r.lastCond;
            case CondType::Nei:      return t > 0 ? rt[size_t(t - 1)].lastCond : false;
            case CondType::NotNei:   return t > 0 ? !rt[size_t(t - 1)].lastCond : true;
            case CondType::Fill:     res = fill.load(); break;
            case CondType::NotFill:  res = !fill.load(); break;
            case CondType::First:    res = r.count == 0; break;
            case CondType::NotFirst: res = r.count != 0; break;
            case CondType::Prob:     res = rand01() < c.prob; break;
            case CondType::AB:       res = (r.count % c.b) == c.a - 1; break;
        }
        r.lastCond = res;
        return res;
    }

    // outside song mode, the step numbering starts where the playing pattern started
    void setFrame() {
        rowOrigin = patOrigin; rowMutes = 0; minK = patOrigin > 0.0 ? 0 : std::numeric_limits<int64_t>::min();
        endStep = std::numeric_limits<double>::infinity();
        if (queued.load() >= 0) {   // a change is waiting: the playing pattern ends at its next boundary
            const int M = std::max<int>(1, st->patterns[current.load()].length);
            endStep = double(lastMasterIter + 1) * M;
        }
    }

    // The current pattern's trigs from fromPpq up to (not including) toPpq, at
    // sample offsets in a block of n samples that starts at blockPpq. A trig
    // goes on the sample at or before it.
    void generate(double fromPpq, double toPpq, double blockPpq, double ppqPerSample, int n, std::vector<Event>& out) {
        if (n <= 0 || toPpq <= fromPpq) return;
        const Pattern& P = st->patterns[current.load()];
        const double swingDelay = 2.0 * std::clamp<int>(P.swing, 50, 80) / 100.0 - 1.0;
        candidates.clear();
        const bool solo = st->anySolo();

        for (int t = 0; t < numTracks; ++t) {
            const Track& T = P.tracks[t];
            const int len = std::clamp<int>(T.length, 1, MaxSteps);
            const double sc = scales()[std::min<size_t>(T.scale, scales().size() - 1)].value;
            const double a = (fromPpq * 4.0 - rowOrigin) * sc;
            const double b = (toPpq * 4.0 - rowOrigin) * sc;
            const double perSample = ppqPerSample * 4.0 * sc;
            const double a0 = (blockPpq * 4.0 - rowOrigin) * sc;   // the block's first sample
            // sample offset of a trig at step position x (a hair of rounding slack, so a
            // trig exactly on a sample isn't pushed to the one before)
            auto at = [&](double x) { return int(std::floor((x - a0) / perSample + 1e-7)); };
            playhead[size_t(t)].store(static_cast<int>(mod(static_cast<int64_t>(std::floor(b - 1e-9)), len)));
            playPos[size_t(t)].store(float(b - double(len) * std::floor(b / double(len))));
            stepsPerSample[size_t(t)].store(float(perSample));
            if (solo ? !st->soloed(t) : (st->muted(t) || ((rowMutes >> t) & 1))) continue;

            const int64_t kFirst = std::max(minK, static_cast<int64_t>(std::floor(a)) - 17);   // retrigs reach back up to 16 steps
            const int64_t kLast  = static_cast<int64_t>(std::ceil(b)) + 1;      // micro timing reaches back 1 step
            for (int64_t k = kFirst; k <= kLast; ++k) {
                const Step& s = T.steps[mod(k, len)];
                if (!s.isOn()) continue;
                if (double(k) >= endStep * sc - 1e-9) continue;   // a step after the row (or the pattern, before a change) ends
                double tk = double(k) + ((k & 1) ? swingDelay : 0.0) + s.micro / 24.0;
                // step 1 nudged early, where nothing came before it (Play, a song row or a
                // pattern change): it plays on the downbeat rather than not at all
                if (k == 0 && tk < 0.0) tk = 0.0;
                if (!s.retrig) {
                    if (tk >= a && tk < b) push(t, k, 0, 1, &s, at(tk), n);
                } else {
                    const double rate = retrigRates()[std::min<size_t>(s.retrigRate, retrigRates().size() - 1)].value;
                    const double L = std::clamp<int>(s.retrigLen, 1, 64) / 4.0;
                    const int count = std::max(1, int(std::ceil(L / rate - 1e-9)));
                    for (int j = 0; j < count; ++j) {
                        const double tj = tk + j * rate;
                        if (tj >= b) break;
                        if (tj >= a) push(t, k, j, count, &s, at(tj), n);
                    }
                }
            }
        }

        // Evaluate in time order (then track order) so Pre/Nei see the right history.
        std::sort(candidates.begin(), candidates.end(), [](const Cand& x, const Cand& y) {
            return x.offset != y.offset ? x.offset < y.offset : x.track < y.track; });

        for (const auto& c : candidates) {
            Runtime& r = rt[size_t(c.track)];
            const int len = std::clamp<int>(P.tracks[c.track].length, 1, MaxSteps);
            bool ok;
            if (c.k == r.cacheK) ok = r.cacheOk;
            else { ok = evaluate(c.track, *c.step, c.k, len); r.cacheK = c.k; r.cacheOk = ok; }
            if (!ok) continue;
            float v = c.step->vel / 127.f;
            if (c.count > 1) v *= 1.f + (c.step->retrigFade / 100.f) * (float(c.j) / float(c.count - 1));
            v = std::clamp(v, 0.f, 1.f);
            if (v <= 0.f) continue;
            if (out.size() < out.capacity())
                out.push_back({ c.offset, c.track, v, c.step, c.step->accent() });   // retrigs keep the trig's locks and accent
        }
    }

    void push(int t, int64_t k, int j, int count, const Step* s, int off, int n) {
        off = std::clamp(off, 0, n - 1);
        if (candidates.size() < candidates.capacity()) candidates.push_back({ off, t, k, j, count, s });
    }

    std::unique_ptr<State> st;
    std::unique_ptr<Song> sg = std::make_unique<Song>();
    double rowOrigin = 0.0;        // where step numbering starts (in steps): the song row, or the pattern
    double patOrigin = 0.0;        // outside song mode: where the playing pattern started (in steps)
    uint16_t rowMutes = 0;         // song mode: the row's mutes
    double endStep = std::numeric_limits<double>::infinity();   // steps (at 1x) from rowOrigin to where this frame ends
    int64_t minK = std::numeric_limits<int64_t>::min();   // song mode: no trigs from before the row
    int lastSongRow = -2;          // -2: not in song mode
    double lastRowStart = -1.0;
    int numTracks = 11;
    std::array<Runtime, MaxTracks> rt {};
    std::vector<Cand> candidates;
    drums::Rng rng { 0xA5A5A5u };
    int64_t lastMasterIter = 0;
};

} // namespace seq

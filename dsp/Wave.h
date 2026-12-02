#pragma once
// Wave (v0.37): a wavetable synth. Eight notes, each one wavetable oscillator
// (Position picks the frame, Scan sweeps through the table from each note's
// start, Jitter starts each note somewhere a little different), one warp of
// the cycle (Bend, Sync, Pulse, Mirror, Phase, Crush), a sine sub an octave or
// two down and noise, then a high-pass and a resonant low-pass with its own
// envelope. Frames are read Smooth (blended), Stepped (jumping from frame to
// frame at the start of a cycle, as the early wavetable machines did) or
// Vintage (stepped, coarse and aliased on purpose). With Hit on, every note is
// a one-shot that decays over Release, and Pitch Env drops it from above: kicks,
// toms, zaps and glitch hats. Off, it plays notes and chords held for Hold.

#include "Cores.h"
#include "Svf.h"
#include "WaveTable.h"
#include <array>
#include <cmath>

namespace drums {

enum WaveMode { WaveSmooth, WaveStepped, WaveVintage, NumWaveModes };
enum WaveWarp { WarpBend, WarpSync, WarpPulse, WarpMirror, WarpPhase, WarpCrush, NumWaveWarps };

// The track settings (bassParams' Wave part), set by the voice every sample.
struct WaveSettings {
    const WaveTable* table = nullptr;   // the table to play (never null in use)
    int mode = WaveSmooth;
    int warp = WarpBend;
    float scanMs = 300.f;      // how long Scan's sweep takes
    float jitter = 0.f;        // 0..1: each note's random start in the table
    float sub = 0.f;           // sine sub level
    int subOct = 0;            // 0 one octave down, 1 two
    float noise = 0.f;
    float attackMs = 2.f;
    float hp = 20.f;           // Hz
    float fenv = 0.f;          // filter envelope, -1..1 (+-5 octaves)
    float fdecay = 400.f;      // ms
    float pitch = 0.f;         // Pitch Env: semitones it starts above (or below) the note
    float pdecay = 60.f;       // ms
    bool hit = false;          // one-shots that decay over Release
    float vib = 0.f;           // vibrato depth (0..1: up to 35 cents)
    float bendRange = 2.f;     // semitones
};

struct WaveCore : CoreBase {
    enum { Note, Position, Warp, Scan, Bright, Res, Hold, Release, NumParams };
    static constexpr bool kInPlace = true;   // a new note joins the ones sounding
    static constexpr int kMaxNotes = 8, kSlots = 10;

    WaveSettings set;            // track settings, from the voice every sample
    float beatSec = 0.5f;        // a beat, for Hold (in steps)
    float bend = 0.f;            // pitch bend, -1..1
    const float* live = nullptr; // the knobs now (0..1): Position, Warp, Bright and Res move ringing notes

    void setSampleRate(double r) {
        fs = r;
        gainC = coeffForTau(0.003, r);
        groupWindow = int64_t(0.006 * r);
        // a harmonic up to here folds back above the audible band, where the decimator takes it
        limit = r >= 150000.0 ? 0.74 : 0.45;
        for (auto& n : notes) n.on = false;
    }

    void start(float v, const float* p, float drift, Rng& rng) {
        resetFade();
        for (auto& n : notes) n.on = false;
        addNote(v, p, drift, rng);
        active = true;
    }
    void retrigger(float v, const float* p, float drift, Rng& rng) { addNote(v, p, drift, rng); }
    void legato(float v, const float* p, float drift) {
        Slot* best = nullptr;
        for (auto& n : notes) if (n.on && !n.dying && !n.released && (!best || n.order > best->order)) best = &n;
        if (!best) { addNote(v, p, drift, noise); return; }
        best->note = std::clamp(std::round(p[Note]), 0.f, 127.f);
        best->key = pendingKey; pendingKey = -1;
    }
    void release() { for (auto& n : notes) if (n.on) n.released = true; }
    void releaseKey(int key) { if (key >= 0) for (auto& n : notes) if (n.on && n.key == key) n.released = true; }
    void setKey(int key) { pendingKey = key; }
    // (holdSteps: the tied trig's own Hold when it has one locked, v0.39; below zero: the note's own again)
    void renewHold(float holdSteps = -1.f) {
        for (auto& n : notes) {
            // a Hold that ran out on this very step (16 steps, tied on at the 16th) carries on too
            if (n.on && !n.dying && n.released && n.key < 0 && n.gateEnd >= 0 && clock - n.gateEnd < int64_t(0.03 * fs)) { n.released = false; n.attacking = true; }
            if (!(n.on && !n.dying && !n.released && n.key < 0)) continue;
            n.gateEnd = -1;
            if (holdSteps >= 0.f) n.holdLen = int64_t(std::max(0.05f, holdSteps) * beatSec * 0.25f * float(fs));
            n.gate = n.holdLen;
        }
    }

    float tick() {
        if (!active) return 0.f;
        const WaveTable* tab = set.table;
        if (!tab || tab->frames < 1) { active = false; return 0.f; }
        ++clock;
        bendNow = std::clamp(bend, -1.f, 1.f) * set.bendRange;
        vibPh += 5.6 / fs; if (vibPh >= 1.0) vibPh -= 1.0;
        const float vibSin = set.vib > 0.f ? sin01(vibPh) : 0.f;

        float sum = 0.f;
        int on = 0;
        for (auto& n : notes) {
            if (!n.on) continue;
            ++on;
            // a trig's note is held for Hold (with Hit off); a key's until it's let go
            if (!set.hit && !n.released && n.key < 0 && n.gate >= 0 && --n.gate <= 0) { n.released = true; n.gateEnd = clock; }
            if (n.attacking) {
                n.aEnv = 1.02f + n.atkC * (n.aEnv - 1.02f);
                if (n.aEnv >= 1.f) { n.aEnv = 1.f; n.attacking = false; }
            } else if (set.hit || n.released) n.aEnv *= n.relC;
            n.fEnv *= n.fDecC;
            n.scanEnv *= n.scanC;
            n.pEnv *= n.pDecC;

            if (--n.ctl <= 0) {   // every 16 samples from the note's start (so every hit is the same)
                n.ctl = 16;
                const float cents = n.drift + set.vib * 35.f * vibSin + bendNow * 100.f + 100.f * set.pitch * n.pEnv;
                const float hz = 440.f * std::exp2((n.note - 69.f) / 12.f + cents / 1200.f) * pitchMul;
                n.inc = double(hz) / fs;
                float pos = n.posP, warp = n.warpP, b = n.brightP, res = n.resP;
                if (live) {   // the knobs moved since the trig: by as much
                    pos += live[Position] - n.posRef; warp += live[Warp] - n.warpRef;
                    b += live[Bright] - n.brightRef; res += live[Res] - n.resRef;
                }
                n.warp = std::clamp(warp, 0.f, 1.f);
                const float at = std::clamp(pos + n.scan * n.scanEnv + n.jit, 0.f, 1.f) * float(tab->frames - 1);
                n.frameNow = at;
                if (set.mode == WaveSmooth) { n.fa = int(at); n.fb = std::min(n.fa + 1, tab->frames - 1); n.ff = at - float(n.fa); }
                // the copy to read: harmonics kept below the limit, at the warp's fastest
                const double speed = n.inc * warpSpeed(set.warp, n.warp);
                // Vintage reads a coarse copy (256 points or fewer) without smoothing: its stair steps are the grain
                n.level = set.mode == WaveVintage ? std::max(3, WaveTable::levelFor(speed * 0.5, limit)) : WaveTable::levelFor(speed, limit);
                const float cut = std::clamp(50.f * std::exp2(8.6f * std::clamp(b, 0.f, 1.f) + n.brightOct + set.fenv * 5.f * n.fEnv),
                                             30.f, std::min(20000.f, 0.45f * float(fs)));
                const float r = 0.93f * std::clamp(res, 0.f, 1.f);
                n.lp.set(cut, r);
                n.hp.set(std::clamp(set.hp, 20.f, 4000.f), 0.35f * r);
            }

            // the cycle: a new one picks up the frame now, in the stepped modes
            n.ph += n.inc;
            if (n.ph >= 1.0) {
                n.ph -= 1.0;
                if (set.mode != WaveSmooth) { n.fa = n.fb = int(std::lround(n.frameNow)); n.ff = 0.f; }
            }
            n.subPh += n.inc * (set.subOct ? 0.25 : 0.5); if (n.subPh >= 1.0) n.subPh -= 1.0;

            float x = osc(*tab, n);
            if (set.sub > 0.f) x += set.sub * 0.8f * sin01(n.subPh);
            if (set.noise > 0.f) x += set.noise * 0.6f * noise.bi();
            x = n.hp.process(x).hp;
            x = n.lp.process(x).lp;

            n.gain = n.gainTarget + gainC * (n.gain - n.gainTarget);
            float y = x * n.aEnv * n.gain * n.amp;
            if (n.dying) {
                n.fade -= n.fadeStep;
                if (n.fade <= 0.f) { n.on = false; continue; }
                y *= n.fade;
            }
            if ((set.hit || n.released) && !n.attacking && n.aEnv < 1e-4f) { n.on = false; continue; }
            sum += y;
        }
        if (!applyFade(sum)) return 0.f;
        if (on == 0) { active = false; return 0.f; }
        return sum;
    }

    // for tests
    int notesSounding() const { int c = 0; for (auto& n : notes) if (n.on && !n.dying) ++c; return c; }
    float framePlaying() const { for (auto& n : notes) if (n.on && !n.dying) return n.frameNow; return -1.f; }
    int levelPlaying() const { for (auto& n : notes) if (n.on && !n.dying) return n.level; return -1; }

    // how much faster than the note a warp reads the table at its steepest (for the copy to use)
    static double warpSpeed(int warp, float a) {
        switch (warp) {
            case WarpBend:   return 1.0 + 7.0 * a;
            case WarpSync:   return 1.0 + 7.0 * a;
            case WarpPulse:  return 1.0 / std::max(0.05, 1.0 - 0.95 * a);
            case WarpMirror: return a > 0.f ? 2.0 : 1.0;
            case WarpPhase:  return 0.5 / std::max(0.01, 0.5 - 0.49 * a);
            default:         return 1.0;
        }
    }

private:
    struct Slot {
        bool on = false, dying = false, released = false, attacking = true;
        int key = -1, group = 0;
        uint64_t order = 0;
        int64_t born = 0, gate = -1, holdLen = 0, gateEnd = -1;
        float note = 60.f, drift = 0.f;
        double ph = 0.0, inc = 0.0, subPh = 0.0;
        int fa = 0, fb = 0, level = 0;
        float ff = 0.f, frameNow = 0.f, warp = 0.f;
        float posP = 0.f, warpP = 0.f, brightP = 0.5f, resP = 0.f, posRef = 0.f, warpRef = 0.f, brightRef = 0.5f, resRef = 0.f;
        float scan = 0.f, jit = 0.f, brightOct = 0.f;
        float aEnv = 0.f, atkC = 0.f, relC = 0.f, fEnv = 1.f, fDecC = 0.f, scanEnv = 1.f, scanC = 0.f, pEnv = 1.f, pDecC = 0.f;
        float crushHeld = 0.f; int crushCount = 0, ctl = 0;
        float amp = 1.f, gain = 1.f, gainTarget = 1.f, fade = 1.f, fadeStep = 0.f;
        Svf hp, lp;
    };

    // one sample of the table at phase x, for this note's frames and copy
    float read(const WaveTable& t, const Slot& n, double x) const {
        const int lv = n.level, size = t.levelSize[size_t(lv)];
        const double p = x * double(size);
        if (set.mode == WaveVintage) {   // the nearest sample, no smoothing: the early machines' grain
            const int i = std::min(int(p), size - 1);
            return t.frame(lv, n.fa)[i];
        }
        const int i = std::min(int(p), size - 1);
        const float fr = float(p - double(i));
        const float* a = t.frame(lv, n.fa);
        const float va = a[i] + fr * (a[i + 1] - a[i]);
        if (n.fb == n.fa || n.ff <= 0.f) return va;
        const float* b = t.frame(lv, n.fb);
        const float vb = b[i] + fr * (b[i + 1] - b[i]);
        return va + n.ff * (vb - va);
    }

    float osc(const WaveTable& t, Slot& n) {
        const float a = n.warp;
        double x = n.ph;
        float y;
        if (a <= 0.0005f || set.warp == WarpCrush) y = read(t, n, x);
        else switch (set.warp) {
            case WarpBend: {   // an S-curve through the cycle: the middle squeezed, the ends drawn out
                const double k = 1.0 + 7.0 * a;
                x = x < 0.5 ? 0.5 * std::pow(2.0 * x, k) : 1.0 - 0.5 * std::pow(2.0 - 2.0 * x, k);
                y = read(t, n, std::clamp(x, 0.0, 0.999999));
                break;
            }
            case WarpSync: {   // read the table faster and restart it every cycle
                x = x * (1.0 + 7.0 * a); x -= std::floor(x);
                y = read(t, n, x);
                break;
            }
            case WarpPulse: {   // the whole cycle squeezed into the start, then silence
                const double w = 1.0 - 0.95 * a;
                y = x < w ? read(t, n, x / w) : 0.f;
                break;
            }
            case WarpMirror: {   // forwards then backwards, blended in
                const double m = x < 0.5 ? 2.0 * x : 2.0 - 2.0 * x;
                y = (1.f - a) * read(t, n, x) + a * read(t, n, std::min(m, 0.999999));
                break;
            }
            default: {   // Phase: the first half of the cycle read quickly, the second slowly (phase distortion)
                const double d = 0.5 - 0.49 * a;
                x = x < d ? 0.5 * x / d : 0.5 + 0.5 * (x - d) / (1.0 - d);
                y = read(t, n, std::min(x, 0.999999));
                break;
            }
        }
        if (set.warp == WarpCrush && a > 0.0005f) {   // fewer levels and a lower rate, as far as 3 bits and 1/64
            const int holdLen = 1 + int(a * a * 63.f);
            if (++n.crushCount >= holdLen) { n.crushCount = 0; n.crushHeld = y; }
            const float lv = std::exp2(9.f - 6.f * a);
            y = std::round(n.crushHeld * lv) / lv;
        }
        if (set.mode == WaveVintage) y = std::round(y * 127.f) / 127.f;   // 8 bits
        return y;
    }

    void addNote(float v, const float* p, float drift, Rng& rng) {
        v = std::clamp(v, 0.f, 1.f);
        const float pitch = std::clamp(std::round(p[Note]), 0.f, 127.f);
        const int key = pendingKey; pendingKey = -1;
        Slot* n = nullptr;
        for (auto& s : notes)
            if (s.on && !s.dying && s.note == pitch) {
                if (set.hit) { s.dying = true; s.fade = 1.f; s.fadeStep = float(1.0 / (0.003 * fs)); continue; }   // a drum hit starts afresh, the last fading out
                n = &s; break;
            }
        const bool fresh = n == nullptr;
        if (fresh) {
            int sounding = 0; Slot* oldest = nullptr;
            for (auto& s : notes)
                if (s.on && !s.dying) {
                    ++sounding;
                    if (!oldest || (s.released && !oldest->released) || (s.released == oldest->released && s.order < oldest->order)) oldest = &s;
                }
            if (sounding >= kMaxNotes && oldest) { oldest->dying = true; oldest->fade = 1.f; oldest->fadeStep = float(1.0 / (0.006 * fs)); }
            for (auto& s : notes) if (!s.on) { n = &s; break; }
            if (!n) {
                for (auto& s : notes) if (s.dying && (!n || s.fade < n->fade)) n = &s;
                if (!n) n = &notes[0];
            }
            *n = Slot {};
            n->on = true;
            n->note = pitch;
            n->drift = 2.f * std::clamp(drift, 0.f, 1.f) * rng.bi();
            n->hp.setSampleRate(fs); n->lp.setSampleRate(fs);
            n->born = clock;
            n->aEnv = 0.f;
        }
        // drums want every hit the same from the start of the cycle; notes run free
        if (set.hit || fresh) { n->ph = set.hit ? 0.0 : rng.uni(); n->subPh = 0.0; }
        n->key = key;
        n->order = ++orderCount;
        n->released = false;
        n->attacking = true;
        if (set.hit) n->aEnv = 0.f;
        n->posP = std::clamp(p[Position], 0.f, 1.f); n->warpP = std::clamp(p[Warp], 0.f, 1.f);
        n->brightP = std::clamp(p[Bright], 0.f, 1.f); n->resP = std::clamp(p[Res], 0.f, 1.f);
        n->posRef = live ? live[Position] : n->posP; n->warpRef = live ? live[Warp] : n->warpP;
        n->brightRef = live ? live[Bright] : n->brightP; n->resRef = live ? live[Res] : n->resP;
        n->scan = std::clamp(p[Scan], -1.f, 1.f);
        n->jit = set.jitter * rng.bi() * 0.5f;
        n->scanEnv = 1.f; n->scanC = coeffFor60dB(std::max(5.f, set.scanMs), fs);
        n->pEnv = 1.f; n->pDecC = coeffFor60dB(std::max(2.f, set.pdecay), fs);
        n->fEnv = 1.f; n->fDecC = coeffFor60dB(std::max(10.f, set.fdecay), fs);
        n->brightOct = 0.5f * (pitch - 60.f) / 12.f + 1.2f * (v - 0.75f);
        const float atk = std::max(0.f, set.attackMs);
        n->atkC = coeffForTau(atk < 1.f ? 0.0002 : atk * 0.001 / 2.0, fs);
        n->relC = coeffFor60dB(std::max(5.f, p[Release]), fs);
        n->holdLen = int64_t(std::max(0.05f, p[Hold]) * beatSec * 0.25f * float(fs));
        n->gate = key < 0 ? n->holdLen : -1;
        n->amp = (set.hit ? 0.9f : 0.4f) * (0.45f + 0.55f * velAmp(v));   // hits are mostly one note at a time; notes leave room for chords
        // the frame, before the first control tick
        const float at = std::clamp(n->posP + n->scan + n->jit, 0.f, 1.f) * float(set.table ? set.table->frames - 1 : 0);
        n->frameNow = at; n->fa = n->fb = int(std::lround(at)); n->ff = 0.f;
        n->inc = 440.0 * std::exp2((double(pitch) - 69.0) / 12.0) / fs;
        n->level = set.mode == WaveVintage ? std::max(3, WaveTable::levelFor(n->inc * warpSpeed(set.warp, n->warpP) * 0.5, limit))
                                           : WaveTable::levelFor(n->inc * warpSpeed(set.warp, n->warpP), limit);

        // notes started together are a chord: they share the level of one note (louder than one, quieter than all)
        if (clock - groupStart > groupWindow || groupCount == 0) { groupStart = clock; groupCount = 0; ++groupId; }
        if (fresh || n->group != groupId) ++groupCount;
        n->group = groupId;
        const float share = 1.f / std::pow(float(groupCount), 0.4f);
        for (auto& s : notes)
            if (s.on && s.group == groupId) {
                s.gainTarget = share;
                if (clock - s.born < groupWindow) s.gain = share;
            }
        if (fresh) n->gain = n->gainTarget;
    }

    std::array<Slot, kSlots> notes {};
    int pendingKey = -1;
    uint64_t orderCount = 0;
    int64_t clock = 0, groupStart = -1000000, groupWindow = 1000;
    int groupCount = 0, groupId = 0;
    float gainC = 0.9995f, bendNow = 0.f;
    double vibPh = 0.0, limit = 0.74;
};

// For drawing: one sample of a frame (fractional: blended) at phase x (0..1) as the warp reads it,
// from the full copy. Crush is shown as steps across the cycle rather than at a rate.
inline float wavePreview(const WaveTable& t, float frame, int warp, float a, double x) {
    if (t.frames < 1) return 0.f;
    frame = std::clamp(frame, 0.f, float(t.frames - 1));
    const int fa = int(frame), fb = std::min(fa + 1, t.frames - 1);
    const float ff = frame - float(fa);
    auto read = [&](double p) {
        p -= std::floor(p);
        const double q = p * WaveTable::kSize;
        const int i = std::min(int(q), WaveTable::kSize - 1);
        const float r = float(q - i);
        const float* A = t.frame(0, fa); const float* B = t.frame(0, fb);
        const float va = A[i] + r * (A[i + 1] - A[i]), vb = B[i] + r * (B[i + 1] - B[i]);
        return va + ff * (vb - va);
    };
    a = std::clamp(a, 0.f, 1.f);
    if (a <= 0.0005f) return read(x);
    switch (warp) {
        case WarpBend: { const double k = 1.0 + 7.0 * a; return read(x < 0.5 ? 0.5 * std::pow(2.0 * x, k) : 1.0 - 0.5 * std::pow(2.0 - 2.0 * x, k)); }
        case WarpSync: return read(x * (1.0 + 7.0 * a));
        case WarpPulse: { const double w = 1.0 - 0.95 * a; return x < w ? read(x / w) : 0.f; }
        case WarpMirror: { const double m = x < 0.5 ? 2.0 * x : 2.0 - 2.0 * x; return (1.f - a) * read(x) + a * read(std::min(m, 0.999999)); }
        case WarpPhase: { const double d = 0.5 - 0.49 * a; return read(x < d ? 0.5 * x / d : 0.5 + 0.5 * (x - d) / (1.0 - d)); }
        default: {
            const double steps = std::max(6.0, 256.0 / (1.0 + double(a) * a * 63.0));
            const float lv = std::exp2(9.f - 6.f * a);
            return std::round(read(std::floor(x * steps) / steps) * lv) / lv;
        }
    }
}

} // namespace drums

#pragma once
// The Sample machine: plays a loaded sound, with tuning, start and end points
// (End before Start plays backwards), an optional loop, and an
// attack/hold/decay amp envelope.
//
// Runs at the voice's oversampled rate like every other core, so pitching a
// sample up is filtered by the voice's decimator instead of aliasing.

#include "Common.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace drums {

// A loaded sample: mono, at its own sample rate. Immutable once built, and
// shared between the loader, the engine and the interface.
struct SampleData {
    static constexpr int Guard = 4;   // zero frames at each end, for interpolation
    std::vector<float> data;          // Guard + frames + Guard
    double rate = 44100.0;
    int frames = 0;
    float peak = 0.f;

    float at(int i) const { return data[size_t(i + Guard)]; }

    static std::shared_ptr<SampleData> fromMono(const float* x, int n, double rate) {
        auto s = std::make_shared<SampleData>();
        s->rate = rate; s->frames = std::max(0, n);
        s->data.assign(size_t(s->frames + 2 * Guard), 0.f);
        for (int i = 0; i < s->frames; ++i) {
            s->data[size_t(i + Guard)] = x[i];
            s->peak = std::max(s->peak, std::fabs(x[i]));
        }
        return s;
    }
    double seconds() const { return frames / rate; }
};

// The frame nearest to frame (within radius) where the wave crosses zero, so
// a cut there doesn't click (v0.31): of the two frames either side of a
// crossing, the quieter. frame itself if there's no crossing that close.
inline int nearestZeroCrossing(const SampleData& s, int frame, int radius) {
    if (s.frames < 2) return frame;
    frame = std::clamp(frame, 0, s.frames - 1);
    if (std::abs(s.at(frame)) < 1e-6f) return frame;
    for (int d = 0; d <= radius; ++d)
        for (int i : { frame - d, frame + d + 1 }) {
            if (i < 1 || i >= s.frames) continue;
            const float a = s.at(i - 1), b = s.at(i);
            if ((a <= 0.f && b > 0.f) || (a >= 0.f && b < 0.f)) return std::abs(a) < std::abs(b) ? i - 1 : i;
        }
    return frame;
}

// Beat slices of a sample (see Slicer.h).
struct SliceMap {
    static constexpr int MaxSlices = 128;
    std::vector<int> points;   // first frame of each slice, ascending; the first is 0
    int beats = 4;             // how long the whole sample is, in beats
    bool on = false;           // slice mode: Start, End and Loop snap to slices
    bool sync = false;         // play in time with the tempo, moving slices instead of resampling
    // Stretch (melodic loops): the sample handed over is a copy already
    // stretched to a tempo and transposed; the core plays it straight and
    // makes up any difference from the current tempo and Tune by speed
    // (until the next copy arrives).
    bool stretch = false;
    float renderedSemis = 0.f;     // the transposition the copy was made with
    float renderedBeatSec = 0.5f;  // one beat of the copy, in seconds

    int count() const { return int(points.size()); }
    // the slice a frame falls in
    int sliceAt(double frame) const {
        if (points.empty()) return 0;
        const auto it = std::upper_bound(points.begin(), points.end(), int(std::floor(frame + 0.5)));
        return std::max(0, int(it - points.begin()) - 1);
    }
    // where slice k ends (the next slice's start, or the end of the sample)
    int endOf(int k, int frames) const { return k + 1 < count() ? points[size_t(k + 1)] : frames; }
};

struct SampleCore {
    enum { Tune, Fine, Start, End, Loop, Attack, Hold, Decay, NumParams };
    static constexpr float HoldInf = 1999.5f;   // Hold at the top of its range: hold forever

    bool active = false;
    double fs = 192000.0;
    float fade = 1.f, fadeStep = 0.f;
    float pitchMul = 1.f;
    std::shared_ptr<const SampleData> sample;   // set by the voice before start()
    std::shared_ptr<const SliceMap> slices;     // likewise (may be null)
    float beatSec = 0.5f;                       // seconds per beat, set by the voice every sample
    bool stretched = false;                     // playing a stretched copy (see SliceMap::stretch)
    float renderedBeatSec = 0.5f;

    // Sync: slices play in time with the tempo. `u` runs through the loop
    // at the tempo's speed; each slice starts when `u` reaches it and plays
    // at its own speed (Tune), so timing and pitch are independent.
    struct Head { double ph = 0.0, end = 0.0; bool on = false; float gain = 1.f, gStep = 0.f, in = 1.f, inStep = 1.f; };
    bool syncing = false, ended = false;
    std::array<int, SliceMap::MaxSlices> order {};
    int orderN = 0, orderPos = 0, loopOrder = 0;
    double u = 0.0, sliceU = 0.0, sliceLen = 1.0;
    Head cur, old;

    double pos = 0.0, inc = 0.0;
    double startF = 0.0, endF = 0.0, loopF = 0.0;
    bool reverse = false, looping = false;
    float amp = 1.f, env = 0.f, atkStep = 1.f, decCoeff = 0.f;
    int stage = 0;        // 0 attack, 1 hold, 2 decay
    double holdLeft = 0.0;
    bool holdForever = false;
    int declick = 0;      // ticks of fade-out left when the region ends

    void setSampleRate(double r) { fs = r; }
    // a loop held forever moves on to its Decay (a one-shot plays out as it always has)
    void endHold() { if (active && looping && holdForever) { holdForever = false; holdLeft = 0.0; } }
    void beginFade(double seconds) { if (active) fadeStep = float(1.0 / (seconds * fs)); }

    void start(float vel, const float* p, float drift, Rng& rng) {
        active = false;
        if (!sample || sample->frames < 4) return;
        const double n = sample->frames;
        double s = std::clamp(double(p[Start]), 0.0, 1.0) * n;
        double e = std::clamp(double(p[End]), 0.0, 1.0) * n;
        if (std::fabs(e - s) < 1.0) return;            // nothing to play
        reverse = e < s;
        looping = p[Loop] > 0.0025f;
        syncing = false;
        // slice mode, or Sync by moving slices: Start, End and Loop snap to slices
        const SliceMap* m = slices && slices->count() > 0 && (slices->on || (slices->sync && !slices->stretch)) ? slices.get() : nullptr;
        stretched = slices && slices->stretch;
        renderedBeatSec = stretched ? std::max(0.01f, slices->renderedBeatSec) : 0.5f;
        int ks = 0, ke = 0;
        if (m) {
            // slice mode: Start, End and Loop snap to slices
            const int frames = sample->frames;
            ks = m->sliceAt(s);
            if (!reverse) {
                s = m->points[size_t(ks)];
                ke = ks;
                while (ke + 1 < m->count() && m->endOf(ke, frames) < e - 0.5) ++ke;
                e = m->endOf(ke, frames);
            } else {
                s = m->endOf(ks, frames);
                ke = m->sliceAt(e);
                e = m->points[size_t(ke)];
            }
            if (looping) {
                const int kl = std::clamp(m->sliceAt(double(p[Loop]) * n), std::min(ks, ke), std::max(ks, ke));
                loopF = reverse ? m->endOf(kl, frames) : m->points[size_t(kl)];
                loopOrder = std::abs(kl - ks);
            }
            if (m->sync && !m->stretch) {
                syncing = true;
                orderN = 0;
                for (int k = ks; orderN < SliceMap::MaxSlices; k += reverse ? -1 : 1) {
                    order[size_t(orderN++)] = k;
                    if (k == ke) break;
                }
                if (!looping) loopOrder = 0;
            }
        }
        startF = s; endF = e;
        // the loop point sits inside the region; at its minimum the knob is Off
        if (looping && !m) {
            const double lo = std::min(s, e), hi = std::max(s, e);
            loopF = std::clamp(double(p[Loop]) * n, lo, hi);
            if (std::fabs(endF - loopF) < 16.0) loopF = reverse ? endF + 16.0 : endF - 16.0;   // a usable loop
        }
        // a stretched copy is already transposed: only a Tune away from that changes its speed
        const float st = p[Tune] + p[Fine] / 100.f + rng.bi() * 0.06f * drift - (stretched ? slices->renderedSemis : 0.f);
        inc = sample->rate / fs * double(semis(st));
        pos = startF;
        amp = std::pow(std::clamp(vel, 0.f, 1.f), 1.3f) * 0.9f;
        const double atk = std::max(0.0, double(p[Attack])) * 0.001 * fs;
        atkStep = atk < 1.0 ? 1.f : float(1.0 / atk);
        env = atk < 1.0 ? 1.f : 0.f;
        stage = atk < 1.0 ? 1 : 0;
        holdForever = p[Hold] >= HoldInf;
        holdLeft = std::max(0.0, double(p[Hold])) * 0.001 * fs;
        decCoeff = coeffFor60dB(std::max(1.f, p[Decay]), fs);
        declick = -1;
        fade = 1.f; fadeStep = 0.f;
        if (syncing) {
            cur = Head {}; old = Head {};
            ended = false; orderPos = 0; u = 0.0; sliceU = 0.0;
            startSlice(order[0], true);
        }
        active = true;
    }

    void startSlice(int k, bool first) {
        const auto& m = *slices;
        if (cur.on && !first) { old = cur; old.gStep = float(1.0 / (0.003 * fs)); }   // the last slice fades over 3 ms
        cur = Head {};
        cur.ph = m.points[size_t(k)];
        cur.end = m.endOf(k, sample->frames);
        cur.on = cur.end > cur.ph + 1.0;
        cur.in = (first || cur.ph < 1.0) ? 1.f : 0.f;
        cur.inStep = float(1.0 / (0.0003 * fs));
        sliceLen = std::max(1.0, cur.end - cur.ph);
    }

    float readHead(Head& h, double step) {
        if (!h.on) return 0.f;
        float v = read(h.ph);
        const double left = (h.end - h.ph) / step, dl = 0.002 * fs;   // the slice's last 2 ms fade
        if (left < dl) v *= float(std::max(0.0, left / dl));
        if (h.in < 1.f) { v *= h.in; h.in = std::min(1.f, h.in + h.inStep); }
        if (h.gStep > 0.f) { h.gain -= h.gStep; if (h.gain <= 0.f) { h.on = false; return 0.f; } v *= h.gain; }
        h.ph += step;
        if (h.ph >= h.end) h.on = false;
        return v;
    }

    float tickSync() {
        const double step = inc * pitchMul;
        // the loop's position, at the tempo's speed: the whole sample lasts `beats` beats
        const double uStep = double(sample->frames) / (double(std::max(1, slices->beats)) * std::max(0.01, double(beatSec)) * fs);
        u += uStep;
        while (!ended && u >= sliceU + sliceLen) {
            sliceU += sliceLen;
            if (++orderPos >= orderN) {
                if (looping) orderPos = loopOrder;
                else { ended = true; break; }
            }
            startSlice(order[size_t(orderPos)], false);
        }
        float x = (readHead(cur, step) + readHead(old, step)) * amp * env;
        if (stage == 0) { env += atkStep; if (env >= 1.f) { env = 1.f; stage = 1; } }
        else if (stage == 1) { if (!holdForever && (holdLeft -= 1.0) <= 0.0) stage = 2; }
        else { env *= decCoeff; if (env < 1e-4f) { active = false; return 0.f; } }
        if (ended && !cur.on && !old.on) { active = false; return 0.f; }
        if (fadeStep > 0.f) {
            fade -= fadeStep;
            if (fade <= 0.f) { active = false; return 0.f; }
            x *= fade;
        }
        return x;
    }

    // 4-point Hermite interpolation; the guard frames make every read safe.
    float read(double at) const {
        const int i = int(std::floor(at));
        const float f = float(at - i);
        const int n = sample->frames;
        auto x = [&](int k) { return (k < -SampleData::Guard || k >= n + SampleData::Guard) ? 0.f : sample->at(k); };
        const float xm = x(i - 1), x0 = x(i), x1 = x(i + 1), x2 = x(i + 2);
        const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

    float tick() {
        if (!active) return 0.f;
        if (syncing) return tickSync();
        const double step = inc * pitchMul * (stretched ? double(renderedBeatSec) / std::max(0.01, double(beatSec)) : 1.0);
        float x = read(pos) * amp * env;

        // amp envelope
        if (stage == 0) { env += atkStep; if (env >= 1.f) { env = 1.f; stage = 1; } }
        else if (stage == 1) { if (!holdForever && (holdLeft -= 1.0) <= 0.0) stage = 2; }
        else { env *= decCoeff; if (env < 1e-4f) { active = false; return 0.f; } }

        // move through the region; loop or stop at its end
        pos += reverse ? -step : step;
        const bool past = reverse ? pos <= endF : pos >= endF;
        if (past) {
            if (looping) pos = reverse ? loopF - (endF - pos) : loopF + (pos - endF);
            else if (declick < 0) declick = 0;
        }
        if (!looping && declick < 0) {
            // fade the last 2 ms of the region so a trimmed end doesn't click
            const double left = (reverse ? pos - endF : endF - pos) / step;
            const double dl = 0.002 * fs;
            if (left < dl) x *= float(std::max(0.0, left / dl));
        }
        if (declick >= 0) { active = false; return 0.f; }

        if (fadeStep > 0.f) {
            fade -= fadeStep;
            if (fade <= 0.f) { active = false; return 0.f; }
            x *= fade;
        }
        return x;
    }

    // Where the playhead is, 0..1 of the whole sample (-1 when silent).
    float position() const { return active && sample ? float((syncing ? cur.ph : pos) / sample->frames) : -1.f; }
};

} // namespace drums

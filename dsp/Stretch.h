#pragma once
// Time stretching for melodic loops (the sample page's Sync > Stretch mode).
//
// A loop is rendered offline into a copy that lasts `beats` beats at the
// project tempo and is transposed by the track's Tune, so playing it costs no
// more than playing any sample. Uses Signalsmith Stretch (MIT; third_party/).
//
// The loop is treated as circular: its end is put in front of it and its start
// after it before stretching, and the middle is kept, so the copy loops without
// a click or a fade at the seam.

#include "SampleCore.h"
#include "signalsmith-stretch.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace drums::stretch {

// One beat of the sample as it is, in seconds.
inline double sourceBeatSeconds(const SampleData& d, int beats) { return d.seconds() / std::max(1, beats); }

// The copy's length in frames for a tempo.
inline int framesFor(const SampleData& d, int beats, double bpm) {
    return std::max(4, int(std::lround(std::max(1, beats) * 60.0 / std::max(20.0, bpm) * d.rate)));
}

// Stretch `d` (which lasts `beats` beats) to `bpm` and transpose it by `semis`.
// Returns null if the sample is too short to stretch.
inline std::shared_ptr<SampleData> render(const SampleData& d, int beats, double bpm, float semis) {
    const int n = d.frames;
    if (n < 2048) return nullptr;
    const int outN = framesFor(d, beats, bpm);
    const double ratio = double(n) / outN;   // playback speed (above 1: faster)

    // circular padding, about a quarter of a second each side (never more than the loop)
    const int pad = std::min(n, int(d.rate * 0.25));
    std::vector<float> in(size_t(n + 2 * pad));
    for (int i = 0; i < n + 2 * pad; ++i) in[size_t(i)] = d.at(((i - pad) % n + n) % n);

    const int extOut = int(std::lround((n + 2 * pad) / ratio));
    std::vector<float> out(size_t(extOut), 0.f);

    signalsmith::stretch::SignalsmithStretch<float> st;
    st.presetDefault(1, float(d.rate));
    // keep the timbre of what is transposed a little more natural above 8 kHz
    st.setTransposeSemitones(semis, float(8000.0 / d.rate));
    float* ip[1] = { in.data() };
    float* op[1] = { out.data() };
    if (!st.exact(ip, n + 2 * pad, op, extOut)) return nullptr;

    const int from = int(std::lround(pad / ratio));
    auto at = [&](int j) { return j >= 0 && j < extOut ? out[size_t(j)] : 0.f; };
    std::vector<float> mid(size_t(outN), 0.f);
    for (int i = 0; i < outN; ++i) mid[size_t(i)] = at(from + i);
    // The stretcher's phases drift, so the copy's end no longer meets its start.
    // What it made past the end carries on smoothly from the end and is the
    // loop's start again: begin with that and crossfade into the real start.
    const int xf = std::min({ outN / 4, int(d.rate * 0.03), extOut - (from + outN) });
    for (int i = 0; i < xf; ++i) {
        const double ph = (i + 0.5) / xf * 1.5707963267948966;
        mid[size_t(i)] = float(at(from + outN + i) * std::cos(ph) + mid[size_t(i)] * std::sin(ph));
    }
    return SampleData::fromMono(mid.data(), outN, d.rate);
}

}  // namespace drums::stretch

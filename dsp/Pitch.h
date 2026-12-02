#pragma once
// Finding the note a recording plays (v0.32), so a sung note or a synth stab
// can be played in tune from the keys: the YIN method (de Cheveigne and
// Kawahara, 2002), frame by frame over the steady, loud part of the sound,
// then the median of the frames that agree. A drum hit, a noise or a phrase
// that moves between notes gives no answer, and the sample stays on C3.

#include <algorithm>
#include <cmath>
#include <vector>

namespace drums {

struct PitchResult {
    bool found = false;
    float midi = 0.f;        // MIDI note with fraction (69 = A4 = 440 Hz)
    float confidence = 0.f;  // share of the analysed frames that agree with it, 0..1
    int note() const { return int(std::lround(midi)); }
    float cents() const { return (midi - float(note())) * 100.f; }   // how far off the nearest note, -50..50
};

namespace pitch {

// YIN on one frame: the period in samples, or 0 when the frame isn't clearly periodic.
inline float yinPeriod(const float* x, int w, int tauMin, int tauMax, std::vector<float>& d, float threshold = 0.15f)
{
    d.assign(size_t(tauMax + 2), 0.f);
    for (int tau = 1; tau <= tauMax + 1; ++tau) {
        float s = 0.f;
        for (int j = 0; j < w; ++j) { const float v = x[j] - x[j + tau]; s += v * v; }
        d[size_t(tau)] = s;
    }
    // cumulative mean normalised difference
    d[0] = 1.f;
    float run = 0.f;
    for (int tau = 1; tau <= tauMax + 1; ++tau) {
        run += d[size_t(tau)];
        d[size_t(tau)] = run > 0.f ? d[size_t(tau)] * float(tau) / run : 1.f;
    }
    int tau = tauMin;
    for (; tau <= tauMax; ++tau) {
        if (d[size_t(tau)] < threshold) {
            while (tau + 1 <= tauMax && d[size_t(tau + 1)] < d[size_t(tau)]) ++tau;   // down to the dip's floor
            break;
        }
    }
    if (tau > tauMax) return 0.f;
    // parabolic interpolation between neighbours
    const float a = d[size_t(tau - 1)], b = d[size_t(tau)], c = d[size_t(tau + 1)];
    const float den = a - 2.f * b + c;
    const float shift = std::abs(den) > 1e-9f ? 0.5f * (a - c) / den : 0.f;
    return float(tau) + std::clamp(shift, -1.f, 1.f);
}

} // namespace pitch

// x: mono, n frames at rate sr. Looks at up to 2 s of the sound from just after it starts.
inline PitchResult detectPitch(const float* x, int n, double sr, float loHz = 40.f, float hiHz = 2000.f)
{
    PitchResult r;
    if (x == nullptr || n < 64 || sr <= 0.0) return r;
    // work at about 22 kHz: plenty for fundamentals up to 2 kHz, and quick
    const int dec = std::max(1, int(sr / 22050.0));
    const double fs = sr / dec;
    std::vector<float> y(size_t(n / dec));
    for (size_t i = 0; i < y.size(); ++i) {
        float s = 0.f;
        for (int k = 0; k < dec; ++k) s += x[i * size_t(dec) + size_t(k)];
        y[i] = s / float(dec);
    }
    const int m = int(y.size());
    const int tauMin = std::max(2, int(fs / hiHz));
    const int tauMax = int(fs / loHz);
    const int w = std::max(1024, tauMax + 32);   // longer than the lowest period
    const int hop = 256;
    if (m < w + tauMax + 2) return r;
    // where the sound starts (first sample within 30 dB of the peak), then skip its attack
    float peak = 0.f;
    for (float v : y) peak = std::max(peak, std::abs(v));
    if (peak <= 1e-6f) return r;
    int onset = 0;
    while (onset < m && std::abs(y[size_t(onset)]) < peak * 0.0316f) ++onset;
    const int from = std::min(m - 1, onset + int(0.04 * fs));
    const int to = std::min(m - (w + tauMax + 2), from + int(2.0 * fs));
    if (to <= from) return r;
    // the frames' loudness: analyse only those within 20 dB of the loudest
    std::vector<int> starts;
    std::vector<float> rms;
    float loudest = 0.f;
    for (int s = from; s <= to; s += hop) {
        float e = 0.f;
        for (int j = 0; j < w; ++j) e += y[size_t(s + j)] * y[size_t(s + j)];
        starts.push_back(s); rms.push_back(std::sqrt(e / float(w)));
        loudest = std::max(loudest, rms.back());
    }
    std::vector<float> notes, d;
    int considered = 0;
    for (size_t f = 0; f < starts.size(); ++f) {
        if (rms[f] < loudest * 0.1f) continue;
        ++considered;
        const float period = pitch::yinPeriod(y.data() + starts[f], w, tauMin, tauMax, d);
        if (period <= 0.f) continue;
        const float hz = float(fs) / period;
        notes.push_back(69.f + 12.f * std::log2(hz / 440.f));
    }
    if (considered < 3 || notes.size() < 3) return r;
    std::vector<float> sorted = notes;
    std::nth_element(sorted.begin(), sorted.begin() + long(sorted.size() / 2), sorted.end());
    const float med = sorted[sorted.size() / 2];
    // agreement: frames within half a semitone of the median
    int agree = 0;
    float sum = 0.f;
    for (float v : notes) if (std::abs(v - med) <= 0.5f) { ++agree; sum += v; }
    r.confidence = float(agree) / float(considered);
    if (r.confidence < 0.6f || agree < 3) return r;   // most of it on one note: a phrase that moves gives none
    r.midi = sum / float(agree);
    r.found = true;
    return r;
}

} // namespace drums

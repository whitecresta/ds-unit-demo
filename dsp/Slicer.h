#pragma once
// Beat slicing: finding the hits in a sample, or cutting it to an even grid.
//
// A SliceMap is what the Sample machine plays from: where each slice starts,
// how many beats the whole sample lasts (so Sync can play it in time with
// the tempo), and whether slice mode and Sync are on. It's immutable once
// built and handed to the audio thread like the sample itself.

#include "SampleCore.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace drums {

namespace slicer {

// Hits: rises in energy in three bands (lows, mids, highs) over 5 ms, so a
// hat over a ringing kick still counts. Sensitivity 0..1: higher finds
// quieter hits and hits closer together.
struct Onset { int at; float strength; int band; };   // band: where it rose most (0 lows: kick, 1 mids: snare or clap, 2 highs: hats)
inline std::vector<Onset> findOnsets(const SampleData& s, float sensitivity);

inline std::vector<int> detectHits(const SampleData& s, float sensitivity) {
    std::vector<int> out { 0 };
    for (const auto& o : findOnsets(s, sensitivity)) {
        if (o.at > int(0.02 * s.rate) && o.at > out.back() + int(0.015 * s.rate)) out.push_back(o.at);
        if (int(out.size()) >= SliceMap::MaxSlices) break;
    }
    return out;
}

// The hits and how strong each is (the rise in energy, in dB summed over the bands).
inline std::vector<Onset> findOnsets(const SampleData& s, float sensitivity) {
    std::vector<Onset> out;
    const int n = s.frames;
    if (n < 64) return out;
    const double sr = s.rate;
    const float sens = std::clamp(sensitivity, 0.f, 1.f);
    const int hop = std::max(16, int(std::lround(sr * 0.0025)));
    const int frames = n / hop;
    if (frames < 4) return out;

    // three bands with one-pole filters
    const float aLo = float(std::exp(-2.0 * 3.14159265358979 * 150.0 / sr));
    const float aMid = float(std::exp(-2.0 * 3.14159265358979 * 2000.0 / sr));
    std::vector<float> eLo(size_t(frames), 0.f), eMid(size_t(frames), 0.f), eHi(size_t(frames), 0.f);
    float lo = 0.f, lm = 0.f;
    for (int f = 0; f < frames; ++f) {
        double a = 0, b = 0, c = 0;
        for (int i = f * hop; i < (f + 1) * hop; ++i) {
            const float x = s.at(i);
            lo = x + aLo * (lo - x);
            lm = x + aMid * (lm - x);
            const float mid = lm - lo, hi = x - lm;
            a += double(lo) * lo; b += double(mid) * mid; c += double(hi) * hi;
        }
        eLo[size_t(f)] = float(a / hop); eMid[size_t(f)] = float(b / hop); eHi[size_t(f)] = float(c / hop);
    }
    auto dB = [](float e) { return 10.f * std::log10(e + 1e-12f); };
    float peakDb = -240.f;
    for (int f = 0; f < frames; ++f) peakDb = std::max(peakDb, dB(eLo[size_t(f)] + eMid[size_t(f)] + eHi[size_t(f)]));
    const float floorDb = peakDb - (30.f + 28.f * sens);     // ignore anything this far below the loudest moment
    const float thresh = 16.f - 11.f * sens;                 // dB of rise, summed over the bands
    const int minGap = int(std::lround((0.12 - 0.085 * sens) * sr / hop));

    std::vector<float> flux(size_t(frames), 0.f);
    std::vector<int> mainBand(size_t(frames), 0);
    for (int f = 2; f < frames; ++f) {
        float sum = 0.f, most = 0.f, energyMost = 0.f;
        int band = 0;
        for (int bi = 0; bi < 3; ++bi) {
            const auto* e = bi == 0 ? &eLo : bi == 1 ? &eMid : &eHi;
            const float now = dB((*e)[size_t(f)]);
            if (now < floorDb) continue;
            const float before = std::max(dB((*e)[size_t(f - 1)]), dB((*e)[size_t(f - 2)]));
            const float rise = std::max(0.f, now - std::max(before, floorDb));
            sum += rise;
            // the band that both rose and carries the most energy names the hit
            const float weight = rise * std::sqrt((*e)[size_t(f)]);
            if (weight > most) { most = weight; band = bi; energyMost = now; }
        }
        (void) energyMost;
        flux[size_t(f)] = sum;
        mainBand[size_t(f)] = band;
    }
    // peaks over the threshold, the stronger one winning when two are too close
    std::vector<int> peaks;
    for (int f = 2; f < frames - 1; ++f) {
        if (flux[size_t(f)] < thresh || flux[size_t(f)] < flux[size_t(f - 1)] || flux[size_t(f)] < flux[size_t(f + 1)]) continue;
        if (!peaks.empty() && f - peaks.back() < minGap) {
            if (flux[size_t(f)] > flux[size_t(peaks.back())]) peaks.back() = f;
            continue;
        }
        peaks.push_back(f);
    }
    // place each cut just before the hit's first movement, on a zero crossing
    for (int f : peaks) {
        const float strength = flux[size_t(f)];
        // which band, a little after the onset when the hit has fully sounded
        int band = mainBand[size_t(f)];
        {
            float lo2 = 0, mid2 = 0, hi2 = 0;
            for (int g = f; g < std::min(frames, f + 6); ++g) { lo2 += eLo[size_t(g)]; mid2 += eMid[size_t(g)]; hi2 += eHi[size_t(g)]; }
            band = (lo2 >= mid2 && lo2 >= hi2) ? 0 : (mid2 >= hi2 ? 1 : 2);
        }
        const int end = std::min(n - 1, (f + 1) * hop);
        const int from = std::max(0, (f - 3) * hop);
        float pk = 0.f;
        for (int i = from; i <= end; ++i) pk = std::max(pk, std::abs(s.at(i)));
        // the quiet level before the hit
        float before = 0.f;
        for (int i = std::max(0, from - 4 * hop); i < from; ++i) before = std::max(before, std::abs(s.at(i)));
        const float level = std::max(0.25f * pk, 1.5f * before);
        int at = end;
        for (int i = from; i <= end; ++i) if (std::abs(s.at(i)) > level) { at = i; break; }
        // a little earlier still: the start of the rise
        int back = at;
        const int limit = std::max(0, at - int(0.003 * sr));
        while (back > limit && std::abs(s.at(back - 1)) > 0.5f * std::max(before, 1e-5f) && std::abs(s.at(back - 1)) <= std::abs(s.at(back)) + 1e-6f) --back;
        at = std::max(0, back - int(0.0005 * sr));
        // nearest zero crossing at or before, within 1 ms
        for (int i = at; i > std::max(0, at - int(0.001 * sr)); --i)
            if ((s.at(i) >= 0.f) != (s.at(i - 1) >= 0.f)) { at = i; break; }
        out.push_back({ at, strength, band });
    }
    return out;
}

// An even grid: `slices` equal parts.
inline std::vector<int> grid(const SampleData& s, int slices) {
    slices = std::clamp(slices, 1, SliceMap::MaxSlices);
    std::vector<int> out;
    for (int k = 0; k < slices; ++k) out.push_back(int(std::llround(double(s.frames) * k / slices)));
    return out;
}

// Where a sample's length in beats came from.
enum class BeatsFrom { Length = 0, Hits = 1, FileTag = 2, FileName = 3, Recording = 4, You = 5 };

// A tempo written in a file name: "Groove_124bpm", "Break 172 BPM", "bpm90",
// or failing that a lone number from 70 to 180 ("Drums_124_Am"). 0: none.
inline double bpmFromName(const std::string& name) {
    std::string low; for (char c : name) low += char(std::tolower(static_cast<unsigned char>(c)));
    if (const auto dot = low.rfind('.'); dot != std::string::npos && low.size() - dot <= 5) low.resize(dot);
    auto numberAt = [&](size_t i, double& v, size_t& end) {
        size_t j = i; while (j < low.size() && (std::isdigit(static_cast<unsigned char>(low[j])) || low[j] == '.')) ++j;
        if (j == i) return false;
        v = std::atof(low.substr(i, j - i).c_str()); end = j; return true; };
    // next to "bpm"
    for (size_t p = low.find("bpm"); p != std::string::npos; p = low.find("bpm", p + 3)) {
        size_t b = p; while (b > 0 && (low[b - 1] == ' ' || low[b - 1] == '_' || low[b - 1] == '-')) --b;
        size_t a = b; while (a > 0 && (std::isdigit(static_cast<unsigned char>(low[a - 1])) || low[a - 1] == '.')) --a;
        double v = 0; size_t e = 0;
        if (a < b && numberAt(a, v, e) && v >= 40 && v <= 300) return v;
        size_t q = p + 3; while (q < low.size() && (low[q] == ' ' || low[q] == '_' || low[q] == '-' || low[q] == ':')) ++q;
        if (numberAt(q, v, e) && v >= 40 && v <= 300) return v;
    }
    // a lone number that looks like a tempo
    for (size_t i = 0; i < low.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(low[i])) || (i > 0 && std::isalnum(static_cast<unsigned char>(low[i - 1])))) continue;
        double v = 0; size_t e = 0;
        numberAt(i, v, e);
        const bool alone = e >= low.size() || !std::isalnum(static_cast<unsigned char>(low[e]));
        if (alone && v >= 70 && v <= 180 && std::floor(v) == v) return v;
        i = e;
    }
    return 0.0;
}

inline int beatsForBpm(double seconds, double bpm) {
    return std::clamp(int(std::lround(seconds * bpm / 60.0)), 1, 64);
}

// How many beats a loop is, from its hits: the beat count whose 16th-note
// grid the hits land on, preferring tempos near the project's (and near
// 115 BPM) between equally good fits. Falls back to the length guess when
// the hits don't settle it. `confidence` is how much of the hits' strength
// lands on the grid (0..1).
inline int guessBeats(double seconds, double tempoHint);
inline int estimateBeats(const SampleData& s, double tempoHint, double* confidence = nullptr) {
    const auto on = findOnsets(s, 0.7f);
    if (confidence) *confidence = 0.0;
    double total = 0; for (const auto& o : on) total += o.strength;
    if (on.size() < 3 || total <= 0.0) return guessBeats(s.seconds(), tempoHint);
    const int candidates[] = { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 };
    double snareTotal = 0; for (const auto& o : on) if (o.band == 1) snareTotal += o.strength;
    int best = 0; double bestScore = -1e9, bestAlign = 0.0;
    for (int b : candidates) {
        const double bpm = b * 60.0 / s.seconds();
        if (bpm < 50.0 || bpm > 260.0) continue;
        const double six = double(s.frames) / (b * 4.0);            // a 16th note, in frames
        const double tol = std::max(0.2 * six, 0.004 * s.rate);
        // the grid can swing: odd 16ths (or odd 8ths) pushed late; each candidate keeps its best fit
        double align = 0, backbeat = 0;
        for (int level = 0; level < 2; ++level)
            for (double sw : { 0.0, 0.12, 0.24, 0.34 }) {
                if (level == 1 && sw == 0.0) continue;
                const double unit = level == 0 ? 1.0 : 2.0;             // swing 16ths, or 8ths
                double a = 0, bb = 0;
                for (const auto& o : on) {
                    const double x = (o.at + 0.001 * s.rate) / six;   // the cut sits ~1 ms before the hit
                    double bestD = 1e9; long bestK = 0;
                    for (long k = long(std::floor(x)) - 1; k <= long(std::floor(x)) + 2; ++k) {
                        const bool off = level == 0 ? (k % 2 != 0) : (k % 4 == 2);
                        const double pos = double(k) + (off ? sw * unit : 0.0);
                        if (std::abs(x - pos) < bestD) { bestD = std::abs(x - pos); bestK = k; }
                    }
                    const double fit = std::max(0.0, 1.0 - bestD * six / tol);
                    a += o.strength * fit;
                    // snares and claps on beats 2 and 4: the backbeat almost every groove has
                    if (o.band == 1 && bestK % 4 == 0 && (bestK / 4) % 2 == 1) bb += o.strength * fit;
                }
                if (a > align) { align = a; backbeat = bb; }
            }
        align /= total;
        if (snareTotal > 0) backbeat /= snareTotal;
        const double prior = 0.12 * std::abs(std::log2(bpm / std::max(40.0, tempoHint))) + 0.10 * std::abs(std::log2(bpm / 115.0))
                           + ((bpm < 70.0 || bpm > 185.0) ? 0.3 : 0.0) + ((b == 3 || b == 6 || b == 12 || b == 24 || b == 48) ? 0.15 : 0.0);
        const double score = align - prior + 0.3 * backbeat;
        if (score > bestScore) { bestScore = score; best = b; bestAlign = align; }
    }
    if (confidence) *confidence = bestAlign;
    return best > 0 && bestAlign >= 0.55 ? best : guessBeats(s.seconds(), tempoHint);
}

// How many beats a loop probably is from its length alone: the power of two
// that puts its tempo nearest the current one (inside 60 to 200 BPM if it can).
inline int guessBeats(double seconds, double tempoHint) {
    if (seconds <= 0.0) return 4;
    int best = 4; double bestScore = 1e9;
    for (int b = 1; b <= 64; b *= 2) {
        const double bpm = b * 60.0 / seconds;
        double score = std::abs(std::log2(bpm / std::max(20.0, tempoHint)));
        if (bpm < 60.0 || bpm > 200.0) score += 4.0;
        if (score < bestScore) { bestScore = score; best = b; }
    }
    return best;
}

// Adds a cut at a frame (moved to the nearest zero crossing within 1 ms), or
// removes the one within `near` frames of it. Slice 0 always stays.
inline std::vector<int> toggleAt(const SampleData& s, std::vector<int> pts, int frame, int near) {
    for (size_t k = 1; k < pts.size(); ++k)
        if (std::abs(pts[k] - frame) <= near) { pts.erase(pts.begin() + long(k)); return pts; }
    if (frame <= near || frame >= s.frames - 8 || int(pts.size()) >= SliceMap::MaxSlices) return pts;
    int at = frame;
    const int w = int(0.001 * s.rate);
    for (int d = 0; d < w; ++d) {
        if (frame - d > 0 && (s.at(frame - d) >= 0.f) != (s.at(frame - d - 1) >= 0.f)) { at = frame - d; break; }
        if (frame + d < s.frames - 1 && (s.at(frame + d) >= 0.f) != (s.at(frame + d - 1) >= 0.f)) { at = frame + d; break; }
    }
    pts.insert(std::upper_bound(pts.begin(), pts.end(), at), at);
    return pts;
}

} // namespace slicer
} // namespace drums

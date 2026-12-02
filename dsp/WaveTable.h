#pragma once
// Wavetables (v0.37): a row of single-cycle frames that the Wave machine scans
// through. Each frame is stored at 2048 samples and, for playing it higher up,
// in band-limited copies with fewer and fewer harmonics (one copy per octave),
// so a high note never has harmonics above what the voice can carry. The voices
// run at four times the host rate, and the decimator after them takes away
// anything above the audible band, so a copy only has to keep its harmonics
// below about 3/4 of the oversampled rate to sound clean.
//
// The built-in tables are generated here, from their own formulas (nothing is
// copied from another instrument). Imported tables come from WAV files in the
// common layout: frames of 2048 samples one after another (the layout many
// wavetable synths write, with a 'clm ' chunk saying the frame size), or any
// sound, cut into single cycles at its pitch (see fromSound).

#include "Common.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <string>
#include <vector>

namespace drums {

// A small radix-2 FFT (complex, in place). n a power of two.
inline void fftInPlace(std::vector<std::complex<double>>& a, bool inverse) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2.0 * 3.14159265358979323846 / double(len) * (inverse ? 1.0 : -1.0);
        const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0);
            for (size_t k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    if (inverse) for (auto& x : a) x /= double(n);
}

struct WaveTable {
    static constexpr int kSize = 2048;       // samples per frame, as given
    static constexpr int kMaxFrames = 64;    // more are thinned to this many
    static constexpr int kLevels = 11;       // band-limited copies: up to 1024, 512, .. 1 harmonics
    std::string name;
    int frames = 0;
    std::vector<float> raw;                  // frames x kSize, levelled (for drawing and saving)
    std::vector<float> data;                 // every copy: [level][frame][size + 1] (the extra sample wraps, for interpolation)
    std::array<int, kLevels> levelSize {}, levelOffset {};

    static int maxHarmonic(int level) { return 1024 >> level; }
    const float* frame(int level, int f) const {
        return data.data() + size_t(levelOffset[size_t(level)]) + size_t(f) * size_t(levelSize[size_t(level)] + 1);
    }
    // the copy to play at this many cycles per sample (of the voice's rate), its highest harmonic kept
    // below `limit` cycles per sample
    static int levelFor(double cyclesPerSample, double limit) {
        int k = 0;
        while (k < kLevels - 1 && double(maxHarmonic(k)) * cyclesPerSample > limit) ++k;
        return k;
    }

    // Build from frames of kSize samples each (x holds frames * kSize). The frames are made
    // periodic and band-limited through their spectra, without DC, and each frame is levelled
    // to peak at 1.
    static std::shared_ptr<WaveTable> fromFrames(std::string name, const float* x, int count) {
        auto t = std::make_shared<WaveTable>();
        t->name = std::move(name);
        count = std::clamp(count, 1, 4096);
        // thin to kMaxFrames, evenly
        const int frames = std::min(count, kMaxFrames);
        t->frames = frames;
        std::vector<std::vector<std::complex<double>>> spectra(static_cast<size_t>(frames));
        std::vector<std::complex<double>> buf(static_cast<size_t>(kSize));
        for (int f = 0; f < frames; ++f) {
            const int src = frames == 1 ? 0 : int(std::lround(double(f) * double(count - 1) / double(frames - 1)));
            for (int i = 0; i < kSize; ++i) buf[size_t(i)] = double(x[size_t(src) * kSize + size_t(i)]);
            fftInPlace(buf, false);
            spectra[size_t(f)].assign(buf.begin(), buf.begin() + kSize / 2);
            spectra[size_t(f)][0] = 0.0;   // no DC
        }
        int off = 0;
        for (int k = 0; k < kLevels; ++k) {
            t->levelSize[size_t(k)] = std::max(64, kSize >> k);
            t->levelOffset[size_t(k)] = off;
            off += frames * (t->levelSize[size_t(k)] + 1);
        }
        t->data.assign(size_t(off), 0.f);
        t->raw.assign(size_t(frames) * kSize, 0.f);
        for (int k = 0; k < kLevels; ++k) {
            const int n = t->levelSize[size_t(k)];
            const int top = std::min(maxHarmonic(k), n / 2 - 1);
            std::vector<std::complex<double>> s(static_cast<size_t>(n));
            for (int f = 0; f < frames; ++f) {
                std::fill(s.begin(), s.end(), std::complex<double>(0.0));
                const auto& sp = spectra[size_t(f)];
                for (int h = 1; h <= top; ++h) {   // scaled for the shorter length
                    const auto c = sp[size_t(h)] * (double(n) / double(kSize));
                    s[size_t(h)] = c; s[size_t(n - h)] = std::conj(c);
                }
                fftInPlace(s, true);
                float* dst = t->data.data() + t->levelOffset[size_t(k)] + f * (n + 1);
                for (int i = 0; i < n; ++i) dst[i] = float(s[size_t(i)].real());
                dst[n] = dst[0];
                if (k == 0) std::copy(dst, dst + kSize, t->raw.begin() + f * kSize);
            }
        }
        // every frame levelled to its own peak (from the full copy), so moving through the
        // table changes the sound and not how loud it is
        for (int f = 0; f < frames; ++f) {
            float peak = 0.f;
            for (int i = 0; i < kSize; ++i) peak = std::max(peak, std::abs(t->raw[size_t(f) * kSize + size_t(i)]));
            if (peak < 1e-9f) continue;
            const float g = 1.f / peak;
            for (int i = 0; i < kSize; ++i) t->raw[size_t(f) * kSize + size_t(i)] *= g;
            for (int k = 0; k < kLevels; ++k) {
                float* dst = t->data.data() + t->levelOffset[size_t(k)] + f * (t->levelSize[size_t(k)] + 1);
                for (int i = 0; i <= t->levelSize[size_t(k)]; ++i) dst[i] *= g;
            }
        }
        return t;
    }

    // Any sound: if it has a pitch (period in samples, from detection), each frame is one of its
    // cycles, resampled to kSize, taken at even steps through the sound; otherwise each frame is a
    // kSize stretch of it (made periodic through its spectrum: a rougher, more digital table).
    static std::shared_ptr<WaveTable> fromSound(std::string name, const float* x, int n, double periodSamples, int wantFrames = 64) {
        n = std::max(0, n);
        wantFrames = std::clamp(wantFrames, 1, kMaxFrames);
        std::vector<float> fr;
        if (periodSamples >= 8.0 && double(n) > periodSamples * 2.0) {
            const int f = std::clamp(int((double(n) - periodSamples) / periodSamples), 1, wantFrames);
            fr.assign(size_t(f) * kSize, 0.f);
            for (int k = 0; k < f; ++k) {
                const double start = f == 1 ? 0.0 : double(k) * (double(n) - periodSamples - 1.0) / double(f - 1);
                for (int i = 0; i < kSize; ++i) {
                    const double p = start + double(i) * periodSamples / double(kSize);
                    const int i0 = std::clamp(int(p), 0, n - 1), i1 = std::min(i0 + 1, n - 1);
                    const float a = float(p - double(i0));
                    fr[size_t(k) * kSize + size_t(i)] = x[i0] + a * (x[i1] - x[i0]);
                }
            }
            return fromFrames(std::move(name), fr.data(), f);
        }
        const int f = std::clamp(n / kSize, 1, wantFrames);
        fr.assign(size_t(f) * kSize, 0.f);
        for (int k = 0; k < f; ++k) {
            const int start = f == 1 ? 0 : int(double(k) * double(std::max(0, n - kSize)) / double(f - 1));
            for (int i = 0; i < kSize && start + i < n; ++i) fr[size_t(k) * kSize + size_t(i)] = x[start + i];
        }
        return fromFrames(std::move(name), fr.data(), f);
    }
};

// ---------------------------------------------------------------------------
// The built-in tables, each 32 frames, generated once.
enum BuiltInTable { TableAnalog, TablePulse, TableHarmonics, TableOrgan, TableVowels, TableResonant, TableSync,
                    TableFold, TableFm, TableDigital, TableSpectra, TableNoise, TableMetal, TableBody, NumBuiltInTables };

inline const std::vector<std::string>& builtInTableNames() {
    static const std::vector<std::string> n { "Analog", "Pulse", "Harmonics", "Organ", "Vowels", "Resonant", "Sync",
                                              "Fold", "FM", "Digital", "Spectra", "Noise", "Metal", "Body" };
    return n;
}

namespace wavegen {
constexpr double kPi = 3.14159265358979323846;
constexpr int kFrames = 32, N = WaveTable::kSize;

// additive: amplitude of harmonic h (sine phase) for frame position t (0..1), made through an inverse FFT
template <class Amp>
inline std::vector<float> additive(Amp amp, int maxH = 512) {
    std::vector<float> x(static_cast<size_t>(kFrames) * N, 0.f);
    std::vector<std::complex<double>> s(static_cast<size_t>(N));
    for (int f = 0; f < kFrames; ++f) {
        const double t = double(f) / double(kFrames - 1);
        std::fill(s.begin(), s.end(), std::complex<double>(0.0));
        for (int h = 1; h <= std::min(maxH, N / 2 - 1); ++h) {
            const double a = amp(h, t);   // a sin(2 pi h n / N) has X[h] = -i a N / 2
            s[size_t(h)] = std::complex<double>(0.0, -0.5 * a * N);
            s[size_t(N - h)] = std::complex<double>(0.0, 0.5 * a * N);
        }
        fftInPlace(s, true);
        for (int i = 0; i < N; ++i) x[size_t(f) * N + size_t(i)] = float(s[size_t(i)].real());
    }
    return x;
}
// time domain: sample at phase p (0..1) for frame position t (0..1)
template <class Fn>
inline std::vector<float> shaped(Fn fn) {
    std::vector<float> x(size_t(kFrames) * N);
    for (int f = 0; f < kFrames; ++f) {
        const double t = double(f) / double(kFrames - 1);
        for (int i = 0; i < N; ++i) x[size_t(f) * N + size_t(i)] = float(fn(double(i) / double(N), t));
    }
    return x;
}
inline double formant(double hz, double centre, double width) { const double d = (hz - centre) / width; return std::exp(-0.5 * d * d); }

inline std::vector<float> make(int which) {
    switch (which) {
        case TableAnalog: return additive([](int h, double t) {   // sine, triangle, saw, square, narrow pulse
            const double seg = t * 4.0; const int i = std::min(3, int(seg)); const double u = seg - double(i);
            auto shape = [h](int k) -> double {
                switch (k) {
                    case 0: return h == 1 ? 1.0 : 0.0;
                    case 1: return (h % 2) ? (((h - 1) / 2) % 2 ? -1.0 : 1.0) * 0.81 / (double(h) * h) : 0.0;
                    case 2: return 0.6 / double(h);
                    case 3: return (h % 2) ? 0.6 / double(h) : 0.0;
                    default: return 0.6 * 2.0 * std::sin(kPi * h * 0.12) / (kPi * h);
                }
            };
            return (1.0 - u) * shape(i) + u * shape(i + 1);
        });
        case TablePulse: return additive([](int h, double t) {   // width from 50% to 3%
            const double w = 0.5 - 0.47 * t;
            return 2.0 * std::sin(kPi * h * w) / (kPi * h);
        });
        case TableHarmonics: return additive([](int h, double t) {   // one harmonic at a time, 1 to 24, with the fundamental under it
            const double c = 1.0 + 23.0 * t, d = std::abs(double(h) - c);
            return (h == 1 ? 0.35 : 0.0) + (d < 1.0 ? 1.0 - d : 0.0);
        }, 32);
        case TableOrgan: return additive([](int h, double t) {   // drawbar settings, one into the next
            static const double reg[4][9] = { { 1, 0.8, 0, 0.5, 0, 0, 0, 0, 0 }, { 1, 1, 0.8, 0.6, 0, 0.4, 0, 0, 0.3 },
                                              { 0.6, 1, 0, 1, 0.7, 0.5, 0.4, 0.3, 0.6 }, { 1, 0.3, 1, 0.2, 1, 0.2, 0.6, 0.2, 0.8 } };
            static const int harm[9] = { 1, 2, 3, 4, 6, 8, 10, 12, 16 };
            const double seg = t * 3.0; const int i = std::min(2, int(seg)); const double u = seg - double(i);
            for (int k = 0; k < 9; ++k) if (harm[k] == h) return 0.5 * ((1.0 - u) * reg[i][k] + u * reg[i + 1][k]);
            return 0.0;
        }, 16);
        case TableVowels: return additive([](int h, double t) {   // A E I O U, on a 130 Hz voice
            static const double F[5][3] = { { 800, 1150, 2900 }, { 400, 1600, 2700 }, { 300, 2300, 3000 }, { 450, 800, 2830 }, { 325, 700, 2530 } };
            const double seg = t * 4.0; const int i = std::min(3, int(seg)); const double u = seg - double(i);
            const double hz = 130.0 * h;
            auto env = [&](int v) { return formant(hz, F[v][0], 90) + 0.6 * formant(hz, F[v][1], 110) + 0.3 * formant(hz, F[v][2], 160); };
            return ((1.0 - u) * env(i) + u * env(i + 1)) / std::sqrt(double(h));
        }, 160);
        case TableResonant: return additive([](int h, double t) {   // a saw through a resonant peak that sweeps up
            const double peak = 2.0 + 46.0 * t * t;
            const double r = 1.0 / (1.0 + std::pow((double(h) - peak) / (0.08 * peak + 0.6), 2.0));
            return (0.5 / h) * (0.25 + 4.0 * r) * (h > peak * 2.5 ? std::exp(-(h - peak * 2.5) / peak) : 1.0);
        });
        case TableSync: return shaped([](double p, double t) {   // a saw synced to the cycle, the slave 1x to 8x
            const double r = 1.0 + 7.0 * t * t, q = std::fmod(p * r, 1.0);
            return (2.0 * q - 1.0) * (1.0 - 0.15 * p);
        });
        case TableFold: return shaped([](double p, double t) {   // a sine folded back on itself, harder and harder
            const double g = 1.0 + 7.0 * t;
            double v = g * std::sin(2.0 * kPi * p);
            for (int k = 0; k < 8 && std::abs(v) > 1.0; ++k) v = v > 0.0 ? 2.0 - v : -2.0 - v;
            return v;
        });
        case TableFm: return shaped([](double p, double t) {   // two-operator FM, the index rising, the ratio stepping 1, 2, 3
            const double idx = 6.0 * t, ratio = t < 0.33 ? 1.0 : t < 0.66 ? 2.0 : 3.0;
            return std::sin(2.0 * kPi * p + idx * std::sin(2.0 * kPi * ratio * p));
        });
        case TableDigital: return shaped([](double p, double t) {   // fewer and fewer steps and levels
            const double steps = std::exp2(8.0 - 5.0 * t), levels = std::exp2(7.0 - 5.5 * t);
            const double q = std::floor(p * steps) / steps;
            const double v = t < 0.5 ? std::sin(2.0 * kPi * q) : 2.0 * q - 1.0;
            return std::round(v * levels) / levels;
        });
        case TableSpectra: {   // scattered harmonics that move from one random set to the next
            Rng rng(0xC0FFEEu);
            std::array<std::array<float, 64>, 5> sets {};
            for (auto& s : sets) for (int h = 0; h < 64; ++h) s[size_t(h)] = rng.uni() < 0.22f ? rng.uni() / std::sqrt(float(h + 1)) : 0.f;
            for (auto& s : sets) s[0] = std::max(s[0], 0.3f);
            return additive([sets](int h, double t) {
                if (h > 64) return 0.0;
                const double seg = t * 4.0; const int i = std::min(3, int(seg)); const double u = seg - double(i);
                return (1.0 - u) * sets[size_t(i)][size_t(h - 1)] + u * sets[size_t(i + 1)][size_t(h - 1)];
            }, 64);
        }
        case TableNoise: {   // a different random cycle every frame, from smooth to raw
            Rng rng(0x5EEDu);
            std::vector<float> x(size_t(kFrames) * N);
            for (int f = 0; f < kFrames; ++f) {
                const double t = double(f) / double(kFrames - 1);
                const int run = std::max(1, int(std::lround(64.0 * std::pow(1.0 - t, 2.0))));   // hold each value this long
                float v = 0.f;
                for (int i = 0; i < N; ++i) { if (i % run == 0) v = rng.bi(); x[size_t(f) * N + size_t(i)] = v; }
            }
            return x;
        }
        case TableMetal: return additive([](int h, double t) {   // sparse high partials, like a struck plate
            static const int part[] = { 1, 3, 7, 11, 13, 17, 23, 29, 31, 37, 41, 47, 53, 59 };
            for (int k = 0; k < 14; ++k)
                if (part[k] == h) {
                    const double centre = 3.0 + 50.0 * t;
                    return (h == 1 ? 0.3 : 0.0) + std::exp(-std::abs(double(h) - centre) / (6.0 + 10.0 * t)) * (0.7 + 0.3 * std::sin(k * 1.7));
                }
            return 0.0;
        }, 64);
        case TableBody: return additive([](int h, double t) {   // a clean sine growing a click: kick and tom bodies
            if (h == 1) return 1.0;
            return t * t * 0.7 / std::pow(double(h), 1.2 - 0.6 * t) * ((h % 2) ? 1.0 : 0.6);
        }, 256);
    }
    return additive([](int h, double) { return h == 1 ? 1.0 : 0.0; }, 1);
}
} // namespace wavegen

// the built-in tables, made the first time they're asked for (from the message thread: the
// plugin asks at construction)
inline const std::vector<std::shared_ptr<const WaveTable>>& builtInTables() {
    static const std::vector<std::shared_ptr<const WaveTable>> tables = [] {
        std::vector<std::shared_ptr<const WaveTable>> v;
        for (int i = 0; i < NumBuiltInTables; ++i) {
            const auto x = wavegen::make(i);
            v.push_back(WaveTable::fromFrames(builtInTableNames()[size_t(i)], x.data(), int(x.size()) / WaveTable::kSize));
        }
        return v;
    }();
    return tables;
}

} // namespace drums

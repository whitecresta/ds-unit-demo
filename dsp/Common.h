#pragma once
// Small shared helpers for the drum voices.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace drums {

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 2.f * kPi;

// Fast deterministic PRNG (xorshift32): repeatable renders, cheap noise.
struct Rng {
    uint32_t s = 0x9E3779B9u;
    explicit Rng(uint32_t seed = 0x9E3779B9u) : s(seed ? seed : 1u) {}
    float uni() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s >> 8) * (1.f / 16777216.f); }
    float bi()  { return uni() * 2.f - 1.f; }
};

// One-pole decay coefficient for an exponential with time constant tau.
inline float coeffForTau(double tauSec, double rate) {
    return static_cast<float>(std::exp(-1.0 / (std::max(tauSec, 1e-6) * rate)));
}

// Coefficient for an exponential that falls 60 dB in `ms` milliseconds.
inline float coeffFor60dB(double ms, double rate) {
    return coeffForTau(ms * 0.001 / 6.9078, rate);
}


// Fast tanh (Pade approximant, clamped): within 2% of std::tanh and
// smooth, at a fraction of the cost. Used where it runs per oversampled sample.
inline float fastTanh(float x) {
    x = std::clamp(x, -3.f, 3.f);
    const float x2 = x * x;
    return x * (27.f + x2) / (27.f + 9.f * x2);
}

// 2^x to within a few parts in ten million, several times cheaper than std::exp2.
// Used for pitch sweeps, which compute it every oversampled sample.
inline float fastExp2(float x) {
    x = std::clamp(x, -126.f, 126.f);
    const float fl = std::floor(x);
    const float f = x - fl;   // 0..1
    // minimax polynomial for 2^f on [0, 1)
    const float p = 1.00000000258f + f * (0.693146928871f + f * (0.240230500921f + f * (0.0554804291451f + f * (0.00968457747802f + f * (0.00123878314772f + f * 0.000218775164564f)))));
    const int32_t e = (int32_t(fl) + 127) << 23;
    float scale; std::memcpy(&scale, &e, sizeof scale);
    return p * scale;
}

inline float semis(float st) { return fastExp2(st / 12.f); }

// tanh to within about one part in a million (a continued fraction, clamped),
// several times cheaper than std::tanh. Used where tanh runs per oversampled
// sample and must sound the same as the real thing.
inline float tanhAcc(float x) {
    if (x > 3.f || x < -3.f) {   // the fraction loses accuracy out here: 1 - 2 / (e^2|x| + 1)
        const float a = std::min(std::abs(x), 20.f);
        const float t = 1.f - 2.f / (fastExp2(a * 2.885390082f) + 1.f);
        return x > 0.f ? t : -t;
    }
    const float x2 = x * x;
    const float y = x * (135135.f + x2 * (17325.f + x2 * (378.f + x2))) / (135135.f + x2 * (62370.f + x2 * (3150.f + 28.f * x2)));
    return std::clamp(y, -1.f, 1.f);
}

// Sine from a table, phase in cycles (any value). Linear interpolation of a
// 4096-point table: error around -130 dB, several times faster than std::sin.
struct SineTable {
    float t[4097] {};
    SineTable() { for (int i = 0; i < 4097; ++i) t[i] = float(std::sin(2.0 * 3.14159265358979323846 * double(i) / 4096.0)); }
};
inline const SineTable kSineTable;
inline float sin01(double phase) {
    const double f = (phase >= 0.0 && phase < 1.0) ? phase : phase - std::floor(phase);   // oscillators keep it in range
    const float x = float(f * 4096.0);
    const int i = std::min(4095, int(x));
    const float fr = x - float(i);
    return kSineTable.t[i] + fr * (kSineTable.t[i + 1] - kSineTable.t[i]);
}
// Triangle in phase with sin01: the same as asin(sin) * 2 / pi, without either.
inline float tri01(double phase) {
    const float p = float(phase - std::floor(phase));
    return p < 0.25f ? 4.f * p : (p < 0.75f ? 2.f - 4.f * p : 4.f * p - 4.f);
}

// Marker for "no parameter lock" in sequencer steps. A sentinel rather than
// NaN, so it survives fast-math builds and binary save/load.
constexpr float kUnlocked = -1.0e30f;
constexpr int kMaxSoundParams = 64;   // lockable params per sound (the sequencer's MaxParams; 32 before v0.38)
inline bool isLocked(float v) { return v > -1.0e29f; }

// Band-limited square wave (PolyBLEP). Used for the metallic voices.
struct BlepSquare {
    double phase = 0.0;
    void reset(double ph = 0.0) { phase = ph; }
    static float blep(double t, double dt) {
        if (t < dt)        { t /= dt;           return static_cast<float>(t + t - t * t - 1.0); }
        if (t > 1.0 - dt)  { t = (t - 1.0) / dt; return static_cast<float>(t * t + t + t + 1.0); }
        return 0.f;
    }
    float tick(double dt) {       // dt = freq / sampleRate
        float v = phase < 0.5 ? 1.f : -1.f;
        v += blep(phase, dt);
        double t2 = phase + 0.5; if (t2 >= 1.0) t2 -= 1.0;
        v -= blep(t2, dt);
        phase += dt; if (phase >= 1.0) phase -= 1.0;
        return v;
    }
};

} // namespace drums

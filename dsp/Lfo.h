#pragma once
// Per-track LFO, Elektron style.
//
//   Rate     tempo-synced cycle length, 1/64 to 16 bars (with triplets),
//            or a free speed in Hz (v0.38)
//   Wave     Triangle, Sine, Square, Saw, Exp, Ramp, Random
//   Depth    -100..+100 %
//   Fade     negative fades the LFO in, positive fades it out, over up to 4 cycles
//   Phase    where in the cycle a reset starts
//   Mode     Free      runs continuously, locked to the song position when playing
//            Trig      restarts on every hit
//            Hold      runs freely; each hit samples it and holds that value
//            One-shot  restarts on a hit, runs one cycle, then stops (an extra envelope)
//            Half      as One-shot, but half a cycle

#include "Common.h"

#include <array>
#include <cmath>

namespace drums {

struct LfoRate { const char* label; double quarters; };
inline const std::array<LfoRate, 14>& lfoRates() {
    static const std::array<LfoRate, 14> r {{
        { "16 bars", 64.0 }, { "8 bars", 32.0 }, { "4 bars", 16.0 }, { "2 bars", 8.0 }, { "1 bar", 4.0 },
        { "1/2", 2.0 }, { "1/4", 1.0 }, { "1/4T", 2.0 / 3.0 }, { "1/8", 0.5 }, { "1/8T", 1.0 / 3.0 },
        { "1/16", 0.25 }, { "1/16T", 1.0 / 6.0 }, { "1/32", 0.125 }, { "1/64", 0.0625 } }};
    return r;
}
constexpr int kLfoRateOneBar = 4;

enum class LfoShape { Triangle, Sine, Square, Saw, Exp, Ramp, Random };
enum class LfoRun { Free, Trig, Hold, OneShot, Half };

class Lfo {
public:
    struct Settings {
        int rate = kLfoRateOneBar;
        LfoShape wave = LfoShape::Triangle;
        float fade = 0.f;    // -1..1
        float phase = 0.f;   // 0..1
        LfoRun mode = LfoRun::Free;
        bool hz = false;      // a free speed (v0.38) rather than the tempo
        float hzRate = 1.f;   // cycles per second, when hz
    };

    explicit Lfo(uint32_t seed = 0x1F0u) : rng(seed) {}

    void reset() { local = 0.0; fadeEnv = 1.f; fadeInc = 0.f; held = 0.f; stopped = false; lastCycle = -1; randVal = rng.bi(); }

    // A hit on this track.
    void onTrigger(const Settings& s, double tempo, double sr) {
        set = s;
        switch (s.mode) {
            case LfoRun::Free: break;
            case LfoRun::Hold: held = value(); break;
            case LfoRun::Trig: case LfoRun::OneShot: case LfoRun::Half:
                local = 0.0; stopped = false; lastCycle = -1; break;
        }
        // fade restarts on every hit
        const double cycleSec = s.hz ? 1.0 / std::max(0.001f, s.hzRate) : cycleQuarters() * 60.0 / tempo;
        const double fadeSec = std::abs(s.fade) * 4.0 * cycleSec;
        if (fadeSec < 1e-3) { fadeEnv = 1.f; fadeInc = 0.f; }
        else { fadeEnv = s.fade < 0.f ? 0.f : 1.f; fadeInc = float((s.fade < 0.f ? 1.0 : -1.0) / (fadeSec * sr)); }
    }

    void setSettings(const Settings& s) { set = s; }

    // Advance one sample. songQuarters: song position in quarter notes (when
    // the transport is running); quartersPerSample: tempo / 60 / sampleRate.
    // secondsPerSample: 1 / sampleRate (for a speed in Hz). rateMul: another LFO
    // pushing its speed (1: none). Free on the tempo, unpushed, follows the song.
    void tick(bool running, double songQuarters, double quartersPerSample, double secondsPerSample = 0.0, double rateMul = 1.0) {
        const double cq = cycleQuarters();
        const double inc = set.hz ? double(set.hzRate) * secondsPerSample * rateMul : quartersPerSample / cq * rateMul;
        if (set.mode == LfoRun::Free || set.mode == LfoRun::Hold) {
            if (running && !set.hz && rateMul == 1.0) free = songQuarters / cq;   // locked to the song
            else free += inc;
        } else if (!stopped) {
            local += inc;
            const double end = set.mode == LfoRun::OneShot ? 1.0 : (set.mode == LfoRun::Half ? 0.5 : 1e300);
            // stop just short of the end, so the last value holds (the exact end is the next cycle's start)
            if (local >= end) { local = end - 1e-6; stopped = true; }
        }
        if (fadeInc != 0.f) {
            fadeEnv += fadeInc;
            if (fadeEnv >= 1.f) { fadeEnv = 1.f; fadeInc = 0.f; }
            if (fadeEnv <= 0.f) { fadeEnv = 0.f; fadeInc = 0.f; }
        }
    }

    // Current output, -1..1 (Exp and Ramp are 0..1, as on Elektron machines), including fade.
    // where in its cycle it is (0..1), for the display
    float position() const {
        const bool freeRunning = set.mode == LfoRun::Free || set.mode == LfoRun::Hold;
        const double pos = (freeRunning ? free : local) + set.phase;
        return float(pos - std::floor(pos));
    }
    float output() {
        const float v = set.mode == LfoRun::Hold ? held : value();
        return v * fadeEnv;
    }

private:
    double cycleQuarters() const { return lfoRates()[size_t(std::clamp(set.rate, 0, int(lfoRates().size()) - 1))].quarters; }

    float value() {
        const bool freeRunning = set.mode == LfoRun::Free || set.mode == LfoRun::Hold;
        const double pos = (freeRunning ? free : local) + set.phase;
        const double cyc = std::floor(pos);
        const float p = float(pos - cyc);
        switch (set.wave) {
            case LfoShape::Triangle: return p < 0.25f ? 4.f * p : (p < 0.75f ? 2.f - 4.f * p : 4.f * p - 4.f);
            case LfoShape::Sine:     return sin01(p);
            case LfoShape::Square:   return p < 0.5f ? 1.f : -1.f;
            case LfoShape::Saw:      return 2.f * p - 1.f;
            case LfoShape::Exp:      return (std::exp(-5.f * p) - 0.006738f) / 0.993262f;   // 1 -> 0, exponential
            case LfoShape::Ramp:     return 1.f - p;                                         // 1 -> 0, linear
            case LfoShape::Random: {
                const auto c = static_cast<int64_t>(cyc);
                if (c != lastCycle) { lastCycle = c; randVal = rng.bi(); }
                return randVal;
            }
        }
        return 0.f;
    }

    Settings set;
    Rng rng;
    double free = 0.0, local = 0.0;
    float fadeEnv = 1.f, fadeInc = 0.f, held = 0.f, randVal = 0.f;
    bool stopped = false;
    int64_t lastCycle = -1;
};

// Normalised (0..1) <-> value, matching the knob's own curve (JUCE's skew-for-centre).
inline float skewFor(float min, float max, float centre) {
    if (!(centre > min && centre < max)) return 1.f;
    return std::log(0.5f) / std::log((centre - min) / (max - min));
}
inline float toNorm(float v, float min, float max, float skew) {
    const float x = std::clamp((v - min) / (max - min), 0.f, 1.f);
    return skew == 1.f ? x : std::pow(x, skew);
}
inline float fromNorm(float n, float min, float max, float skew) {
    n = std::clamp(n, 0.f, 1.f);
    return min + (max - min) * (skew == 1.f ? n : std::pow(n, 1.f / skew));
}

} // namespace drums

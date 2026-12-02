#pragma once
// State-variable filter, zero-delay-feedback (TPT) form after Zavalishin.
// Stable under fast modulation, which matters for drum envelopes.
// Used here for the kick's click, and later as the per-voice multimode filter.

#include <cmath>

namespace drums {

class Svf {
public:
    struct Out { float lp, bp, hp; };

    void reset() { ic1 = ic2 = 0.f; }

    void setSampleRate(double sr) { fs = sr; }

    // cutoffHz: clamped below Nyquist. res: 0..1 (1 = near self-oscillation).
    void set(float cutoffHz, float res) {
        const float maxHz = static_cast<float>(fs * 0.49);
        if (cutoffHz > maxHz) cutoffHz = maxHz;
        if (cutoffHz < 10.f) cutoffHz = 10.f;
        constexpr float pi = 3.14159265358979f;   // M_PI isn't standard C++ (MSVC lacks it)
        g = std::tan(pi * cutoffHz / static_cast<float>(fs));
        k = 2.f - 1.98f * res;              // damping
        a1 = 1.f / (1.f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    Out process(float x) {
        const float v3 = x - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1;
        ic2 = 2.f * v2 - ic2;
        return { v2, v1, x - k * v1 - v2 };
    }

private:
    double fs = 48000.0;
    float g = 0.f, k = 2.f, a1 = 0.f, a2 = 0.f, a3 = 0.f;
    float ic1 = 0.f, ic2 = 0.f;
};

} // namespace drums

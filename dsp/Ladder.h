#pragma once
// The transistor ladder filter (the Moog 24 dB low-pass).
//
// The circuit: an input transistor pair takes the signal and the inverted
// feedback, then four stages of transistor pair and capacitor, each a one-pole
// low-pass with the differential pair's tanh law at its input and at its own
// state. With voltages in units of 2 V_T, after Huovilainen (DAFx-04):
//
//   dy1/dt = wc * (tanh(x - k y4) - tanh(y1))
//   dyi/dt = wc * (tanh(y[i-1]) - tanh(yi))          i = 2..4
//
// All five tanh terms are kept. A SPICE-referenced comparison of digital
// ladders (DAFx 2026, "Nonlinear Behaviour in Digital Moog Ladder Filters")
// found that this "1 + 4" placement is what keeps the harmonics close to the
// circuit; saturating only at the input and the feedback does not.
//
// Solved per sample with the trapezoidal rule and zero-delay feedback, prewarped
// so the cutoff is exact at any frequency (Zavalishin, "The Art of VA Filter
// Design", ch. 5). Each tanh is replaced by its secant through zero at an
// estimate of its argument (Mystran's method), which makes the sample a linear
// solve. From an estimate extrapolated from the last two samples, one solve
// matches the converged answer.
// tools/test_ladder.cpp checks the result against the same equations integrated
// at 16 times the rate.

#include "Common.h"

namespace drums {

// tan(x) for 0 <= x <= ~1.2 (a [5/4] Pade approximant: within 1e-5 below 1.0).
inline float fastTan(float x) {
    const float x2 = x * x;
    return x * (945.f + x2 * (-105.f + x2)) / (945.f + x2 * (-420.f + 15.f * x2));
}

// tanh(x) / x, the slope of the secant through zero, as a fraction n / d (so
// callers can fold the division into their own). The same continued fraction
// as tanhAcc, without its division by x.
struct Ratio { float n, d; };
inline Ratio tanhOver(float x) {
    const float x2 = x * x;
    if (x2 > 9.f) return { tanhAcc(x), x };
    return { 135135.f + x2 * (17325.f + x2 * (378.f + x2)), 135135.f + x2 * (62370.f + x2 * (3150.f + 28.f * x2)) };
}

class Ladder {
public:
    // The first estimate carries each output on from the last two samples; one
    // solve from there matches the converged answer (tools/test_ladder.cpp)
    // until the cutoff nears a fiftieth of the rate, where the waveform moves
    // too far between samples and a second solve keeps self-oscillation exact.
    int iterations = 0;        // 0: one or two as the cutoff needs (tests force 1 or 2)
    bool extrapolate = true;

    void setSampleRate(double r) { fs = float(r); piOverFs = kPi / fs; maxHz = 0.3f * fs; }
    void reset() { for (int i = 0; i < 4; ++i) s[i] = y[i] = p[i] = 0.f; }

    // hz: cutoff. k: feedback (4 = the edge of self-oscillation).
    void set(float hz, float fb) {
        hz = std::clamp(hz, 5.f, maxHz);
        G = fastTan(hz * piOverFs);
        k = fb;
    }

    float process(float x) {
        float e0 = y[0], e1 = y[1], e2 = y[2], e3 = y[3];   // estimates of this sample's outputs
        if (extrapolate) { e0 += e0 - p[0]; e1 += e1 - p[1]; e2 += e2 - p[2]; e3 += e3 - p[3]; }
        float y0 = 0.f, y1 = 0.f, y2 = 0.f, y3 = 0.f;
        const int passes = iterations > 0 ? iterations : (G > 0.045f ? 2 : 1);
        for (int it = 0; it < passes; ++it) {
            const Ratio ra = tanhOver(x - k * e3);
            const Ratio r0 = tanhOver(e0), r1 = tanhOver(e1), r2 = tanhOver(e2), r3 = tanhOver(e3);
            const float a = ra.n / ra.d, b0 = r0.n / r0.d, b1 = r1.n / r1.d, b2 = r2.n / r2.d;
            // each stage: y = (s + G * a_in * in) / (1 + G * b_out)  =  al * in + be
            const float d0 = r0.d / (r0.d + G * r0.n), d1 = r1.d / (r1.d + G * r1.n),
                        d2 = r2.d / (r2.d + G * r2.n), d3 = r3.d / (r3.d + G * r3.n);
            const float al0 = G * a * d0, al1 = G * b0 * d1, al2 = G * b1 * d2, al3 = G * b2 * d3;
            const float be0 = s[0] * d0, be1 = s[1] * d1, be2 = s[2] * d2, be3 = s[3] * d3;
            const float A = al0 * al1 * al2 * al3;
            const float B = ((be0 * al1 + be1) * al2 + be2) * al3 + be3;
            y3 = (A * x + B) / (1.f + k * A);   // the feedback loop, solved
            const float u = x - k * y3;
            y0 = al0 * u + be0;
            y1 = al1 * y0 + be1;
            y2 = al2 * y1 + be2;
            y3 = al3 * y2 + be3;
            e0 = y0; e1 = y1; e2 = y2; e3 = y3;
        }
        s[0] = 2.f * y0 - s[0]; s[1] = 2.f * y1 - s[1]; s[2] = 2.f * y2 - s[2]; s[3] = 2.f * y3 - s[3];
        for (int i = 0; i < 4; ++i) p[i] = y[i];
        y[0] = y0; y[1] = y1; y[2] = y2; y[3] = y3;
        return y3;
    }

    void copyStateFrom(const float* states, const float* outs) { for (int i = 0; i < 4; ++i) { s[i] = states[i]; y[i] = p[i] = outs[i]; } }
    const float* states() const { return s; }
    const float* outputs() const { return y; }

private:
    float fs = 192000.f, piOverFs = kPi / 192000.f, maxHz = 57600.f;
    float G = 0.f, k = 0.f;
    float s[4] {}, y[4] {}, p[4] {};   // integrator states, last outputs, the outputs before
};

} // namespace drums

namespace drums {

// The OTA cascade: Roland's four-pole filter (the IR3109 in the SH-101,
// MC-202, Juno-6/60 and Jupiter-8). Four buffered OTA stages, each a one-pole
// whose transconductance saturates on the *difference* between its input and
// its own output (an OTA: I = g tanh(V+ - V-); the transistor ladder above
// saturates each side separately). Pushed hard it slew-limits, so the cutoff
// moves with level. The feedback is clipped by a diode pair (set here so the
// self-oscillation stays within about 20 cents of the cutoff; clipped harder it
// sags flat, by 140 cents at a 2.5x higher clip level), and the stages lean
// slightly to one side (an input bias of about -0.05, which brings the even
// harmonics these chips have):
//
//   dy1/dt = wc * f(x - D(k y4) - y1),   dyi/dt = wc * f(y[i-1] - yi)
//   f(v) = (tanh(v + b) - tanh b) / (1 - tanh^2 b),   D(v) = Vd tanh(v / Vd)
//
// Solved like the ladder: trapezoidal, zero-delay feedback, secant slopes at an
// extrapolated estimate. tools/test_ota.cpp checks it against the same
// equations integrated finely.
class OtaCascade {
public:
    static constexpr float kBias = -0.05f;   // the stages' lean
    static constexpr float kDiode = 0.8f;    // the feedback clip level: low enough that self-oscillation stays in tune (about -20 cents)
    int iterations = 0;                      // 0: one or two as the cutoff needs
    bool extrapolate = true;

    void setSampleRate(double r) { fs = float(r); piOverFs = kPi / fs; maxHz = 0.3f * fs; }
    void reset() { for (int i = 0; i < 4; ++i) s[i] = y[i] = p[i] = 0.f; }
    void set(float hz, float fb) {
        hz = std::clamp(hz, 5.f, maxHz);
        G = fastTan(hz * piOverFs);
        k = fb;
    }

    // the stage's curve over its input: f(v) / v (1 at v = 0)
    static float slope(float v) {
        if (std::abs(v) < 1e-4f) return 1.f;
        constexpr float tb = -0.0499583957f, nrm = 1.00250208f;   // tanh(kBias), 1 / (1 - tanh^2(kBias))
        return (tanhAcc(v + kBias) - tb) * nrm / v;
    }
    static float stage(float v) { return v * slope(v); }

    float process(float x) {
        float e0 = y[0], e1 = y[1], e2 = y[2], e3 = y[3];
        if (extrapolate) { e0 += e0 - p[0]; e1 += e1 - p[1]; e2 += e2 - p[2]; e3 += e3 - p[3]; }
        float y0 = 0.f, y1 = 0.f, y2 = 0.f, y3 = 0.f;
        const int passes = iterations > 0 ? iterations : (G > 0.045f ? 2 : 1);
        for (int it = 0; it < passes; ++it) {
            const Ratio rd = tanhOver(k * e3 / kDiode);           // the diodes: D(k y4) = k d y4
            const float d = rd.n / rd.d;
            const float a0 = slope(x - k * d * e3 - e0), a1 = slope(e0 - e1), a2 = slope(e1 - e2), a3 = slope(e2 - e3);
            const float n0 = 1.f / (1.f + G * a0), n1 = 1.f / (1.f + G * a1), n2 = 1.f / (1.f + G * a2), n3 = 1.f / (1.f + G * a3);
            const float al0 = G * a0 * n0, al1 = G * a1 * n1, al2 = G * a2 * n2, al3 = G * a3 * n3;
            const float be0 = s[0] * n0, be1 = s[1] * n1, be2 = s[2] * n2, be3 = s[3] * n3;
            const float A = al0 * al1 * al2 * al3;
            const float B = ((be0 * al1 + be1) * al2 + be2) * al3 + be3;
            const float kd = k * d;
            y3 = (A * x + B) / (1.f + kd * A);
            const float u = x - kd * y3;
            y0 = al0 * u + be0;
            y1 = al1 * y0 + be1;
            y2 = al2 * y1 + be2;
            y3 = al3 * y2 + be3;
            e0 = y0; e1 = y1; e2 = y2; e3 = y3;
        }
        s[0] = 2.f * y0 - s[0]; s[1] = 2.f * y1 - s[1]; s[2] = 2.f * y2 - s[2]; s[3] = 2.f * y3 - s[3];
        for (int i = 0; i < 4; ++i) p[i] = y[i];
        y[0] = y0; y[1] = y1; y[2] = y2; y[3] = y3;
        return y3;
    }

    // hand the stage states over from (or to) another four-pole, so switching filters mid-note doesn't click
    void copyStateFrom(const float* states, const float* outs) { for (int i = 0; i < 4; ++i) { s[i] = states[i]; y[i] = p[i] = outs[i]; } }
    const float* states() const { return s; }
    const float* outputs() const { return y; }

private:
    float fs = 192000.f, piOverFs = kPi / 192000.f, maxHz = 57600.f;
    float G = 0.f, k = 0.f;
    float s[4] {}, y[4] {}, p[4] {};
};

} // namespace drums

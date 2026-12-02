#pragma once
// Windowed-sinc FIR decimator. The voice runs at Factor x the host rate so that
// pitch sweeps, the click and drive don't alias; this brings it back down.
// (In the plugin we may swap this for juce::dsp::Oversampling.)

#include <array>
#include <cmath>
#include <vector>

namespace drums {

template <int Factor, int Taps = 127>
class Decimator {
    static_assert(Taps % 2 == 1, "odd tap count keeps the filter linear-phase");
public:
    Decimator() {
        // Kaiser-windowed sinc, cutoff just below the output Nyquist.
        constexpr double pi = 3.14159265358979323846;   // M_PI isn't standard C++ (MSVC lacks it)
        const double fc = 0.45 / Factor;     // cycles per internal sample
        const double beta = 9.0;
        const int M = Taps - 1;
        double sum = 0.0;
        for (int n = 0; n < Taps; ++n) {
            const double m = n - M / 2.0;
            const double sinc = (std::abs(m) < 1e-9) ? 2.0 * fc
                                           : std::sin(2.0 * pi * fc * m) / (pi * m);
            const double r = 2.0 * n / M - 1.0;
            const double w = bessel0(beta * std::sqrt(1.0 - r * r)) / bessel0(beta);
            h[n] = static_cast<float>(sinc * w);
            sum += h[n];
        }
        for (auto& c : h) c = static_cast<float>(c / sum);  // unity gain at DC
        reset();
    }

    void reset() { buf.fill(0.f); pos = 0; }

    // Push Factor internal samples, get one output sample.
    float process(const float* in) {
        for (int i = 0; i < Factor; ++i) {
            buf[pos] = buf[pos + Taps] = in[i];   // mirrored ring buffer
            if (++pos == Taps) pos = 0;
        }
        // The filter is symmetric (linear phase), so pair up mirrored taps:
        // half the multiplications for the same result. Four running sums
        // instead of one let the processor overlap the additions.
        const float* x = &buf[pos];               // oldest sample first
        constexpr int M = (Taps - 1) / 2;
        float a0 = h[M] * x[M], a1 = 0.f, a2 = 0.f, a3 = 0.f;
        int n = 0;
        for (; n + 3 < M; n += 4) {
            a0 += h[n] * (x[n] + x[Taps - 1 - n]);
            a1 += h[n + 1] * (x[n + 1] + x[Taps - 2 - n]);
            a2 += h[n + 2] * (x[n + 2] + x[Taps - 3 - n]);
            a3 += h[n + 3] * (x[n + 3] + x[Taps - 4 - n]);
        }
        for (; n < M; ++n) a0 += h[n] * (x[n] + x[Taps - 1 - n]);
        return (a0 + a1) + (a2 + a3);
    }

    static constexpr int latency() { return (Taps - 1) / 2 / Factor; }

private:
    static double bessel0(double x) {
        double s = 1.0, t = 1.0;
        for (int k = 1; k < 30; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; }
        return s;
    }
    std::array<float, Taps> h{};
    std::array<float, 2 * Taps> buf{};
    int pos = 0;
};

} // namespace drums

#pragma once
// "Hardware" character: what makes the kit sound like one particular,
// slightly imperfect machine rather than a perfect simulation.
//
//   Component tolerance  each voice is slightly detuned, slightly louder or
//                        quieter, and saturates a little asymmetrically, fixed
//                        per unit (seeded), like the parts in one real machine
//   Thermal drift        pitch wanders a few cents over tens of seconds
//   Power-supply sag     loud stacked hits pull the supply down: the whole kit
//                        squashes slightly and pitches dip for a moment
//   Output transformer   low end thickens and saturates, the very top softens
//   Noise                hiss and 50 Hz mains hum (separate knob, off by default)
//
// One Circuit knob (0..1) scales everything except the noise.

#include "Common.h"

#include <array>
#include <cmath>

namespace drums {

class Hardware {
public:
    static constexpr int MaxVoices = 16;

    void prepare(double sr, uint32_t unitSeed = 0x5EED1234u) {
        fs = sr;
        Rng r(unitSeed);
        for (auto& v : voices) {
            v.cents   = r.bi() * 7.f;                       // tuning tolerance
            v.levelDb = r.bi() * 0.6f;                      // gain tolerance
            v.bias    = 0.12f + 0.25f * r.uni();            // saturation asymmetry
            if (r.uni() < 0.25f) v.bias = -v.bias;          // the odd one leans the other way
            v.fa = 0.012f + 0.035f * r.uni();               // two slow drift rates (Hz)
            v.fb = 0.06f + 0.14f * r.uni();
            v.pa = r.uni(); v.pb = r.uni();
        }
        Rng rd(unitSeed ^ 0xDECA7u);   // separate, so each unit's other tolerances stay as they were
        for (auto& v : voices) v.decay = rd.bi() * 0.06f;   // decay tolerance (v0.19): capacitors are +-20%
        env = 0.f; t = 0; counter = 0;
        sagAtt = 1.f - std::exp(-1.f / (0.003f * float(sr)));
        sagRel = 1.f - std::exp(-1.f / (0.12f * float(sr)));
        for (auto& c : xf) c = {};
        xfLpA = std::exp(-kTwoPi * 150.f / float(sr));
        noiseRng = Rng(unitSeed ^ 0xABCDEFu);
        humPhase = 0.f;
        update();
    }

    void set(float circuitAmount, float noiseAmount) {
        amount = std::clamp(circuitAmount, 0.f, 1.f);
        noise = std::clamp(noiseAmount, 0.f, 1.f);
        hfA = std::exp(-kTwoPi * (20000.f - 7000.f * amount) / float(fs));
    }

    // Call once per sample before rendering the voices.
    void tick() {
        ++t;
        if (++counter >= 64) { counter = 0; update(); }
    }

    float pitchMul(int v) const { return voices[size_t(v)].pitch * sagPitch; }
    float decayTol(int v) const { return 1.f + amount * voices[size_t(v)].decay; }
    float voiceGain(int v) const { return voices[size_t(v)].gain * sagGain; }
    float bias(int v) const { return voices[size_t(v)].bias; }
    float circuit() const { return amount; }
    float supplyGain() const { return sagGain; }   // 1 = no sag; lower while big stacks pull the supply down

    // Feed the summed voice level after rendering the voices (drives the sag).
    void feedSupply(float level) {
        env += (level - env) * (level > env ? sagAtt : sagRel);
        // only big stacks of hits pull the supply down; single hits stay clean
        const float sag = amount * std::clamp((env - 0.45f) * 1.6f, 0.f, 1.f);
        sagGain = 1.f / (1.f + 0.3f * sag);       // at most about -2 dB
        sagPitch = 1.f - 0.012f * sag;            // at most about -20 cents
    }

    // Output stage: transformer, then noise. Call on the final mix.
    void outputStage(float& l, float& r) {
        if (amount > 0.001f) {
            const float d = 1.f + 1.2f * amount;
            for (int ch = 0; ch < 2; ++ch) {
                float& x = ch == 0 ? l : r;
                auto& s = xf[size_t(ch)];
                s.lp = x + xfLpA * (s.lp - x);                     // low band
                const float lowSat = std::tanh(s.lp * d) / d;      // saturate the low band only
                float y = x - s.lp + lowSat;
                s.hf = y + hfA * (s.hf - y);                       // soften the very top
                x = s.hf;
            }
        }
        if (noise > 0.001f) {
            humPhase += 50.f / float(fs); if (humPhase >= 1.f) humPhase -= 1.f;
            const float hum = 0.6f * std::sin(kTwoPi * humPhase) + 0.3f * std::sin(2.f * kTwoPi * humPhase)
                            + 0.2f * std::sin(3.f * kTwoPi * humPhase);
            const float hissAmp = 0.00016f * noise;   // about -76 dBFS at full
            const float humAmp = 0.00025f * noise;    // about -72 dBFS at full
            l += noiseRng.bi() * hissAmp + hum * humAmp;
            r += noiseRng.bi() * hissAmp + hum * humAmp;
        }
    }

private:
    struct VoiceTol { float cents, levelDb, bias, fa, fb, pa, pb; float pitch = 1.f, gain = 1.f, decay = 0.f; };
    struct Xf { float lp = 0.f, hf = 0.f; };

    void update() {
        const double sec = double(t) / fs;
        for (auto& v : voices) {
            const float drift = 4.f * (0.6f * std::sin(kTwoPi * float(std::fmod(v.fa * sec + v.pa, 1.0)))
                                     + 0.4f * std::sin(kTwoPi * float(std::fmod(v.fb * sec + v.pb, 1.0))));
            v.pitch = semis(amount * (v.cents + drift) / 100.f);
            v.gain = std::pow(10.f, amount * v.levelDb / 20.f) * (1.f + 0.22f * amount);   // make-up for the saturation
        }
    }

    double fs = 48000.0;
    std::array<VoiceTol, MaxVoices> voices {};
    float amount = 0.f, noise = 0.f;
    float env = 0.f, sagAtt = 0.01f, sagRel = 0.001f, sagGain = 1.f, sagPitch = 1.f;
    std::array<Xf, 2> xf {};
    float xfLpA = 0.98f, hfA = 0.f;
    Rng noiseRng;
    float humPhase = 0.f;
    int64_t t = 0; int counter = 0;
};

} // namespace drums

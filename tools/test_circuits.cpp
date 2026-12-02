// Checks for the v0.19 sounds: the 808 and 909 kick and snare machines, the
// 808's clipping VCA (Grit) and the 606's oscillators on the hats, cymbal and
// cowbell, the 808's sawtooth clap, the rim's Circuit model, tom glide and
// the per-unit decay tolerance. Each check is the behaviour the circuit
// analyses describe, measured.
//   test_circuits <out dir>

#include "Kit.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace drums;
static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++failures; } else std::printf("ok:   %s\n", m); } while (0)
static constexpr double FS = 192000.0, SR = 48000.0;

template <class C> static std::vector<float> core(std::vector<float> p, float vel, double secs, uint32_t seed = 3) {
    C c; c.setSampleRate(FS); Rng r(seed); c.start(vel, p.data(), 0.f, r);
    std::vector<float> x(size_t(secs * FS)); for (auto& v : x) v = c.tick(); return x;
}
static double zcHz(const std::vector<float>& x, double fs, double a, double b) {
    int n = 0; double f = -1, l = 0;
    for (size_t i = size_t(a * fs) + 1; i < size_t(b * fs) && i < x.size(); ++i)
        if (x[i - 1] < 0 && x[i] >= 0) { const double z = (double(i) - 1 + x[i - 1] / double(x[i - 1] - x[i])) / fs; if (f < 0) f = z; else ++n; l = z; }
    return n ? n / (l - f) : 0.0;
}
static double mag(const std::vector<float>& x, double fs, double hz, double a, double b) {
    double re = 0, im = 0; const size_t i0 = size_t(a * fs), i1 = std::min(x.size(), size_t(b * fs));
    for (size_t i = i0; i < i1; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * double(i - i0) / double(i1 - i0)); const double ph = 2 * M_PI * hz * double(i) / fs; re += w * x[i] * std::cos(ph); im += w * x[i] * std::sin(ph); }
    return std::sqrt(re * re + im * im) / double(i1 - i0);
}
static float peakOf(const std::vector<float>& x) { float p = 0; for (float v : x) p = std::max(p, std::abs(v)); return p; }
static double rmsOf(const std::vector<float>& x, size_t a, size_t b) { double e = 0; for (size_t i = a; i < b && i < x.size(); ++i) e += double(x[i]) * x[i]; return std::sqrt(e / double(b - a)); }
static double lengthOf(const std::vector<float>& x, double fs, float rel = 0.01f) { const float p = peakOf(x); size_t last = 0; for (size_t i = 0; i < x.size(); ++i) if (std::abs(x[i]) > p * rel) last = i; return double(last) / fs; }
static double db(double v) { return 20.0 * std::log10(v + 1e-12); }
static int slotIdx(DrumKit& k, const char* id) { for (int s = 0; s < k.numSlots(); ++s) if (k.slotDef(s).id == id) return s; return -1; }
static std::vector<float> kitHit(const char* id, int machine, float vel, double secs, float circuit = 0.f, double tempo = 120.0,
                                 uint32_t unit = 0x5EED1234u, std::vector<std::pair<int, float>> knobs = {}) {
    DrumKit kit; kit.fxValues()[Circuit] = circuit; kit.setUnitSeed(unit); kit.prepare(SR); kit.setTempo(tempo);
    const int s = slotIdx(kit, id);
    auto* v = kit.slotValues(s); const size_t np = kit.slotDef(s).params.size();
    for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) v[np - NumCommon + size_t(c)] = 0.f;
    kit.useMachine(s, machine);
    for (auto [i, real] : knobs) v[size_t(i)] = machineToNorm(*machineSpec(kit.slotDef(s), machine, i), real);
    std::vector<float> L(size_t(secs * SR)), R(L.size());
    kit.trigger(s, vel); kit.render(L.data(), R.data(), int(L.size()));
    return L;
}

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    std::printf("808 kick\n");
    {
        const std::vector<float> p { 50, 14, 6, 0.6f, 700, 0.5f, 0.5f, 0.f };
        auto x = core<KickBridgeCore>(p, 1.f, 1.0);
        const double early = zcHz(x, FS, 0.03, 0.08), late = zcHz(x, FS, 0.25, 0.30);
        auto flat = p; flat[KickBridgeCore::Sigh] = 0.f;
        auto y = core<KickBridgeCore>(flat, 1.f, 1.0);
        std::printf("      pitch 30-80 ms %.1f Hz, 250-300 ms %.1f Hz (Sigh 60%%); without Sigh %.1f -> %.1f Hz\n", early, late, zcHz(y, FS, 0.03, 0.08), zcHz(y, FS, 0.25, 0.30));
        CHECK(late / early > 1.04 && late / early < 1.16 && std::abs(late - 50.0) < 2.0, "the sigh: pitch rises over the first 300 ms to the tuned pitch (about 20% at full Sigh)");
        CHECK(std::abs(zcHz(y, FS, 0.25, 0.30) / zcHz(y, FS, 0.03, 0.08) - 1.0) < 0.02, "without Sigh the pitch holds");
        // the attack jump: well over an octave for the first few milliseconds, so the
        // first half-cycle is over in well under the 10 ms a 50 Hz one takes
        auto firstCross = [](const std::vector<float>& v) { const size_t a = size_t(0.0005 * FS); for (size_t i = a + 1; i < v.size(); ++i) if ((v[i] < 0) != (v[a] < 0)) return double(i) / FS; return 1.0; };
        auto noJump = p; noJump[KickBridgeCore::Attack] = 0.f;
        const double tj = firstCross(x), tn = firstCross(core<KickBridgeCore>(noJump, 1.f, 0.1));
        std::printf("      first half-cycle: %.1f ms with the attack jump, %.1f ms without\n", tj * 1000, tn * 1000);
        CHECK(tj < 6.0e-3 && tn > tj * 1.8, "the attack: the first few ms ring more than an octave above the tuning");
        // level follows the pulse, not the tuning
        auto lo = core<KickBridgeCore>({ 40, 14, 6, 0.6f, 700, 0.5f, 0.5f, 0 }, 1.f, 0.6), hi = core<KickBridgeCore>({ 90, 14, 6, 0.6f, 700, 0.5f, 0.5f, 0 }, 1.f, 0.6);
        CHECK(std::abs(db(peakOf(lo)) - db(peakOf(hi))) < 3.0, "the level hardly changes with the tuning (40 Hz against 90 Hz, within 3 dB)");
        auto half = core<KickBridgeCore>(p, 0.5f, 1.0);
        std::printf("      velocity 50%%: %+.1f dB\n", db(peakOf(half)) - db(peakOf(x)));
        CHECK(db(peakOf(half)) - db(peakOf(x)) < -4.0, "a softer hit drives a smaller pulse: quieter");
        // a hit while it rings joins the ringing: no click, and not a restart
        KickBridgeCore c; c.setSampleRate(FS); Rng r(3); c.start(1.f, p.data(), 0.f, r);
        std::vector<float> two(size_t(0.4 * FS)); float step = 0.f, prev = 0.f;
        for (size_t i = 0; i < two.size(); ++i) {
            if (i == size_t(0.12 * FS)) c.retrigger(1.f, p.data(), 0.f, r);
            two[i] = c.tick();
            if (i > size_t(0.12 * FS) - 10 && i < size_t(0.12 * FS) + 400) step = std::max(step, std::abs(two[i] - prev));
            prev = two[i];
        }
        float stepRef = 0.f; for (size_t i = 1; i < 400; ++i) stepRef = std::max(stepRef, std::abs(x[i] - x[i - 1]));
        std::vector<float> fresh(x.begin(), x.begin() + long(0.28 * FS));
        double diff = 0; for (size_t i = 0; i < size_t(0.1 * FS); ++i) diff = std::max(diff, double(std::abs(two[size_t(0.12 * FS) + i] - fresh[i])));
        CHECK(step <= stepRef * 1.2f && diff > 0.05, "a second hit adds to the ringing (as the circuit does): no click, not a restart");
    }

    std::printf("\nTri kick\n");
    {
        const std::vector<float> p { 52, 26, 28, 12, 380, 0.55f, 0.5f, 0.2f };
        auto x = core<KickTriCore>(p, 1.f, 0.6);
        const double settled = zcHz(x, FS, 0.25, 0.35);
        std::printf("      settles at %.1f Hz (Tune 52)\n", settled);
        CHECK(std::abs(settled - 52.0) < 1.5, "settles at its Tune after the sweep");
        CHECK(zcHz(x, FS, 0.004, 0.02) > 80.0, "starts high and sweeps down");
        auto again = core<KickTriCore>(p, 1.f, 0.05, 99);
        double d = 0; for (size_t i = 0; i < size_t(0.005 * FS); ++i) d = std::max(d, double(std::abs(again[i] - x[i])));
        // only the attack noise differs between two hits: the body starts the same (phase reset)
        auto quiet = p; quiet[KickTriCore::Attack] = 0.f;
        auto q1 = core<KickTriCore>(quiet, 1.f, 0.05, 3), q2 = core<KickTriCore>(quiet, 1.f, 0.05, 77);
        double dq = 0; for (size_t i = 0; i < q1.size(); ++i) dq = std::max(dq, double(std::abs(q1[i] - q2[i])));
        CHECK(dq < 1e-4, "the oscillator resets on every hit: two hits start the same");
        auto od = p; od[KickTriCore::Overload] = 1.f;
        auto y = core<KickTriCore>(od, 1.f, 0.6);
        const double h3x = mag(x, FS, 3 * settled, 0.25, 0.35) / mag(x, FS, settled, 0.25, 0.35), h3y = mag(y, FS, 3 * settled, 0.25, 0.35) / mag(y, FS, settled, 0.25, 0.35);
        std::printf("      3rd harmonic: %.1f dB below the fundamental at Overload 20%%, %.1f dB at 100%%\n", -db(h3x), -db(h3y));
        CHECK(h3y > h3x * 4.0, "Overload pushes the shaper into clipping: much more 3rd harmonic");
    }

    std::printf("\nBridge and 909 snares\n");
    {
        auto s0 = core<SnareBridgeCore>({ 238, 0.45f, 150, 0.f, 0.45f, 200, 0.f, 0.f }, 1.f, 0.3);
        auto s1 = core<SnareBridgeCore>({ 238, 0.45f, 150, 0.f, 0.45f, 200, 1.f, 0.f }, 1.f, 0.3);
        const double oct0 = mag(s0, FS, 476, 0.005, 0.06), mode0 = mag(s0, FS, 378, 0.005, 0.06);
        const double oct1 = mag(s1, FS, 476, 0.005, 0.06), mode1 = mag(s1, FS, 378, 0.005, 0.06);
        std::printf("      Shell 0: 476 Hz %.1f dB, 378 Hz %.1f dB; Shell 1: 476 Hz %.1f dB, 378 Hz %.1f dB\n", db(oct0), db(mode0), db(oct1), db(mode1));
        CHECK(oct0 > mode0 * 3 && mode1 > oct1 * 3, "808 snare: an octave pair (238/476 Hz), moving to a real head's 1.59 ratio with Shell");
        auto dull = core<SnareTriCore>({ 190, 4, 150, 0.8f, 0.f, 230, 1.65f, 0.f }, 1.f, 0.2), bright = core<SnareTriCore>({ 190, 4, 150, 0.8f, 1.f, 230, 1.65f, 0.f }, 1.f, 0.2);
        const double hd = mag(dull, FS, 7000, 0.01, 0.06) + mag(dull, FS, 9000, 0.01, 0.06), hb = mag(bright, FS, 7000, 0.01, 0.06) + mag(bright, FS, 9000, 0.01, 0.06);
        CHECK(hb > hd * 2, "909 snare: Tone opens the noise's low-pass");
        auto sn0 = core<SnareBridgeCore>({ 238, 0.45f, 150, 0.f, 0.45f, 200, 0.f, 0.f }, 1.f, 0.2), sn1 = core<SnareBridgeCore>({ 238, 0.45f, 150, 1.f, 0.45f, 200, 0.f, 0.f }, 1.f, 0.2);
        CHECK(mag(sn1, FS, 238, 0.005, 0.06) > mag(sn0, FS, 238, 0.005, 0.06) * 1.2, "808 snare: Snappy also hits the shells harder (it sizes their pulse)");
    }

    std::printf("\nhats, cymbal and cowbell\n");
    {
        auto clean = core<MetalCore>({ 0, 45, 0.7f, 0, 0.4f, 25, 0.f, 0 }, 1.f, 0.1), grit = core<MetalCore>({ 0, 45, 0.7f, 0, 0.4f, 25, 0.7f, 0 }, 1.f, 0.1);
        auto hf = [](const std::vector<float>& x) { double e = 0, d = 0; for (size_t i = 1; i < size_t(0.02 * FS); ++i) { e += x[i] * x[i]; const double q = x[i] - x[i - 1]; d += q * q; } return d / e; };
        std::printf("      closed hat: Grit 0 -> 70%%: level %+.1f dB\n", db(rmsOf(grit, 0, size_t(0.03 * FS))) - db(rmsOf(clean, 0, size_t(0.03 * FS))));
        // the clipping fills the band between the six squares' partials: measure how evenly it's filled
        auto flatness = [](std::vector<float> p) {
            auto x = core<MetalCore>(p, 1.f, 0.2); const size_t a = size_t(0.02 * FS), n = size_t(0.1 * FS); double lg = 0, ar = 0; int cnt = 0;
            for (double hz = 4000; hz < 12000; hz += 20) { double re = 0, im = 0;
                for (size_t i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(n)); re += w * x[a + i] * std::cos(2 * M_PI * hz * double(i) / FS); im += w * x[a + i] * std::sin(2 * M_PI * hz * double(i) / FS); }
                const double m = re * re + im * im + 1e-20; lg += std::log(m); ar += m; ++cnt; }
            return std::exp(lg / cnt) / (ar / cnt); };
        const double f0 = flatness({ 0, 420, 0.7f, 0, 0.f, 25, 0.f, 0 }), f1 = flatness({ 0, 420, 0.7f, 0, 0.f, 25, 0.35f, 0 });
        std::printf("      open hat, spectral flatness 4-12 kHz: Grit 0 %.4f, Grit 35%% %.4f\n", f0, f1);
        CHECK(f1 > f0 * 20, "Grit: the clipping VCA fills the spectrum with dense, inharmonic partials");
        CHECK(std::abs(db(rmsOf(grit, 0, size_t(0.03 * FS))) - db(rmsOf(clean, 0, size_t(0.03 * FS)))) < 2.0, "Grit changes the character, not the level (within 2 dB)");
        MetalCore m; m.setSampleRate(FS); Rng r(1); const float pClose[8] = { 0, 45, 0.7f, 0, 0.4f, 25, 0, 1 }; m.start(1.f, pClose, 0.f, r);
        CHECK(std::abs(m.dt[0] * FS - 245.0) < 0.5 && std::abs(m.dt[5] * FS - 619.0) < 0.5, "Model 606: the 606's six oscillators (245 to 619 Hz)");
        const double slow = lengthOf(kitHit("oh", 0, 1.f, 3.0, 0.f, 80.0, 0x5EED1234u, { { 7, 2.f } }), SR), fast = lengthOf(kitHit("oh", 0, 1.f, 3.0, 0.f, 160.0, 0x5EED1234u, { { 7, 2.f } }), SR);
        const double plain = lengthOf(kitHit("oh", 0, 1.f, 3.0, 0.f, 80.0, 0x5EED1234u, { { 7, 0.f } }), SR);
        std::printf("      open hat, 606 + tempo: %.0f ms at 80 BPM, %.0f ms at 160 (808 model at 80 BPM: %.0f ms)\n", slow * 1000, fast * 1000, plain * 1000);
        CHECK(slow > fast * 1.6 && slow > plain * 1.2, "606 + tempo: the open hat's decay follows the tempo");
        auto cb0 = core<CowbellCore>({ 540, 1.48f, 260, 2640, 0.f }, 1.f, 0.3), cb1 = core<CowbellCore>({ 540, 1.48f, 260, 2640, 0.6f }, 1.f, 0.3);
        CHECK(std::abs(db(rmsOf(cb1, 0, size_t(0.15 * FS))) - db(rmsOf(cb0, 0, size_t(0.15 * FS)))) < 2.0, "cowbell Grit keeps the level (within 2 dB)");
        auto cy0 = core<CymbalCore>({ -3, 1600, 0.45f, 0, 0.4f, 0.5f, 0.f, 0 }, 1.f, 0.3), cy1 = core<CymbalCore>({ -3, 1600, 0.45f, 0, 0.4f, 0.5f, 0.5f, 0 }, 1.f, 0.3);
        CHECK(hf(cy1) > hf(cy0) * 1.1, "cymbal Grit: brighter, with the output stage's rising tilt");
    }

    std::printf("\nclap, rim, toms\n");
    {
        auto c0 = core<ClapCore>({ 1150, 9, 4, 320, 0.55f, 0.5f, 0.5f, 0.f }, 1.f, 0.4), c1 = core<ClapCore>({ 1150, 9, 4, 320, 0.55f, 0.5f, 0.5f, 1.f }, 1.f, 0.4);
        CHECK(std::abs(db(rmsOf(c1, 0, size_t(0.1 * FS))) - db(rmsOf(c0, 0, size_t(0.1 * FS)))) < 1.0, "clap Shape: the 808's sawtooth bursts at the same level");
        // sawtooth: each burst falls in a straight line, so its middle holds more than an exponential's
        auto mid = [](const std::vector<float>& x) { return rmsOf(x, size_t(0.003 * FS), size_t(0.006 * FS)) / rmsOf(x, 0, size_t(0.003 * FS)); };
        CHECK(mid(c1) > mid(c0) * 1.2, "clap Shape: bursts fall as straight ramps");
        auto r0 = core<RimCore>({ 480, 35, 0.55f, 0.4f, 0.45f, 0.f }, 1.f, 0.2), r1 = core<RimCore>({ 480, 35, 0.55f, 0.4f, 0.45f, 1.f }, 1.f, 0.2);
        std::printf("      rim: Classic %.1f dB, Circuit %.1f dB\n", db(peakOf(r0)), db(peakOf(r1)));
        CHECK(std::abs(db(peakOf(r1)) - db(peakOf(r0))) < 3.0 && lengthOf(r1, FS) < 0.12, "rim Circuit: rung resonators, at Classic's level and length");
        // tom glide: no sweep, so any fall is the tension
        const std::vector<float> tp { 120, 0, 50, 0, 600, 0, 0, 0 };
        auto hard = core<TomCore>(tp, 1.f, 0.6), soft = core<TomCore>(tp, 0.3f, 0.6);
        const double gh = zcHz(hard, FS, 0.02, 0.06) / zcHz(hard, FS, 0.4, 0.5), gs = zcHz(soft, FS, 0.02, 0.06) / zcHz(soft, FS, 0.4, 0.5);
        std::printf("      tom glide: hard hit %.2f%%, soft hit %.2f%% (early pitch over late)\n", (gh - 1) * 100, (gs - 1) * 100);
        CHECK(gh > 1.008 && gs < 1.0 + (gh - 1.0) * 0.3, "toms: a hard hit starts sharp and settles (tension); a soft one barely moves");
    }

    std::printf("\ncircuit tolerances\n");
    {
        const double a = lengthOf(kitHit("bd", 0, 1.f, 2.0, 1.f, 120, 0x1111u), SR, 0.001f), b = lengthOf(kitHit("bd", 0, 1.f, 2.0, 1.f, 120, 0x2222u), SR, 0.001f);
        const double a2 = lengthOf(kitHit("bd", 0, 1.f, 2.0, 1.f, 120, 0x1111u), SR, 0.001f), off = lengthOf(kitHit("bd", 0, 1.f, 2.0, 0.f, 120, 0x1111u), SR, 0.001f);
        const double off2 = lengthOf(kitHit("bd", 0, 1.f, 2.0, 0.f, 120, 0x2222u), SR, 0.001f);
        std::printf("      kick length, two units at full Circuit: %.0f and %.0f ms; with Circuit off: %.0f and %.0f ms\n", a * 1000, b * 1000, off * 1000, off2 * 1000);
        CHECK(std::abs(a - b) > 0.002 && std::abs(a - a2) < 1e-6 && std::abs(off - off2) < 0.002, "each unit's decays differ a little (one unit is always the same; none with Circuit off)");
    }

    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}

// Checks for the Poly machine (dsp/Poly.h, v0.30): pitch and the layers'
// octaves, Brightness and Resonance, the filter envelope, Swell and
// aftertouch, Hold and keys, vibrato, pitch bend and its glide, chords and
// stealing, Ensemble, aliasing and cost. With an output folder it also writes
// a few phrases through the kit to listen to.
//   test_poly [folder]

#include "Kit.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace drums;
static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++failures; } else std::printf("ok:   %s\n", m); } while (0)
static constexpr double FS = 192000.0, SR = 48000.0;

static double mag(const std::vector<float>& x, double fs, double hz, double a, double b) {
    double re = 0, im = 0; const size_t i0 = size_t(a * fs), i1 = std::min(x.size(), size_t(b * fs));
    for (size_t i = i0; i < i1; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * double(i - i0) / double(i1 - i0)); const double ph = 2 * M_PI * hz * double(i) / fs; re += w * x[i] * std::cos(ph); im += w * x[i] * std::sin(ph); }
    return 2.0 * std::sqrt(re * re + im * im) / double(i1 - i0);
}
static double rmsOf(const std::vector<float>& x, size_t a, size_t b) { double e = 0; b = std::min(b, x.size()); for (size_t i = a; i < b; ++i) e += double(x[i]) * x[i]; return std::sqrt(e / double(std::max<size_t>(1, b - a))); }
static double db(double v) { return 20.0 * std::log10(v + 1e-12); }
static bool finite(const std::vector<float>& x) { for (float v : x) if (!std::isfinite(v)) return false; return true; }
static double hzOf(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }
// the strongest frequency near hz (within +-range), to a hundredth of a hertz
static double peakHz(const std::vector<float>& x, double hz, double range, double a, double b) {
    double best = 0, bestHz = hz;
    for (double f = hz - range; f < hz + range; f += 0.05) { const double m = mag(x, FS, f, a, b); if (m > best) { best = m; bestHz = f; } }
    return bestHz;
}
// the spectral centroid over harmonics 1..30, in harmonics
static double brightness(const std::vector<float>& x, double f0, double a, double b) {
    double num = 0, den = 0;
    for (int k = 1; k <= 30; ++k) { const double m = std::pow(mag(x, FS, f0 * k, a, b), 2.0); num += k * m; den += m; }
    return num / (den + 1e-30);
}

//                        Note  Bright Res  Atk  Hold Rel    Swell Ens
static std::vector<float> P(float note = 69, float bright = 0.6f, float res = 0.f, float atk = 0.f, float hold = 16.f, float rel = 300.f,
                            float swell = 0.f, float ens = 0.f) {
    return { note, bright, res, atk, hold, rel, swell, ens };
}
static PolySettings S(int w1 = PolySaw, int w2 = PolySaw, float detune = 0.f) {
    PolySettings s; s.wave1 = w1; s.wave2 = w2; s.detune = detune; s.pwm = 0.f; s.hp = 20.f; s.fenv = 0.f; s.vib = 0.f; s.swellPitch = 0.f;
    return s;
}
struct Rig {
    PolyCore c; Rng r { 3 };
    explicit Rig(const PolySettings& s) { c.setSampleRate(FS); c.set = s; c.beatSec = 0.5f; }
    void note(const std::vector<float>& p, float vel = 0.9f, int key = -1) {
        if (key >= 0) c.setKey(key);
        if (!c.active) c.start(vel, p.data(), 0.f, r); else c.retrigger(vel, p.data(), 0.f, r);
    }
    std::vector<float> run(double secs) { std::vector<float> x(size_t(secs * FS)); for (auto& v : x) v = c.tick(); return x; }
};

// a 16-bit stereo WAV at 48 kHz
static void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R) {
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    const uint32_t n = uint32_t(L.size()), bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2); u32(48000); u32(48000 * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    float pk = 1e-6f; for (size_t i = 0; i < n; ++i) pk = std::max(pk, std::max(std::abs(L[i]), std::abs(R[i])));
    const float g = std::min(1.f, 0.89f / pk);
    for (size_t i = 0; i < n; ++i) { int16_t a = int16_t(std::lround(std::clamp(L[i] * g, -1.f, 1.f) * 32767.f)), b = int16_t(std::lround(std::clamp(R[i] * g, -1.f, 1.f) * 32767.f)); std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f); }
    std::fclose(f);
}

int main(int argc, char** argv) {
    std::printf("Pitch and layers\n");
    {
        Rig g(S(PolySine, PolySine)); g.note(P(69));
        auto x = g.run(0.6);
        const double hz = peakHz(x, 440.0, 6.0, 0.2, 0.6);
        std::printf("      A4 plays at %.2f Hz\n", hz);
        CHECK(std::abs(1200.0 * std::log2(hz / 440.0)) < 6.0, "A4 plays 440 Hz (within the notes' own drift)");
        CHECK(finite(x), "finite audio");
        auto s = S(PolySine, PolySine); s.feet1 = 0; s.feet2 = 2; s.mix = 0.5f;
        Rig o(s); o.note(P(69)); auto y = o.run(0.6);
        const double m220 = mag(y, FS, 220, 0.2, 0.6), m880 = mag(y, FS, 880, 0.2, 0.6), m440 = mag(y, FS, 440, 0.2, 0.6);
        std::printf("      16' and 4' sines: 220 Hz %.3f, 880 Hz %.3f, 440 Hz %.4f (only the mixer's warmth)\n", m220, m880, m440);
        CHECK(m220 > 0.02 && m880 > 0.02 && m440 < 0.15 * std::min(m220, m880), "Layer octaves: 16' plays an octave down, 4' an octave up");
        auto d = S(PolySine, PolySine, 20.f);
        Rig dt(d); dt.note(P(69)); auto z = dt.run(1.0);
        // two sines 20 cents apart beat at about 5 Hz: the level swings
        double lo = 1e9, hi = 0; for (double t = 0.3; t < 0.95; t += 0.01) { const double r = rmsOf(z, size_t(t * FS), size_t((t + 0.01) * FS)); lo = std::min(lo, r); hi = std::max(hi, r); }
        std::printf("      Detune 20 ct: the level swings %.1f dB as the layers beat\n", db(hi / lo));
        CHECK(db(hi / lo) > 6.0, "Detune: the two layers beat against each other");
    }
    std::printf("Filters\n");
    {
        Rig dark(S()), bright(S());
        dark.note(P(57, 0.3f)); bright.note(P(57, 0.75f));
        auto a = dark.run(0.5), b = bright.run(0.5);
        const double ba = brightness(a, hzOf(57), 0.2, 0.5), bb = brightness(b, hzOf(57), 0.2, 0.5);
        std::printf("      Brightness 30%%: %.2f harmonics, 75%%: %.2f\n", ba, bb);
        CHECK(bb > 1.6 * ba, "Brightness opens the low-pass");
        Rig flat(S()), peak(S());
        flat.note(P(45, 0.45f, 0.f)); peak.note(P(45, 0.45f, 0.9f));
        auto f = flat.run(0.5), q = peak.run(0.5);
        CHECK(brightness(q, hzOf(45), 0.2, 0.5) > 1.15 * brightness(f, hzOf(45), 0.2, 0.5), "Resonance: a peak at the cutoff");
        auto hs = S(); hs.hp = 1500.f;
        Rig hp(hs); hp.note(P(45, 0.9f)); auto h = hp.run(0.5);
        CHECK(mag(h, FS, hzOf(45), 0.2, 0.5) < 0.2 * mag(f, FS, hzOf(45), 0.2, 0.5), "High-Pass takes the bottom away");
        auto es = S(); es.fenv = 1.f; es.fdecay = 600.f;
        Rig env(es); env.note(P(57, 0.3f)); auto e = env.run(1.2);
        const double early = brightness(e, hzOf(57), 0.01, 0.08), late = brightness(e, hzOf(57), 0.9, 1.2);
        std::printf("      Filter Env +100%%: %.2f harmonics at the start, %.2f later\n", early, late);
        CHECK(early > 1.3 * late, "Filter Env: the filter opens at the start and closes over Filter Decay");
    }
    std::printf("Swell and aftertouch\n");
    {
        auto s = S(); s.swellMs = 800.f;
        Rig still(s), lean(s);
        still.note(P(57, 0.3f, 0.f, 0.f, 16.f, 300.f, 0.f)); lean.note(P(57, 0.3f, 0.f, 0.f, 16.f, 300.f, 1.f));
        auto a = still.run(1.5), b = lean.run(1.5);
        const double b0 = brightness(b, hzOf(57), 0.02, 0.1), b1 = brightness(b, hzOf(57), 1.1, 1.5), a1 = brightness(a, hzOf(57), 1.1, 1.5);
        const double l0 = rmsOf(b, size_t(0.02 * FS), size_t(0.1 * FS)), l1 = rmsOf(b, size_t(1.1 * FS), size_t(1.5 * FS));
        std::printf("      Swell 100%%: brightness %.2f -> %.2f harmonics (none: %.2f), level %+.1f dB\n", b0, b1, a1, db(l1 / l0));
        CHECK(b1 > 1.3 * b0 && b1 > 1.3 * a1, "Swell: the filter opens after the note starts");
        CHECK(db(l1 / l0) > 2.0, "Swell: and the note gets louder");
        s.swellPitch = 30.f;
        auto ps = s; ps.wave1 = ps.wave2 = PolySine;
        Rig rise(ps); rise.note(P(69, 0.6f, 0.f, 0.f, 16.f, 300.f, 1.f));
        auto r = rise.run(1.6);
        const double h0 = peakHz(r, 440.0, 15.0, 0.0, 0.08), h1 = peakHz(r, 440.0 * std::exp2(30.0 / 1200.0), 15.0, 1.2, 1.6);
        std::printf("      Swell Pitch 30 ct: %.1f Hz -> %.1f Hz\n", h0, h1);
        CHECK(1200.0 * std::log2(h1 / h0) > 20.0, "Swell Pitch: the note rises as it swells");
        // aftertouch on one key leans that note in; the other stays put
        Rig at(S()); at.note(P(57, 0.3f), 0.9f, 57); at.note(P(64, 0.3f), 0.9f, 64);
        at.run(0.1); at.c.pressure(64, 1.f); at.run(0.3);
        std::printf("      pressure on E only: A leans %.2f, E %.2f\n", at.c.lean(57), at.c.lean(64));
        CHECK(at.c.lean(64) > 0.9f && at.c.lean(57) < 0.05f, "Aftertouch on one key leans just that note in");
        at.c.pressure(-1, 0.5f); at.run(0.3);
        CHECK(at.c.lean(57) > 0.45f, "Channel pressure leans every note in");
    }
    std::printf("Hold, keys, release\n");
    {
        Rig h(S()); h.c.beatSec = 0.5f;   // a step: 125 ms
        h.note(P(57, 0.5f, 0.f, 0.f, 2.f, 100.f));   // Hold 2 steps: 250 ms, then a 100 ms release
        auto x = h.run(0.6);
        const double held = rmsOf(x, size_t(0.15 * FS), size_t(0.24 * FS)), after = rmsOf(x, size_t(0.45 * FS), size_t(0.55 * FS));
        std::printf("      Hold 2 steps: %.1f dB held, %.1f dB 200 ms after\n", db(held), db(after));
        CHECK(held > 0.02 && after < 0.01 * held, "Hold: a trig's note is held for Hold steps, then released");
        Rig k(S()); k.note(P(57, 0.5f, 0.f, 0.f, 0.25f, 100.f), 0.9f, 57);
        auto y = k.run(0.5);
        CHECK(rmsOf(y, size_t(0.4 * FS), size_t(0.5 * FS)) > 0.02, "a key is held until it's let go (Hold doesn't apply)");
        k.c.releaseKey(57); auto z = k.run(0.3);
        CHECK(rmsOf(z, size_t(0.2 * FS), size_t(0.3 * FS)) < 1e-3, "letting the key go releases it");
        // a tied trig renews Hold
        Rig t(S()); t.note(P(57, 0.5f, 0.f, 0.f, 2.f, 100.f));
        t.run(0.2); t.c.renewHold(); auto w = t.run(0.3);
        CHECK(rmsOf(w, size_t(0.15 * FS), size_t(0.2 * FS)) > 0.02, "a tie holds the note on for another Hold");
        // v0.39: or for the tied trig's own Hold (2 steps is 0.25 s here; renewed for 6 steps, 0.75 s)
        Rig t2(S()); t2.note(P(57, 0.5f, 0.f, 0.f, 2.f, 100.f));
        t2.run(0.2); t2.c.renewHold(6.f); auto w2 = t2.run(1.2);
        CHECK(rmsOf(w2, size_t(0.6 * FS), size_t(0.7 * FS)) > 0.02 && rmsOf(w2, size_t(1.1 * FS), size_t(1.2 * FS)) < 1e-3,
              "a tied trig with its own Hold holds the note for that long");
        Rig a(S()); a.note(P(57, 0.5f, 0.f, 800.f));
        auto v = a.run(1.0);
        CHECK(rmsOf(v, 0, size_t(0.05 * FS)) < 0.25 * rmsOf(v, size_t(0.8 * FS), size_t(1.0 * FS)), "Attack 800 ms: the note swells in");
    }
    std::printf("Vibrato and bend\n");
    {
        auto s = S(PolySine, PolySine); s.vib = 1.f; s.vibDelay = 500.f;
        Rig v(s); v.note(P(69));
        auto x = v.run(1.6);
        // the frequency wobble: zero crossings in 50 ms windows
        auto spread = [&](double a, double b) {
            double lo = 1e9, hi = 0;
            for (double t0 = a; t0 + 0.05 < b; t0 += 0.025) {
                int zc = 0; for (size_t i = size_t(t0 * FS) + 1; i < size_t((t0 + 0.05) * FS); ++i) if (x[i - 1] < 0.f && x[i] >= 0.f) ++zc;
                lo = std::min(lo, double(zc)); hi = std::max(hi, double(zc));
            }
            return hi - lo;
        };
        const double early = spread(0.05, 0.45), late = spread(1.0, 1.6);
        std::printf("      zero crossings per 50 ms vary by %.0f before the delay, %.0f after\n", early, late);
        CHECK(early <= 1.0 && late >= 2.0, "Vibrato fades in after Vibrato Delay");
        auto b = S(PolySine, PolySine); b.bendRange = 2.f;
        Rig bn(b); bn.note(P(69)); bn.c.bend = 1.f;
        auto y = bn.run(0.6);
        const double hz = peakHz(y, hzOf(71), 8.0, 0.2, 0.6);
        CHECK(std::abs(1200.0 * std::log2(hz / hzOf(71))) < 8.0, "Pitch bend: up two semitones at Bend Range 2");
        b.bendGlide = 800.f;
        Rig gl(b); gl.note(P(69)); gl.run(0.05); gl.c.bend = 1.f;
        auto z = gl.run(1.5);
        const double mid = peakHz(z, 450.0, 25.0, 0.05, 0.15), end = peakHz(z, hzOf(71), 8.0, 1.2, 1.5);
        std::printf("      Bend Glide 800 ms: %.1f Hz after 0.1 s, %.1f Hz after 1.3 s\n", mid, end);
        CHECK(mid < hzOf(71) - 10.0 && std::abs(end - hzOf(71)) < 5.0, "Bend Glide: the bend slides over, slowly");
    }
    std::printf("Chords, stealing, Ensemble, cost\n");
    {
        Rig one(S()), three(S());
        one.note(P(57)); three.note(P(57)); three.note(P(60)); three.note(P(64));
        auto a = one.run(0.5), b = three.run(0.5);
        const double r = db(rmsOf(b, size_t(0.2 * FS), b.size()) / rmsOf(a, size_t(0.2 * FS), a.size()));
        std::printf("      a three-note chord against one note: %+.1f dB\n", r);
        CHECK(r > 0.5 && r < 5.0, "a chord is a little louder than one note, not three times");
        Rig st(S()); for (int k = 0; k < 10; ++k) { st.note(P(48.f + float(k) * 2.f)); st.run(0.02); }
        auto c = st.run(0.1);
        float worst = 0.f; for (size_t i = 1; i < c.size(); ++i) worst = std::max(worst, std::abs(c[i] - c[i - 1]));
        CHECK(st.c.notesSounding() <= PolyCore::kMaxNotes, "ten notes: eight sound, the oldest give way");
        CHECK(worst < 0.05f, "and the stolen ones fade out without a click");
        Rig dry(S()), wet(S());
        dry.note(P(57, 0.6f, 0.f, 0.f, 16.f, 300.f, 0.f, 0.f)); wet.note(P(57, 0.6f, 0.f, 0.f, 16.f, 300.f, 0.f, 1.f));
        auto d = dry.run(1.0), w = wet.run(1.0);
        double xy = 0, xx = 0, yy = 0; for (size_t i = size_t(0.3 * FS); i < d.size(); ++i) { xy += double(d[i]) * w[i]; xx += double(d[i]) * d[i]; yy += double(w[i]) * w[i]; }
        const double corr = xy / std::sqrt(xx * yy + 1e-30), lv = db(std::sqrt(yy / xx));
        std::printf("      Ensemble 100%%: correlation with dry %.2f, level %+.1f dB\n", corr, lv);
        CHECK(corr < 0.85 && std::abs(lv) < 4.0, "Ensemble: the wobbling delays change the sound, not the level");
        // aliasing: a saw at C7 leaves little below its fundamental
        Rig al(S()); al.note(P(96, 1.f)); auto hi = al.run(0.4);
        double below = 0; for (double f = 200; f < 1900; f += 37) below += mag(hi, FS, f, 0.1, 0.4);
        const double fund = mag(hi, FS, hzOf(96), 0.1, 0.4);
        std::printf("      C7 saw: fundamental %.3f, everything below it %.4f\n", fund, below);
        CHECK(below < 0.05 * fund, "high notes don't alias");
        Rig cpu(S(PolySawPulse, PolyPulse, 12.f)); for (int k = 0; k < 8; ++k) cpu.note(P(48.f + float(k) * 3.f, 0.6f, 0.3f, 0.f, 16.f, 300.f, 0.5f, 1.f));
        const auto t0 = std::chrono::steady_clock::now();
        auto e = cpu.run(4.0);
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("      eight notes with Ensemble (at 192 kHz): %.1fx faster than real time\n", 4.0 / secs);
        CHECK(4.0 / secs > 3.0 && finite(e), "cost: eight notes run well within real time");
    }
    std::printf("Live knobs (v0.31)\n");
    {
        float knobs[8] = { 57, 0.3f, 0.f, 0.f, 16.f, 300.f, 0.f, 0.f };
        Rig r(S()); r.c.live = knobs;
        r.note(P(57, 0.3f));
        auto a = r.run(0.4);
        knobs[PolyCore::Bright] = 0.8f;   // turned up while the note rings
        auto b = r.run(0.4);
        const double ba = brightness(a, hzOf(57), 0.1, 0.4), bb = brightness(b, hzOf(57), 0.1, 0.4);
        std::printf("      Brightness turned 30%% -> 80%% while held: %.2f -> %.2f harmonics\n", ba, bb);
        CHECK(bb > 1.5 * ba, "turning Brightness moves a note that's already sounding");
        // a step's lock still counts: the note keeps its offset from the knob
        float k2[8] = { 57, 0.5f, 0.f, 0.f, 16.f, 300.f, 0.f, 0.f };
        Rig q(S()); q.c.live = k2;
        q.note(P(57, 0.2f));   // locked darker than the knob
        auto c = q.run(0.4);
        Rig plain(S()); plain.note(P(57, 0.2f)); auto d = plain.run(0.4);
        CHECK(std::abs(brightness(c, hzOf(57), 0.1, 0.4) - brightness(d, hzOf(57), 0.1, 0.4)) < 0.05, "a locked Brightness plays as locked until the knob moves");
    }
    std::printf("In the kit\n");
    {
        DrumKit kit; kit.prepare(SR); kit.setTempo(90);
        int u = -1; for (int s = 0; s < kit.numSlots(); ++s) if (kit.slotDef(s).id == "u1") u = s;
        const auto& d = kit.slotDef(u);
        const int m = polyMachineIndex(d);
        CHECK(m == int(d.machines.size()) - 2 && fmSynthMachineIndex(d) == m - 1 && waveMachineIndex(d) == m + 1,
              "Poly comes after the FM Synth and before Wave on every track (older choices keep their meaning)");
        CHECK(polyMachineIndex(kit.slotDef(0)) >= 0, "the kick's track has it too");
        kit.useMachine(u, m);
        CHECK(kit.playsNotes(u), "a track on Poly plays notes");
        auto* v = kit.slotValues(u); const size_t c0 = d.params.size() - NumCommon;
        for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) v[c0 + size_t(c)] = 0.f;
        auto setStart = [&](int i) {
            const auto& st = d.machines[size_t(m)].starts[size_t(i)];
            for (int k = 0; k < NumMachineParams; ++k) v[k] = machineToNorm(d.machines[size_t(m)].params[size_t(k)], st.v[size_t(k)]);
            for (const auto& [id, val] : st.settings)
                for (size_t b = 0; b < bassParams().size(); ++b) if (bassParams()[b].id == id) kit.bassValues(u)[b] = val;
        };
        auto norm = [&](float note) { return machineToNorm(d.machines[size_t(m)].params[0], note); };
        std::vector<float> L, R;
        auto render = [&](double secs) {
            std::vector<float> l(size_t(secs * SR)), r(l.size());
            for (size_t i = 0; i < l.size(); i += 256) kit.render(l.data() + i, r.data() + i, int(std::min<size_t>(256, l.size() - i)));
            L.insert(L.end(), l.begin(), l.end()); R.insert(R.end(), r.begin(), r.end());
        };
        // a trig with a step chord: three notes
        setStart(0);
        v[0] = norm(57);
        const int8_t chord[MaxStepChord] = { 3, 7, 0, 0, 0 };
        kit.trigger(u, 0.9f, nullptr, 0.f, false, false, chord);
        render(1.0);
        auto win = std::vector<float>(L.begin() + long(0.5 * SR), L.end());
        auto magSR = [&](double hz) { double re = 0, im = 0; for (size_t i = 0; i < win.size(); ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(win.size())); re += w * win[i] * std::cos(2 * M_PI * hz * double(i) / SR); im += w * win[i] * std::sin(2 * M_PI * hz * double(i) / SR); } return 2 * std::sqrt(re * re + im * im) / double(win.size()); };
        std::printf("      Strings, A minor on one step: A %.4f, C %.4f, E %.4f, C# %.5f\n", magSR(hzOf(57)), magSR(hzOf(60)), magSR(hzOf(64)), magSR(hzOf(61)));
        CHECK(magSR(hzOf(60)) > 4 * magSR(hzOf(61)) && magSR(hzOf(64)) > 4 * magSR(hzOf(61)), "a step's chord plays on Poly");
        kit.stopAll(); render(0.2);
        // MIDI-style pressure and bend through the kit
        kit.noteOn(u, 57, 0.9f); render(0.1);
        kit.pressure(u, 57, 1.f); kit.pitchBend(u, 0.5f); render(0.4);
        kit.noteOff(u, 57); kit.pitchBend(u, 0.f); render(0.5);
        CHECK(finite(L), "keys, pressure and bend through the kit: finite audio");

        if (argc > 1) {   // phrases to listen to
            const std::string dir = argv[1];
            auto phrase = [&](const char* name, int start, std::vector<std::vector<int>> chords, double stepSecs, int steps, float bendAt = -1.f) {
                kit.stopAll(); L.clear(); R.clear(); render(0.05);
                setStart(start);
                for (size_t i = 0; i < chords.size(); ++i) {
                    const auto& c = chords[i];
                    v[0] = norm(float(c[0]));
                    v[PolyCore::Hold] = machineToNorm(d.machines[size_t(m)].params[PolyCore::Hold], float(std::min(16, steps)));
                    int8_t ch[MaxStepChord] = {}; for (size_t k = 1; k < c.size() && k <= MaxStepChord; ++k) ch[k - 1] = int8_t(c[k] - c[0]);
                    kit.trigger(u, 0.85f, nullptr, 0.f, false, false, ch);
                    if (bendAt >= 0.f && i + 1 == chords.size()) { render(stepSecs * steps * bendAt); kit.pitchBend(u, 1.f); render(stepSecs * steps * (1.0 - bendAt)); kit.pitchBend(u, 0.f); }
                    else render(stepSecs * steps);
                }
                render(3.0);
                writeWav(dir + "/" + name + ".wav", L, R);
                std::printf("      wrote %s.wav\n", name);
            };
            const double step = 60.0 / 90.0 / 4.0;
            phrase("poly_strings", 0, { { 45, 57, 60, 64 }, { 41, 57, 60, 65 }, { 48, 55, 60, 64 }, { 43, 55, 59, 62 } }, step, 16);
            phrase("poly_slow_strings", 1, { { 50, 57, 62, 65 }, { 46, 58, 62, 65 }, { 43, 55, 58, 62 }, { 45, 57, 61, 64 } }, step, 16);
            kit.bassValues(u)[PolyBend] = 2.f; kit.bassValues(u)[PolyGlide] = 700.f;
            phrase("poly_brass_swell", 2, { { 48, 55, 60, 63 }, { 44, 56, 60, 63 }, { 46, 55, 58, 62 } }, step, 24, 0.6f);
            phrase("poly_pad", 4, { { 48, 60, 64, 67, 71 }, { 45, 57, 60, 64, 67 }, { 41, 57, 60, 65, 69 } }, step, 20);
            phrase("poly_choir", 5, { { 57, 60, 64 }, { 53, 60, 65 }, { 55, 59, 62 } }, step, 16);
            phrase("poly_glass", 7, { { 72, 76, 79 }, { 69, 72, 76 }, { 65, 69, 72, 76 }, { 67, 71, 74 } }, step, 8);
        }
    }
    std::printf(failures ? "%d FAILED\n" : "all Poly checks passed\n", failures);
    return failures ? 1 : 0;
}

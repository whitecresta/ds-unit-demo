// Checks for the Wave machine (dsp/Wave.h, v0.37): the tables (built-in and
// imported), pitch, Position and Scan, the Stepped mode, band-limiting at the
// top of the keyboard, each warp, Hit with its pitch envelope, Hold and keys,
// chords and stealing, and cost.
//   test_wave [folder]   (with a folder: writes every starting point to listen to)

#include "Kit.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace drums;
static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++failures; } else std::printf("ok:   %s\n", m); } while (0)
static constexpr double FS = 192000.0;

static double mag(const std::vector<float>& x, double hz, double a, double b) {
    double re = 0, im = 0; const size_t i0 = size_t(a * FS), i1 = std::min(x.size(), size_t(b * FS));
    for (size_t i = i0; i < i1; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * double(i - i0) / double(i1 - i0)); const double ph = 2 * M_PI * hz * double(i) / FS; re += w * x[i] * std::cos(ph); im += w * x[i] * std::sin(ph); }
    return 2.0 * std::sqrt(re * re + im * im) / double(i1 - i0);
}
static double rmsOf(const std::vector<float>& x, double a, double b) { double e = 0; size_t i0 = size_t(a * FS), i1 = std::min(x.size(), size_t(b * FS)); for (size_t i = i0; i < i1; ++i) e += double(x[i]) * x[i]; return std::sqrt(e / double(std::max<size_t>(1, i1 - i0))); }
static bool finite(const std::vector<float>& x) { for (float v : x) if (!std::isfinite(v)) return false; return true; }
static double hzOf(double note) { return 440.0 * std::pow(2.0, (note - 69.0) / 12.0); }
static double peakHz(const std::vector<float>& x, double hz, double range, double a, double b) {
    double best = 0, bestHz = hz;
    for (double f = hz - range; f < hz + range; f += 0.05) { const double m = mag(x, f, a, b); if (m > best) { best = m; bestHz = f; } }
    return bestHz;
}
// energy above `hz` against the total, by a crude DFT scan over a range of frequencies (dB)
static double partialsBetween(const std::vector<float>& x, double f0, int h0, int h1, double a, double b) {
    double e = 0; for (int h = h0; h <= h1; ++h) { const double m = mag(x, f0 * h, a, b); e += m * m; } return e;
}

//                          Note  Pos  Warp Scan Bright Res  Hold Release
static std::vector<float> P(float note = 57, float pos = 0.f, float warp = 0.f, float scan = 0.f, float bright = 1.f, float res = 0.f,
                            float hold = 16.f, float rel = 200.f) {
    return { note, pos, warp, scan, bright, res, hold, rel };
}
struct Rig {
    WaveCore c; Rng r { 3 };
    explicit Rig(int table = TableAnalog, int mode = WaveSmooth, int warp = WarpBend) {
        c.setSampleRate(FS); c.beatSec = 0.5f;
        c.set.table = builtInTables()[size_t(table)].get(); c.set.mode = mode; c.set.warp = warp; c.set.attackMs = 0.f;
    }
    void note(const std::vector<float>& p, float vel = 0.9f, int key = -1) {
        if (key >= 0) c.setKey(key);
        if (!c.active) c.start(vel, p.data(), 0.f, r); else c.retrigger(vel, p.data(), 0.f, r);
    }
    std::vector<float> run(double secs) { std::vector<float> x(size_t(secs * FS)); for (auto& v : x) v = c.tick(); return x; }
};

static void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R) {
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    const uint32_t n = uint32_t(L.size()), bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2); u32(48000); u32(48000 * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (size_t i = 0; i < n; ++i) { int16_t a = int16_t(std::lround(std::clamp(L[i], -1.f, 1.f) * 32767.f)), b = int16_t(std::lround(std::clamp(R[i], -1.f, 1.f) * 32767.f)); std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f); }
    std::fclose(f);
}

int main(int argc, char** argv) {
    // --- tables
    {
        const auto& t = builtInTables();
        CHECK(int(t.size()) == NumBuiltInTables, "every built-in table is made");
        bool ok = true;
        for (auto& w : t) {
            if (w->frames != 32) ok = false;
            float peak = 0; double dc = 0;
            for (float v : w->raw) { peak = std::max(peak, std::abs(v)); dc += v; }
            if (std::abs(peak - 1.f) > 1e-3f || std::abs(dc / double(w->raw.size())) > 1e-3) ok = false;
            if (!std::isfinite(peak)) ok = false;
        }
        CHECK(ok, "built-in tables: 32 frames, levelled to 1, no DC");
        { bool each = true; for (auto& w : t) for (int f = 0; f < w->frames; ++f) { float p = 0; for (int i = 0; i < 2048; ++i) p = std::max(p, std::abs(w->raw[size_t(f * 2048 + i)])); if (std::abs(p - 1.f) > 1e-3f) each = false; }
          CHECK(each, "and every frame peaks at 1 (Position changes the sound, not the level)"); }
        // a band-limited copy keeps no harmonic above its limit: check level 5 (32 harmonics) of the saw frame
        const WaveTable& a = *t[TableAnalog];
        const int lv = 5, n = a.levelSize[lv];
        const float* f = a.frame(lv, 21);   // between triangle and saw
        std::vector<std::complex<double>> s(static_cast<size_t>(n)); for (int i = 0; i < n; ++i) s[size_t(i)] = f[i];
        fftInPlace(s, false);
        double above = 0, below = 0;
        for (int h = 1; h < n / 2; ++h) (h > 32 ? above : below) += std::norm(s[size_t(h)]);
        CHECK(above < below * 1e-8, "a band-limited copy has nothing above its harmonic limit");
        CHECK(f[n] == f[0], "each copy wraps for interpolation");

        // imported: 2048-sample frames; and a sound cut at its period
        std::vector<float> frames(5 * 2048);
        for (int k = 0; k < 5; ++k) for (int i = 0; i < 2048; ++i) frames[size_t(k * 2048 + i)] = float(std::sin(2 * M_PI * (k + 1) * i / 2048.0));
        const auto imp = WaveTable::fromFrames("imp", frames.data(), 5);
        CHECK(imp->frames == 5, "frames come in as they are");
        std::vector<float> many(100 * 2048, 0.f);
        CHECK(WaveTable::fromFrames("many", many.data(), 100)->frames == WaveTable::kMaxFrames, "more frames than 64 are thinned to 64");
        std::vector<float> sound(48000);
        for (size_t i = 0; i < sound.size(); ++i) sound[i] = float(std::sin(2 * M_PI * 220.0 * double(i) / 48000.0));
        const auto cut = WaveTable::fromSound("cut", sound.data(), int(sound.size()), 48000.0 / 220.0);
        // a cycle of a sine resampled to 2048 is a sine: harmonic 1 holds it all
        std::vector<std::complex<double>> c(2048); for (int i = 0; i < 2048; ++i) c[size_t(i)] = cut->raw[size_t(i)];
        fftInPlace(c, false);
        double h1 = std::norm(c[1]), rest = 0; for (int h = 2; h < 1024; ++h) rest += std::norm(c[size_t(h)]);
        CHECK(cut->frames == 64 && rest < h1 * 1e-3, "a pitched sound is cut into single cycles");
        const auto rough = WaveTable::fromSound("rough", sound.data(), int(sound.size()), 0.0);
        CHECK(rough->frames == 23, "without a pitch, a sound is cut into 2048-sample stretches");
    }

    // --- pitch
    {
        Rig g; g.note(P(57));
        const auto x = g.run(0.5);
        CHECK(finite(x), "output is finite");
        const double hz = peakHz(x, hzOf(57), 3, 0.1, 0.5);
        CHECK(std::abs(hz - hzOf(57)) < 0.15, "Note plays its pitch");
        CHECK(rmsOf(x, 0.1, 0.5) > 0.05, "a note sounds");
    }
    // --- Position picks the frame: Analog at 0 is a sine, at 2/3 a saw-ish frame with harmonics
    {
        Rig a; a.note(P(57, 0.f)); const auto x = a.run(0.4);
        Rig b; b.note(P(57, 0.6f)); const auto y = b.run(0.4);
        const double f0 = hzOf(57);
        const double ha = partialsBetween(x, f0, 2, 10, 0.1, 0.4) / std::pow(mag(x, f0, 0.1, 0.4), 2);
        const double hb = partialsBetween(y, f0, 2, 10, 0.1, 0.4) / std::pow(mag(y, f0, 0.1, 0.4), 2);
        CHECK(ha < 1e-3 && hb > 0.1, "Position moves through the table (sine to saw)");
    }
    // --- Scan: starts higher in the table and returns to Position
    {
        Rig g; g.c.set.scanMs = 100.f; g.note(P(57, 0.f, 0.f, 1.f));
        g.run(0.002);
        const float early = g.c.framePlaying();
        g.run(0.4);
        const float late = g.c.framePlaying();
        CHECK(early > 25.f && late < 0.5f, "Scan sweeps from the end of the table back to Position");
    }
    // --- Stepped: between two frames, Smooth blends them and Stepped plays one. In Harmonics at 0.5
    // (frame 15.5 of 32) frame 15 is mostly harmonic 12 and frame 16 mostly harmonic 13.
    {
        const double f0 = hzOf(45);
        Rig s(TableHarmonics, WaveSmooth); s.note(P(45, 0.5f)); const auto xs = s.run(0.3);
        Rig t(TableHarmonics, WaveStepped); t.note(P(45, 0.5f)); const auto xt = t.run(0.3);
        const double s11 = mag(xs, f0 * 12, 0.1, 0.3), s13 = mag(xs, f0 * 13, 0.1, 0.3);
        const double t11 = mag(xt, f0 * 12, 0.1, 0.3), t13 = mag(xt, f0 * 13, 0.1, 0.3);
        CHECK(s11 > 0.5 * s13 && s13 > 0.5 * s11, "Smooth blends the frames either side");
        CHECK(t11 < 0.2 * t13, "Stepped plays one frame at a time");
    }
    // --- band-limited at the top: a saw at note 120 (8.4 kHz) at 192 kHz has nothing folding below 20 kHz
    {
        Rig g(TableAnalog); g.note(P(120, 0.66f)); const auto x = g.run(0.2);
        // energy at the fold-back of harmonics 12..30 (which would be above 96 kHz and fold) should be negligible;
        // instead check the level: harmonics below 0.74*fs are kept
        const int lv = g.c.levelPlaying();
        const double f0 = hzOf(120) * 1.0;
        CHECK(double(WaveTable::maxHarmonic(lv)) * f0 <= 0.74 * FS, "high notes read a copy with harmonics below the limit");
        CHECK(lv > 0, "and it is a reduced copy");
        Rig l(TableAnalog); l.note(P(30, 0.66f)); l.run(0.01);
        CHECK(l.c.levelPlaying() == 0, "low notes read the full table");
    }
    // --- warps change the sound, and stay finite; Crush and Vintage add steps
    {
        const double f0 = hzOf(57);
        Rig base(TableAnalog); base.note(P(57, 0.f)); const auto x0 = base.run(0.3);
        const double h0 = partialsBetween(x0, f0, 2, 20, 0.1, 0.3);
        const char* names[] = { "Bend", "Sync", "Pulse", "Mirror", "Phase", "Crush" };
        for (int w = 0; w < NumWaveWarps; ++w) {
            Rig g(TableAnalog, WaveSmooth, w); g.note(P(57, 0.f, 0.8f)); const auto x = g.run(0.3);
            const double h = partialsBetween(x, f0, 2, 20, 0.1, 0.3);
            const std::string m = std::string("warp ") + names[w] + " adds harmonics to a sine";
            CHECK(finite(x) && h > h0 * 100.0 + 1e-6, m.c_str());
        }
        Rig v(TableAnalog, WaveVintage); v.note(P(57, 0.f)); const auto xv = v.run(0.3);
        CHECK(finite(xv) && partialsBetween(xv, f0, 2, 20, 0.1, 0.3) > h0 * 10.0 + 1e-8, "Vintage is grainier than Smooth");
        // warp follows the knob live
        Rig k(TableAnalog, WaveSmooth, WarpSync); float knobs[8] = { 57, 0, 0, 0, 1, 0, 16, 200 };
        k.c.live = knobs; k.note(P(57, 0.f, 0.f)); const auto a = k.run(0.2);
        knobs[2] = 0.8f; const auto b = k.run(0.3);
        CHECK(partialsBetween(b, f0, 2, 20, 0.1, 0.3) > 100.0 * partialsBetween(a, f0, 2, 20, 0.1, 0.2) + 1e-6, "Warp moves ringing notes");
    }
    // --- Hit: a one-shot with a pitch drop
    {
        Rig g(TableBody); g.c.set.hit = true; g.c.set.pitch = 24.f; g.c.set.pdecay = 40.f;
        g.note(P(36, 0.2f, 0.f, 0.f, 0.6f, 0.f, 16.f, 300.f));
        const auto x = g.run(1.2);
        CHECK(finite(x), "a hit is finite");
        const double early = peakHz(x, hzOf(36) * 3.0, hzOf(36) * 2.5, 0.0005, 0.006);
        const double late = peakHz(x, hzOf(36), 8, 0.2, 0.4);
        CHECK(early > hzOf(36) * 1.8, "Pitch Env starts a hit above the note");
        CHECK(std::abs(late - hzOf(36)) < 1.5, "and drops to it");
        CHECK(rmsOf(x, 0.0, 0.05) > 10.0 * rmsOf(x, 0.5, 0.6), "a hit decays over Release");
        CHECK(!g.c.active, "and ends");
        // every hit starts the same
        Rig h(TableBody); h.c.set.hit = true; h.note(P(40)); const auto a = h.run(1.0);
        h.note(P(40)); const auto b = h.run(1.0);
        double diff = 0; for (size_t i = 0; i < a.size(); ++i) diff = std::max(diff, double(std::abs(a[i] - b[i])));
        CHECK(diff < 1e-4, "hits repeat exactly (from the start of the cycle)");
        // a hit on a ringing hit: no jump
        Rig q(TableBody); q.c.set.hit = true; q.note(P(40, 0.f, 0.f, 0.f, 0.6f, 0.f, 16.f, 800.f)); auto x1 = q.run(0.05);
        q.note(P(40, 0.f, 0.f, 0.f, 0.6f, 0.f, 16.f, 800.f)); const auto x2 = q.run(0.01);
        double jump = std::abs(double(x2[0] - x1.back())), step = 0; for (size_t i = 1; i < x1.size(); ++i) step = std::max(step, double(std::abs(x1[i] - x1[i - 1])));
        CHECK(jump < 3.0 * step + 1e-3, "a hit over a ringing one starts without a click");
    }
    // --- Hold, keys, chords, stealing
    {
        Rig g; g.note(P(57, 0.f, 0.f, 0.f, 1.f, 0.f, 4.f, 50.f));   // 4 steps at 120: 0.5 s
        const auto x = g.run(1.0);
        CHECK(rmsOf(x, 0.3, 0.45) > 0.05 && rmsOf(x, 0.85, 1.0) < 1e-3, "a trig holds for Hold then releases");
        Rig k; k.note(P(57, 0.f, 0.f, 0.f, 1.f, 0.f, 1.f, 50.f), 0.9f, 60);
        const auto y = k.run(1.0);
        CHECK(rmsOf(y, 0.8, 1.0) > 0.05, "a key holds until let go");
        k.c.releaseKey(60); k.run(0.5);
        CHECK(!k.c.active, "and stops after");
        Rig c; for (int n : { 57, 61, 64 }) c.note(P(float(n)));
        c.run(0.05);
        CHECK(c.c.notesSounding() == 3, "a chord plays three notes");
        Rig one; one.note(P(57)); const auto x1 = one.run(0.3);
        Rig three; for (int n : { 57, 61, 64 }) three.note(P(float(n))); const auto x3 = three.run(0.3);
        const double r = rmsOf(x3, 0.1, 0.3) / rmsOf(x1, 0.1, 0.3);
        CHECK(r > 1.05 && r < 1.8, "a chord is louder than one note, quieter than three");
        Rig s; for (int n = 0; n < 10; ++n) s.note(P(float(48 + n)));
        s.run(0.05);
        CHECK(s.c.notesSounding() == WaveCore::kMaxNotes, "no more than eight notes");
    }
    // --- sub and noise
    {
        Rig g(TableAnalog); g.c.set.sub = 1.f; g.c.set.subOct = 0; g.note(P(57, 0.f)); const auto x = g.run(0.4);
        CHECK(mag(x, hzOf(45), 0.1, 0.4) > 0.3 * mag(x, hzOf(57), 0.1, 0.4), "Sub adds an octave below");
        Rig n(TableAnalog); n.c.set.noise = 1.f; n.note(P(57, 0.f)); const auto y = n.run(0.4);
        Rig q(TableAnalog); q.note(P(57, 0.f)); const auto z = q.run(0.4);
        CHECK(mag(y, 5003.0, 0.1, 0.4) > 10.0 * mag(z, 5003.0, 0.1, 0.4), "Noise adds noise");
    }
    // --- cost: eight notes of a warped, scanning table
    {
        Rig g(TableVowels, WaveSmooth, WarpPhase); g.c.set.sub = 0.5f; g.c.set.noise = 0.1f;
        for (int n = 0; n < 8; ++n) g.note(P(float(48 + n * 3), 0.3f, 0.6f, 0.5f, 0.7f, 0.4f, 64.f, 400.f));
        const int N = int(FS * 1.0);
        const auto t0 = std::chrono::steady_clock::now();
        float acc = 0; for (int i = 0; i < N; ++i) acc += g.c.tick();
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("      eight notes: %.1f%% of real time at 4x (sum %g)\n", 100.0 * secs, double(acc));
        CHECK(secs < 0.5, "eight notes run well under real time");
    }

    // --- in the kit: every starting point, a user table, keys
    {
        constexpr double SR = 48000.0;
        DrumKit kit; kit.prepare(SR); kit.setTempo(120);
        int u = -1; for (int t = 0; t < kit.numSlots(); ++t) if (kit.slotDef(t).id == "u1") u = t;
        const auto& d = kit.slotDef(u);
        const int m = waveMachineIndex(d);
        CHECK(m == int(d.machines.size()) - 1, "Wave is the last machine on every track");
        CHECK(int(d.machines.size()) <= kReservedMachines, "and within the room kept for machines");
        CHECK(waveMachineIndex(kit.slotDef(0)) >= 0, "the kick's track has it too");
        kit.useMachine(u, m);
        CHECK(kit.playsNotes(u), "a track on Wave plays notes");
        auto* v = kit.slotValues(u); const size_t c0 = d.params.size() - NumCommon;
        for (int c : { SendDelay, SendReverb, SendChorus, SendGate }) v[c0 + size_t(c)] = 0.f;
        auto setting = [&](const std::string& id, float val) { for (size_t b = 0; b < bassParams().size(); ++b) if (bassParams()[b].id == id) kit.bassValues(u)[b] = val; };
        auto setStart = [&](size_t i) {
            const auto& st = d.machines[size_t(m)].starts[i];
            for (int k = 0; k < NumMachineParams; ++k) v[k] = machineToNorm(d.machines[size_t(m)].params[size_t(k)], st.v[size_t(k)]);
            for (const auto& [id, val] : st.settings) setting(id, val);
        };
        std::vector<float> L, R;
        auto render = [&](double secs) {
            std::vector<float> l(size_t(secs * SR)), r(l.size());
            for (size_t i = 0; i < l.size(); i += 256) kit.render(l.data() + i, r.data() + i, int(std::min<size_t>(256, l.size() - i)));
            L.insert(L.end(), l.begin(), l.end()); R.insert(R.end(), r.begin(), r.end());
        };
        auto peakOf = [&](size_t a, size_t b) { float p = 0; for (size_t i = a; i < std::min(b, L.size()); ++i) p = std::max(p, std::abs(L[i])); return p; };
        bool allOk = true;
        const auto& starts = d.machines[size_t(m)].starts;
        for (size_t i = 0; i < starts.size(); ++i) {
            kit.stopAll(); L.clear(); R.clear(); render(0.05);
            setStart(i);
            const bool hit = kit.bassValues(u)[WvHit] > 0.5f;
            const size_t from = L.size();
            // drums: four hits a beat apart; notes: a chord, then a short line
            if (hit) for (int k = 0; k < 4; ++k) { kit.trigger(u, k == 0 ? 1.f : 0.8f, nullptr, 0.f, false, false, nullptr); render(0.25); }
            else {
                const int8_t ch[MaxStepChord] = { 4, 7, 0, 0, 0 };
                kit.trigger(u, 0.9f, nullptr, 0.f, false, false, ch); render(1.5);
                for (int k = 0; k < 4; ++k) { kit.trigger(u, 0.85f, nullptr, 0.f, false, false, nullptr); render(0.25); }
            }
            render(hit ? 0.8 : 3.0);
            const float pk = peakOf(from, L.size());
            double e = 0; for (size_t j = from; j < L.size(); ++j) e += double(L[j]) * L[j]; e = std::sqrt(e / double(L.size() - from));
            const float tail = peakOf(L.size() - size_t(0.1 * SR), L.size());
            std::printf("      %-13s peak %.2f  rms %.3f  tail %.5f\n", starts[i].name.c_str(), double(pk), e, double(tail));
            if (!finite(L) || pk < 0.05f || pk > 1.5f || tail > 0.01f) allOk = false;
            if (argc > 1) {
                std::string n = starts[i].name; for (auto& ch : n) ch = ch == ' ' ? '_' : char(std::tolower(ch));
                writeWav(std::string(argv[1]) + "/wave_" + n + ".wav", L, R);
            }
        }
        CHECK(allOk, "every starting point sounds, stays in range and ends");

        // a user table: the track plays its own, and the first built-in without one
        setStart(0); setting("wave_table", 0.f);
        kit.stopAll(); L.clear(); R.clear(); kit.trigger(u, 0.9f, nullptr, 0.f, false, false, nullptr); render(0.3);
        CHECK(finite(L) && peakOf(0, L.size()) > 0.05f, "User with no table of its own plays the first built-in");
        std::vector<float> sq(2048); for (int i = 0; i < 2048; ++i) sq[size_t(i)] = i < 1024 ? 1.f : -1.f;
        kit.setWaveTable(u, WaveTable::fromFrames("square", sq.data(), 1));
        CHECK(kit.waveTable(u) && kit.waveTable(u)->frames == 1, "a track takes a table of its own");
        setting("wave_hit", 0.f); setting("wave_pitch", 0.f); setting("wave_sub", 0.f); setting("wave_noise", 0.f); setting("wave_hp", 20.f); setting("wave_fenv", 0.f);
        v[WaveCore::Note] = machineToNorm(d.machines[size_t(m)].params[0], 57.f); v[WaveCore::Bright] = 1.f; v[WaveCore::Res] = 0.f; v[WaveCore::Warp] = 0.f;
        v[WaveCore::Hold] = machineToNorm(d.machines[size_t(m)].params[WaveCore::Hold], 8.f);
        kit.stopAll(); L.clear(); R.clear(); kit.trigger(u, 0.9f, nullptr, 0.f, false, false, nullptr); render(0.6);
        auto magK = [&](double hz) { double re = 0, im = 0; const size_t a = size_t(0.2 * SR), b = size_t(0.5 * SR); for (size_t i = a; i < b; ++i) { const double w = 0.5 - 0.5 * std::cos(2 * M_PI * double(i - a) / double(b - a)); re += w * L[i] * std::cos(2 * M_PI * hz * double(i) / SR); im += w * L[i] * std::sin(2 * M_PI * hz * double(i) / SR); } return 2 * std::sqrt(re * re + im * im) / double(b - a); };
        const double f0 = hzOf(57);
        std::printf("      square table: h1 %.4f h2 %.5f h3 %.4f\n", magK(f0), magK(2 * f0), magK(3 * f0));
        CHECK(magK(3 * f0) > 0.2 * magK(f0) && magK(2 * f0) < 0.05 * magK(f0), "and plays it (a square: odd harmonics)");
        // keys and bend through the kit
        kit.stopAll(); L.clear(); R.clear();
        kit.noteOn(u, 60, 0.9f); kit.noteOn(u, 64, 0.9f); render(0.3);
        kit.pitchBend(u, 1.f); render(0.3); kit.pitchBend(u, 0.f);
        kit.noteOff(u, 60); kit.noteOff(u, 64); render(1.0);
        CHECK(finite(L) && peakOf(size_t(0.1 * SR), size_t(0.3 * SR)) > 0.05f && peakOf(L.size() - size_t(0.1 * SR), L.size()) < 1e-3f, "keys play and let go through the kit");
        kit.setWaveTable(u, nullptr);
    }

    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}

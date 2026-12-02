// Offline sequencer checks: prints which trigs fire in each bar, checks timing,
// and renders 8 bars of the demo pattern (with Fill held in bars 4 and 8).
//   g++ -std=c++17 -O2 -I../dsp test_sequencer.cpp -o test_sequencer && ./test_sequencer ../renders

#include "DemoPattern.h"
#include "Generate.h"
#include "Kit.h"
#include "Sequencer.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("FAIL: %s\n", m); ++failures; } else std::printf("ok:   %s\n", m); } while (0)

static void writeWav24(const std::string& path, const std::vector<float>& L, const std::vector<float>& R, double sr) {
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); }; auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const uint32_t n = uint32_t(L.size()), bytes = n * 6;
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2);
    u32(uint32_t(sr)); u32(uint32_t(sr) * 6); u16(6); u16(24); std::fwrite("data", 1, 4, f); u32(bytes);
    auto put = [&](float s) { s = std::clamp(s, -1.f, 1.f); int32_t v = int32_t(std::lround(s * 8388607.0));
        uint8_t b[3] = { uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16) }; std::fwrite(b, 1, 3, f); };
    for (uint32_t i = 0; i < n; ++i) { put(L[i]); put(R[i]); }
    std::fclose(f); std::printf("wrote %s\n", path.c_str());
}

struct Logged { double step; int track; float vel; bool locked; };

// Runs the engine over `bars` bars and returns every event as a position in 16th steps.
static std::vector<Logged> run(seq::Engine& e, double bpm, double sr, int bars, int block,
                               std::vector<int> fillBars = {}, drums::DrumKit* kit = nullptr,
                               std::vector<float>* L = nullptr, std::vector<float>* R = nullptr) {
    std::vector<Logged> log;
    std::vector<seq::Event> ev; ev.reserve(2048);
    const double pps = bpm / 60.0 / sr;
    const int total = int(bars * 4 / pps);
    e.start(0.0);
    for (int pos = 0; pos < total; pos += block) {
        const int n = std::min(block, total - pos);
        const double ppq = pos * pps;
        const int bar = int(ppq / 4.0);
        e.fill.store(std::find(fillBars.begin(), fillBars.end(), bar) != fillBars.end());
        ev.clear();
        e.process(ppq, pps, n, ev);
        int done = 0;
        for (auto& x : ev) {
            log.push_back({ (pos + x.offset) * pps * 4.0, x.track, x.vel, x.step && x.step->hasLocks() });
            if (kit) {
                if (x.offset > done) { kit->render(&(*L)[size_t(pos + done)], &(*R)[size_t(pos + done)], x.offset - done); done = x.offset; }
                kit->trigger(x.track, x.vel, x.step ? x.step->locks : nullptr);
            }
        }
        if (kit && n > done) kit->render(&(*L)[size_t(pos + done)], &(*R)[size_t(pos + done)], n - done);
    }
    return log;
}

int main(int argc, char** argv) {
    const std::string dir = argc > 1 ? argv[1] : ".";
    const double sr = 48000.0;
    const auto& slots = drums::kitSlots();

    // 0. Every sound's knobs fit in a step's parameter locks
    {
        size_t most = 0; for (const auto& d : slots) most = std::max(most, d.params.size());
        CHECK(most <= size_t(seq::MaxParams), ("largest sound has " + std::to_string(most) + " lockable knobs; steps hold "
              + std::to_string(seq::MaxParams)).c_str());
    }
    // 0b. Converting a v0.3/v0.4 save keeps everything
    {
        auto old = std::make_unique<seq::legacy::StateV2>();
        auto& os = old->patterns[3].tracks[2].steps[5];
        os.on = 3; os.vel = 77; os.micro = -5; os.cond = 12; os.retrig = 1; os.locks[0] = 123.f; os.locks[23] = 0.5f;
        old->patterns[3].tracks[2].length = 40; old->patterns[3].swing = 61; old->mutes[4] = 2;
        auto now = std::make_unique<seq::State>();
        seq::upgrade(*old, *now);
        const auto& ns = now->patterns[3].tracks[2].steps[5];
        CHECK(ns.isOn() && ns.accent() && ns.vel == 77 && ns.micro == -5 && ns.cond == 12 && ns.retrig == 1
              && ns.locks[0] == 123.f && ns.locks[23] == 0.5f && !drums::isLocked(ns.locks[24]) && !drums::isLocked(ns.locks[31])
              && now->patterns[3].tracks[2].length == 40 && now->patterns[3].swing == 61 && now->soloed(4),
              "a v0.3/v0.4 pattern converts with trigs, accents, locks, lengths, swing and solos intact");
    }
    // 1. Timing: a straight trig on every step lands exactly on the grid, any block size.
    {
        seq::Engine e;
        auto& T = e.state().patterns[0].tracks[0];
        for (int s = 0; s < 16; ++s) T.steps[s].on = 1;
        for (int block : { 1, 64, 256, 1000 }) {
            auto log = run(e, 120.0, sr, 1, block);
            double worst = 0; for (size_t i = 0; i < log.size(); ++i) worst = std::max(worst, std::abs(log[i].step - double(i)));
            CHECK(log.size() == 16 && worst < 0.001, ("16 trigs on the grid, block " + std::to_string(block)
                  + " (max error " + std::to_string(worst * 60.0 / 120.0 / 4.0 * 1000.0) + " ms)").c_str());
        }
    }
    // 2. Swing, micro timing, per-track scale and length
    {
        seq::Engine e;
        auto& P = e.state().patterns[0];
        P.swing = 75;                                        // off-beats delayed half a step
        P.tracks[0].steps[1].on = 1;
        P.tracks[1].steps[0].on = 1; P.tracks[1].steps[0].micro = 12;   // half a step late
        P.tracks[2].steps[0].on = 1; P.tracks[2].scale = 6;   // 2x: one trig per 8 steps of a 16-step track
        P.tracks[3].steps[0].on = 1; P.tracks[3].length = 3; // polymeter: every 3 steps
        auto log = run(e, 120.0, sr, 1, 128);
        std::map<int, std::vector<double>> by; for (auto& l : log) by[l.track].push_back(l.step);
        CHECK(by[0].size() == 1 && std::abs(by[0][0] - 1.5) < 0.01, "swing 75% moves step 2 half a step later");
        CHECK(by[1].size() == 1 && std::abs(by[1][0] - 0.5) < 0.01, "micro timing +12/384 is half a step late");
        CHECK(by[2].size() == 2 && std::abs(by[2][1] - 8.0) < 0.01, "2x track loops twice per bar");
        CHECK(by[3].size() == 6 && std::abs(by[3][2] - 6.0) < 0.01, "3-step track repeats every 3 steps");
    }
    // 3. Retrig: 1/32 over one step = 2 hits, fading
    {
        seq::Engine e;
        auto& s = e.state().patterns[0].tracks[0].steps[4];
        s.on = 1; s.vel = 100; s.retrig = 1; s.retrigRate = 4; s.retrigLen = 8; s.retrigFade = -50;  // 2 steps
        auto log = run(e, 120.0, sr, 1, 256);
        CHECK(log.size() == 4 && std::abs(log[1].step - 4.5) < 0.01 && log[3].vel < log[0].vel,
              "retrig 1/32 for 2 steps gives 4 hits, fading down");
    }
    // 4. Conditions over 8 loops of a 1-bar pattern
    {
        seq::Engine e;
        auto& P = e.state().patterns[0];
        auto set = [&](int t, const char* c) { P.tracks[t].steps[0].on = 1; P.tracks[t].steps[0].cond = seq::findCondition(c); };
        set(0, "1:2"); set(1, "2:4"); set(2, "1st"); set(3, "Not 1st"); set(4, "Fill");
        set(5, "1:2");                                   // track 5: step 1 is 1:2 ...
        P.tracks[5].steps[8].on = 1; P.tracks[5].steps[8].cond = seq::findCondition("Pre");   // ... step 9 copies it
        set(6, "Nei");                                   // track 6 follows track 5
        set(7, "50%");
        auto log = run(e, 120.0, sr, 8, 256, { 5 });
        std::map<int, std::string> pat; for (int t = 0; t < 8; ++t) pat[t] = "........";
        std::string pre = "........";
        for (auto& l : log) { if (l.track == 5 && std::fmod(l.step, 16.0) > 4.0) pre[size_t(l.step / 16.0)] = 'x';
                              else pat[l.track][size_t(l.step / 16.0 + 0.01)] = 'x'; }
        std::printf("      track 5 Pre (step 9) %s\n", pre.c_str());
        for (int t = 0; t < 8; ++t) std::printf("      track %d %-8s %s\n", t, seq::conditions()[P.tracks[t].steps[0].cond].label.c_str(), pat[t].c_str());
        CHECK(pat[0] == "x.x.x.x.", "1:2 plays loops 1,3,5,7");
        CHECK(pat[1] == ".x...x..", "2:4 plays loops 2 and 6");
        CHECK(pat[2] == "x.......", "1st plays the first loop only");
        CHECK(pat[3] == ".xxxxxxx", "Not 1st plays every loop but the first");
        CHECK(pat[4] == ".....x..", "Fill plays only while Fill is on");
        CHECK(pre == pat[5] && pat[5] == "x.x.x.x.", "Pre plays when the track's previous condition did");
        CHECK(pat[6] == pat[5], "Nei plays when the track above's condition did");
        int n50 = int(std::count(pat[7].begin(), pat[7].end(), 'x'));
        CHECK(n50 >= 1 && n50 <= 7, "50% plays some loops, not all");
    }
    // 5. Pattern change waits for the end of the pattern
    {
        seq::Engine e;
        e.state().patterns[0].tracks[0].steps[0].on = 1;
        e.state().patterns[1].tracks[1].steps[0].on = 1;
        std::vector<seq::Event> ev; ev.reserve(64);
        const double pps = 120.0 / 60.0 / sr;
        e.start(0.0);
        int t0 = 0, t1 = 0; double firstNew = -1;
        bool q = false;
        for (int pos = 0; pos < int(12.0 / pps); pos += 256) {
            if (!q && pos * pps >= 1.3) { e.queued.store(1); q = true; }   // queue during beat 2 of bar 1
            ev.clear(); e.process(pos * pps, pps, 256, ev);
            for (auto& x : ev) { (x.track == 0 ? t0 : t1)++; if (x.track == 1 && firstNew < 0) firstNew = (pos + x.offset) * pps; }
        }
        CHECK(t0 == 1 && t1 == 2 && std::abs(firstNew - 4.0) < 0.001, "queued pattern starts exactly at the next bar");
    }

    // 5b. Mute, solo and accents
    {
        seq::Engine e;
        auto& P = e.state().patterns[0];
        for (int t = 0; t < 4; ++t) P.tracks[t].steps[0].on = 1;
        P.tracks[2].steps[0].setAccent(true);
        e.state().setMuted(1, true);
        auto log = run(e, 120.0, sr, 1, 256);
        std::set<int> heard; for (auto& l : log) heard.insert(l.track);
        CHECK(heard == std::set<int>({ 0, 2, 3 }), "muted track 2 is silent");
        e.state().setSoloed(2, true); e.state().setSoloed(3, true);
        std::vector<seq::Event> ev; ev.reserve(64);
        e.start(0.0); e.process(0.0, 120.0 / 60.0 / sr, 512, ev);
        std::set<int> solo; bool acc = false; for (auto& x : ev) { solo.insert(x.track); if (x.track == 2) acc = x.accent; }
        CHECK(solo == std::set<int>({ 2, 3 }), "with tracks 3 and 4 soloed, only they play");
        CHECK(acc, "accented trig arrives flagged as an accent");
        CHECK(P.tracks[2].steps[0].isOn() && P.tracks[2].steps[0].on == 3, "accent shares the on byte (old saves stay compatible)");
        e.state().setSoloed(2, false); e.state().setSoloed(3, false);
        CHECK(!e.state().anySolo() && e.state().muted(1), "clearing solo leaves the mute as it was");
    }

    // 6. The demo pattern: log bars 1-2, render 8 bars with Fill in bars 4 and 8.
    {
        seq::Engine e; demo::load(e.state().patterns[0]);
        drums::DrumKit kit; kit.prepare(sr); kit.setMasterDb(-3.f);
        const double bpm = 120.0;
        const size_t N = size_t(8 * 4 * 60.0 / bpm * sr + 2.0 * sr);
        std::vector<float> L(N, 0.f), R(N, 0.f);
        auto log = run(e, bpm, sr, 8, 512, { 3, 7 }, &kit, &L, &R);
        for (int bar = 0; bar < 8; ++bar) {
            std::string line;
            for (auto& l : log) if (int(l.step / 16.0) == bar) {
                char b[48]; std::snprintf(b, sizeof b, "%s@%.2f%s ", slots[size_t(l.track)].id.c_str(), std::fmod(l.step, 16.0) + 1.0, l.locked ? "*" : "");
                line += b;
            }
            if (bar < 2 || bar == 3) std::printf("      bar %d: %s\n", bar + 1, line.c_str());
        }
        auto hits = [&](const char* id, int bar) { int c = 0; for (auto& l : log) if (slots[size_t(l.track)].id == id && int(l.step / 16.0) == bar) ++c; return c; };
        CHECK(hits("cy", 0) == 1 && hits("cy", 1) == 0 && hits("cy", 4) == 0, "demo: cymbal on the first loop only");
        CHECK(hits("cb", 0) == 1 && hits("cb", 1) == 0 && hits("cb", 4) == 1, "demo: cowbell every fourth loop");
        CHECK(hits("ht", 3) == 1 && hits("ht", 2) == 0, "demo: tom fill only while Fill is held");
        CHECK(hits("sd", 3) >= 4 && hits("cp", 1) == 1 && hits("cp", 0) == 0, "demo: snare roll on fill, clap every second loop");
        writeWav24(dir + "/sequencer_demo_120bpm.wav", L, R, sr);
    }

    // 7. Song mode
    {
        auto setup = [](seq::Engine& e) {
            e.setNumTracks(11);
            auto& st = e.state();
            st.patterns[0] = seq::Pattern {}; st.patterns[1] = seq::Pattern {}; st.patterns[2] = seq::Pattern {};
            st.patterns[0].tracks[0].steps[0].on = 1;                      // kick on the one
            st.patterns[1].tracks[1].steps[0].on = 1;                      // snare on the one
            st.patterns[2].length = 8; st.patterns[2].tracks[2].steps[0].on = 1; st.patterns[2].tracks[2].length = 8;   // rim, half a bar
            auto& sg = e.song();
            sg = seq::Song {};
            sg.enabled = true; sg.loop = true; sg.numRows = 3;
            sg.rows[0] = { 0, 2, 0 }; sg.rows[1] = { 1, 1, 0 }; sg.rows[2] = { 2, 2, 0 };
        };
        auto bars = [](const std::vector<Logged>& log, int track) {
            std::vector<double> v; for (auto& l : log) if (l.track == track) v.push_back(l.step); return v; };
        seq::Engine e; setup(e);
        auto log = run(e, 120.0, 48000.0, 8, 256);
        const auto k = bars(log, 0), sn = bars(log, 1), rm = bars(log, 2);
        // rows: kick x2 (bars 0-1), snare (bar 2), rim x2 at half a bar (bar 3), then it loops
        CHECK(k.size() == 4 && std::abs(k[0]) < 1e-6 && std::abs(k[1] - 16) < 1e-6 && std::abs(k[2] - 64) < 1e-6 && std::abs(k[3] - 80) < 1e-6,
              "song: row 1 plays pattern 1 twice, and the song loops after the last row");
        CHECK(sn.size() == 2 && std::abs(sn[0] - 32) < 1e-6 && std::abs(sn[1] - 96) < 1e-6, "song: row 2 plays once, a bar later");
        CHECK(rm.size() == 4 && std::abs(rm[0] - 48) < 1e-6 && std::abs(rm[1] - 56) < 1e-6, "song: a half-bar pattern repeats twice in one bar");

        seq::Engine e2; setup(e2); e2.song().rows[0].mutes = 1;   // kick muted in row 1
        auto log2 = run(e2, 120.0, 48000.0, 4, 256);
        CHECK(bars(log2, 0).empty() && bars(log2, 1).size() == 1, "song: a row's mutes silence that track in that row only");

        seq::Engine e3; setup(e3); e3.song().loop = false;
        auto log3 = run(e3, 120.0, 48000.0, 8, 256);
        CHECK(bars(log3, 0).size() == 2 && !log3.empty() && log3.back().step < 64.0, "song: with Loop off it stops after the last row");

        // block size doesn't matter, and row changes land on the exact sample
        seq::Engine e4; setup(e4);
        auto log4 = run(e4, 133.0, 44100.0, 8, 1000);
        seq::Engine e5; setup(e5);
        auto log5 = run(e5, 133.0, 44100.0, 8, 7);
        bool same = log4.size() == log5.size();
        for (size_t i = 0; same && i < log4.size(); ++i) same = std::abs(log4[i].step - log5[i].step) < 1e-3 && log4[i].track == log5[i].track;
        CHECK(same && log4.size() == 10, "song: the same trigs at any block size");

        // a 64-step track: lengthening it takes the pattern length along, so its
        // song row plays all four bars (before v0.26 the row stayed one bar long
        // and only ever played steps 1 to 16)
        {
            seq::Engine el; el.setNumTracks(11);
            auto& P = el.state().patterns[0]; P = seq::Pattern {};
            P.tracks[0].length = 64; seq::fitPatternLength(P, 0);
            for (int s : { 0, 20, 40, 60 }) P.tracks[0].steps[s].on = 1;
            el.song() = seq::Song {}; el.song().enabled = true; el.song().numRows = 1; el.song().rows[0] = { 0, 1, 0 };
            const auto kl = bars(run(el, 120.0, 48000.0, 8, 256), 0);
            CHECK(P.length == 64 && el.rowSteps(el.song().rows[0]) == 64, "song: a 64-step track makes a four-bar row");
            CHECK(kl.size() == 8 && std::abs(kl[1] - 20) < 1e-6 && std::abs(kl[3] - 60) < 1e-6 && std::abs(kl[4] - 64) < 1e-6,
                  "song: the row plays all 64 steps before it repeats");
            P.length = 16; P.tracks[1].length = 24; P.tracks[1].scale = 2; seq::fitPatternLength(P, 1);   // 24 steps at 1/2x
            CHECK(P.length == 48, "a slower track's length counts at its speed");
            P.length = 16; P.tracks[2].length = 8; seq::fitPatternLength(P, 2);
            CHECK(P.length == 16, "a shorter track leaves a pattern length set on purpose alone");
            P.tracks[3].length = 64; P.tracks[3].scale = 0; seq::fitPatternLength(P, 3);     // 512 steps at 1/8x
            CHECK(P.length == 64, "the pattern length stops at 64");
        }

        // step 1 nudged early: on Play and at each new row it plays on the downbeat
        // (before v0.26 it was lost, since nothing came before it)
        {
            seq::Engine en; setup(en);
            en.state().patterns[0].tracks[0].steps[0].micro = -6;
            en.state().patterns[1].tracks[1].steps[0].micro = -6;
            const auto lg = run(en, 120.0, 48000.0, 4, 256);
            const auto kk = bars(lg, 0), ss = bars(lg, 1);
            CHECK(kk.size() == 2 && std::abs(kk[0]) < 1e-6 && std::abs(kk[1] - 15.75) < 1e-6,
                  "song: an early step 1 plays on the one at the start, then early as set on the repeat");
            CHECK(ss.size() == 1 && std::abs(ss[0] - 32) < 1e-6, "song: an early step 1 plays on the new row's first step");
        }

        // jumping into the middle of the song (a DAW locate) lands in the right row
        seq::Engine e6; setup(e6);
        std::vector<seq::Event> ev; ev.reserve(64);
        const double pps = 120.0 / 60.0 / 48000.0;
        e6.start(8.0);   // bar 3: row 2
        e6.process(8.0, pps, 512, ev);
        CHECK(ev.size() == 1 && ev[0].track == 1 && e6.songRow.load() == 1 && e6.current.load() == 1,
              "song: starting at bar 3 plays row 2's pattern straight away");
        // DAW pre-roll before bar 1: nothing until the song starts
        seq::Engine e7; setup(e7);
        ev.clear(); e7.start(-0.01);
        e7.process(-0.01, pps, 2048, ev);
        CHECK(ev.size() == 1 && ev[0].track == 0 && std::abs(ev[0].offset - 0.01 / pps) <= 1.0, "song: a count-in before bar 1 starts the song on the one");
    }

    // 7b. Pattern changes land on the boundary at any tempo and block size (v0.20):
    // the new pattern's first trig is its own, never the old pattern's step 1
    {
        // a DAW's song position: accumulated, so boundaries fall between samples
        auto runAcc = [](seq::Engine& e, double bpm, double sr, double beats, int block, int queueAtBlock = -1, int queuePattern = 0) {
            std::vector<Logged> log; std::vector<seq::Event> ev; ev.reserve(2048);
            const double pps = bpm / 60.0 / sr;
            double ppq = 0.0; int pos = 0;
            e.start(0.0);
            for (int b = 0; ppq < beats; ++b) {
                if (b == queueAtBlock) e.queued.store(queuePattern);
                ev.clear(); e.process(ppq, pps, block, ev);
                for (auto& x : ev) log.push_back({ ppq * 4.0 + x.offset * pps * 4.0, x.track, x.vel, false });
                ppq += pps * block; pos += block;
            }
            return log;
        };
        auto fourOnFloor = [](seq::Pattern& P, int track, int len) { P = seq::Pattern {}; P.length = uint8_t(len);
            for (int t = 0; t < seq::MaxTracks; ++t) P.tracks[t].length = uint8_t(len);
            for (int k = 0; k < len; k += 4) P.tracks[track].steps[k].on = 1; };
        int wrong = 0, missing = 0, runs = 0;
        for (double bpm : { 120.0, 128.0, 133.0, 137.5 })
            for (double sr : { 44100.0, 48000.0, 96000.0 })
                for (int block : { 64, 441, 512, 1024 }) {
                    seq::Engine e; e.setNumTracks(11);
                    for (int p = 0; p < 3; ++p) fourOnFloor(e.state().patterns[p], p, 16);
                    auto& sg = e.song(); sg = seq::Song {}; sg.enabled = true; sg.loop = true; sg.numRows = 3;
                    sg.rows[0] = { 0, 1, 0 }; sg.rows[1] = { 1, 1, 0 }; sg.rows[2] = { 2, 1, 0 };
                    const auto log = runAcc(e, bpm, sr, 4.0 * 6, block);   // the song twice
                    int counted = 0;
                    for (const auto& l : log) {
                        if (l.step > 96.0 - 0.01) continue;   // the song twice: 6 bars
                        const int bar = int(std::floor((l.step + 0.01) / 16.0));   // a trig sits on the sample at or before it
                        if (l.track != bar % 3) ++wrong;   // bar b plays pattern b mod 3, so only track b mod 3
                        ++counted;
                    }
                    if (counted != 24) ++missing;
                    ++runs;
                }
        std::printf("      song rows at 4 tempos x 3 rates x 4 block sizes: %d trigs from the wrong pattern, %d runs with trigs missing\n", wrong, missing);
        CHECK(wrong == 0 && missing == 0, "song: every row change plays the new pattern from its first step, on the boundary");

        // a queued pattern of a different length starts from its own first step
        int wrongQ = 0, firstAt = -1;
        for (double bpm : { 120.0, 128.0, 133.0 }) {
            seq::Engine e; e.setNumTracks(11);
            fourOnFloor(e.state().patterns[0], 0, 16);
            auto& P1 = e.state().patterns[1]; P1 = seq::Pattern {}; P1.length = 12;
            for (int t = 0; t < seq::MaxTracks; ++t) P1.tracks[t].length = 12;
            P1.tracks[1].steps[0].on = 1;   // one trig, on its step 1
            const auto log = runAcc(e, bpm, 48000.0, 4.0 + 9.0, 512, 3, 1);   // queued early in bar 1; plays from bar 2
            std::vector<double> sn;
            for (const auto& l : log) { if (l.step > 52.0 - 0.01) continue; if (l.track == 1) sn.push_back(l.step); if (l.track == 0 && l.step > 15.9) ++wrongQ; }
            bool ok = sn.size() == 3;
            for (size_t i = 0; ok && i < sn.size(); ++i) ok = std::abs(sn[i] - (16.0 + 12.0 * double(i))) < 0.01;
            if (!ok) ++wrongQ;
            if (!sn.empty()) firstAt = int(std::lround(sn[0]));
        }
        std::printf("      queued 12-step pattern: first trig at step %d\n", firstAt);
        CHECK(wrongQ == 0, "a queued pattern starts on the boundary from its first step, and loops at its own length");
    }

    // 8. Pattern generation
    {
        using namespace gen;
        int bad = 0;
        for (int sIdx = 0; sIdx < int(styles().size()); ++sIdx)
            for (const char* b : styles()[size_t(sIdx)].bar) if (std::string(b).size() != 16) ++bad;
        CHECK(bad == 0 && styles().size() == 8, "generator: 8 styles, every bar 16 steps");
        auto count = [](const seq::Pattern& P, int t) { int n = 0; for (int k = 0; k < P.tracks[t].length; ++k) n += P.tracks[t].steps[k].isOn(); return n; };
        auto total = [&](const seq::Pattern& P) { int n = 0; for (int t = 0; t < NumTracks; ++t) n += count(P, t); return n; };

        StyleOptions o; o.style = 0; o.seed = 1234; o.density = 0.5f; o.variation = 0.f;
        seq::Pattern P; stylePattern(P, o);
        bool fourFloor = true; for (int k = 0; k < 16; ++k) fourFloor = fourFloor && (P.tracks[BD].steps[k].isOn() == (k % 4 == 0));
        CHECK(fourFloor && P.tracks[CP].steps[4].isOn() && P.tracks[CP].steps[12].isOn(), "generator: techno has four on the floor and claps on 2 and 4");
        seq::Pattern P2; stylePattern(P2, o);
        // (field by field: the structs have padding bytes, which hold whatever was there)
        auto same = [](const seq::Pattern& A, const seq::Pattern& B) {
            if (A.length != B.length || A.swing != B.swing) return false;
            for (int t = 0; t < seq::MaxTracks; ++t) {
                const auto& x = A.tracks[t]; const auto& y = B.tracks[t];
                if (x.length != y.length || x.scale != y.scale) return false;
                for (int k = 0; k < seq::MaxSteps; ++k) {
                    const auto& u = x.steps[k]; const auto& v = y.steps[k];
                    if (u.on != v.on || u.vel != v.vel || u.micro != v.micro || u.cond != v.cond || u.retrig != v.retrig
                        || u.retrigRate != v.retrigRate || u.retrigLen != v.retrigLen || u.retrigFade != v.retrigFade
                        || std::memcmp(u.locks, v.locks, sizeof(u.locks)) != 0) return false;
                }
            }
            return true;
        };
        CHECK(same(P, P2), "generator: the same seed gives the same pattern");
        o.seed = 99; seq::Pattern P3; stylePattern(P3, o);
        CHECK(std::memcmp(&P, &P3, sizeof(P)) != 0, "generator: a new seed gives a different pattern");

        int lo = 0, hi = 0, condsLo = 0, condsHi = 0;
        for (uint32_t sd = 1; sd <= 20; ++sd)
            for (int sIdx = 0; sIdx < 8; ++sIdx) {
                StyleOptions a; a.style = sIdx; a.seed = sd; a.density = 0.f; a.variation = 0.f;
                StyleOptions b = a; b.density = 1.f; b.variation = 1.f;
                seq::Pattern A, B; stylePattern(A, a); stylePattern(B, b);
                lo += total(A); hi += total(B);
                for (int t = 0; t < NumTracks; ++t) for (int k = 0; k < 16; ++k) {
                    condsLo += A.tracks[t].steps[k].cond != 0 && A.tracks[t].steps[k].cond != seq::findCondition("Fill");
                    condsHi += B.tracks[t].steps[k].cond != 0 && B.tracks[t].steps[k].cond != seq::findCondition("Fill"); }
            }
        std::printf("      generator: %.1f hits per pattern at density 0, %.1f at density 1; %d vs %d conditional trigs\n",
                    lo / 160.0, hi / 160.0, condsLo, condsHi);
        CHECK(hi > lo * 1.4 && condsHi > 100 && condsLo == 0, "generator: Density adds hits and Variation adds conditional trigs");

        bool fills = true;
        for (uint32_t sd = 1; sd <= 10; ++sd) {
            StyleOptions a; a.style = int(sd % 8); a.seed = sd;
            seq::Pattern A; stylePattern(A, a);
            int f = 0; for (int t = 0; t < NumTracks; ++t) for (int k = 12; k < 16; ++k) f += A.tracks[t].steps[k].cond == seq::findCondition("Fill");
            fills = fills && f >= 1;
        }
        CHECK(fills, "generator: every pattern has a fill for the Fill button");

        StyleOptions four; four.style = 3; four.bars = 4; four.seed = 5; four.variation = 1.f;
        seq::Pattern P4; stylePattern(P4, four);
        CHECK(P4.length == 64 && P4.tracks[BD].length == 64 && P4.swing == 52, "generator: 4 bars sets 64-step tracks and the style's swing");
        bool noClash = true;
        for (int k = 0; k < 64; ++k) noClash = noClash && !(P4.tracks[OH].steps[k].isOn() && P4.tracks[CH].steps[k].isOn());
        CHECK(noClash, "generator: open and closed hats never land on the same step");

        // playing generated patterns: they render and change from loop to loop
        seq::Engine eg; eg.setNumTracks(11);
        StyleOptions g; g.style = 0; g.seed = 7; g.variation = 0.8f; g.density = 0.6f;
        stylePattern(eg.state().patterns[0], g);
        auto glog = run(eg, 128.0, 48000.0, 8, 512);
        std::set<std::vector<int>> loops;
        for (int b = 0; b < 8; ++b) { std::vector<int> v; for (auto& l : glog) if (l.step >= b * 16 && l.step < b * 16 + 16) v.push_back(l.track * 100 + int(l.step) % 16); loops.insert(v); }
        CHECK(loops.size() >= 3, "generator: with Variation, loops differ from one another");

        // Euclidean
        auto e38 = euclid(3, 8, 0);
        std::string s38; for (bool b : e38) s38 += b ? 'x' : '.';
        auto e516 = euclid(5, 16, 2); int n516 = 0; for (bool b : e516) n516 += b;
        CHECK(s38 == "x..x..x." && n516 == 5 && euclid(0, 7, 3).size() == 7, "euclidean: 3 in 8 is x..x..x., 5 in 16 has five hits");
        std::string r1; for (bool b : euclid(3, 8, 1)) r1 += b ? 'x' : '.';
        CHECK(r1 == "..x..x.x", "euclidean: rotate turns the rhythm by a step");
        seq::Track T; T.steps[3].on = 1; T.steps[3].vel = 77; T.steps[3].locks[0] = 0.4f; T.steps[5].on = 1;
        applyEuclid(T, 3, 8, 0);
        CHECK(T.length == 8 && T.steps[0].isOn() && T.steps[3].isOn() && T.steps[3].vel == 77 && T.steps[3].locks[0] == 0.4f && !T.steps[5].isOn(),
              "euclidean: trigs that stay keep their level and locks; others go");

        // Mutate and humanise
        seq::Pattern M; StyleOptions m; m.style = 1; m.seed = 3; stylePattern(M, m);
        seq::Pattern M0 = M;
        int changed = 0, anchorsKept = 1;
        for (int t = 0; t < NumTracks; ++t) mutate(M.tracks[t], 0.5f, 100u + uint32_t(t));
        for (int t = 0; t < NumTracks; ++t) for (int k = 0; k < 16; ++k)
            changed += std::memcmp(&M.tracks[t].steps[k], &M0.tracks[t].steps[k], sizeof(seq::Step)) != 0;
        for (int k = 0; k < 16; k += 4) anchorsKept &= M.tracks[BD].steps[k].isOn();
        std::printf("      mutate at 50%%: %d steps changed, %d hits before, %d after\n", changed, total(M0), total(M));
        CHECK(changed >= 8 && anchorsKept && std::abs(total(M) - total(M0)) <= total(M0) / 3, "mutate: a variation that keeps the kick on the beat");
        seq::Track E; mutate(E, 1.f, 5);
        int eHits = 0; for (auto& st : E.steps) eHits += st.isOn();
        CHECK(eHits == 0, "mutate: an empty track stays empty");
        seq::Pattern H = M0;
        for (int t = 0; t < NumTracks; ++t) humanise(H.tracks[t], 1.f, 1.f, 50u + uint32_t(t), t == BD);
        int velCh = 0, microCh = 0, maxMicro = 0, maxKick = 0;
        for (int t = 0; t < NumTracks; ++t) for (int k = 0; k < 16; ++k) {
            const auto& a = M0.tracks[t].steps[k]; const auto& b = H.tracks[t].steps[k];
            if (!a.isOn()) continue;
            velCh += a.vel != b.vel; microCh += a.micro != b.micro; maxMicro = std::max(maxMicro, std::abs(int(b.micro)));
            if (t == BD) maxKick = std::max(maxKick, std::abs(int(b.micro)));
        }
        CHECK(velCh > total(M0) / 2 && microCh > total(M0) / 2 && maxMicro <= 7 && maxKick <= 4, "humanise: nudges levels and timing, the kick less");
    }

    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}

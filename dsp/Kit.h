#pragma once
// The drum kit: which sounds exist, their knobs, MIDI notes and choke groups,
// plus the engine that renders them. No JUCE dependency, so the same code
// runs in the plugin and in the offline render tool.

#include "Character.h"
#include "Effects.h"
#include "Spaces.h"
#include "Tape.h"
#include "Eq.h"
#include "FmDrums.h"
#include "CircuitDrums.h"
#include "Arp.h"
#include "Lfo.h"
#include "Voice.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

namespace drums {

enum class Unit { Hz, Semis, Ms, Percent, Db, Pan, Ratio, Count, Choice, Bipolar, Bits, OffPercent, Seconds, Morph, Fade, Phase, Machine,
                  Cents, LoopPoint, HoldMs,
                  Note,    // v0.20: a MIDI note number, shown as its name (C2)
                  Shape,    // v0.20: the Bass machine's Wave (0..1 across the Model D's six shapes)
                  SawPulse,    // v0.21: the OTA Bass's Wave (saw, saw and pulse, pulse)
                  FmRatio,     // v0.24: the FM Synth's Ratio (0..1 through its set of ratios)
                  FmFeedback,   // v0.24: the FM Synth's Feedback (-1 square .. +1 saw)
                  OffHz,        // v0.26: a frequency whose lowest setting is Off (the master EQ's Low Cut)
                  GainDb,       // v0.26: an EQ gain, shown with its sign (+3.0 dB, -2.5 dB, 0 dB)
                  FaderDb,      // v0.26: a mixer fader, -inf at the bottom
                  Steps };      // v0.30: a length in sixteenth steps (Poly's Hold)

struct ParamSpec {
    std::string id;     // e.g. "tune"; plugin ID becomes "<slot>_<id>"
    std::string name;   // knob label
    float min, max, def;
    float centre;       // value at the knob's midpoint (0 = linear)
    Unit unit;
    float step = 0.f;   // 1 for whole-number knobs
    std::vector<std::string> choices = {};   // labels for Unit::Choice
};

enum class CoreType { Body, Tom, Snare, Rim, Clap, Metal, Cymbal, Cowbell, FmKick, FmTom, FmSnare, FmMetal, FmClap, FmPerc, Sample,
                      KickTri, KickBridge, SnareTri, SnareBridge,
                      Bass,     // v0.20
                      BassOta,     // v0.21
                      FmSynth,   // v0.24
                      Poly,    // v0.30
                      Wave };  // v0.37

constexpr int NumMachineParams = 8;
constexpr int MaxStepChord = 5;   // a step's chord: notes beyond its own (seq::MaxChordNotes)

// A named starting sound: real values for a machine's knobs, in order.
// algo: the FM Synth's algorithm (-1: none). settings: track settings (bassParams ids) it sets too (Poly, v0.30).
struct StartPoint { std::string name; std::array<float, NumMachineParams> v; int algo = -1; std::vector<std::pair<std::string, float>> settings = {}; };

// A machine: one way a track can make its sound, with up to eight knobs.
struct MachineDef {
    std::string name;
    CoreType type;
    std::vector<ParamSpec> params;   // up to NumMachineParams, in real units
    std::vector<StartPoint> starts = {};
    // the view's XY pad: the knob it moves sideways (with named zones) and up and down
    int xKnob = -1, yKnob = -1;
    std::vector<std::string> xZones = {};
    std::string origin = {};         // on a utility track: the drum track and machine it's borrowed from ("bd:0")
    std::string yTop = "Long", yBottom = "Short";   // the XY pad's labels for its up-and-down knob
};

struct SlotDef {
    std::string id, name;
    int note;           // General MIDI drum note
    CoreType type;      // the track's own (Analog) sound
    int chokeGroup;     // 0 = none; slots sharing a group cut each other off
    // Knobs: NumMachineParams generic machine knobs (stored 0..1, meaning set by
    // the current machine), then the common knobs (Drive ... LFO).
    std::vector<ParamSpec> params;
    std::vector<MachineDef> machines = {};   // drum tracks: [0] Analog, [1] FM, [2] Sample, then (kick, snare) [3] 909, [4] 808;
                                             // utility tracks: Sample, every drum's Analog and FM, the 909 and 808 kick and snare, then Bass, then FM Synth
    int legacyOwn = 0;  // how many own knobs the sound had before machines (v0.6), for converting old projects
    bool utility = false;   // a utility track: Sample by default, or any drum's voice
};

// Machines by kind rather than by position (utility tracks list them differently).
inline bool isFmType(CoreType t) {
    return t == CoreType::FmKick || t == CoreType::FmTom || t == CoreType::FmSnare || t == CoreType::FmMetal || t == CoreType::FmClap || t == CoreType::FmPerc;
}
inline bool isSampleMachine(const SlotDef& d, int m) { return m >= 0 && m < int(d.machines.size()) && d.machines[size_t(m)].type == CoreType::Sample; }
inline int sampleMachineIndex(const SlotDef& d) { for (size_t i = 0; i < d.machines.size(); ++i) if (d.machines[i].type == CoreType::Sample) return int(i); return -1; }
inline bool isFmMachine(const SlotDef& d, int m) { return m >= 0 && m < int(d.machines.size()) && isFmType(d.machines[size_t(m)].type); }

// The Sample machine's knobs (the same on every track).
enum MachineIndex { MachineAnalog = 0, MachineFm = 1, MachineSample = 2, MachineTri = 3, MachineBridge = 4 };

// The 909 and 808 machines on the kick and snare tracks (see CircuitDrums.h).
inline std::vector<MachineDef> circuitMachines(const std::string& id) {
    if (id == "bd") return {
        { "Tri", CoreType::KickTri, {
            { "tune",       "Tune",        30.f, 120.f, 52.f, 60.f, Unit::Hz },
            { "sweep",      "Sweep",       0.f, 48.f, 26.f, 0.f, Unit::Semis },
            { "sweeptime",  "Sweep Time",  2.f, 150.f, 28.f, 35.f, Unit::Ms },
            { "hold",       "Hold",        0.f, 200.f, 12.f, 40.f, Unit::Ms },
            { "decay",      "Decay",       30.f, 2000.f, 380.f, 400.f, Unit::Ms },
            { "attack",     "Attack",      0.f, 1.f, 0.55f, 0.f, Unit::Percent },
            { "attacktone", "Attack Tone", 0.f, 1.f, 0.5f, 0.f, Unit::Percent },
            { "overload",   "Overload",    0.f, 1.f, 0.2f, 0.f, Unit::Percent } } },
        { "Bridge", CoreType::KickBridge, {
            { "tune",       "Tune",        30.f, 120.f, 50.f, 55.f, Unit::Hz },
            { "attack",     "Attack",      0.f, 24.f, 14.f, 0.f, Unit::Semis },
            { "attacktime", "Attack Time", 0.5f, 15.f, 6.f, 6.f, Unit::Ms },
            { "sigh",       "Sigh",        0.f, 1.f, 0.6f, 0.f, Unit::Percent },
            { "decay",      "Decay",       60.f, 5000.f, 700.f, 600.f, Unit::Ms },
            { "tone",       "Tone",        0.f, 1.f, 0.5f, 0.f, Unit::Percent },
            { "punch",      "Punch",       0.f, 1.f, 0.5f, 0.f, Unit::Percent },
            { "clip",       "Clip",        0.f, 1.f, 0.1f, 0.f, Unit::Percent } } } };   // the circuit's op-amp clipping
    if (id == "sd") return {
        { "Tri", CoreType::SnareTri, {
            { "tune",       "Tune",        120.f, 400.f, 190.f, 200.f, Unit::Hz },
            { "sweep",      "Sweep",       0.f, 12.f, 4.f, 0.f, Unit::Semis },
            { "bodydecay",  "Body Decay",  30.f, 600.f, 150.f, 150.f, Unit::Ms },
            { "snappy",     "Snappy",      0.f, 1.f, 0.65f, 0.f, Unit::Percent },
            { "tone",       "Tone",        0.f, 1.f, 0.55f, 0.f, Unit::Percent },
            { "snapdecay",  "Snap Decay",  40.f, 900.f, 230.f, 250.f, Unit::Ms },
            { "interval",   "Interval",    1.2f, 2.5f, 1.65f, 0.f, Unit::Ratio },
            { "grit",       "Grit",        0.f, 1.f, 0.2f, 0.f, Unit::Percent } } },
        { "Bridge", CoreType::SnareBridge, {
            { "tune",       "Tune",        120.f, 400.f, 238.f, 230.f, Unit::Hz },
            { "tone",       "Tone",        0.f, 1.f, 0.45f, 0.f, Unit::Percent },
            { "decay",      "Decay",       30.f, 600.f, 150.f, 150.f, Unit::Ms },
            { "snappy",     "Snappy",      0.f, 1.f, 0.6f, 0.f, Unit::Percent },
            { "snaptone",   "Snap Tone",   0.f, 1.f, 0.45f, 0.f, Unit::Percent },
            { "snapdecay",  "Snap Decay",  30.f, 800.f, 200.f, 220.f, Unit::Ms },
            { "shell",      "Shell",       0.f, 1.f, 0.f, 0.f, Unit::Percent },
            { "clip",       "Clip",        0.f, 1.f, 0.1f, 0.f, Unit::Percent } } } };
    return {};
}
// The Bass machine (utility tracks): a Model D-style mono voice (see Bass.h).
inline MachineDef bassMachine() {
    MachineDef m { "Bass", CoreType::Bass, {
        { "note",    "Note",      12.f, 96.f, 36.f, 0.f, Unit::Note, 1.f },
        { "wave",    "Wave",      0.f, 1.f, 0.4f, 0.f, Unit::Shape },
        { "detune",  "Detune",    0.f, 50.f, 0.f, 8.f, Unit::Cents },
        { "cutoff",  "Cutoff",    20.f, 12000.f, 420.f, 700.f, Unit::Hz },
        { "res",     "Resonance", 0.f, 1.f, 0.3f, 0.f, Unit::Percent },
        { "contour", "Contour",   0.f, 1.f, 0.45f, 0.f, Unit::Percent },
        { "decay",   "Decay",     30.f, 3000.f, 350.f, 400.f, Unit::Ms },
        { "glide",   "Glide",     0.f, 1000.f, 0.f, 120.f, Unit::Ms } } };
    //                          Note  Wave  Detune Cutoff  Res   Contour Decay  Glide
    m.starts = { { "Classic", { 36.f, 0.4f,  6.f,  380.f, 0.25f, 0.45f, 450.f,   0.f } },
                 { "Acid",    { 36.f, 0.4f,  0.f,  240.f, 0.78f, 0.6f,  180.f,  70.f } },
                 { "Sub",     { 36.f, 0.f,   0.f,  200.f, 0.1f,  0.12f, 700.f,   0.f } },
                 { "Rubber",  { 36.f, 0.62f, 4.f,  300.f, 0.45f, 0.55f, 240.f,   0.f } },
                 { "Reese",   { 36.f, 0.4f, 24.f,  520.f, 0.2f,  0.15f, 1400.f,  0.f } },
                 { "Pluck",   { 48.f, 0.85f, 0.f,  600.f, 0.35f, 0.7f,  110.f,   0.f } } };
    m.xKnob = 3; m.yKnob = 4;   // the pad: Cutoff across, Resonance up
    m.yTop = "Resonant"; m.yBottom = "Smooth";
    return m;
}
// The Bass's arpeggiator (v0.20): settings per utility track (see Arp.h and
// DrumKit's arp section). Not lockable per step.
inline const std::vector<ParamSpec>& arpParams() {
    static const std::vector<ParamSpec> p = [] {
        std::vector<std::string> chords;
        for (int i = 0; i < NumArpChords; ++i) chords.push_back(arpChords()[i].name);
        chords.push_back("Custom");
        chords.push_back("Triad in key");   // v0.29: from the project's key and scale
        chords.push_back("7th in key");
        return std::vector<ParamSpec> {
            { "arp_mode",  "Mode",    0.f, 5.f, 0.f, 0.f, Unit::Choice, 1.f, { "Off", "Up", "Down", "Up & Down", "Order", "Random" } },
            { "arp_rate",  "Rate",    0.f, 6.f, float(ArpSixteenth), 0.f, Unit::Choice, 1.f, { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32", "Trig" } },
            { "arp_oct",   "Octaves", 1.f, 4.f, 1.f, 0.f, Unit::Count, 1.f },
            { "arp_gate",  "Gate",    0.05f, 1.05f, 0.5f, 0.f, Unit::Percent },   // above 100%: Legato
            { "arp_chord", "Chord",   0.f, float(NumChordChoices - 1), 0.f, 0.f, Unit::Choice, 1.f, chords },
            { "arp_latch", "Latch",   0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, { "Off", "On" } },
            // v0.22: the rhythm row and the keyboard's own chord (bit masks; shown as pictures, not numbers)
            { "arp_rests",   "Rests",   0.f, 65535.f, 0.f, 0.f, Unit::Count, 1.f },
            { "arp_accents", "Accents", 0.f, 65535.f, 0.f, 0.f, Unit::Count, 1.f },
            { "arp_len",     "Steps",   1.f, 16.f, 16.f, 0.f, Unit::Count, 1.f },
            { "arp_custom",  "Custom Chord", 0.f, 8191.f, 145.f, 0.f, Unit::Count, 1.f },   // 145: root, major third, fifth
        };
    }();
    return p;
}
constexpr float kArpLegato = 1.025f;   // Gate at or above this: Legato

// The Bass's OTA model (v0.21, on the lines of the SH-101): the same knobs in
// the same places, except knob 3 (Sub instead of Detune), so a line, its locks
// and the arp play on either model.
inline MachineDef bassOtaMachine() {
    MachineDef m = bassMachine();
    m.name = "Bass OTA";
    m.type = CoreType::BassOta;
    m.params[1] = { "wave", "Wave", 0.f, 1.f, 0.35f, 0.f, Unit::SawPulse };
    m.params[2] = { "sub",  "Sub",  0.f, 1.f, 0.6f, 0.f, Unit::Percent };
    m.params[5].name = "Env";
    //                          Note  Wave  Sub   Cutoff  Res   Env    Decay  Glide
    m.starts = { { "Classic", { 36.f, 0.5f,  0.6f, 330.f, 0.2f,  0.45f, 320.f,   0.f } },
                 { "Acid",    { 36.f, 0.f,   0.f,  260.f, 0.75f, 0.6f,  190.f,  70.f } },
                 { "Sub",     { 36.f, 0.f,   1.f,  150.f, 0.05f, 0.1f,  900.f,   0.f } },
                 { "Stab",    { 48.f, 0.5f,  0.3f, 500.f, 0.35f, 0.7f,  140.f,   0.f } },
                 { "Zap",     { 48.f, 1.f,   0.f,  200.f, 0.6f,  1.f,    90.f,   0.f } },
                 { "Plonk",   { 36.f, 0.75f, 0.5f, 450.f, 0.3f,  0.55f, 220.f,   0.f } } };
    return m;
}
// The FM Synth (v0.24, utility tracks): four operators, six algorithms, up to
// six notes at once (see FmSynth.h). Its algorithm, attack and Vintage are
// track settings (bassParams).
inline MachineDef fmSynthMachine() {
    MachineDef m { "FM Synth", CoreType::FmSynth, {
        { "note",     "Note",       24.f, 108.f, 60.f, 0.f, Unit::Note, 1.f },
        { "ratio",    "Ratio",      0.f, 1.f, 1.f / 13.f, 0.f, Unit::FmRatio },
        { "bright",   "Brightness", 0.f, 1.f, 0.42f, 0.f, Unit::Percent },
        { "pluck",    "Pluck",      3.f, 4000.f, 900.f, 300.f, Unit::Ms },
        { "sustain",  "Sustain",    0.f, 1.f, 0.15f, 0.f, Unit::Percent },
        { "feedback", "Feedback",   -1.f, 1.f, 0.f, 0.f, Unit::FmFeedback },
        { "detune",   "Detune",     0.f, 100.f, 4.f, 12.f, Unit::Cents },
        { "decay",    "Decay",      40.f, 12000.f, 2600.f, 1200.f, Unit::Ms } } };
    constexpr float r1 = 1.f / 13.f, r2 = 3.f / 13.f, r35 = 6.f / 13.f, r4 = 7.f / 13.f;
    //                          Note  Ratio Bright Pluck  Sus    Fb     Detune Decay
    m.starts = { { "E.Piano", { 60.f, r1,   0.42f, 900.f, 0.15f, 0.f,   4.f,  2600.f }, FmPairs },
                 { "Bells",   { 72.f, r35,  0.5f, 2500.f, 0.1f,  0.f,   6.f,  5000.f }, FmStack },
                 { "Bass",    { 36.f, r1,   0.55f, 180.f, 0.25f, 0.35f, 0.f,   700.f }, FmStackSub },
                 { "Brass",   { 60.f, r1,   0.6f,  250.f, 0.5f,  0.25f, 8.f,   600.f }, FmThreeOne },
                 { "Dub",     { 60.f, r2,   0.35f, 300.f, 0.f,   0.f,  10.f,   800.f }, FmOneThree },
                 { "Mallet",  { 72.f, r4,   0.3f,   60.f, 0.f,   0.f,   0.f,   500.f }, FmPairs } };
    m.xKnob = 1; m.yKnob = 2;   // the pad: Ratio across, Brightness up
    m.yTop = "Bright"; m.yBottom = "Pure";
    return m;
}

// Poly (v0.30, every track): eight notes, two layers each, high-pass and
// low-pass filters, Swell, Ensemble (see Poly.h). Its layers, filter envelope,
// swell, vibrato and bend are track settings (bassParams).
inline MachineDef polyMachine() {
    MachineDef m { "Poly", CoreType::Poly, {
        { "note",     "Note",       24.f, 108.f, 60.f, 0.f, Unit::Note, 1.f },
        { "bright",   "Brightness", 0.f, 1.f, 0.55f, 0.f, Unit::Percent },
        { "res",      "Resonance",  0.f, 1.f, 0.15f, 0.f, Unit::Percent },
        { "attack",   "Attack",     0.f, 6000.f, 400.f, 600.f, Unit::Ms },
        { "hold",     "Hold",       0.25f, 16.f, 4.f, 2.f, Unit::Steps },
        { "release",  "Release",    10.f, 10000.f, 1500.f, 1200.f, Unit::Ms },
        { "swell",    "Swell",      0.f, 1.f, 0.3f, 0.f, Unit::Percent },
        { "ensemble", "Ensemble",   0.f, 1.f, 0.6f, 0.f, Unit::Percent } } };
    using S = std::vector<std::pair<std::string, float>>;
    // waves: 0 saw, 1 square, 2 pulse, 3 saw + pulse, 4 sine. feet: 0 16', 1 8', 2 4'
    //                                Note  Bright Res    Atk     Hold  Rel     Swell Ens
    m.starts = {
        { "Strings",     { 60.f, 0.5f,  0.1f,  450.f,  4.f,  1600.f, 0.25f, 0.75f }, -1,
          S { { "poly_w1", 0 }, { "poly_f1", 1 }, { "poly_w2", 0 }, { "poly_f2", 2 }, { "poly_mix", 0.35f }, { "poly_detune", 11 }, { "poly_pwm", 0.3f },
              { "poly_hp", 180 }, { "poly_fenv", 0.1f }, { "poly_fdecay", 1500 }, { "poly_swtime", 1500 }, { "poly_swpitch", 0 }, { "poly_vib", 0.12f }, { "poly_vibdelay", 700 } } },
        { "Slow Strings", { 60.f, 0.42f, 0.08f, 1800.f, 8.f,  3500.f, 0.45f, 0.85f }, -1,
          S { { "poly_w1", 0 }, { "poly_f1", 1 }, { "poly_w2", 2 }, { "poly_f2", 1 }, { "poly_mix", 0.45f }, { "poly_detune", 14 }, { "poly_pwm", 0.6f },
              { "poly_hp", 220 }, { "poly_fenv", 0.f }, { "poly_fdecay", 2000 }, { "poly_swtime", 3000 }, { "poly_swpitch", 0 }, { "poly_vib", 0.15f }, { "poly_vibdelay", 900 } } },
        { "Brass Swell", { 60.f, 0.32f, 0.3f,  250.f,  4.f,  900.f,  0.85f, 0.25f }, -1,
          S { { "poly_w1", 0 }, { "poly_f1", 1 }, { "poly_w2", 0 }, { "poly_f2", 1 }, { "poly_mix", 0.5f }, { "poly_detune", 7 }, { "poly_pwm", 0.f },
              { "poly_hp", 60 }, { "poly_fenv", 0.35f }, { "poly_fdecay", 700 }, { "poly_swtime", 1400 }, { "poly_swpitch", 18 }, { "poly_vib", 0.2f }, { "poly_vibdelay", 500 } } },
        { "Soft Brass",  { 60.f, 0.38f, 0.2f,  120.f,  2.f,  500.f,  0.4f,  0.2f }, -1,
          S { { "poly_w1", 0 }, { "poly_f1", 1 }, { "poly_w2", 2 }, { "poly_f2", 1 }, { "poly_mix", 0.4f }, { "poly_detune", 5 }, { "poly_pwm", 0.2f },
              { "poly_hp", 50 }, { "poly_fenv", 0.45f }, { "poly_fdecay", 400 }, { "poly_swtime", 800 }, { "poly_swpitch", 0 }, { "poly_vib", 0.1f }, { "poly_vibdelay", 400 } } },
        { "Pad",         { 60.f, 0.4f,  0.25f, 1200.f, 8.f,  4000.f, 0.35f, 0.6f }, -1,
          S { { "poly_w1", 3 }, { "poly_f1", 1 }, { "poly_w2", 4 }, { "poly_f2", 0 }, { "poly_mix", 0.4f }, { "poly_detune", 9 }, { "poly_pwm", 0.5f },
              { "poly_hp", 40 }, { "poly_fenv", 0.15f }, { "poly_fdecay", 3000 }, { "poly_swtime", 2500 }, { "poly_swpitch", 0 }, { "poly_vib", 0.08f }, { "poly_vibdelay", 1200 } } },
        { "Choir",       { 60.f, 0.3f,  0.55f, 700.f,  6.f,  2200.f, 0.3f,  0.9f }, -1,
          S { { "poly_w1", 2 }, { "poly_f1", 1 }, { "poly_w2", 4 }, { "poly_f2", 2 }, { "poly_mix", 0.3f }, { "poly_detune", 12 }, { "poly_pwm", 0.7f },
              { "poly_hp", 400 }, { "poly_fenv", 0.f }, { "poly_fdecay", 2000 }, { "poly_swtime", 1800 }, { "poly_swpitch", 0 }, { "poly_vib", 0.22f }, { "poly_vibdelay", 300 } } },
        { "Sync Lead",   { 72.f, 0.6f,  0.45f, 15.f,   2.f,  400.f,  0.6f,  0.1f }, -1,
          S { { "poly_w1", 0 }, { "poly_f1", 1 }, { "poly_w2", 1 }, { "poly_f2", 2 }, { "poly_mix", 0.45f }, { "poly_detune", 4 }, { "poly_pwm", 0.f },
              { "poly_hp", 120 }, { "poly_fenv", 0.3f }, { "poly_fdecay", 350 }, { "poly_swtime", 900 }, { "poly_swpitch", 30 }, { "poly_vib", 0.3f }, { "poly_vibdelay", 350 } } },
        { "Glass",       { 72.f, 0.7f,  0.35f, 5.f,    1.f,  2500.f, 0.f,   0.5f }, -1,
          S { { "poly_w1", 4 }, { "poly_f1", 1 }, { "poly_w2", 1 }, { "poly_f2", 2 }, { "poly_mix", 0.3f }, { "poly_detune", 3 }, { "poly_pwm", 0.f },
              { "poly_hp", 300 }, { "poly_fenv", -0.3f }, { "poly_fdecay", 1200 }, { "poly_swtime", 1000 }, { "poly_swpitch", 0 }, { "poly_vib", 0.f }, { "poly_vibdelay", 600 } } },
    };
    m.xKnob = 1; m.yKnob = 6;   // (no pad on Poly's view: its settings take the room)
    m.yTop = "Swell"; m.yBottom = "Still";
    return m;
}

// Wave (v0.37): a wavetable synth. One table oscillator with a warp, a sub and noise,
// high-pass and resonant low-pass. Hit (a track setting) turns every note into a
// one-shot that decays over Release, with Pitch Env dropping it from above: drums.
// Table, mode, warp, sub, noise and the envelopes are track settings (bassParams).
inline MachineDef waveMachine() {
    MachineDef m { "Wave", CoreType::Wave, {
        { "note",     "Note",       12.f, 108.f, 48.f, 0.f, Unit::Note, 1.f },
        { "pos",      "Position",   0.f, 1.f, 0.f, 0.f, Unit::Percent },
        { "warp",     "Warp",       0.f, 1.f, 0.f, 0.f, Unit::Percent },
        { "scan",     "Scan",       -1.f, 1.f, 0.f, 0.f, Unit::Bipolar },
        { "bright",   "Brightness", 0.f, 1.f, 0.75f, 0.f, Unit::Percent },
        { "res",      "Resonance",  0.f, 1.f, 0.1f, 0.f, Unit::Percent },
        { "hold",     "Hold",       0.25f, 16.f, 2.f, 2.f, Unit::Steps },
        { "release",  "Release",    5.f, 10000.f, 300.f, 600.f, Unit::Ms } } };
    using S = std::vector<std::pair<std::string, float>>;
    // tables: 0 User, then the built-ins in order (1 Analog .. 14 Body). modes: 0 Smooth, 1 Stepped, 2 Vintage.
    // warps: 0 Bend, 1 Sync, 2 Pulse, 3 Mirror, 4 Phase Dist, 5 Crush. hit: 0 Notes, 1 Hits
    auto drum = [](int table, int mode, int warp, float pitch, float pdecay, float sub, float noise, float fenv, float fdecay, float hp) {
        return S { { "wave_table", float(table) }, { "wave_mode", float(mode) }, { "wave_warp", float(warp) }, { "wave_hit", 1 },
                   { "wave_pitch", pitch }, { "wave_pdecay", pdecay }, { "wave_sub", sub }, { "wave_suboct", 0 }, { "wave_noise", noise },
                   { "wave_attack", 0 }, { "wave_hp", hp }, { "wave_fenv", fenv }, { "wave_fdecay", fdecay }, { "wave_scantime", 200 },
                   { "wave_jitter", 0 }, { "wave_vib", 0 } };
    };
    auto keys = [](int table, int mode, int warp, float attack, float scanTime, float jitter, float sub, float fenv, float fdecay, float vib) {
        return S { { "wave_table", float(table) }, { "wave_mode", float(mode) }, { "wave_warp", float(warp) }, { "wave_hit", 0 },
                   { "wave_pitch", 0 }, { "wave_pdecay", 50 }, { "wave_sub", sub }, { "wave_suboct", 0 }, { "wave_noise", 0 },
                   { "wave_attack", attack }, { "wave_hp", 30 }, { "wave_fenv", fenv }, { "wave_fdecay", fdecay }, { "wave_scantime", scanTime },
                   { "wave_jitter", jitter }, { "wave_vib", vib } };
    };
    //                                Note  Pos    Warp   Scan   Bright Res    Hold  Release
    m.starts = {
        { "Digital Kick", { 33.f, 0.15f, 0.f,   0.5f,  0.55f, 0.1f,  2.f,  420.f }, -1, drum(14, 0, 0, 30.f, 45.f, 0.4f, 0.f, 0.3f, 120.f, 25.f) },
        { "Laser Tom",    { 45.f, 0.1f,  0.35f, 0.f,   0.6f,  0.35f, 2.f,  350.f }, -1, drum(1, 0, 4, 24.f, 120.f, 0.f, 0.f, 0.2f, 200.f, 40.f) },
        { "Zap",          { 60.f, 0.6f,  0.5f,  -0.6f, 0.75f, 0.5f,  1.f,  160.f }, -1, drum(7, 0, 1, 36.f, 60.f, 0.f, 0.f, 0.4f, 80.f, 80.f) },
        { "Glitch Hat",   { 96.f, 0.5f,  0.7f,  1.f,   1.f,   0.35f, 1.f,  70.f },  -1, drum(12, 1, 5, 0.f, 50.f, 0.f, 0.45f, 0.f, 100.f, 1200.f) },
        { "Metal Snap",   { 64.f, 0.4f,  0.5f,  0.7f,  1.f,   0.15f, 1.f,  160.f }, -1, drum(13, 0, 1, 12.f, 25.f, 0.f, 0.8f, 0.4f, 90.f, 200.f) },
        { "Bit Snare",    { 62.f, 0.3f,  0.6f,  0.5f,  0.8f,  0.15f, 1.f,  180.f }, -1, drum(10, 2, 5, 12.f, 25.f, 0.f, 0.5f, 0.2f, 80.f, 180.f) },
        { "Glass Pad",    { 60.f, 0.3f,  0.f,   0.4f,  0.6f,  0.2f,  8.f,  2500.f }, -1, keys(11, 0, 3, 600.f, 3000.f, 0.15f, 0.f, 0.1f, 2000.f, 0.1f) },
        { "Vowel Lead",   { 72.f, 0.2f,  0.f,   0.6f,  0.7f,  0.3f,  2.f,  300.f }, -1, keys(5, 0, 0, 5.f, 900.f, 0.f, 0.3f, 0.2f, 500.f, 0.25f) },
        { "Stepped Keys", { 60.f, 0.f,   0.2f,  0.8f,  0.65f, 0.25f, 2.f,  600.f }, -1, keys(3, 1, 4, 2.f, 1200.f, 0.f, 0.f, 0.3f, 400.f, 0.f) },
        { "Wave Bass",    { 36.f, 0.55f, 0.3f,  0.f,   0.45f, 0.4f,  2.f,  200.f }, -1, keys(1, 0, 4, 2.f, 300.f, 0.f, 0.6f, 0.5f, 250.f, 0.f) },
    };
    m.xKnob = 1; m.yKnob = 2;   // (no pad on Wave's view: its table and settings take the room)
    m.yTop = "Warped"; m.yBottom = "Plain";
    return m;
}

inline bool isBassType(CoreType t) { return t == CoreType::Bass || t == CoreType::BassOta; }
// machines that play notes from keys and the arp (the Bass and the FM Synth)
inline bool isKeysType(CoreType t) { return isBassType(t) || t == CoreType::FmSynth || t == CoreType::Poly || t == CoreType::Wave; }
// and the one that plays several at once
inline bool isPolyType(CoreType t) { return t == CoreType::FmSynth || t == CoreType::Poly || t == CoreType::Wave; }
// What a track is playing, for its name (v0.27): "Kick" for a drum track on
// one of its own machines, the machine's name when it borrows another drum's
// voice ("FM Snare"), "Bass", "FM Synth", or "Sample" (the editor shows the
// sample's name instead when one is loaded).
inline std::string soundName(const SlotDef& d, int m) {
    if (m < 0 || m >= int(d.machines.size())) return d.utility ? "Sample" : d.name;
    const auto& M = d.machines[size_t(m)];
    if (M.type == CoreType::Sample) return "Sample";
    if (isBassType(M.type)) return "Bass";
    if (M.type == CoreType::FmSynth) return "FM Synth";
    if (M.type == CoreType::Poly) return "Poly";
    if (M.type == CoreType::Wave) return "Wave";
    if (!M.origin.empty()) return M.name;
    return d.name;
}
inline int fmSynthMachineIndex(const SlotDef& d) { for (size_t i = 0; i < d.machines.size(); ++i) if (d.machines[i].type == CoreType::FmSynth) return int(i); return -1; }
// the machine knob that says how long a trig holds its notes, in steps (-1: the machine has none)
inline int holdKnob(CoreType t) { return t == CoreType::Poly ? int(PolyCore::Hold) : t == CoreType::Wave ? int(WaveCore::Hold) : -1; }
inline int polyMachineIndex(const SlotDef& d) { for (size_t i = 0; i < d.machines.size(); ++i) if (d.machines[i].type == CoreType::Poly) return int(i); return -1; }
inline int waveMachineIndex(const SlotDef& d) { for (size_t i = 0; i < d.machines.size(); ++i) if (d.machines[i].type == CoreType::Wave) return int(i); return -1; }
inline int bassMachineIndex(const SlotDef& d) { for (size_t i = 0; i < d.machines.size(); ++i) if (d.machines[i].type == CoreType::Bass) return int(i); return -1; }
inline int bassOtaMachineIndex(const SlotDef& d) { for (size_t i = 0; i < d.machines.size(); ++i) if (d.machines[i].type == CoreType::BassOta) return int(i); return -1; }
// the other model of the Bass a machine is (Ladder <-> OTA), or -1
inline int otherBassModel(const SlotDef& d, int machine) {
    if (machine < 0 || machine >= int(d.machines.size())) return -1;
    const auto t = d.machines[size_t(machine)].type;
    return t == CoreType::Bass ? bassOtaMachineIndex(d) : t == CoreType::BassOta ? bassMachineIndex(d) : -1;
}

// The keyboard machines' track settings. The OTA Bass (v0.21): the sub-oscillator's
// type and the pulse width, by hand or moved by the LFO or the envelope (the
// SH-101's PWM switch). The FM Synth (v0.24): its algorithm, amp attack and
// Clean or Vintage. Not lockable per step.
inline const std::vector<ParamSpec>& bassParams() {
    static const std::vector<ParamSpec> p {
        { "bass_sub",   "Sub Type", 0.f, 2.f, 0.f, 0.f, Unit::Choice, 1.f, { "-1 Oct", "-2 Oct", "-2 Pulse" } },
        { "bass_width", "Width",    0.f, 1.f, 0.f, 0.f, Unit::Percent },
        { "bass_pwm",   "PWM",      0.f, 2.f, 0.f, 0.f, Unit::Choice, 1.f, { "Manual", "LFO", "Env" } },
        { "fm_algo",    "Algorithm", 0.f, 5.f, 0.f, 0.f, Unit::Choice, 1.f, { "Stack", "Pairs", "Three to One", "One to Three", "Stack + Sub", "Additive" } },
        { "fm_attack",  "Attack",   0.f, 3000.f, 0.f, 150.f, Unit::Ms },
        { "fm_char",    "Character", 0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, { "Clean", "Vintage" } },
        // Poly (v0.30)
        { "poly_w1",       "Layer 1",        0.f, 4.f, 0.f, 0.f, Unit::Choice, 1.f, { "Saw", "Square", "Pulse", "Saw + Pulse", "Sine" } },
        { "poly_f1",       "Layer 1 Octave", 0.f, 2.f, 1.f, 0.f, Unit::Choice, 1.f, { "16'", "8'", "4'" } },
        { "poly_w2",       "Layer 2",        0.f, 4.f, 0.f, 0.f, Unit::Choice, 1.f, { "Saw", "Square", "Pulse", "Saw + Pulse", "Sine" } },
        { "poly_f2",       "Layer 2 Octave", 0.f, 2.f, 1.f, 0.f, Unit::Choice, 1.f, { "16'", "8'", "4'" } },
        { "poly_mix",      "Layer Mix",      0.f, 1.f, 0.5f, 0.f, Unit::Percent },
        { "poly_detune",   "Detune",         0.f, 50.f, 9.f, 12.f, Unit::Cents },
        { "poly_pwm",      "PWM",            0.f, 1.f, 0.4f, 0.f, Unit::OffPercent },
        { "poly_noise",    "Noise",          0.f, 1.f, 0.f, 0.f, Unit::OffPercent },
        { "poly_hp",       "High-Pass",      20.f, 2000.f, 60.f, 200.f, Unit::Hz },
        { "poly_fenv",     "Filter Env",     -1.f, 1.f, 0.2f, 0.f, Unit::Bipolar },
        { "poly_fdecay",   "Filter Decay",   20.f, 8000.f, 800.f, 800.f, Unit::Ms },
        { "poly_swtime",   "Swell Time",     50.f, 8000.f, 1200.f, 1200.f, Unit::Ms },
        { "poly_swpitch",  "Swell Pitch",    0.f, 100.f, 0.f, 0.f, Unit::Cents },
        { "poly_vib",      "Vibrato",        0.f, 1.f, 0.15f, 0.f, Unit::OffPercent },
        { "poly_vibdelay", "Vibrato Delay",  0.f, 3000.f, 600.f, 600.f, Unit::Ms },
        { "poly_bend",     "Bend Range",     1.f, 12.f, 2.f, 0.f, Unit::Semis, 1.f },
        { "poly_glide",    "Bend Glide",     0.f, 2000.f, 0.f, 300.f, Unit::Ms },
        // Wave (v0.37)
        { "wave_table",    "Table",          0.f, float(NumBuiltInTables), 1.f, 0.f, Unit::Choice, 1.f, [] {
              std::vector<std::string> c { "User" }; for (const auto& n : builtInTableNames()) c.push_back(n); return c; }() },
        { "wave_mode",     "Mode",           0.f, 2.f, 0.f, 0.f, Unit::Choice, 1.f, { "Smooth", "Stepped", "Vintage" } },
        { "wave_warp",     "Warp Type",      0.f, 5.f, 0.f, 0.f, Unit::Choice, 1.f, { "Bend", "Sync", "Pulse", "Mirror", "Phase Dist", "Crush" } },
        { "wave_hit",      "Play As",        0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, { "Notes", "Hits" } },
        { "wave_scantime", "Scan Time",      5.f, 8000.f, 400.f, 500.f, Unit::Ms },
        { "wave_jitter",   "Jitter",         0.f, 1.f, 0.f, 0.f, Unit::OffPercent },
        { "wave_pitch",    "Pitch Env",      -48.f, 48.f, 0.f, 0.f, Unit::Semis },
        { "wave_pdecay",   "Pitch Decay",    2.f, 2000.f, 50.f, 150.f, Unit::Ms },
        { "wave_sub",      "Sub",            0.f, 1.f, 0.f, 0.f, Unit::OffPercent },
        { "wave_suboct",   "Sub Octave",     0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, { "-1 Oct", "-2 Oct" } },
        { "wave_noise",    "Noise",          0.f, 1.f, 0.f, 0.f, Unit::OffPercent },
        { "wave_attack",   "Attack",         0.f, 3000.f, 0.f, 150.f, Unit::Ms },
        { "wave_hp",       "High-Pass",      20.f, 4000.f, 20.f, 200.f, Unit::Hz },
        { "wave_fenv",     "Filter Env",     -1.f, 1.f, 0.f, 0.f, Unit::Bipolar },
        { "wave_fdecay",   "Filter Decay",   10.f, 8000.f, 300.f, 800.f, Unit::Ms },
        { "wave_vib",      "Vibrato",        0.f, 1.f, 0.f, 0.f, Unit::OffPercent },
        { "wave_bend",     "Bend Range",     1.f, 12.f, 2.f, 0.f, Unit::Semis, 1.f },
    };
    return p;
}
// Room in the lists most likely to grow (v0.31), so their parameters' ranges
// never change again and a DAW's automation of them keeps its meaning: 40
// machines a track, 24 Chord choices, 12 FM algorithms, 8 Poly waves.
constexpr int kReservedMachines = 40;
inline float reservedMax(const ParamSpec& s) {
    if (s.id == "arp_chord") return std::max(s.max, 23.f);
    if (s.id == "fm_algo") return std::max(s.max, 11.f);
    if (s.id == "poly_w1" || s.id == "poly_w2") return std::max(s.max, 7.f);
    if (s.id == "wave_table") return std::max(s.max, 47.f);   // User and up to 47 built-in tables
    if (s.id == "wave_warp") return std::max(s.max, 11.f);
    return s.max;
}
enum BassParam { BassSubTypeParam, BassWidthParam, BassPwmParam, FmAlgoParam, FmAttackParam, FmCharParam,
                 PolyW1, PolyF1, PolyW2, PolyF2, PolyMix, PolyDetune, PolyPwm, PolyNoise, PolyHp, PolyFenv, PolyFdecay,
                 PolySwellTime, PolySwellPitch, PolyVib, PolyVibDelay, PolyBend, PolyGlide,
                 WvTable, WvMode, WvWarp, WvHit, WvScanTime, WvJitter, WvPitch, WvPdecay, WvSub, WvSubOct, WvNoise,
                 WvAttack, WvHp, WvFenv, WvFdecay, WvVib, WvBend, NumBassParams };

// Every track's EQ (v0.26): three bands, after the filter and before the sends.
// A mixer setting, not lockable per step (TrackEq's order).
inline const std::vector<ParamSpec>& eqParams() {
    static const std::vector<ParamSpec> p {
        { "eq_lo_gain",  "Low",       -12.f, 12.f, 0.f, 0.f, Unit::GainDb },
        { "eq_lo_freq",  "Low Freq",  30.f, 600.f, 120.f, 120.f, Unit::Hz },
        { "eq_mid_gain", "Mid",       -12.f, 12.f, 0.f, 0.f, Unit::GainDb },
        { "eq_mid_freq", "Mid Freq",  150.f, 10000.f, 1000.f, 1000.f, Unit::Hz },
        { "eq_hi_gain",  "High",      -12.f, 12.f, 0.f, 0.f, Unit::GainDb },
        { "eq_hi_freq",  "High Freq", 1500.f, 16000.f, 7000.f, 5000.f, Unit::Hz },
    };
    return p;
}
constexpr int NumEqParams = TrackEq::NumParams;

// The mixer (v0.26): each track's fader, after its EQ and before its pan and
// sends. A mixer setting, separate from the sound's Level, not lockable.
inline const std::vector<ParamSpec>& mixerParams() {
    static const std::vector<ParamSpec> p {
        { "mix_fader", "Fader", -60.f, 6.f, 0.f, -12.f, Unit::FaderDb },
    };
    return p;
}
inline float faderGain(float db) { return db <= -59.9f ? 0.f : std::pow(10.f, db / 20.f); }

inline std::vector<ParamSpec> sampleParams() {
    return {
        { "tune",   "Tune",   -24.f, 24.f, 0.f, 0.f, Unit::Semis },
        { "fine",   "Fine",   -50.f, 50.f, 0.f, 0.f, Unit::Cents },
        { "start",  "Start",  0.f, 1.f, 0.f, 0.f, Unit::Percent },
        { "end",    "End",    0.f, 1.f, 1.f, 0.f, Unit::Percent },
        { "loop",   "Loop",   0.f, 1.f, 0.f, 0.f, Unit::LoopPoint },
        { "attack", "Attack", 0.f, 500.f, 0.f, 40.f, Unit::Ms },
        { "hold",   "Hold",   0.f, 2000.f, 2000.f, 250.f, Unit::HoldMs },
        { "decay",  "Decay",  5.f, 10000.f, 300.f, 500.f, Unit::Ms },
    };
}

// The FM machine for each track: knobs in drum terms, starting points, and the
// XY pad's two knobs. First starting point = the defaults.
inline MachineDef fmMachine(const std::string& id) {
    auto def = [](std::vector<ParamSpec> p, const std::array<float, NumMachineParams>& v) {
        for (size_t i = 0; i < p.size(); ++i) p[i].def = v[i];
        return p;
    };
    if (id == "bd") {
        std::vector<StartPoint> st = { { "Punch",  { 52.f, 30.f, 26.f, 0.45f, 0.55f, 18.f, 0.15f, 420.f } },
                                       { "Boom",   { 44.f, 22.f, 45.f, 0.15f, 0.3f, 30.f, 0.05f, 1300.f } },
                                       { "Thud",   { 60.f, 10.f, 14.f, 0.3f, 0.75f, 10.f, 0.1f, 200.f } },
                                       { "Rumble", { 41.f, 32.f, 60.f, 0.2f, 0.6f, 45.f, 0.55f, 1700.f } } };
        return { "FM", CoreType::FmKick, def({
            { "tune",      "Tune",       30.f, 120.f, 0, 55.f, Unit::Hz },
            { "punch",     "Punch",      0.f, 48.f, 0, 0.f, Unit::Semis },
            { "punchtime", "Punch Time", 5.f, 150.f, 0, 35.f, Unit::Ms },
            { "click",     "Click",      0.f, 1.f, 0, 0.f, Unit::Percent },
            { "body",      "Body",       0.f, 1.f, 0, 0.f, Unit::Percent },
            { "bodytime",  "Body Time",  2.f, 120.f, 0, 20.f, Unit::Ms },
            { "grit",      "Grit",       0.f, 1.f, 0, 0.f, Unit::Percent },
            { "decay",     "Decay",      60.f, 3000.f, 0, 500.f, Unit::Ms } }, st[0].v), st, 4, 7, { "Soft", "Firm", "Hard" } };
    }
    if (id == "lt" || id == "mt" || id == "ht") {
        const float t = id == "lt" ? 92.f : id == "mt" ? 132.f : 190.f;
        const float lo = id == "lt" ? 50.f : id == "mt" ? 70.f : 100.f, hi = id == "lt" ? 220.f : id == "mt" ? 300.f : 420.f;
        const float d = id == "lt" ? 520.f : id == "mt" ? 460.f : 400.f;
        std::vector<StartPoint> st = { { "Round", { t, 10.f, 0.35f, 12.f, 0.1f, 0.25f, 1.5f, d } },
                                       { "Skin",  { t, 8.f, 0.65f, 18.f, 0.3f, 0.45f, 2.5f, d * 0.8f } },
                                       { "Synth", { t, 24.f, 0.1f, 6.f, 0.f, 0.05f, 0.5f, d * 1.4f } },
                                       { "Metal", { t, 5.f, 0.7f, 40.f, 0.8f, 0.35f, 0.5f, d * 0.9f } } };
        return { "FM", CoreType::FmTom, def({
            { "tune",     "Tune",      lo, hi, 0, (lo + hi) * 0.4f, Unit::Hz },
            { "punch",    "Punch",     0.f, 36.f, 0, 0.f, Unit::Semis },
            { "body",     "Body",      0.f, 1.f, 0, 0.f, Unit::Percent },
            { "bodytime", "Body Time", 2.f, 120.f, 0, 20.f, Unit::Ms },
            { "ring",     "Ring",      0.f, 1.f, 0, 0.f, Unit::Percent },
            { "click",    "Click",     0.f, 1.f, 0, 0.f, Unit::Percent },
            { "glide",    "Glide",     0.f, 6.f, 0, 0.f, Unit::Semis },
            { "decay",    "Decay",     60.f, 2500.f, 0, 450.f, Unit::Ms } }, st[0].v), st, 4, 7, { "Round", "Hollow", "Metal" } };
    }
    if (id == "sd") {
        std::vector<StartPoint> st = { { "Crack", { 200.f, 0.35f, 0.55f, 0.7f, 0.6f, 0.7f, 120.f, 180.f } },
                                       { "Fat",   { 175.f, 0.15f, 0.85f, 0.5f, 0.35f, 0.35f, 240.f, 300.f } },
                                       { "Tight", { 250.f, 0.65f, 0.6f, 0.5f, 0.75f, 0.6f, 70.f, 100.f } },
                                       { "Noisy", { 190.f, 0.5f, 0.35f, 0.95f, 0.5f, 0.4f, 130.f, 450.f } } };
        return { "FM", CoreType::FmSnare, def({
            { "tune",      "Tune",       120.f, 420.f, 0, 200.f, Unit::Hz },
            { "head",      "Head",       0.f, 1.f, 0, 0.f, Unit::Percent },
            { "body",      "Body",       0.f, 1.f, 0, 0.f, Unit::Percent },
            { "snap",      "Snap",       0.f, 1.f, 0, 0.f, Unit::Percent },
            { "snaptone",  "Snap Tone",  0.f, 1.f, 0, 0.f, Unit::Percent },
            { "crack",     "Crack",      0.f, 1.f, 0, 0.f, Unit::Percent },
            { "bodydecay", "Body Decay", 30.f, 800.f, 0, 180.f, Unit::Ms },
            { "snapdecay", "Snap Decay", 30.f, 1200.f, 0, 250.f, Unit::Ms } }, st[0].v), st, 1, 7, { "Round", "Tight", "Rattly" } };
    }
    if (id == "ch" || id == "oh" || id == "cy") {
        std::vector<StartPoint> st;
        float dlo = 15.f, dhi = 800.f, dc = 100.f;
        if (id == "cy") {
            dlo = 200.f; dhi = 6000.f; dc = 1500.f;
            st = { { "Crash", { 330.f, 0.9f, 0.8f, 0.4f, 0.3f, 0.4f, 0.6f, 2200.f } },
                   { "Classic", { 330.f, 0.f, 0.6f, 0.3f, 0.1f, 0.45f, 0.4f, 1600.f } },
                   { "Ride",  { 360.f, 0.6f, 0.35f, 0.1f, 0.05f, 0.35f, 0.2f, 2800.f } },
                   { "China", { 300.f, 1.f, 1.f, 0.5f, 0.6f, 0.5f, 0.5f, 1500.f } } };
        } else {
            const bool open = id == "oh";
            if (open) { dlo = 60.f; dhi = 3000.f; dc = 500.f; }
            st = { { "Classic", { 420.f, 0.f, 0.6f, 0.25f, 0.1f, 0.55f, 0.2f, open ? 420.f : 55.f } },
                   { "Tight",  { 480.f, 0.33f, 0.45f, 0.5f, 0.05f, 0.75f, 0.1f, open ? 300.f : 35.f } },
                   { "Bell",   { 520.f, 0.66f, 0.4f, 0.05f, 0.05f, 0.5f, 0.4f, open ? 600.f : 110.f } },
                   { "Trashy", { 380.f, 1.f, 0.9f, 0.4f, 0.3f, 0.5f, 0.3f, open ? 650.f : 90.f } } };
        }
        return { "FM", CoreType::FmMetal, def({
            { "tune",    "Tune",    150.f, 1200.f, 0, 450.f, Unit::Hz },
            { "metal",   "Metal",   0.f, 1.f, 0, 0.f, Unit::Percent },
            { "bright",  "Bright",  0.f, 1.f, 0, 0.f, Unit::Percent },
            { "noise",   "Noise",   0.f, 1.f, 0, 0.f, Unit::Percent },
            { "spread",  "Spread",  0.f, 1.f, 0, 0.f, Unit::Percent },
            { "tone",    "Tone",    0.f, 1.f, 0, 0.f, Unit::Percent },
            { "shimmer", "Shimmer", 0.f, 1.f, 0, 0.f, Unit::Percent },
            { "decay",   "Decay",   dlo, dhi, 0, dc, Unit::Ms } }, st[0].v), st, 1, 7, { "Classic", "Tight", "Bell", "Trashy" } };
    }
    if (id == "cp") {
        std::vector<StartPoint> st = { { "Classic", { 1200.f, 9.f, 4.f, 0.4f, 0.15f, 7.f, 200.f, 0.6f } },
                                       { "Big",     { 900.f, 12.f, 5.f, 0.5f, 0.3f, 9.f, 480.f, 0.8f } },
                                       { "Tight",   { 1700.f, 5.f, 3.f, 0.3f, 0.f, 4.f, 90.f, 0.4f } },
                                       { "Dirty",   { 1100.f, 8.f, 4.f, 1.f, 0.4f, 8.f, 260.f, 0.7f } } };
        return { "FM", CoreType::FmClap, def({
            { "tone",      "Tone",       500.f, 3500.f, 0, 1200.f, Unit::Hz },
            { "spread",    "Spread",     3.f, 25.f, 0, 10.f, Unit::Ms },
            { "bursts",    "Bursts",     1.f, 6.f, 0, 0.f, Unit::Count, 1.f },
            { "grit",      "Grit",       0.f, 1.f, 0, 0.f, Unit::Percent },
            { "body",      "Body",       0.f, 1.f, 0, 0.f, Unit::Percent },
            { "snap",      "Snap",       2.f, 30.f, 0, 8.f, Unit::Ms },
            { "tail",      "Tail",       40.f, 2000.f, 0, 300.f, Unit::Ms },
            { "taillevel", "Tail Level", 0.f, 1.f, 0, 0.f, Unit::Percent } }, st[0].v), st, 3, 6, { "Clean", "Grainy", "Dirty" } };
    }
    // rim and cowbell
    const bool rim = id == "rs";
    std::vector<StartPoint> st = rim
        ? std::vector<StartPoint> { { "Rim",   { 600.f, 1.f, 0.3f, 0.5f, 0.5f, 0.6f, 2.f, 45.f } },
                                    { "Block", { 900.f, 1.f, 0.f, 0.3f, 0.9f, 0.3f, 0.f, 60.f } },
                                    { "Clave", { 1500.f, 1.f, 0.1f, 0.2f, 0.6f, 0.4f, 0.f, 70.f } },
                                    { "Tick",  { 750.f, 1.48f, 0.85f, 0.7f, 0.1f, 0.7f, 4.f, 40.f } } }
        : std::vector<StartPoint> { { "Classic", { 560.f, 1.48f, 0.5f, 0.45f, 0.f, 0.2f, 0.f, 280.f } },
                                    { "Clank", { 720.f, 1.48f, 0.85f, 0.75f, 0.2f, 0.4f, 2.f, 180.f } },
                                    { "Agogo", { 900.f, 1.5f, 0.6f, 0.35f, 0.1f, 0.3f, 0.f, 420.f } },
                                    { "Wood",  { 450.f, 1.33f, 0.1f, 0.3f, 0.8f, 0.3f, 0.f, 120.f } } };
    return { "FM", CoreType::FmPerc, def({
        { "tune",     "Tune",     rim ? 200.f : 250.f, rim ? 2000.f : 1500.f, 0, 600.f, Unit::Hz },
        { "interval", "Interval", 1.f, 2.5f, 0, 0.f, Unit::Ratio },
        { "metal",    "Metal",    0.f, 1.f, 0, 0.f, Unit::Percent },
        { "bright",   "Bright",   0.f, 1.f, 0, 0.f, Unit::Percent },
        { "wood",     "Wood",     0.f, 1.f, 0, 0.f, Unit::Percent },
        { "click",    "Click",    0.f, 1.f, 0, 0.f, Unit::Percent },
        { "drop",     "Drop",     0.f, 24.f, 0, 0.f, Unit::Semis },
        { "decay",    "Decay",    10.f, 1500.f, 0, 150.f, Unit::Ms } }, st[0].v), st, 2, 7, { "Wood", "Hollow", "Metal" } };
}

// The knobs every sound has, after its own. The first four sit on the Sound
// page with the sound's own knobs; the rest make up the Filter & FX page.
// All of these respond continuously and can be parameter-locked per step.
enum CommonParam { Drive, Drift, Level, Pan,
                   FilterType, Cutoff, Resonance, FilterEnv, FilterDecay,
                   Bits, SampleRate, SendDelay, SendReverb, SendChorus,
                   LfoRate, LfoWave, LfoDepth, LfoDest, LfoFade, LfoPhase, LfoMode,
                   SendGate,   // added in v0.14, so it comes last (saved locks keep their places); shown with the sends
                   Tape,       // added in v0.15: how hard this drum is recorded to tape; shown with Bits and Rate Crush
                   // v0.38: LFO 1's free speed and two more destinations, then LFO 2 (all on the LFO page)
                   LfoSync, LfoHz, LfoDest2, LfoDepth2, LfoDest3, LfoDepth3,
                   Lfo2Rate, Lfo2Sync, Lfo2Hz, Lfo2Wave, Lfo2Fade, Lfo2Phase, Lfo2Mode,
                   Lfo2Dest, Lfo2Depth, Lfo2Dest2, Lfo2Depth2, Lfo2Dest3, Lfo2Depth3,
                   NumCommon };
// Each LFO's knobs, in one order (Rate, Sync, Speed, Wave, Fade, Phase, Mode, then three
// destinations, each with its depth): the LFO page and the engine read them through this.
enum LfoKnob { LkRate, LkSync, LkHz, LkWave, LkFade, LkPhase, LkMode, LkDest1, LkDepth1, LkDest2, LkDepth2, LkDest3, LkDepth3, NumLfoKnobs };
constexpr int kLfoRoutes = 3;
inline const std::array<std::array<int, NumLfoKnobs>, 2>& lfoKnobParams() {
    static constexpr std::array<std::array<int, NumLfoKnobs>, 2> k {{
        { LfoRate, LfoSync, LfoHz, LfoWave, LfoFade, LfoPhase, LfoMode, LfoDest, LfoDepth, LfoDest2, LfoDepth2, LfoDest3, LfoDepth3 },
        { Lfo2Rate, Lfo2Sync, Lfo2Hz, Lfo2Wave, Lfo2Fade, Lfo2Phase, Lfo2Mode, Lfo2Dest, Lfo2Depth, Lfo2Dest2, Lfo2Depth2, Lfo2Dest3, Lfo2Depth3 } }};
    return k;
}
// LFO 2's destinations start with LFO 1's speed and depth (then, as for LFO 1, the knobs)
constexpr int kLfo2Extra = 2;
enum { LfoTargetNone = -1, LfoTargetSpeed = -2, LfoTargetDepth = -3 };
// a destination choice as a parameter index (machine knobs first, then the common ones), or LfoTarget*
inline int lfoTarget(int lfo, float choice) {
    int d = int(std::lround(choice));
    if (d <= 0) return LfoTargetNone;
    if (lfo == 1) {
        if (d == 1) return LfoTargetSpeed;
        if (d == 2) return LfoTargetDepth;
        d -= kLfo2Extra;
    }
    return d - 1;
}
constexpr int LfoEndCommon = SendGate;  // LFO knobs: FirstLfoCommon .. LfoEndCommon - 1
constexpr int NumSoundPageCommon = 4;   // Drive..Pan sit on the Sound page
constexpr int FirstLfoCommon = LfoRate; // LFO knobs have their own page

inline std::vector<ParamSpec> withCommon(std::vector<ParamSpec> p, float drive, float levelDb, float pan) {
    p.push_back({ "drive", "Drive", 0.f, 1.f, drive, 0.f, Unit::Percent });
    p.push_back({ "drift", "Drift", 0.f, 1.f, 0.6f, 0.f, Unit::Percent });
    p.push_back({ "level", "Level", -60.f, 6.f, levelDb, -12.f, Unit::Db });
    p.push_back({ "pan",   "Pan",   -1.f, 1.f, pan, 0.f, Unit::Pan });
    p.push_back({ "ftype",   "Filter",     0.f, 5.f, 0.f, 0.f, Unit::Choice, 1.f, { "Off", "Low-pass", "Band-pass", "High-pass", "Ladder", "OTA" } });   // Ladder: v0.20, OTA: v0.21
    p.push_back({ "cutoff",  "Cutoff",     20.f, 20000.f, 2000.f, 1000.f, Unit::Hz });
    p.push_back({ "res",     "Resonance",  0.f, 1.f, 0.2f, 0.f, Unit::Percent });
    p.push_back({ "fenv",    "Env Amount", -1.f, 1.f, 0.f, 0.f, Unit::Bipolar });
    p.push_back({ "fdecay",  "Env Decay",  5.f, 2000.f, 200.f, 200.f, Unit::Ms });
    p.push_back({ "bits",    "Bits",       2.f, 16.f, 16.f, 0.f, Unit::Bits, 1.f });
    p.push_back({ "srr",     "Rate Crush", 0.f, 1.f, 0.f, 0.f, Unit::OffPercent });
    p.push_back({ "delay",   "Delay",      0.f, 1.f, 0.f, 0.f, Unit::Percent });
    p.push_back({ "reverb",  "Reverb",     0.f, 1.f, 0.f, 0.f, Unit::Percent });
    p.push_back({ "chorus",  "Chorus",     0.f, 1.f, 0.f, 0.f, Unit::Percent });

    // LFO: its destination can be any knob above
    std::vector<std::string> dests { "None" };
    for (const auto& q : p) dests.push_back(q.name);
    std::vector<std::string> rates;
    for (const auto& r : lfoRates()) rates.push_back(r.label);
    p.push_back({ "lfo_rate",  "Rate",        0.f, float(rates.size() - 1), float(kLfoRateOneBar), 0.f, Unit::Choice, 1.f, rates });
    p.push_back({ "lfo_wave",  "Wave",        0.f, 6.f, 0.f, 0.f, Unit::Choice, 1.f, { "Triangle", "Sine", "Square", "Saw", "Exp", "Ramp", "Random" } });
    p.push_back({ "lfo_depth", "Depth",       -1.f, 1.f, 0.f, 0.f, Unit::Bipolar });
    p.push_back({ "lfo_dest",  "Destination", 0.f, float(dests.size() - 1), 0.f, 0.f, Unit::Choice, 1.f, dests });
    p.push_back({ "lfo_fade",  "Fade",        -1.f, 1.f, 0.f, 0.f, Unit::Fade });
    p.push_back({ "lfo_phase", "Phase",       0.f, 1.f, 0.f, 0.f, Unit::Phase });
    p.push_back({ "lfo_mode",  "Mode",        0.f, 4.f, 0.f, 0.f, Unit::Choice, 1.f, { "Free", "Trig", "Hold", "One-shot", "Half" } });
    p.push_back({ "gate",      "Gated",       0.f, 1.f, 0.f, 0.f, Unit::Percent });   // send to the gated reverb
    p.push_back({ "tape",      "Tape",        0.f, 1.f, 0.f, 0.f, Unit::Percent });   // drive onto its tape track
    // v0.38: LFO 1's free speed and second and third destinations (their lists are made per track)
    const std::vector<std::string> sync { "Tempo", "Free" };
    p.push_back({ "lfo_sync",   "Speed Mode",    0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, sync });
    p.push_back({ "lfo_hz",     "Speed",         0.02f, 40.f, 2.f, 2.f, Unit::Hz });
    p.push_back({ "lfo_dest2",  "Destination 2", 0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, { "None" } });
    p.push_back({ "lfo_depth2", "Depth 2",       -1.f, 1.f, 0.f, 0.f, Unit::Bipolar });
    p.push_back({ "lfo_dest3",  "Destination 3", 0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, { "None" } });
    p.push_back({ "lfo_depth3", "Depth 3",       -1.f, 1.f, 0.f, 0.f, Unit::Bipolar });
    // and LFO 2, which can also move LFO 1's speed and depth
    p.push_back({ "lfo2_rate",   "Rate",          0.f, float(rates.size() - 1), float(kLfoRateOneBar - 1), 0.f, Unit::Choice, 1.f, rates });
    p.push_back({ "lfo2_sync",   "Speed Mode",    0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, sync });
    p.push_back({ "lfo2_hz",     "Speed",         0.02f, 40.f, 0.5f, 2.f, Unit::Hz });
    p.push_back({ "lfo2_wave",   "Wave",          0.f, 6.f, 1.f, 0.f, Unit::Choice, 1.f, { "Triangle", "Sine", "Square", "Saw", "Exp", "Ramp", "Random" } });
    p.push_back({ "lfo2_fade",   "Fade",          -1.f, 1.f, 0.f, 0.f, Unit::Fade });
    p.push_back({ "lfo2_phase",  "Phase",         0.f, 1.f, 0.f, 0.f, Unit::Phase });
    p.push_back({ "lfo2_mode",   "Mode",          0.f, 4.f, 0.f, 0.f, Unit::Choice, 1.f, { "Free", "Trig", "Hold", "One-shot", "Half" } });
    for (const char* n : { "", "2", "3" }) {
        p.push_back({ std::string("lfo2_dest") + n, *n ? std::string("Destination ") + n : std::string("Destination"), 0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, { "None" } });
        p.push_back({ std::string("lfo2_depth") + n, *n ? std::string("Depth ") + n : std::string("Depth"), -1.f, 1.f, 0.f, 0.f, Unit::Bipolar });
    }
    return p;
}

inline void setDefault(std::vector<ParamSpec>& p, const char* id, float v) {
    for (auto& s : p) if (s.id == id) s.def = v;
}

inline std::vector<ParamSpec> bodyParams(float tune, float tuneMin, float tuneMax, float sweep, float sweepMax,
                                         float sweepTime, float hold, float decay,
                                         float click, float clickTone, float wave) {
    return {
        { "tune",      "Tune",       tuneMin, tuneMax, tune, (tuneMin + tuneMax) * 0.3f, Unit::Hz },
        { "sweep",     "Sweep",      0.f, sweepMax, sweep, 0.f, Unit::Semis },
        { "sweeptime", "Sweep Time", 2.f, 200.f, sweepTime, 35.f, Unit::Ms },
        { "hold",      "Hold",       0.f, 200.f, hold, 40.f, Unit::Ms },
        { "decay",     "Decay",      20.f, 3000.f, decay, 400.f, Unit::Ms },
        { "click",     "Click",      0.f, 1.f, click, 0.f, Unit::Percent },
        { "clicktone", "Click Tone", 0.f, 1.f, clickTone, 0.f, Unit::Percent },
        { "wave",      "Wave",       0.f, 1.f, wave, 0.f, Unit::Percent },
    };
}

inline std::vector<ParamSpec> metalParams(float tune, float decay, float decMin, float decMax, float decCentre,
                                          float tone, float noise, bool cymbal = false) {
    std::vector<ParamSpec> p = {
        { "tune",  "Tune",  -24.f, 24.f, tune, 0.f, Unit::Semis },
        { "decay", "Decay", decMin, decMax, decay, decCentre, Unit::Ms },
        { "tone",  "Tone",  0.f, 1.f, tone, 0.f, Unit::Percent },
        { "noise", "Noise", 0.f, 1.f, noise, 0.f, Unit::Percent },
    };
    if (cymbal) {
        p.push_back({ "ping",    "Ping",    0.f, 1.f, 0.4f, 0.f, Unit::Percent });
        p.push_back({ "shimmer", "Shimmer", 0.f, 1.f, 0.5f, 0.f, Unit::Percent });
    } else {
        p.push_back({ "tick",  "Tick",  0.f, 1.f, 0.4f, 0.f, Unit::Percent });
        p.push_back({ "choke", "Choke", 2.f, 200.f, 25.f, 30.f, Unit::Ms });   // how fast it closes when cut off
    }
    // v0.19: the 808's clipping VCA, and the 606's oscillators. At 0 both are as before.
    p.push_back({ "grit", "Grit", 0.f, 1.f, cymbal ? 0.3f : 0.35f, 0.f, Unit::Percent });
    if (cymbal) p.push_back({ "model", "Model", 0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, { "Wide", "Close" } });
    else        p.push_back({ "model", "Model", 0.f, 2.f, 0.f, 0.f, Unit::Choice, 1.f, { "Wide", "Close", "Close + tempo" } });
    return p;
}

// Toms: the kick's first five knobs, then the stick, the 808's skin noise, and the head's overtones.
inline std::vector<ParamSpec> tomParams(float tune, float sweep, float sweepTime, float decay, float click, float skin, float modes) {
    auto p = bodyParams(tune, 40.f, 400.f, sweep, 36.f, sweepTime, 0.f, decay, click, 0.f, 0.f);
    p[6] = { "skin",  "Skin",  0.f, 1.f, skin, 0.f, Unit::Percent };
    p[7] = { "modes", "Modes", 0.f, 1.f, modes, 0.f, Unit::Percent };
    return p;
}

inline const std::vector<SlotDef>& kitSlots() {
    static const std::vector<SlotDef> slots = [] {
    std::vector<SlotDef> s = {
        { "bd", "Kick", 36, CoreType::Body, 0,
          withCommon(bodyParams(54.f, 30.f, 120.f, 34.f, 60.f, 22.f, 25.f, 320.f, 0.6f, 0.65f, 0.2f), 0.35f, 0.f, 0.f) },
        { "sd", "Snare", 38, CoreType::Snare, 0,
          withCommon({
              { "tune",      "Tune",       80.f, 500.f, 185.f, 200.f, Unit::Hz },
              { "sweep",     "Sweep",      0.f, 24.f, 5.f, 0.f, Unit::Semis },
              { "bodydecay", "Body Decay", 20.f, 1000.f, 160.f, 200.f, Unit::Ms },
              { "snap",      "Snap",       0.f, 1.f, 0.7f, 0.f, Unit::Percent },
              { "snaptone",  "Snap Tone",  0.f, 1.f, 0.55f, 0.f, Unit::Percent },
              { "snapdecay", "Snap Decay", 20.f, 1500.f, 230.f, 250.f, Unit::Ms },
              { "crack",     "Crack",      0.f, 1.f, 0.6f, 0.f, Unit::Percent },
              { "rattle",    "Rattle",     0.f, 1.f, 0.45f, 0.f, Unit::Percent },
          }, 0.2f, 0.f, 0.f) },
        { "rs", "Rim", 37, CoreType::Rim, 0,
          withCommon({
              { "tune",  "Tune",  200.f, 1500.f, 480.f, 500.f, Unit::Hz },
              { "decay", "Decay", 5.f, 300.f, 35.f, 50.f, Unit::Ms },
              { "tone",  "Tone",  0.f, 1.f, 0.55f, 0.f, Unit::Percent },
              { "click", "Click", 0.f, 1.f, 0.4f, 0.f, Unit::Percent },
              { "snap",  "Snap",  0.f, 1.f, 0.45f, 0.f, Unit::Percent },
              { "model", "Model", 0.f, 1.f, 1.f, 0.f, Unit::Choice, 1.f, { "Classic", "Circuit" } },   // v0.19
          }, 0.3f, -4.f, 0.f) },
        { "cp", "Clap", 39, CoreType::Clap, 0,
          withCommon({
              { "tone",      "Tone",       400.f, 6000.f, 1150.f, 1200.f, Unit::Hz },
              { "spread",    "Spread",     2.f, 30.f, 9.f, 10.f, Unit::Ms },
              { "bursts",    "Bursts",     1.f, 8.f, 4.f, 0.f, Unit::Count, 1.f },
              { "tail",      "Tail",       30.f, 2000.f, 320.f, 300.f, Unit::Ms },
              { "taillevel", "Tail Level", 0.f, 1.f, 0.55f, 0.f, Unit::Percent },
              { "room",      "Room",       0.f, 1.f, 0.5f, 0.f, Unit::Percent },
              { "hands",     "Hands",      0.f, 1.f, 0.5f, 0.f, Unit::Percent },
              { "shape",     "Shape",      0.f, 1.f, 1.f, 0.f, Unit::Percent },   // v0.19: 0 smooth, 1 the 808's sawtooth bursts
          }, 0.15f, 0.f, 0.f) },
        { "lt", "Low Tom", 41, CoreType::Tom, 0,
          withCommon(tomParams(95.f, 10.f, 70.f, 600.f, 0.3f, 0.35f, 0.45f), 0.2f, -3.f, -0.3f) },
        { "mt", "Mid Tom", 45, CoreType::Tom, 0,
          withCommon(tomParams(135.f, 10.f, 60.f, 480.f, 0.3f, 0.35f, 0.45f), 0.2f, -3.f, 0.f) },
        { "ht", "High Tom", 48, CoreType::Tom, 0,
          withCommon(tomParams(190.f, 10.f, 50.f, 400.f, 0.3f, 0.35f, 0.45f), 0.2f, -3.f, 0.3f) },
        { "ch", "Closed Hat", 42, CoreType::Metal, 1,
          withCommon(metalParams(0.f, 45.f, 5.f, 500.f, 60.f, 0.7f, 0.f), 0.1f, -6.f, 0.15f) },   // no noise: the 808 has none
        { "oh", "Open Hat", 46, CoreType::Metal, 1,
          withCommon(metalParams(0.f, 420.f, 40.f, 2500.f, 500.f, 0.7f, 0.f), 0.1f, -8.f, 0.15f) },
        { "cy", "Cymbal", 49, CoreType::Cymbal, 0,
          withCommon(metalParams(-3.f, 1600.f, 100.f, 6000.f, 1500.f, 0.45f, 0.f, true), 0.1f, -9.f, -0.2f) },
        { "cb", "Cowbell", 56, CoreType::Cowbell, 0,
          withCommon({
              { "tune",     "Tune",     200.f, 1500.f, 540.f, 560.f, Unit::Hz },
              { "interval", "Interval", 1.05f, 2.f, 1.48f, 0.f, Unit::Ratio },
              { "decay",    "Decay",    20.f, 1500.f, 260.f, 300.f, Unit::Ms },
              { "tone",     "Tone",     500.f, 6000.f, 2640.f, 2500.f, Unit::Hz },
              { "grit",     "Grit",     0.f, 1.f, 0.3f, 0.f, Unit::Percent },   // v0.19
          }, 0.2f, -6.f, 0.1f) },
        // utility tracks (v0.17): Sample by default, or any drum's Analog or FM voice
        { "u1", "Utility 1", 60, CoreType::Sample, 0, withCommon(sampleParams(), 0.f, -3.f, 0.f) },
        { "u2", "Utility 2", 61, CoreType::Sample, 0, withCommon(sampleParams(), 0.f, -3.f, 0.f) },
        { "u3", "Utility 3", 62, CoreType::Sample, 0, withCommon(sampleParams(), 0.f, -3.f, 0.f) },
        { "u4", "Utility 4", 63, CoreType::Sample, 0, withCommon(sampleParams(), 0.f, -3.f, 0.f) },
        { "u5", "Utility 5", 64, CoreType::Sample, 0, withCommon(sampleParams(), 0.f, -3.f, 0.f) },   // v0.27: track 16
    };
    // a little reverb on the sounds that usually get some
    auto send = [&](const char* id, const char* param, float v) { for (auto& d : s) if (d.id == id) setDefault(d.params, param, v); };
    send("sd", "reverb", 0.12f); send("rs", "reverb", 0.25f); send("cp", "reverb", 0.22f);
    send("oh", "reverb", 0.12f); send("cy", "reverb", 0.2f);  send("lt", "reverb", 0.1f);
    send("mt", "reverb", 0.1f);  send("ht", "reverb", 0.1f);

    // Each track's own sound becomes its Analog machine; add FM; replace the
    // sound's knobs with eight generic machine knobs (0..1).
    for (auto& d : s) {
        const size_t n = d.params.size() - NumCommon;
        // knobs added since v0.6: snare Crack, Rattle (v0.9); rim Snap, clap Room, Hands, hats Tick, Choke, cymbal Ping, Shimmer (v0.10)
        d.legacyOwn = d.id == "sd" ? 6 : d.id == "rs" ? 4 : d.id == "cp" ? 5 : (d.id == "ch" || d.id == "oh" || d.id == "cy" || d.id == "cb") ? 4 : int(n);
        std::vector<ParamSpec> core(d.params.begin(), d.params.begin() + long(n));
        std::vector<ParamSpec> common(d.params.begin() + long(n), d.params.end());
        // Every track can play every machine (v0.27). A track's machines keep the
        // order they had, so saved choices keep their meaning: a drum track's own
        // Analog, FM, Sample (and on the kick and snare the two circuits) come
        // first, then the other drums' voices, then the keyboard machines.
        // Tracks 12 to 16 (once the utility tracks) start on Sample.
        const bool utilityTrack = d.id.size() == 2 && d.id[0] == 'u';
        if (!utilityTrack) {
            d.machines = { { "Analog", d.type, core }, fmMachine(d.id), { "Sample", CoreType::Sample, sampleParams() } };
            for (auto& m : circuitMachines(d.id)) d.machines.push_back(m);
        }
        d.utility = utilityTrack;
        if (utilityTrack) d.machines = { { "Sample", CoreType::Sample, sampleParams() } };
        std::vector<ParamSpec> knobs;
        for (int i = 0; i < NumMachineParams; ++i) {
            float def = 0.f;
            if (size_t(i) < n) { const auto& c = core[size_t(i)]; def = toNorm(c.def, c.min, c.max, skewFor(c.min, c.max, c.centre)); }
            knobs.push_back({ "m" + std::to_string(i + 1), "Machine " + std::to_string(i + 1), 0.f, 1.f, def, 0.f, Unit::Machine });
        }
        std::vector<std::string> dests { "None" };
        for (const auto& k : knobs) dests.push_back(k.name);
        for (int c = 0; c < LfoRate; ++c) dests.push_back(common[size_t(c)].name);
        for (int c : { int(LfoDest), int(LfoDest2), int(LfoDest3) }) {
            common[size_t(c)].choices = dests;
            common[size_t(c)].max = float(dests.size() - 1);
        }
        auto dests2 = dests;   // LFO 2: LFO 1's speed and depth, then the same knobs
        dests2.insert(dests2.begin() + 1, { "LFO 1 Speed", "LFO 1 Depth" });
        for (int c : { int(Lfo2Dest), int(Lfo2Dest2), int(Lfo2Dest3) }) {
            common[size_t(c)].choices = dests2;
            common[size_t(c)].max = float(dests2.size() - 1);
        }
        knobs.insert(knobs.end(), common.begin(), common.end());
        d.params = knobs;
    }
    // then every other drum's voices and the keyboard machines, once every drum has its own
    const size_t drumCount = size_t(std::count_if(s.begin(), s.end(), [](const SlotDef& d) { return !d.utility; }));
    std::vector<std::vector<MachineDef>> ownMachines;
    for (const auto& d : s) ownMachines.push_back(d.machines);
    for (auto& d : s) {
        {
            const bool utilityTrack = d.utility;
            // a drum track skips its own voices, which it already has (the two hats share theirs)
            auto own = [&](const char* src) { return !utilityTrack && (d.id == src || (std::string(src) == "ch" && d.id == "oh")); };
            const std::pair<const char*, const char*> kinds[] = { { "bd", "Kick" }, { "sd", "Snare" }, { "lt", "Tom" }, { "rs", "Rim" },
                                                                  { "cp", "Clap" }, { "ch", "Hats" }, { "cy", "Cymbal" }, { "cb", "Cowbell" } };
            for (int kind = 0; kind < 2; ++kind)
                for (const auto& [src, label] : kinds)
                    for (size_t oi = 0; oi < drumCount; ++oi)
                        if (const auto& o = s[oi]; o.id == src && !own(src)) {
                            MachineDef m = ownMachines[oi][size_t(kind)];
                            m.name = std::string(kind == 0 ? "Analog " : "FM ") + label;
                            m.origin = std::string(src) + ":" + std::to_string(kind);
                            d.machines.push_back(m);
                        }
            // appended after every older machine, so saved choices keep their meaning
            const std::pair<const char*, const char*> circuit[] = { { "bd", "Kick" }, { "sd", "Snare" } };
            for (const char* model : { "Tri", "Bridge" })
                for (const auto& [src, label] : circuit)
                    for (size_t oi = 0; oi < drumCount; ++oi)
                        if (const auto& o = s[oi]; o.id == src && !own(src))
                            for (size_t mi = 0; mi < ownMachines[oi].size(); ++mi)
                                if (ownMachines[oi][mi].name == model) {
                                    MachineDef m = ownMachines[oi][mi];
                                    m.name = std::string(model) + " " + label;
                                    m.origin = std::string(src) + ":" + std::to_string(mi);
                                    d.machines.push_back(m);
                                }
            d.machines.push_back(bassMachine());      // v0.20
            d.machines.push_back(bassOtaMachine());   // v0.21
            d.machines.push_back(fmSynthMachine());   // v0.24
            d.machines.push_back(polyMachine());      // v0.30
            d.machines.push_back(waveMachine());      // v0.37
        }
    }
    return s;
    }();
    return slots;
}

// --------------------------------------------------------------------------
// Shared effects. Delay times are note values, synced to the tempo.
struct DelayDivision { const char* label; float quarters; };
inline const std::array<DelayDivision, 12>& delayDivisions() {
    static const std::array<DelayDivision, 12> d {{
        { "1/32", 0.125f }, { "1/16T", 1.f / 6.f }, { "1/16", 0.25f }, { "1/16D", 0.375f },
        { "1/8T", 1.f / 3.f }, { "1/8", 0.5f }, { "1/8D", 0.75f }, { "1/4T", 2.f / 3.f },
        { "1/4", 1.f }, { "1/4D", 1.5f }, { "1/2", 2.f }, { "1 bar", 4.f } }};
    return d;
}

enum FxParam {
    DlyTime, DlyFeedback, DlyPingPong, DlyLowCut, DlyHighCut, DlyLevel,
    RevDecay, RevPreDelay, RevSize, RevDamp, RevLowCut, RevLevel,
    ChoRate, ChoDepth, ChoLevel,
    CmpCharacter, CmpThreshold, CmpRatio, CmpAttack, CmpRelease, CmpMakeup, CmpMix,
    DuckAmount, DuckRelease,
    Circuit, Noise, SnareBuzz,
    GateTime, GateRelease, GateSize, GateTone, GateLowCut, GateLevel,
    TapeDrive, TapeBias, TapeBump, TapeHf, TapeWow, TapeHiss, TapeMix,
    RevType, RevCharacter, RevMotion, ChoMode, ChoHiss, DlyType, DlyCharacter, DlyMotion,
    LimOn, LimGain, LimCeiling, LimRelease,   // v0.24: the master limiter
    LimAuto, LimTruePeak, LimClip, LimTarget,
    MeqLowCut, MeqLoGain, MeqLoFreq, MeqM1Gain, MeqM1Freq, MeqM1Width, MeqM2Gain, MeqM2Freq, MeqM2Width, MeqHiGain, MeqHiFreq,   // v0.26: MasterEq's order
    NumFx
};

// Effect settings added since v0.22, and the values that keep older projects
// and kits sounding as they did (new ones get the parameters' defaults).
inline const std::vector<std::pair<std::string, float>>& legacyFx() {
    static const std::vector<std::pair<std::string, float>> v { { "rev_motion", 0.f }, { "cho_mode", 0.f }, { "cho_hiss", 0.f }, { "dly_motion", 0.f },
                                                                        { "lim_on", 0.f } };   // v0.24: older projects without the limiter
    return v;
}

// Perform: eight macro knobs that move the whole kit at once, live, without
// changing any sound (v0.19). Each is off at 0.
enum PerformParam { PerfFilter, PerfDecay, PerfTune, PerfDrive, PerfCrush, PerfDelay, PerfReverb, PerfTape, NumPerform };
inline const std::vector<ParamSpec>& performParams() {
    static const std::vector<ParamSpec> p {
        { "perf_filter", "Filter", -1.f, 1.f, 0.f, 0.f, Unit::Bipolar },   // the main mix: low-pass to the left, high-pass to the right
        { "perf_decay",  "Decay",  -1.f, 1.f, 0.f, 0.f, Unit::Bipolar },   // every decay, a quarter to four times
        { "perf_tune",   "Tune",   -1.f, 1.f, 0.f, 0.f, Unit::Bipolar },   // every track, an octave either way
        { "perf_drive",  "Drive",  0.f, 1.f, 0.f, 0.f, Unit::Percent },
        { "perf_crush",  "Crush",  0.f, 1.f, 0.f, 0.f, Unit::Percent },
        { "perf_delay",  "Delay",  0.f, 1.f, 0.f, 0.f, Unit::Percent },    // added to every track's delay send
        { "perf_reverb", "Reverb", 0.f, 1.f, 0.f, 0.f, Unit::Percent },
        { "perf_tape",   "Tape",   0.f, 1.f, 0.f, 0.f, Unit::Percent },    // more of the master tape, driven harder
    };
    return p;
}

inline const std::vector<ParamSpec>& fxParams() {
    static const std::vector<ParamSpec> p = [] {
        std::vector<std::string> divs;
        for (const auto& d : delayDivisions()) divs.push_back(d.label);
        return std::vector<ParamSpec> {
            { "dly_time",     "Time",       0.f, 11.f, 6.f, 0.f, Unit::Choice, 1.f, divs },
            { "dly_feedback", "Feedback",   0.f, 1.f, 0.45f, 0.f, Unit::Percent },
            { "dly_pingpong", "Ping-Pong",  0.f, 1.f, 0.7f, 0.f, Unit::Percent },
            { "dly_lowcut",   "Low Cut",    20.f, 2000.f, 250.f, 200.f, Unit::Hz },
            { "dly_highcut",  "High Cut",   500.f, 20000.f, 6000.f, 4000.f, Unit::Hz },
            { "dly_level",    "Level",      0.f, 1.f, 0.7f, 0.f, Unit::Percent },
            { "rev_decay",    "Decay",      0.2f, 12.f, 2.2f, 2.f, Unit::Seconds },
            { "rev_predelay", "Pre-delay",  0.f, 200.f, 15.f, 40.f, Unit::Ms },
            { "rev_size",     "Size",       0.f, 1.f, 0.6f, 0.f, Unit::Percent },
            { "rev_damp",     "Damping",    1000.f, 20000.f, 7000.f, 5000.f, Unit::Hz },
            { "rev_lowcut",   "Low Cut",    20.f, 1000.f, 180.f, 150.f, Unit::Hz },
            { "rev_level",    "Level",      0.f, 1.f, 0.7f, 0.f, Unit::Percent },
            { "cho_rate",     "Rate",       0.05f, 5.f, 0.5f, 0.8f, Unit::Hz },
            { "cho_depth",    "Depth",      0.f, 1.f, 0.5f, 0.f, Unit::Percent },
            { "cho_level",    "Level",      0.f, 1.f, 0.8f, 0.f, Unit::Percent },
            { "cmp_character","Character",  0.f, 1.f, 0.f, 0.f, Unit::Morph },
            { "cmp_threshold","Threshold",  -40.f, 0.f, 0.f, 0.f, Unit::Db },
            { "cmp_ratio",    "Ratio",      1.f, 20.f, 4.f, 4.f, Unit::Ratio },
            { "cmp_attack",   "Attack",     0.1f, 100.f, 10.f, 10.f, Unit::Ms },
            { "cmp_release",  "Release",    10.f, 1000.f, 150.f, 150.f, Unit::Ms },
            { "cmp_makeup",   "Makeup",     0.f, 18.f, 0.f, 0.f, Unit::Db },
            { "cmp_mix",      "Mix",        0.f, 1.f, 1.f, 0.f, Unit::Percent },
            { "duck_amount",  "Duck",       0.f, 1.f, 0.f, 0.f, Unit::OffPercent },
            { "duck_release", "Duck Release", 20.f, 1000.f, 180.f, 180.f, Unit::Ms },
            { "hw_circuit",   "Circuit",    0.f, 1.f, 0.5f, 0.f, Unit::OffPercent },
            { "hw_noise",     "Noise",      0.f, 1.f, 0.f, 0.f, Unit::OffPercent },
            { "hw_buzz",      "Snare Buzz", 0.f, 1.f, 0.3f, 0.f, Unit::OffPercent },
            { "gate_time",    "Gate",       20.f, 1000.f, 260.f, 250.f, Unit::Ms },
            { "gate_release", "Release",    1.f, 400.f, 30.f, 40.f, Unit::Ms },
            { "gate_size",    "Size",       0.f, 1.f, 0.75f, 0.f, Unit::Percent },
            { "gate_tone",    "Tone",       1000.f, 20000.f, 7500.f, 5000.f, Unit::Hz },
            { "gate_lowcut",  "Low Cut",    20.f, 1000.f, 220.f, 150.f, Unit::Hz },
            { "gate_level",   "Level",      0.f, 1.f, 0.8f, 0.f, Unit::Percent },
            { "tape_drive",   "Drive",      0.f, 24.f, 4.f, 6.f, Unit::Db },   // v0.26: gentler default, and the knob's middle is 6 dB
            { "tape_bias",    "Bias",       0.f, 1.f, 0.3f, 0.f, Unit::Percent },
            { "tape_bump",    "Head Bump",  0.f, 1.f, 0.35f, 0.f, Unit::Percent },
            { "tape_hf",      "HF Loss",    0.f, 1.f, 0.2f, 0.f, Unit::Percent },
            { "tape_wow",     "Wow",        0.f, 1.f, 0.15f, 0.f, Unit::Percent },
            { "tape_hiss",    "Hiss",       0.f, 1.f, 0.1f, 0.f, Unit::Percent },
            { "tape_mix",     "Mix",        0.f, 1.f, 0.f, 0.f, Unit::OffPercent },
            // v0.23: the reverb's and delay's types and the BBD chorus (older projects and kits: see legacyFx)
            { "rev_type",     "Type",       0.f, 1.f, 0.f, 0.f, Unit::Choice, 1.f, { "Hall", "Plate" } },
            { "rev_char",     "Age",        0.f, 1.f, 0.f, 0.f, Unit::OffPercent },
            { "rev_motion",   "Motion",     0.f, 1.f, 0.3f, 0.f, Unit::Percent },
            { "cho_mode",     "Mode",       0.f, 4.f, 1.f, 0.f, Unit::Choice, 1.f, { "Clean", "I", "II", "I+II", "Free" } },
            { "cho_hiss",     "Hiss",       0.f, 1.f, 0.1f, 0.f, Unit::OffPercent },
            { "dly_type",     "Type",       0.f, 2.f, 0.f, 0.f, Unit::Choice, 1.f, { "Digital", "Tape", "Bucket" } },
            { "dly_char",     "Character",  0.f, 1.f, 0.f, 0.f, Unit::OffPercent },
            { "dly_motion",   "Motion",     0.f, 1.f, 0.3f, 0.f, Unit::Percent },
            // v0.24: the master limiter (older projects and kits: off, see legacyFx)
            { "lim_on",       "Limiter",    0.f, 1.f, 1.f, 0.f, Unit::Choice, 1.f, { "Off", "On" } },
            { "lim_gain",     "Gain",       0.f, 18.f, 0.f, 0.f, Unit::Db },
            { "lim_ceiling",  "Ceiling",    -12.f, 0.f, -1.f, 0.f, Unit::Db },
            { "lim_release",  "Release",    5.f, 1000.f, 80.f, 100.f, Unit::Ms },
            { "lim_auto",     "Release Mode", 0.f, 1.f, 1.f, 0.f, Unit::Choice, 1.f, { "Manual", "Auto" } },
            { "lim_tp",       "True Peak",  0.f, 1.f, 1.f, 0.f, Unit::Choice, 1.f, { "Off", "On" } },
            { "lim_clip",     "Clip",       0.f, 1.f, 0.f, 0.f, Unit::Percent },
            { "lim_target",   "Target",     0.f, 2.f, 1.f, 0.f, Unit::Choice, 1.f, { "-14", "-9", "-6" } },   // the meter's target line (LUFS), not the sound
            // v0.26: the master EQ, first in the master chain (flat by default, so older projects sound the same)
            { "meq_lowcut",   "Low Cut",    10.f, 300.f, 10.f, 40.f, Unit::OffHz },
            { "meq_lo_gain",  "Low",        -12.f, 12.f, 0.f, 0.f, Unit::GainDb },
            { "meq_lo_freq",  "Low Freq",   30.f, 400.f, 100.f, 100.f, Unit::Hz },
            { "meq_m1_gain",  "Mid 1",      -12.f, 12.f, 0.f, 0.f, Unit::GainDb },
            { "meq_m1_freq",  "Mid 1 Freq", 60.f, 2000.f, 300.f, 300.f, Unit::Hz },
            { "meq_m1_width", "Mid 1 Width", 0.f, 1.f, 0.5f, 0.f, Unit::Percent },
            { "meq_m2_gain",  "Mid 2",      -12.f, 12.f, 0.f, 0.f, Unit::GainDb },
            { "meq_m2_freq",  "Mid 2 Freq", 500.f, 12000.f, 3000.f, 3000.f, Unit::Hz },
            { "meq_m2_width", "Mid 2 Width", 0.f, 1.f, 0.5f, 0.f, Unit::Percent },
            { "meq_hi_gain",  "High",       -12.f, 12.f, 0.f, 0.f, Unit::GainDb },
            { "meq_hi_freq",  "High Freq",  2000.f, 20000.f, 10000.f, 8000.f, Unit::Hz },
        };
    }();
    return p;
}

inline std::string formatValue(const ParamSpec& s, float v) {
    char b[32];
    switch (s.unit) {
        case Unit::Hz:      if (v >= 1000.f) { std::snprintf(b, sizeof b, "%.2f kHz", v / 1000.f); }
                            else if (v < 10.f) { std::snprintf(b, sizeof b, "%.2f Hz", v); }      // LFO-type rates
                            else { std::snprintf(b, sizeof b, "%.0f Hz", v); }
                            break;
        case Unit::Semis:   std::snprintf(b, sizeof b, "%+.1f st", v); break;
        case Unit::Ms:      if (s.id == "glide" && v < 0.5f) { std::snprintf(b, sizeof b, "Off"); break; }
                            std::snprintf(b, sizeof b, v >= 1000.f ? "%.2f s" : "%.0f ms", v >= 1000.f ? v / 1000.f : v); break;
        case Unit::Percent: if (s.id == "arp_gate" && v >= kArpLegato) { std::snprintf(b, sizeof b, "Legato"); break; }
                            std::snprintf(b, sizeof b, s.id == "start" || s.id == "end" ? "%.1f%%" : "%.0f%%", v * 100.f); break;
        case Unit::Db:      if (s.min <= -59.f && v <= s.min + 0.01f) { std::snprintf(b, sizeof b, "-inf dB"); }
                            else { std::snprintf(b, sizeof b, "%+.1f dB", v); }
                            break;
        case Unit::Pan:     if (std::fabs(v) < 0.01f) { std::snprintf(b, sizeof b, "C"); }
                            else { std::snprintf(b, sizeof b, "%.0f%s", std::fabs(v) * 100.f, v < 0 ? "L" : "R"); }
                            break;
        case Unit::Ratio:   if (s.id == "cmp_ratio") { std::snprintf(b, sizeof b, "%.1f:1", v); }
                            else { std::snprintf(b, sizeof b, "x%.2f", v); }
                            break;
        case Unit::Count:   std::snprintf(b, sizeof b, "%d", static_cast<int>(std::lround(v))); break;
        case Unit::Choice: {
            const int i = std::clamp(static_cast<int>(std::lround(v)), 0, std::max(0, int(s.choices.size()) - 1));
            std::snprintf(b, sizeof b, "%s", s.choices.empty() ? "" : s.choices[size_t(i)].c_str());
            break;
        }
        case Unit::Bipolar: std::snprintf(b, sizeof b, "%+.0f%%", v * 100.f); break;
        case Unit::Bits:    if (v >= 15.5f) { std::snprintf(b, sizeof b, "Off"); }
                            else { std::snprintf(b, sizeof b, "%d bit", static_cast<int>(std::lround(v))); }
                            break;
        case Unit::OffHz:   if (v <= MasterEq::kLowCutOff + 0.05f) { std::snprintf(b, sizeof b, "Off"); }
                            else if (v >= 1000.f) { std::snprintf(b, sizeof b, "%.2f kHz", v / 1000.f); }
                            else { std::snprintf(b, sizeof b, "%.0f Hz", v); }
                            break;
        case Unit::FaderDb: if (v <= -59.9f) { std::snprintf(b, sizeof b, "-inf"); }
                            else if (std::abs(v) < 0.05f) { std::snprintf(b, sizeof b, "0.0 dB"); }
                            else { std::snprintf(b, sizeof b, "%+.1f dB", v); }
                            break;
        case Unit::GainDb:  if (std::abs(v) < 0.05f) { std::snprintf(b, sizeof b, "0 dB"); }
                            else { std::snprintf(b, sizeof b, "%+.1f dB", v); }
                            break;
        case Unit::OffPercent: if (v < 0.005f) { std::snprintf(b, sizeof b, "Off"); }
                            else { std::snprintf(b, sizeof b, "%.0f%%", v * 100.f); }
                            break;
        case Unit::Seconds: std::snprintf(b, sizeof b, "%.2f s", v); break;
        case Unit::Fade:    if (v < -0.005f) { std::snprintf(b, sizeof b, "In %.1f cyc", -v * 4.f); }
                            else if (v > 0.005f) { std::snprintf(b, sizeof b, "Out %.1f cyc", v * 4.f); }
                            else { std::snprintf(b, sizeof b, "Off"); }
                            break;
        case Unit::Phase:   std::snprintf(b, sizeof b, "%.0f deg", v * 360.f); break;
        case Unit::Machine: std::snprintf(b, sizeof b, "%.0f%%", v * 100.f); break;   // the plugin shows real units
        case Unit::Cents:   if (s.id == "detune" && v < 0.5f) { std::snprintf(b, sizeof b, "Off"); }
                            else { std::snprintf(b, sizeof b, "%+.0f ct", v); }
                            break;
        case Unit::Note: {
            static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            const int n = std::clamp(int(std::lround(v)), 0, 127);
            std::snprintf(b, sizeof b, "%s%d", names[n % 12], n / 12 - 1);   // MIDI 36 = C2 (60 = C4)
            break;
        }
        case Unit::SawPulse: {
            v = std::clamp(v, 0.f, 1.f);
            if (v < 0.03f) std::snprintf(b, sizeof b, "Saw");
            else if (v > 0.97f) std::snprintf(b, sizeof b, "Pulse");
            else if (std::abs(v - 0.5f) < 0.03f) std::snprintf(b, sizeof b, "Saw+Pulse");
            else if (v < 0.5f) std::snprintf(b, sizeof b, "Saw+%.0f%% Pls", 200.f * v);    // the pulse coming in
            else std::snprintf(b, sizeof b, "Pls+%.0f%% Saw", 200.f * (1.f - v));        // the saw going out
            break;
        }
        case Unit::FmRatio: {
            const float r = fmRatioAt(v);
            std::snprintf(b, sizeof b, fmRatioOnStep(v) ? "%g" : "~%.2f", double(r));
            break;
        }
        case Unit::FmFeedback:
            if (std::fabs(v) < 0.01f) std::snprintf(b, sizeof b, "Off");
            else std::snprintf(b, sizeof b, v > 0.f ? "Saw %.0f%%" : "Square %.0f%%", std::fabs(v) * 100.f);
            break;
        case Unit::Shape: {
            static const char* names[] = { "Triangle", "Shark", "Saw", "Square" };
            const float pos = std::clamp(v, 0.f, 1.f) * 5.f;
            if (pos < 3.f) {
                const int i = int(pos); const float f = pos - float(i);
                if (f < 0.06f) std::snprintf(b, sizeof b, "%s", names[i]);
                else if (f > 0.94f) std::snprintf(b, sizeof b, "%s", names[i + 1]);
                else std::snprintf(b, sizeof b, "%s/%s", names[i] == names[0] ? "Tri" : names[i], names[i + 1]);
            } else {
                const float w = pos < 4.f ? 0.5f - 0.15f * (pos - 3.f) : 0.35f - 0.2f * (pos - 4.f);
                if (w > 0.495f) std::snprintf(b, sizeof b, "Square");
                else std::snprintf(b, sizeof b, "Pulse %.0f%%", w * 100.f);
            }
            break;
        }
        case Unit::LoopPoint: if (v <= 0.0025f) { std::snprintf(b, sizeof b, "Off"); }
                            else { std::snprintf(b, sizeof b, "%.1f%%", v * 100.f); }
                            break;
        case Unit::Steps:   if (std::abs(v - std::round(v)) < 0.01f) std::snprintf(b, sizeof b, std::lround(v) == 1 ? "%.0f step" : "%.0f steps", v);
                            else std::snprintf(b, sizeof b, "%.2g steps", v);
                            break;
        case Unit::HoldMs:  if (v >= 1999.5f) { std::snprintf(b, sizeof b, "Inf"); }
                            else { std::snprintf(b, sizeof b, v >= 1000.f ? "%.2f s" : "%.0f ms", v >= 1000.f ? v / 1000.f : v); }
                            break;
        case Unit::Morph:   if (v < 0.02f) { std::snprintf(b, sizeof b, "Glue"); }
                            else if (v > 0.98f) { std::snprintf(b, sizeof b, "Smash"); }
                            else { std::snprintf(b, sizeof b, "%.0f%% Smash", v * 100.f); }
                            break;
    }
    return b;
}

// Machine knob <-> real value for a given machine.
inline const ParamSpec* machineSpec(const SlotDef& d, int machine, int i) {
    if (machine < 0 || machine >= int(d.machines.size())) return nullptr;
    const auto& m = d.machines[size_t(machine)];
    return i >= 0 && i < int(m.params.size()) ? &m.params[size_t(i)] : nullptr;
}
inline float machineToReal(const ParamSpec& sp, float norm) { return fromNorm(norm, sp.min, sp.max, skewFor(sp.min, sp.max, sp.centre)); }
inline float machineToNorm(const ParamSpec& sp, float real) { return toNorm(real, sp.min, sp.max, skewFor(sp.min, sp.max, sp.centre)); }
// Text for a knob value, using the machine's real units for machine knobs.
inline std::string knobText(const SlotDef& d, int machine, int param, float v) {
    if (param < NumMachineParams) {
        const auto* sp = machineSpec(d, machine, param);
        return sp ? formatValue(*sp, machineToReal(*sp, v)) : std::string("-");
    }
    return formatValue(d.params[size_t(param)], v);
}
inline std::string knobName(const SlotDef& d, int machine, int param) {
    if (param < NumMachineParams) { const auto* sp = machineSpec(d, machine, param); return sp ? sp->name : std::string(); }
    return d.params[size_t(param)].name;
}

// --------------------------------------------------------------------------
class DrumKit {
public:
    DrumKit() {
        builtInTables();   // Wave's tables, made here (not on the audio thread)
        const auto& defs = kitSlots();
        uint32_t seed = 0xC0FFEEu;
        for (const auto& d : defs) {
            Slot s;
            s.def = &d;
            s.values.resize(d.params.size());
            for (size_t i = 0; i < d.params.size(); ++i) {
                s.values[i] = d.params[i].def;
                s.skews.push_back(skewFor(d.params[i].min, d.params[i].max, d.params[i].centre));
            }
            // Seeds follow the machines each track had before v0.19 (3 on a drum
            // track, 17 on a utility track), so their voices keep their exact
            // random variations; machines added since get seeds of their own.
            const size_t older = d.utility ? 17 : 3;
            for (size_t mi = 0; mi < d.machines.size(); ++mi)
                s.voices.push_back(makeVoice(d.machines[mi].type, mi < older ? (seed += 0x9E3779B9u)
                                                                         : (seed ^ (0x85EBCA6Bu * uint32_t(mi + 1)))));
            s.live.reserve(s.voices.size());   // never grows past this, so the audio thread never allocates
            s.lfo = Lfo(seed ^ 0x7777u);
            s.lfo.reset();
            slots.push_back(std::move(s));
        }
        for (size_t i = 0; i < fxParams().size(); ++i) fx[i] = fxParams()[i].def;
    }

    void prepare(double sampleRate) {
        sr = sampleRate;
        for (auto& f : perfSvf) { f.setSampleRate(sampleRate); f.reset(); }
        snapMaster = true;
        smoothC = coeffForTau(0.01, sr);
        muteStep = float(1.0 / (0.003 * sr));
        for (auto& s : slots) {
            for (auto& v : s.voices) v->prepare(sr);
            s.eq.prepare(sr); s.eq.set(s.eqSet.data());
            s.fader = faderGain(s.faderDb);
            s.sm = s.targets();
            computePan(s);
            s.gL = s.tL; s.gR = s.tR;
        }
        delay.prepare(sr); reverb.prepare(sr); chorus.prepare(sr); bbd.prepare(sr); gated.prepare(sr); tapeMachine.prepare(sr);
        comp.prepare(sr); ducker.prepare(sr); limiter.prepare(sr);
        masterEq.prepare(sr); masterEq.set(&fx[MeqLowCut]);
        buzz.bp.setSampleRate(sr); buzz.hp.setSampleRate(sr);
        buzz.bp.set(4200.f, 0.3f); buzz.hp.set(7500.f, 0.1f);
        buzz.env = 0.f;
        snareSlot = -1;
        for (size_t i = 0; i < slots.size(); ++i) if (slots[i].def->id == "sd") snareSlot = int(i);
        hw.prepare(sr, unitSeed);
        updateFx();
    }

    int numSlots() const { return static_cast<int>(slots.size()); }
    void setMachine(int slot, int machine) {
        auto& s = slots[size_t(slot)];
        s.machine = std::clamp(machine, 0, int(s.voices.size()) - 1);
    }
    int machine(int slot) const { return slots[size_t(slot)].machine; }
    // Switch machine and set its knobs to that machine's defaults (as choosing
    // it for the first time in the editor does).
    void useMachine(int slot, int machine) {
        setMachine(slot, machine);
        auto& s = slots[size_t(slot)];
        for (int i = 0; i < NumMachineParams; ++i)
            if (const auto* sp = machineSpec(*s.def, s.machine, i)) s.values[size_t(i)] = machineToNorm(*sp, sp->def);
    }
    // The sound a track's Sample machine plays (nullptr: none). Hits already
    // playing keep the sample they started with.
    void setSample(int slot, std::shared_ptr<const SampleData> smp) {
        auto& s = slots[size_t(slot)];
        for (size_t m = 0; m < s.voices.size(); ++m)
            if (s.def->machines[m].type == CoreType::Sample) s.voices[m]->setSample(smp);
    }
    // A track's own wavetable (Wave's "User" table; nullptr: none, it plays the first built-in).
    // Audio thread: the caller keeps the old one alive, so nothing is freed here.
    void setWaveTable(int slot, std::shared_ptr<const WaveTable> t) { slots[size_t(slot)].userTable = std::move(t); }
    const WaveTable* waveTable(int slot) const { return slots[size_t(slot)].userTable.get(); }
    void setSlices(int slot, std::shared_ptr<const SliceMap> sl) {
        auto& s = slots[size_t(slot)];
        for (size_t m = 0; m < s.voices.size(); ++m)
            if (s.def->machines[m].type == CoreType::Sample) s.voices[m]->setSlices(sl);
    }
    // Where each track's sample is playing, 0..1 (-1: not playing). Any thread.
    float samplePosition(int slot) const { return slots[size_t(slot)].playPos->load(std::memory_order_relaxed); }
    const SlotDef& slotDef(int i) const { return *slots[size_t(i)].def; }

    // Raw knob values for a slot (core params, then the common ones).
    float* slotValues(int i) { return slots[size_t(i)].values.data(); }
    // The arp's settings for a track (arpParams order), once per block.
    void setArp(int slot, const float* v) {
        auto& s = slots[size_t(slot)];
        for (int i = 0; i < NumArpParams; ++i) s.arpSet[size_t(i)] = v[i];
    }
    float* arpValues(int slot) { return slots[size_t(slot)].arpSet.data(); }
    float* bassValues(int slot) { return slots[size_t(slot)].bassSet.data(); }
    float* eqValues(int slot) { return slots[size_t(slot)].eqSet.data(); }
    void setFader(int slot, float db) { slots[size_t(slot)].faderDb = db; }
    // the track's peak level since the last call (the mixer's meters)
    float takeMeter(int slot) const { return slots[size_t(slot)].meter->exchange(0.f, std::memory_order_relaxed); }
    // The playing pattern's swing (50..80), which the arp follows at 1/16.
    void setSwing(int percent) { swing = std::clamp(percent, 50, 80); }
    // the project's key and scale, for the chords built from it (v0.29)
    void setKey(int root, int scale) { keyRoot = std::clamp(root, 0, 11); keyScale = std::max(0, scale); }
    // MIDI aftertouch and pitch bend (v0.30, Poly): pressure on one key (note), or every key (-1)
    void pressure(int slot, int note, float v) {
        if (slot < 0 || slot >= numSlots()) return;
        auto& s = slots[size_t(slot)];
        s.voices[size_t(s.machine)]->pressure(note, v);
    }
    void pitchBend(int slot, float v) { if (slot >= 0 && slot < numSlots()) slots[size_t(slot)].bend = std::clamp(v, -1.f, 1.f); }
    bool arpRunning(int slot) const { return slots[size_t(slot)].ar.running; }
    int arpNotesPlayed(int slot) const { return slots[size_t(slot)].ar.fired; }
    int arpLastNote(int slot) const { return slots[size_t(slot)].ar.lastNote; }
    int arpStep(int slot) const { return slots[size_t(slot)].ar.step; }
    // the notes the arp is working from now: held or latched keys, or the trig's note
    int arpKeys(int slot, int* out, int max) const {
        const auto& s = slots[size_t(slot)];
        if (!s.ar.running) return 0;
        if (!s.ar.fromKeys) { if (s.ar.trigRoot < 0 || max < 1) return 0; out[0] = s.ar.trigRoot; return 1; }
        const bool latch = s.arpSet[ArpLatch] > 0.5f;
        const int n = std::min(max, latch ? s.ar.latchedN : s.keyCount);
        for (int i = 0; i < n; ++i) out[i] = latch ? s.ar.latched[size_t(i)] : s.keys[size_t(i)];
        return n;
    }
    float lfoPosition(int slot, int which = 0) const { const auto& s = slots[size_t(slot)]; return (which ? s.lfo2 : s.lfo).position(); }
    // Shared effect values, in fxParams() order.
    float* fxValues() { return fx.data(); }

    void setMasterDb(float db) {
        masterTarget = db <= -59.9f ? 0.f : std::pow(10.f, db / 20.f);
        if (snapMaster) { master = masterTarget; snapMaster = false; }   // first block: start at the knob, don't glide to it
    }
    void setTempo(double bpm) { tempo = std::clamp(bpm, 20.0, 400.0); }
    // Which individual "unit" this is: sets the component tolerances.
    void setUnitSeed(uint32_t seed) { unitSeed = seed; hw.prepare(sr, seed); }
    // Song position for the LFOs (call before render while the transport runs).
    void setTransport(bool isRunning, double quarters, double quartersPerSample) {
        running = isRunning; songQ = quarters; qps = quartersPerSample;
        // the arp's clock follows the song while it plays (and jumps with it); stopped, it runs on by itself
        if (isRunning) {
            const bool jump = !arpWasRunning || std::abs(quarters - arpQ) > 1e-4;
            arpQ = quarters;
            if (jump) for (size_t i = 0; i < slots.size(); ++i) if (slots[i].ar.running) arpRegrid(int(i));
        }
        arpWasRunning = isRunning;
    }
    float lfoOutput(int slot, int which = 0) const { const auto& s = slots[size_t(slot)]; return which ? s.lfo2Out : s.lfoOut * s.lfo1Scale(); }

    // Stop: everything goes quiet at once. Every voice fades out over 8 ms (a
    // cut without a click); the delay, reverbs and chorus fade over 20 ms and
    // are then emptied, so no tail or feedback carries on. Audio thread.
    void stopAll() {
        // The sends stay closed for 120 ms too: a voice's DC blocker settles for
        // about 50 ms after its fade, far below hearing on its own, but a delay at
        // full feedback would keep it going.
        for (auto& s : slots) {
            for (auto& v : s.voices) v->choke(0.008f);
            s.sendMute = int(0.12 * sr); s.keyCount = 0;
            s.ar.running = false; s.ar.sounding = false; s.ar.latchedN = 0; s.ar.offQ = s.ar.endQ = -1.0;
        }
        buzz.coeff = coeffFor60dB(8.f, sr);
        fxFadeStep = float(1.0 / (0.02 * sr));
    }
    float supplyGain() const { return hw.supplyGain(); }
    float compressorReductionDb() const { return comp.gainReductionDb(); }
    float takeLimiterReductionDb() { return limiter.takeReductionDb(); }   // the most since the last call
    float takeLimiterInputPeakDb() { return limiter.takeInputPeakDb(); }   // the highest going in since the last call
    // samples the main mix is delayed by the limiter's lookahead (on or off), on top of the voices' latency
    int limiterLatency() const { return limiter.latency(); }

    // locks: optional per-parameter overrides for this hit (kUnlocked = use the knob).
    // The sound's own params apply to the hit; the common ones (level, filter,
    // sends...) stay overridden until the slot's next hit, as an Elektron
    // parameter lock does.
    // accent: 0..1 strength of this hit's accent (0 = none). An accented hit is
    // louder, brighter (velocity pushed up) and drives the voice harder.
    // legato: a keyboard note played while another key is held (see noteOn): the
    // voice moves to the new note without starting its contours again.
    // fromArp: a note the arpeggiator plays (a trig on a track whose arp is on starts the arp instead).
    // stepChord: the step's own chord (v0.29; MaxChordNotes offsets from its note,
    // 0 for none), played instead of the track's Chord.
    void trigger(int slot, float velocity, const float* locks = nullptr, float accent = 0.f, bool legato = false, bool fromArp = false,
                 const int8_t* stepChord = nullptr) {
        if (slot < 0 || slot >= numSlots()) return;
        auto& s = slots[size_t(slot)];
        s.sendMute = 0;   // a new hit after Stop reaches the effects as usual
        s.muteFade = false; s.muteGain = 1.f;   // and one after muting sounds in full
        if (!legato && !fromArp && arpOn(s)) { arpTrig(slot, velocity, locks, accent, stepChord); return; }
        if (s.def->chokeGroup != 0 && !legato)
            for (int i = 0; i < numSlots(); ++i)
                if (i != slot && slots[size_t(i)].def->chokeGroup == s.def->chokeGroup)
                    for (auto& v : slots[size_t(i)].voices) v->choke(chokeSeconds(slots[size_t(i)]));
        const size_t np = s.values.size();
        std::array<float, kMaxSoundParams> p {};
        for (size_t i = 0; i < np && i < p.size(); ++i)
            p[i] = (locks && isLocked(locks[i])) ? std::clamp(locks[i], s.def->params[i].min, s.def->params[i].max)
                                                 : s.values[i];
        for (int c = 0; c < NumCommon; ++c) {
            const size_t i = np - NumCommon + size_t(c);
            s.overrides[size_t(c)] = (locks && isLocked(locks[i])) ? p[i] : kUnlocked;
        }
        // LFOs: restart/hold/fade on the hit, then move this hit's machine knobs (and Drift)
        const size_t c0 = np - NumCommon;
        if (!legato) { s.lfo.onTrigger(lfoSettings(p.data() + c0), tempo, sr); s.lfo2.onTrigger(lfoSettings(p.data() + c0, 1), tempo, sr); }
        s.lfoOut = s.lfo.output();
        s.lfo2Out = s.lfo2.output();
        if (s.nRoutes > 0) s.updateMods();   // the continuous routes start from the LFOs as they are at the hit
        bool pitchRoute = false;
        s.nPitchRoutes = 0;
        {
            std::array<float, kMaxSoundParams> hitMod {};
            std::array<bool, kMaxSoundParams> hitOn {};
            const auto& kp = lfoKnobParams();
            float depthAmt = 0.f;
            for (int r = 0; r < kLfoRoutes; ++r)   // LFO 2 on LFO 1's depth, as it stands at the hit
                if (lfoTarget(1, p[c0 + size_t(kp[1][size_t(LkDest1 + 2 * r)])]) == LfoTargetDepth) depthAmt += p[c0 + size_t(kp[1][size_t(LkDepth1 + 2 * r)])];
            const float o1 = s.lfoOut * (depthAmt != 0.f ? std::clamp(1.f + depthAmt * s.lfo2Out, 0.f, 2.f) : 1.f);
            for (int l = 0; l < 2; ++l)
                for (int r = 0; r < kLfoRoutes; ++r) {
                    const int dest = lfoTarget(l, p[c0 + size_t(kp[size_t(l)][size_t(LkDest1 + 2 * r)])]);
                    if (dest < 0 || !(dest < int(c0) || dest == int(c0) + Drift)) continue;
                    // An LFO on the first machine knob (every machine's pitch) keeps moving
                    // the pitch while the hit rings; the hit itself starts as it always has.
                    if (dest == 0) { pitchRoute = true; s.pitchRoutes[size_t(s.nPitchRoutes++)] = { kp[size_t(l)][size_t(LkDepth1 + 2 * r)], l }; }
                    hitMod[size_t(dest)] += p[c0 + size_t(kp[size_t(l)][size_t(LkDepth1 + 2 * r)])] * (l == 0 ? o1 : s.lfo2Out);
                    hitOn[size_t(dest)] = true;
                }
            s.lfoPitchSpec = pitchRoute ? machineSpec(*s.def, s.machine, 0) : nullptr;
            s.lfoPitchNorm = p[0];
            for (size_t i = 0; i < np && i < hitOn.size(); ++i)
                if (hitOn[i]) p[i] = s.modulated(i, p[i], hitMod[i]);
        }
        if (s.lfoPitchSpec) s.lfoPitchAtHit = machineToReal(*s.lfoPitchSpec, p[0]);

        accent = std::clamp(accent, 0.f, 1.f);
        velocity = std::clamp(velocity + accent * 0.35f * (1.f - velocity), 0.f, 1.f);
        s.accentGain = 1.f + 0.4f * accent;       // with the velocity push: about +7 dB at full
        s.accentDrive = 0.25f * accent;
        // the machine knobs (0..1) become the current machine's real values
        std::array<float, NumMachineParams> real {};
        for (int i = 0; i < NumMachineParams; ++i)
            if (const auto* sp = machineSpec(*s.def, s.machine, i)) {
                real[size_t(i)] = machineToReal(*sp, p[size_t(i)]);
                // each unit's decays differ a little, as its components do (the Circuit page)
                if (sp->unit == Unit::Ms && sp->id.find("decay") != std::string::npos)
                    real[size_t(i)] = std::clamp(real[size_t(i)] * hw.decayTol(slot) * std::exp2(2.f * perf[PerfDecay]), sp->min * 0.5f, sp->max * 2.f);
            }
        // the 606's open hat: its decay follows the tempo (shorter as it gets faster)
        if (s.def->machines[size_t(s.machine)].type == CoreType::Metal && real[MetalCore::Model] > 1.5f)
            real[MetalCore::Decay] *= std::clamp(120.f / std::max(20.f, float(tempo)), 0.5f, 2.f);
        // the OTA Bass glides as the SH-101's Auto mode does: only into a note that
        // overlaps the last (held keys, the arp's Legato), or where Glide is locked
        if (!legato && s.def->machines[size_t(s.machine)].type == CoreType::BassOta && !(locks && isLocked(locks[BassOtaCore::Glide])))
            real[BassOtaCore::Glide] = 0.f;
        const int key = nextKey; nextKey = -1;
        auto& voice = *s.voices[size_t(s.machine)];
        markLive(s, &voice);   // (before any return: a legato note can start a voice too)
        if (isPolyType(s.def->machines[size_t(s.machine)].type)) {
            // the FM Synth: a trig or a key plays its Chord at once (the arp builds chords into runs itself)
            voice.setFmSettings(s.fmSettings());
            voice.setWaveSettings(s.waveSettings());
            voice.setKey(key);
            int iv[ArpCustomKeys]; int nIv = 1; iv[0] = 0;
            int own = 0;
            if (stepChord) for (int c = 0; c < MaxStepChord; ++c) if (stepChord[c] != 0) iv[1 + own++] = stepChord[c];
            if (own > 0) nIv = 1 + own;   // the step's own chord
            else if (!fromArp) nIv = chordIntervals(int(std::lround(s.arpSet[ArpChord])), uint32_t(std::lround(s.arpSet[ArpCustom])), iv,
                                                     int(std::lround(real[0])), keyRoot, keyScale);
            const float root = real[0];
            // the notes this plays, to tell whether a tie holds them on
            std::array<int, ArpCustomKeys> notes {}; for (int c = 0; c < nIv; ++c) notes[size_t(c)] = int(std::lround(root)) + iv[c];
            if (legato) {
                if (fromArp) { voice.legato(velocity, real.data(), p[np - NumCommon + Drift]); return; }   // the arp's Legato gate
                // a tied trig: the same notes ring on (Poly holds them for another Hold); different ones play afresh
                if (nIv == s.polyN && std::equal(notes.begin(), notes.begin() + nIv, s.polyNotes.begin())) {
                    const int hk = holdKnob(s.def->machines[size_t(s.machine)].type);   // its own Hold, when the tied trig locks one (v0.39)
                    voice.renewHold(hk >= 0 && locks && isLocked(locks[hk]) ? real[size_t(hk)] : -1.f);
                    return;
                }
            }
            s.polyN = nIv; s.polyNotes = notes;
            for (int c = 0; c < nIv; ++c) {
                real[0] = root + float(iv[c]);
                voice.setKey(key);
                voice.trigger(velocity, real.data(), p[np - NumCommon + Drift]);
            }
            real[0] = root;
        } else {
            if (legato) { voice.legato(velocity, real.data(), p[np - NumCommon + Drift]); return; }
            voice.trigger(velocity, real.data(), p[np - NumCommon + Drift]);
        }
        // Each hit starts exactly at its own values; smoothing is only for knob
        // moves during a hit, so a lock never leaks into the next hit's attack.
        s.sm = s.targets();
        computePan(s);
        s.gL = s.tL; s.gR = s.tR;
        s.lastHit = ++hitCounter;
        if (p[c0 + SendGate] > 0.005f) gated.trigger();   // the gate opens on every hit sent to it

        // a kick or tom sets the snare's wires buzzing
        const auto& id = s.def->id;
        if (snareSlot >= 0 && fx[SnareBuzz] > 0.f && (id == "bd" || id == "lt" || id == "mt" || id == "ht")) {
            const auto type = s.def->machines[size_t(s.machine)].type;
            const bool hz = type != CoreType::Sample;   // knob 0 is Tune in Hz on every machine but Sample
            buzz.hz = hz ? std::clamp(double(real[0]), 30.0, 400.0) : 60.0;
            const float near = id == "bd" ? 1.f : 0.75f;
            const float lvl = s.eff(Level) <= -59.9f ? 0.f : std::pow(10.f, std::min(6.f, s.eff(Level)) / 20.f);   // a turned-down drum barely shakes the snare
            buzz.level = std::max(buzz.level * buzz.env, fx[SnareBuzz] * velocity * near * lvl * 0.2f);
            buzz.env = 1.f; buzz.rise = 0.f;
            buzz.coeff = coeffFor60dB(id == "bd" ? 160.f : 220.f, sr);
            buzz.riseStep = float(1.0 / (0.003 * sr));
        }
    }

    // ---- keyboard notes (MIDI), for a track whose machine plays them (Bass)
    // A key sets the Note knob for that note, as a lock on a step would. Keys
    // held together play legato, as on a Minimoog: the last one sounds, letting
    // it go returns to the one still held, and the contours only start again
    // when every key was up.
    bool playsNotes(int slot) const {
        if (slot < 0 || slot >= numSlots()) return false;
        const auto& s = slots[size_t(slot)];
        return isKeysType(s.def->machines[size_t(s.machine)].type);
    }
    void noteOn(int slot, int note, float velocity) {
        if (!playsNotes(slot)) return;
        auto& s = slots[size_t(slot)];
        removeKey(s, note);
        const bool held = s.keyCount > 0;
        if (s.keyCount < int(s.keys.size())) s.keys[size_t(s.keyCount++)] = note;
        s.keyVel = velocity;
        if (arpOn(s)) { arpKeyOn(slot, note, velocity, held); return; }
        if (isPolyType(s.def->machines[size_t(s.machine)].type)) { nextKey = note; playKey(slot, note, velocity, false); return; }   // every key its own note (or chord)
        playKey(slot, note, velocity, held);
    }
    void noteOff(int slot, int note) {
        if (!playsNotes(slot)) return;
        auto& s = slots[size_t(slot)];
        if (arpOn(s)) { removeKey(s, note); arpKeysChanged(slot); return; }
        if (isPolyType(s.def->machines[size_t(s.machine)].type)) { removeKey(s, note); s.voices[size_t(s.machine)]->releaseKey(note); return; }
        const bool wasTop = s.keyCount > 0 && s.keys[size_t(s.keyCount - 1)] == note;
        if (!removeKey(s, note) || !wasTop) return;
        if (s.keyCount > 0) playKey(slot, s.keys[size_t(s.keyCount - 1)], s.keyVel, true);
        else s.voices[size_t(s.machine)]->release();
    }

    // Sympathetic snare buzz: the snare's wires rattle when the kick or a tom
    // is hit (the kit's Snare Buzz knob; silent while the snare can't be heard).
    void setSnareAudible(bool a) { snareAudible = a; }
    // Muting a track silences what it is playing now too (a 3 ms fade), not only
    // its next trigs. Hits played from MIDI or a pad afterwards still sound.
    void setAudible(int slot, bool a) {
        if (slot < 0 || size_t(slot) >= slots.size()) return;
        auto& s = slots[size_t(slot)];
        if (s.audible && !a) {
            for (auto& v : s.voices) v->choke(0.003f);
            if (s.ar.running) arpStop(slot);
            s.muteFade = true;
        }
        s.audible = a;
    }

    static int slotForNote(int note) {
        if (note == 44) note = 42;     // pedal hat plays the closed hat
        const auto& defs = kitSlots();
        for (size_t i = 0; i < defs.size(); ++i) if (defs[i].note == note) return static_cast<int>(i);
        return -1;
    }

    // Adds n samples of the kit (with effects) into L and R.
    // Separate outputs: for each track, where its dry signal goes instead of
    // the main mix (nullptr: the main mix). Its effect sends still go to the
    // shared effects, and the kick still drives the ducking.
    // tap: one track whose own sound is also copied into tapL/tapR (for
    // resampling it), without taking it out of the mix.
    struct Outs { std::array<float*, 16> L {}, R {}; int tap = -1; float* tapL = nullptr; float* tapR = nullptr; };

    void render(float* L, float* R, int n, const Outs* outs = nullptr) {
        updateFx();
        perfPitch = semis(12.f * perf[PerfTune]);
        if (!running) qps = tempo / 60.0 / sr;
        const double spsLfo = 1.0 / sr;   // for LFOs on a free speed
        const double arpStep = running ? qps : tempo / 60.0 / sr;
        bool anyArp = false;
        for (size_t si = 0; si < slots.size(); ++si) {
            auto& s = slots[si];
            if (!s.ar.running) continue;
            const bool keysGone = s.ar.fromKeys && s.keyCount == 0 && !arpLatch(s);
            if (!arpOn(s) || keysGone) arpStop(int(si));
            else anyArp = true;
        }
        for (auto& s : slots) {
            s.live.clear();
            for (auto& v : s.voices) if (v->busy()) s.live.push_back(v.get());
            std::array<float, NumCommon> c {};
            for (int i = 0; i < NumCommon; ++i) c[size_t(i)] = s.common(i);   // includes this hit's locks
            s.lfo.setSettings(lfoSettings(c.data()));
            s.lfo2.setSettings(lfoSettings(c.data(), 1));
            s.updateLfoTarget();
            if (s.nRoutes > 0) s.updateMods();
            computePan(s);
            // Without an LFO on a common knob, its targets and controls hold for
            // the whole block: work them out once rather than every sample.
            s.blockT = s.targets();
            s.blockCtl = s.controls();
            s.eq.set(s.eqSet.data());
        }
        masterEq.set(&fx[MeqLowCut]);
        const float k = 1.f - smoothC;
        for (int i = 0; i < n; ++i) {
            if (anyArp) for (size_t si = 0; si < slots.size(); ++si) if (slots[si].ar.running) arpTick(int(si));
            arpQ += arpStep;
            master += (masterTarget - master) * k;
            hw.tick();
            float supply = 0.f;
            float dl = 0.f, dr = 0.f, kl = 0.f, kr = 0.f;          // dry mix, kick in the main mix
            float duckL = 0.f, duckR = 0.f;                         // the kick, wherever it goes (duck source)
            float sdl = 0.f, sdr = 0.f, srl = 0.f, srr = 0.f, sc = 0.f, sgl = 0.f, sgr = 0.f;   // sends
            float scl = 0.f, scr = 0.f;   // the tracks blended into the BBD chorus
            const bool blend = choMode != 0;
            float buzzX = 0.f;
            if (buzz.env > 1e-5f) {
                const float nz = buzzRng.bi();
                if (buzz.rise < 1.f) buzz.rise = std::min(1.f, buzz.rise + buzz.riseStep);
                buzz.ph += buzz.hz / sr; if (buzz.ph >= 1.0) buzz.ph -= 1.0;
                const float slap = 0.35f + 0.65f * std::abs(sin01(buzz.ph));   // in time with the head
                buzzX = (buzz.bp.process(nz).bp + 0.4f * buzz.hp.process(nz).hp) * slap * buzz.env * buzz.rise * buzz.level;
                buzz.env *= buzz.coeff;
                if (!snareAudible) buzzX = 0.f;
            }
            for (size_t si = 0; si < slots.size(); ++si) {
                auto& s = slots[si];
                s.lfo2.tick(running, songQ, qps, spsLfo);
                if (s.speedAmt != 0.f) {   // LFO 2 pushing LFO 1's speed: up to two octaves either way
                    s.lfo2Out = s.lfo2.output();
                    s.lfo.tick(running, songQ, qps, spsLfo, std::exp2(2.0 * double(std::clamp(s.speedAmt * s.lfo2Out, -1.f, 1.f))));
                } else s.lfo.tick(running, songQ, qps, spsLfo);
                bool any = false;
                for (auto* v : s.live) if (v->busy()) { any = true; break; }
                const float extra = int(si) == snareSlot ? buzzX : 0.f;
                // A silent track has nothing to smooth: each hit starts from exact
                // values. Its LFO output is only needed every so often (the display).
                if (!any && extra == 0.f) {
                    s.muteFade = false; s.muteGain = 1.f;
                    s.fader = faderGain(s.faderDb);
                    if ((i & 63) == 0) { s.lfoOut = s.lfo.output(); s.lfo2Out = s.lfo2.output(); }
                    continue;
                }
                s.lfoOut = s.lfo.output();
                if (s.lfo2Used || (i & 63) == 0) s.lfo2Out = s.lfo2.output();   // (unused: only for the display)
                if (s.nRoutes > 0) s.updateMods();
                if (s.lfoPanTarget) computePan(s);   // LFO on level or pan: follow it every sample
                s.gL += (s.tL - s.gL) * k;
                s.gR += (s.tR - s.gR) * k;
                const auto t = s.anyCommonMod ? s.targets() : s.blockT;
                s.sm.drive += (t.drive - s.sm.drive) * k;
                s.sm.logCut += (t.logCut - s.sm.logCut) * k;
                s.sm.delay += (t.delay - s.sm.delay) * k;
                s.sm.reverb += (t.reverb - s.sm.reverb) * k;
                s.sm.chorus += (t.chorus - s.sm.chorus) * k;
                s.sm.gate += (t.gate - s.sm.gate) * k;
                s.sm.tape = std::abs(t.tape - s.sm.tape) < 1e-5f ? t.tape : s.sm.tape + (t.tape - s.sm.tape) * k;

                VoiceCtl ctl = s.anyCommonMod ? s.controls() : s.blockCtl;
                ctl.bass.lfo = s.lfoOut;
                ctl.drive = std::min(1.f, s.sm.drive + s.accentDrive + perf[PerfDrive]);
                if (perf[PerfCrush] > 0.001f) { ctl.srr = std::max(ctl.srr, perf[PerfCrush] * 0.6f); ctl.bits = std::min(ctl.bits, 16.f - 10.f * perf[PerfCrush]); }
                if (ctl.filterType > 0) {   // exp only when the filter is in use, and only when the cutoff moves
                    if (s.sm.logCut != s.logCutCached) { s.logCutCached = s.sm.logCut; s.cutCached = std::exp(s.sm.logCut); }
                    ctl.cutoff = s.cutCached;
                }
                ctl.pitchMul = hw.pitchMul(int(si)) * perfPitch;
                if (s.lfoPitchSpec) ctl.pitchMul *= s.lfoPitch();
                ctl.circuit = hw.circuit();
                ctl.satBias = hw.bias(int(si));
                ctl.beatSeconds = float(60.0 / std::max(20.0, double(tempo)));
                ctl.tape = s.sm.tape;            // this drum's own tape track, inside the voice (oversampled)
                ctl.tapeBias = fx[TapeBias];
                float x = 0.f, side = 0.f;
                for (auto* v : s.live) if (v->busy()) { x += v->process(ctl); side += v->side(); }   // a switched-away machine rings out
                x += extra;
                if (s.muteFade) s.muteGain = std::max(0.f, s.muteGain - muteStep);
                const float g = hw.voiceGain(int(si)) * s.accentGain * s.muteGain;
                x *= g;
                if (s.eq.active()) x = s.eq.process(x);   // the track's EQ: before its pan, its own output and its sends
                {   // then its fader (v0.26)
                    const float ft = faderGain(s.faderDb);
                    if (s.fader != ft) { s.fader += (ft - s.fader) * k; if (std::abs(ft - s.fader) < 1e-6f) s.fader = ft; }
                    x *= s.fader;
                    s.peak = std::max(s.peak, std::abs(x));
                }
                supply += std::abs(x);
                // Poly's Ensemble spreads it across the stereo field (v0.30): its side, after the pan
                side *= g * s.fader * 0.7071f;
                const float xl = x * s.gL + side, xr = x * s.gR - side;
                const bool own = outs && si < outs->L.size() && outs->L[si] && outs->R[si];
                if (own) { outs->L[si][i] += xl; outs->R[si][i] += xr; }
                if (outs && outs->tap == int(si) && outs->tapL) { outs->tapL[i] += xl; outs->tapR[i] += xr; }
                // BBD chorus modes: as the Chorus knob goes up, the track goes through the
                // chorus instead of past it (a track on its own output keeps its dry there)
                const float b = blend && s.sendMute == 0 ? std::clamp(s.sm.chorus, 0.f, 1.f) : 0.f;
                const float keep = own ? 1.f : 1.f - b;
                if (si == 0) { duckL += xl; duckR += xr; if (!own) { kl += xl * keep; kr += xr * keep; } }
                else if (!own) { dl += xl * keep; dr += xr * keep; }
                if (s.sendMute > 0) { --s.sendMute; continue; }
                const float sDly = std::min(1.f, s.sm.delay + perf[PerfDelay]), sRev = std::min(1.f, s.sm.reverb + perf[PerfReverb]);
                sdl += xl * sDly;  sdr += xr * sDly;
                srl += xl * sRev; srr += xr * sRev;
                if (blend) { scl += xl * b; scr += xr * b; }
                else sc += (xl + xr) * 0.5f * s.sm.chorus;
                sgl += xl * s.sm.gate; sgr += xr * s.sm.gate;
            }

            hw.feedSupply(supply);
            float el, er, rl, rr, cl, cr, gl, gr;
            delay.process(sdl, sdr, el, er);
            reverb.process(srl, srr, rl, rr);
            if (blend) bbd.process(scl, scr, cl, cr);
            else chorus.process(sc, cl, cr);
            gated.process(sgl, sgr, gl, gr);
            if (fxFadeStep > 0.f) {   // stopping: fade the effects out, then empty them
                fxGain -= fxFadeStep;
                if (fxGain <= 0.f) {
                    delay.clear(); reverb.clear(); chorus.clear(); bbd.clear(); gated.clear();
                    fxGain = 1.f; fxFadeStep = 0.f;
                    el = er = rl = rr = cl = cr = gl = gr = 0.f;
                } else {
                    el *= fxGain; er *= fxGain; rl *= fxGain; rr *= fxGain; cl *= fxGain; cr *= fxGain; gl *= fxGain; gr *= fxGain;
                }
            }
            const float choOut = blend ? 1.f : fx[ChoLevel];   // (a blend carries its own dry; Level is its wet)
            float ol = dl + el * fx[DlyLevel] + rl * fx[RevLevel] + cl * choOut + gl * fx[GateLevel];
            float orr = dr + er * fx[DlyLevel] + rr * fx[RevLevel] + cr * choOut + gr * fx[GateLevel];
            const float duck = ducker.gain(duckL, duckR);
            float ml = kl + ol * duck, mr = kr + orr * duck;
            if (masterEq.active()) masterEq.process(ml, mr);   // the master chain: EQ, compressor, tape, then the limiter
            comp.process(ml, mr);
            if (tapeMachine.active()) tapeMachine.process(ml, mr);   // mixdown to tape, after the bus compressor
            perfFilter += (perf[PerfFilter] - perfFilter) * k;
            if (std::abs(perfFilter) > 0.004f) {   // Perform's filter: 24 dB, low-pass to the left, high-pass to the right
                if ((i & 15) == 0) {
                    const float hz = perfFilter < 0.f ? 20000.f * std::exp2(7.2f * perfFilter) : 20.f * std::exp2(7.5f * perfFilter);
                    for (auto& f : perfSvf) f.set(hz, 0.25f);
                }
                const bool lp = perfFilter < 0.f;
                auto pick = [lp](const Svf::Out& o) { return lp ? o.lp : o.hp; };
                ml = pick(perfSvf[1].process(pick(perfSvf[0].process(ml))));
                mr = pick(perfSvf[3].process(pick(perfSvf[2].process(mr))));
            }
            ml *= master; mr *= master;
            hw.outputStage(ml, mr);
            limiter.process(ml, mr);   // (delays by its lookahead, on or off)
            if (limiter.active()) { L[i] += ml; R[i] += mr; }
            else { L[i] += softClip(ml); R[i] += softClip(mr); }
            songQ += qps;
        }
        for (auto& s : slots) {
            float p = -1.f;
            for (size_t m = 0; m < s.voices.size(); ++m)
                if (s.def->machines[m].type == CoreType::Sample) p = s.voices[m]->playPosition();
            s.playPos->store(p, std::memory_order_relaxed);
            if (s.peak > s.meter->load(std::memory_order_relaxed)) s.meter->store(s.peak, std::memory_order_relaxed);
            s.peak = 0.f;
        }
    }

    // Transparent below 0.7 (-3 dB), then rounds off towards 1.0 (0 dB), so
    // stacked hits never hard-clip.
    static float softClip(float x) {
        const float a = std::fabs(x);
        if (a <= 0.7f) return x;
        const float y = 0.7f + 0.3f * std::tanh((a - 0.7f) / 0.3f);
        return x < 0.f ? -y : y;
    }

    template <class S> static void markLive(S& s, VoiceBase* v) {
        if (std::find(s.live.begin(), s.live.end(), v) == s.live.end() && s.live.size() < s.live.capacity()) s.live.push_back(v);
    }

    // Let go of a pad or key: a looping sample with Hold at Inf decays instead of looping on.
    void releaseHold(int slot) {
        if (slot < 0 || slot >= numSlots()) return;
        for (auto& v : slots[size_t(slot)].voices) v->endHold();
    }
    // The song has ended: every such loop decays.
    void endHolds() { for (int s = 0; s < numSlots(); ++s) releaseHold(s); }
    bool slotBusy(int i) const { for (auto& v : slots[size_t(i)].voices) if (v->busy()) return true; return false; }

    // One hit of a slot's sound, for the interface's scope (no effects, no locks).
    static std::vector<float> renderPreview(int slot, int machine, const float* values, double rate, double seconds) {
        const auto& d = kitSlots()[size_t(slot)];
        const auto* m = machine >= 0 && machine < int(d.machines.size()) ? &d.machines[size_t(machine)] : nullptr;
        std::vector<float> out(size_t(rate * seconds), 0.f);
        if (!m) return out;
        auto v = makeVoice(m->type, 0x51CE5u);
        v->prepare(rate);
        std::array<float, NumMachineParams> real {};
        for (int i = 0; i < NumMachineParams; ++i)
            if (const auto* sp = machineSpec(d, machine, i)) real[size_t(i)] = machineToReal(*sp, values[i]);
        const size_t c0 = d.params.size() - NumCommon;
        v->trigger(1.f, real.data(), 0.f);
        VoiceCtl ctl; ctl.drive = values[c0 + Drive];
        for (auto& x : out) x = v->process(ctl);
        return out;
    }

private:
    // ---- the arpeggiator (v0.20) --------------------------------------------
    // A trig starts it on the trig's Note (built into the Chord) and it runs
    // until the next trig on the track (at most a bar with the transport
    // stopped, so a pad press ends). Held keys (MIDI channels 2 to 5) take it
    // over while they're held, or until a new chord with Latch on. Notes land
    // on the song's grid, the first as soon as it starts; at Trig rate the
    // track's trigs are its rhythm and it only picks the notes.
    template <class S> bool arpOn(const S& s) const {
        return int(std::lround(s.arpSet[ArpMode])) != ArpOff && isKeysType(s.def->machines[size_t(s.machine)].type);
    }
    template <class S> static int arpRate(const S& s) { return std::clamp(int(std::lround(s.arpSet[ArpRate])), 0, int(ArpTrig)); }
    template <class S> static bool arpLatch(const S& s) { return s.arpSet[ArpLatch] > 0.5f; }
    template <class S> static bool arpLegatoGate(const S& s) { return s.arpSet[ArpGate] >= kArpLegato; }
    template <class S> void arpConfigure(S& s) {
        // a trig with a chord of its own runs through its notes, as they are
        const int chord = s.ar.ownChord && !s.ar.fromKeys ? 0 : int(std::lround(s.arpSet[ArpChord]));
        s.ar.arp.configure(int(std::lround(s.arpSet[ArpMode])), int(std::lround(s.arpSet[ArpOctaves])), chord,
                           uint32_t(std::lround(s.arpSet[ArpCustom])), keyRoot, keyScale);
    }
    // the rhythm row (v0.22): which of its steps rest and which are accented
    template <class S> static int arpLength(const S& s) { return std::clamp(int(std::lround(s.arpSet[ArpLength])), 1, 16); }
    template <class S> static bool arpRestAt(const S& s, int step) { return (uint32_t(std::lround(s.arpSet[ArpRests])) >> step) & 1u; }
    template <class S> static bool arpAccentAt(const S& s, int step) { return (uint32_t(std::lround(s.arpSet[ArpAccents])) >> step) & 1u; }
    static constexpr float kArpAccent = 0.8f;
    // play the step of the rhythm row: a note, an accented note, or a rest
    void arpPlayStep(int slot, int64_t index) {
        auto& s = slots[size_t(slot)];
        auto& r = s.ar;
        const int len = arpLength(s);
        const int step = int(((index % len) + len) % len);
        r.step = step;
        if (arpRestAt(s, step)) {   // a rest: a tied note ends here
            if (r.sounding && arpLegatoGate(s)) { s.voices[size_t(s.machine)]->release(); r.sounding = false; }
            return;
        }
        const float keep = r.accent;
        if (arpAccentAt(s, step)) r.accent = std::max(r.accent, kArpAccent);
        arpFire(slot);
        r.accent = keep;
    }
    // where grid step g falls (in quarters), with the pattern's swing on the off-16ths
    double arpGridTime(int64_t g, int rate) const {
        const double q = arpRateQuarters(rate);
        double t = double(g) * q;
        if (rate == ArpSixteenth && (g & 1)) t += (2.0 * swing / 100.0 - 1.0) * q;
        return t;
    }
    void arpRegrid(int slot) {
        auto& r = slots[size_t(slot)].ar;
        const int rate = arpRate(slots[size_t(slot)]);
        r.rate = rate;
        if (rate == ArpTrig) return;
        const double q = arpRateQuarters(rate);
        r.grid = int64_t(std::ceil(arpQ / q - 1e-9));   // a note due exactly now plays now
        r.nextQ = arpGridTime(r.grid, rate);
        if (r.offQ >= 0.0) r.offQ = arpQ;
        if (running) r.endQ = -1.0;
    }
    // play the next note now
    void arpFire(int slot) {
        auto& s = slots[size_t(slot)];
        auto& r = s.ar;
        arpConfigure(s);
        int note = r.arp.next(r.rng);
        if (note < 0) { arpStop(slot); return; }
        while (note > 96) note -= 12;
        while (note < 12) note += 12;
        auto locks = r.locks;
        if (const auto* sp = machineSpec(*s.def, s.machine, BassCore::Note)) locks[0] = machineToNorm(*sp, float(note));
        const bool tie = arpLegatoGate(s) && r.sounding;
        ++r.fired; r.lastNote = note;
        trigger(slot, r.vel, locks.data(), r.accent, tie, true);
        r.sounding = true;
        const int rate = arpRate(s);
        const double stepQ = rate == ArpTrig ? 0.25 : arpRateQuarters(rate);
        r.offQ = arpLegatoGate(s) ? -1.0 : arpQ + stepQ * std::clamp(double(s.arpSet[ArpGate]), 0.05, 1.0);
    }
    // start running: the first note now, the next on the grid
    void arpStart(int slot) {
        auto& s = slots[size_t(slot)];
        auto& r = s.ar;
        r.running = true;
        r.sounding = false;
        r.rate = arpRate(s);
        if (r.rate != ArpTrig) {
            const double q = arpRateQuarters(r.rate);
            r.grid = std::llround(arpQ / q) + 1;   // this note takes the nearest grid line
            r.nextQ = arpGridTime(r.grid, r.rate);
        }
        // the first note always plays (it's what was asked for), with its step's accent
        const int len = arpLength(s);
        const int64_t first = r.rate == ArpTrig ? r.trigCount++ : r.grid - 1;
        r.step = int(((first % len) + len) % len);
        const float keep = r.accent;
        if (arpAccentAt(s, r.step)) r.accent = std::max(r.accent, kArpAccent);
        arpFire(slot);
        r.accent = keep;
    }
    void arpStop(int slot) {
        auto& s = slots[size_t(slot)];
        auto& r = s.ar;
        if (r.sounding) s.voices[size_t(s.machine)]->release();
        r.running = false; r.sounding = false; r.pendingStart = false; r.offQ = r.endQ = -1.0;
    }
    void arpTick(int slot) {
        auto& s = slots[size_t(slot)];
        auto& r = s.ar;
        if (r.pendingStart) { r.pendingStart = false; arpStart(slot); return; }
        if (r.offQ >= 0.0 && arpQ + 1e-9 >= r.offQ) {
            r.offQ = -1.0;
            if (r.sounding) { s.voices[size_t(s.machine)]->release(); r.sounding = false; }
        }
        if (r.endQ >= 0.0 && arpQ + 1e-9 >= r.endQ) { arpStop(slot); return; }
        const int rate = arpRate(s);
        if (rate == ArpTrig) { r.rate = rate; return; }
        if (rate != r.rate) arpRegrid(slot);   // Rate turned while it plays
        if (arpQ + 1e-9 >= r.nextQ) {   // (a hair of slack: a note due on this sample plays on it)
            arpPlayStep(slot, r.grid);
            ++r.grid;
            r.nextQ = arpGridTime(r.grid, rate);
        }
    }
    // a trig on a track whose arp is on
    void arpTrig(int slot, float velocity, const float* locks, float accent, const int8_t* stepChord = nullptr) {
        auto& s = slots[size_t(slot)];
        auto& r = s.ar;
        const int rate = arpRate(s);
        if (r.running && r.fromKeys) {   // the keys have it: at Trig rate the trig plays their next note
            if (rate == ArpTrig) { r.vel = velocity; r.accent = accent; arpPlayStep(slot, r.trigCount++); }
            return;
        }
        r.locks.fill(kUnlocked);
        if (locks) for (size_t i = 0; i < s.values.size() && i < r.locks.size(); ++i) r.locks[i] = locks[i];
        const float rootN = (locks && isLocked(locks[0])) ? locks[0] : s.values[0];
        const auto* sp = machineSpec(*s.def, s.machine, BassCore::Note);
        const int root = sp ? int(std::lround(machineToReal(*sp, rootN))) : 36;
        int pool[1 + MaxStepChord] = { root }; int nPool = 1;
        if (stepChord) for (int c = 0; c < MaxStepChord; ++c) if (stepChord[c] != 0) pool[nPool++] = root + stepChord[c];
        r.ownChord = nPool > 1;
        arpConfigure(s);
        r.arp.setPool(pool, nPool);
        r.trigRoot = root;
        r.vel = velocity; r.accent = accent;
        if (rate == ArpTrig && r.running) {   // Trig rate: each trig plays the next note
            arpPlayStep(slot, r.trigCount++);
            r.endQ = running ? -1.0 : arpQ + 4.0;
            return;
        }
        r.fromKeys = false;
        r.pendingStart = false;
        r.arp.restart();
        r.trigCount = 0;
        arpStart(slot);
        r.endQ = running ? -1.0 : arpQ + 4.0;   // a pad press with the transport stopped: one bar
    }
    // keys (MIDI channels 2 to 5) with the arp on
    void arpKeyOn(int slot, int note, float velocity, bool othersHeld) {
        auto& s = slots[size_t(slot)];
        auto& r = s.ar;
        r.ownChord = false;   // keys play the track's Chord
        if (arpLatch(s)) {
            if (!othersHeld || !r.fromKeys) r.latchedN = 0;   // a new chord after letting go replaces the latched one
            bool there = false; for (int i = 0; i < r.latchedN; ++i) there = there || r.latched[size_t(i)] == note;
            if (!there && r.latchedN < int(r.latched.size())) r.latched[size_t(r.latchedN++)] = note;
        }
        r.vel = velocity;
        arpConfigure(s);
        arpSetKeyPool(s);
        if (!r.running || !r.fromKeys) {
            r.fromKeys = true;
            r.accent = 0.f;
            r.locks.fill(kUnlocked);
            r.arp.restart();
            r.trigCount = 0;
            r.endQ = -1.0;
            if (r.sounding) s.voices[size_t(s.machine)]->release();
            r.running = true; r.sounding = false;
            // start on the next sample, so every key of a chord sent at once is in the first note's choice
            r.pendingStart = arpRate(s) != ArpTrig;
        }
    }
    void arpKeysChanged(int slot) {
        auto& s = slots[size_t(slot)];
        auto& r = s.ar;
        if (!r.running || !r.fromKeys || arpLatch(s)) return;
        if (s.keyCount == 0) { arpStop(slot); return; }
        arpSetKeyPool(s);
    }
    template <class S> static void arpSetKeyPool(S& s) {
        if (arpLatch(s)) s.ar.arp.setPool(s.ar.latched.data(), s.ar.latchedN);
        else s.ar.arp.setPool(s.keys.data(), s.keyCount);
    }

    void playKey(int slot, int note, float velocity, bool legato) {
        auto& s = slots[size_t(slot)];
        std::array<float, kMaxSoundParams> locks; locks.fill(kUnlocked);
        if (const auto* sp = machineSpec(*s.def, s.machine, 0)) locks[0] = machineToNorm(*sp, float(note));
        trigger(slot, velocity, locks.data(), 0.f, legato);
    }
    template <class S> static bool removeKey(S& s, int note) {
        for (int i = 0; i < s.keyCount; ++i)
            if (s.keys[size_t(i)] == note) {
                for (int j = i + 1; j < s.keyCount; ++j) s.keys[size_t(j - 1)] = s.keys[size_t(j)];
                --s.keyCount;
                return true;
            }
        return false;
    }

    struct Smoothed { float drive = 0.f, logCut = 7.6f, delay = 0.f, reverb = 0.f, chorus = 0.f, gate = 0.f, tape = 0.f; };

    struct Slot {
        const SlotDef* def = nullptr;
        int sendMute = 0;   // after Stop: samples left with the sends closed (until the voice's last trace has gone)
        std::vector<float> values;
        std::vector<std::unique_ptr<VoiceBase>> voices;   // one per machine
        // The voices sounding (v0.33): a track has a voice for every machine it can play (about 27),
        // and asking each of them every sample whether it was busy cost more than most of the sound.
        // Rebuilt at the start of each render; a voice started in between is added by markLive.
        std::vector<VoiceBase*> live;
        int machine = 0;
        std::unique_ptr<std::atomic<float>> playPos = std::make_unique<std::atomic<float>>(-1.f);
        std::unique_ptr<std::atomic<float>> meter = std::make_unique<std::atomic<float>>(0.f);   // the strip's peak since the screen last looked
        float faderDb = 0.f, fader = 1.f, peak = 0.f;   // the mixer fader: its setting and its gliding gain
        float tL = 0.7f, tR = 0.7f, gL = 0.7f, gR = 0.7f;
        Smoothed sm;
        float accentGain = 1.f, accentDrive = 0.f;   // the current hit's accent
        bool audible = true;                         // Mute and Solo, as last pushed
        float muteGain = 1.f; bool muteFade = false; // muting: what was sounding fades out over 3 ms and stays silent
        std::array<int, 16> keys {}; int keyCount = 0; float keyVel = 1.f;   // keyboard keys held, oldest first
        // the arpeggiator: its settings (arpParams order) and where it is
        std::array<float, NumArpParams> arpSet { 0.f, float(ArpSixteenth), 1.f, 0.5f, 0.f, 0.f, 0.f, 0.f, 16.f, 145.f };
        // the keyboard machines' settings (bassParams order), from their defaults
        std::array<float, NumBassParams> bassSet = [] { std::array<float, NumBassParams> a {}; for (size_t i = 0; i < a.size(); ++i) a[i] = bassParams()[i].def; return a; }();
        float bend = 0.f;   // pitch bend, -1..1 (Poly, Wave)
        std::shared_ptr<const WaveTable> userTable;   // the track's own wavetable (Wave's "User"); the bank keeps old ones alive
        std::array<float, NumEqParams> eqSet { 0.f, 120.f, 0.f, 1000.f, 0.f, 7000.f };   // the track's EQ (eqParams order)
        TrackEq eq;
        PolySettings polySettings() const {
            PolySettings q;
            auto ch = [&](int i, int hi) { return std::clamp(int(std::lround(bassSet[size_t(i)])), 0, hi); };
            q.wave1 = ch(PolyW1, NumPolyWaves - 1); q.wave2 = ch(PolyW2, NumPolyWaves - 1);
            q.feet1 = ch(PolyF1, 2); q.feet2 = ch(PolyF2, 2);
            q.mix = bassSet[PolyMix]; q.detune = bassSet[PolyDetune]; q.pwm = bassSet[PolyPwm]; q.noise = bassSet[PolyNoise];
            q.hp = bassSet[PolyHp]; q.fenv = bassSet[PolyFenv]; q.fdecay = bassSet[PolyFdecay];
            q.swellMs = bassSet[PolySwellTime]; q.swellPitch = bassSet[PolySwellPitch];
            q.vib = bassSet[PolyVib]; q.vibDelay = bassSet[PolyVibDelay];
            q.bendRange = bassSet[PolyBend]; q.bendGlide = bassSet[PolyGlide];
            return q;
        }
        WaveSettings waveSettings() const {
            WaveSettings w;
            auto ch = [&](int i, int hi) { return std::clamp(int(std::lround(bassSet[size_t(i)])), 0, hi); };
            const int t = ch(WvTable, NumBuiltInTables);
            w.table = t == 0 ? (userTable ? userTable.get() : builtInTables()[0].get()) : builtInTables()[size_t(t - 1)].get();
            w.mode = ch(WvMode, NumWaveModes - 1); w.warp = ch(WvWarp, NumWaveWarps - 1);
            w.hit = bassSet[WvHit] > 0.5f;
            w.scanMs = bassSet[WvScanTime]; w.jitter = bassSet[WvJitter];
            w.pitch = bassSet[WvPitch]; w.pdecay = bassSet[WvPdecay];
            w.sub = bassSet[WvSub]; w.subOct = ch(WvSubOct, 1); w.noise = bassSet[WvNoise];
            w.attackMs = bassSet[WvAttack]; w.hp = bassSet[WvHp];
            w.fenv = bassSet[WvFenv]; w.fdecay = bassSet[WvFdecay];
            w.vib = bassSet[WvVib]; w.bendRange = bassSet[WvBend];
            return w;
        }
        FmSynthSettings fmSettings() const {
            FmSynthSettings f;
            f.algo = std::clamp(int(std::lround(bassSet[FmAlgoParam])), 0, NumFmAlgos - 1);
            f.attackMs = std::max(0.f, bassSet[FmAttackParam]);
            f.vintage = bassSet[FmCharParam] > 0.5f ? 1 : 0;
            return f;
        }
        struct ArpRun {
            Arp arp; Rng rng { 0xA4B1u };
            bool running = false, fromKeys = false, sounding = false, pendingStart = false;
            int rate = ArpSixteenth;
            int64_t grid = 0;
            double nextQ = 0.0, offQ = -1.0, endQ = -1.0;
            std::array<float, kMaxSoundParams> locks {};
            float vel = 1.f, accent = 0.f;
            std::array<int, 16> latched {}; int latchedN = 0;
            int fired = 0, lastNote = -1;   // for tests and the display
            int step = -1;                  // the rhythm row's step last played (the display)
            int64_t trigCount = 0;          // Trig rate: which step of the rhythm row the next trig plays
            int trigRoot = -1;              // the trig's note the arp is on (the display)
            bool ownChord = false;          // the trig had a chord of its own: the arp runs through its notes (v0.29)
        } ar;
        uint64_t lastHit = 0;
        std::array<int, ArpCustomKeys> polyNotes {}; int polyN = 0;   // the FM Synth's last trig's notes (for ties)
        std::array<float, NumCommon> overrides = [] { std::array<float, NumCommon> a {}; a.fill(kUnlocked); return a; }();
        // knob value, or the current hit's parameter lock
        float common(int which) const {
            const float o = overrides[size_t(which)];
            return isLocked(o) ? o : values[values.size() - NumCommon + size_t(which)];
        }
        // the voice controls that come straight from knobs (with locks and the LFO)
        VoiceCtl controls() const {
            VoiceCtl c;
            c.filterType = std::clamp(int(std::lround(eff(FilterType))), 0, 5);
            c.bass.subType = std::clamp(int(std::lround(bassSet[BassSubTypeParam])), 0, 2);
            c.bass.width = bassSet[BassWidthParam];
            c.bass.pwm = std::clamp(int(std::lround(bassSet[BassPwmParam])), 0, 2);
            c.fm = fmSettings();
            c.poly = polySettings();
            c.wave = waveSettings();
            c.bend = bend;
            c.knobs = anyKnobMod ? liveKnobs.data() : values.data();
            c.res = eff(Resonance);
            c.envAmt = eff(FilterEnv);
            c.envDecayMs = eff(FilterDecay);
            c.bits = eff(Bits);
            c.srr = eff(SampleRate);
            return c;
        }
        // LFO on pitch, continuously (see trigger)
        const ParamSpec* lfoPitchSpec = nullptr;
        float lfoPitchNorm = 0.f, lfoPitchAtHit = 0.f;
        std::array<std::pair<int, int>, 2 * kLfoRoutes> pitchRoutes {};   // the hit's routes to pitch: depth knob, LFO
        int nPitchRoutes = 0;
        float lfoPitch() const {
            float amt = 0.f;
            const float o1 = lfoOut * lfo1Scale();
            for (int i = 0; i < nPitchRoutes; ++i) amt += common(pitchRoutes[size_t(i)].first) * (pitchRoutes[size_t(i)].second == 0 ? o1 : lfo2Out);
            const float now = machineToReal(*lfoPitchSpec, modulated(0, lfoPitchNorm, amt));
            if (lfoPitchSpec->unit == Unit::Hz) return lfoPitchAtHit > 1e-3f ? now / lfoPitchAtHit : 1.f;
            return semis(now - lfoPitchAtHit);   // semitones (and cents knobs, which are semitones here too)
        }
        Smoothed blockT {};
        VoiceCtl blockCtl {};
        float logCutCached = -1e9f, cutCached = 2000.f;
        Smoothed targets() const {
            return { eff(Drive), std::log(std::clamp(eff(Cutoff), 20.f, 20000.f)),
                     eff(SendDelay), eff(SendReverb), eff(SendChorus), eff(SendGate), eff(Tape) };
        }

        // ---- LFOs (two since v0.38, each with three destinations) ----------
        Lfo lfo, lfo2 { 0x2F0u };
        float lfoOut = 0.f, lfo2Out = 0.f;
        std::vector<float> skews;
        struct Route { int target = LfoTargetNone; int depthParam = 0; int src = 0; };   // depthParam: a common knob, read live (a hit's lock takes effect at once)
        std::array<Route, 2 * kLfoRoutes> routes {};
        int nRoutes = 0;
        float speedAmt = 0.f, depthAmt = 0.f;           // LFO 2 on LFO 1's speed and depth
        std::array<bool, NumCommon> commonModOn {};     // common knobs the LFOs move continuously
        std::array<float, NumCommon> commonMod {};      // and by how much now (as a knob movement, -1..1 = full range)
        std::array<float, NumMachineParams> knobMod {}, liveKnobs {};
        bool anyCommonMod = false, anyKnobMod = false, lfoPanTarget = false, lfo2Used = false;
        int lfoCommonTarget = -1;      // (kept for the display: the first common knob moved, or -1)
        size_t firstCommon() const { return values.size() - NumCommon; }

        // value moved by the LFO in the knob's own (normalised) range
        float modulated(size_t idx, float v, float amount) const {
            const auto& sp = def->params[idx];
            float out = fromNorm(toNorm(v, sp.min, sp.max, skews[idx]) + 0.5f * amount, sp.min, sp.max, skews[idx]);
            if (sp.step > 0.f) out = sp.min + std::round((out - sp.min) / sp.step) * sp.step;
            return out;
        }
        // Read the routes from the knobs (with this hit's locks): once a block.
        void updateLfoTarget() {
            nRoutes = 0; speedAmt = 0.f; depthAmt = 0.f;
            commonModOn.fill(false);
            anyKnobMod = false;
            lfoCommonTarget = -1;
            const auto& kp = lfoKnobParams();
            for (int l = 0; l < 2; ++l)
                for (int r = 0; r < kLfoRoutes; ++r) {
                    const int t = lfoTarget(l, common(kp[size_t(l)][size_t(LkDest1 + 2 * r)]));
                    const float depth = common(kp[size_t(l)][size_t(LkDepth1 + 2 * r)]);
                    if (t == LfoTargetNone || std::abs(depth) <= 1e-4f) continue;
                    if (t == LfoTargetSpeed) { speedAmt += depth; continue; }
                    if (t == LfoTargetDepth) { depthAmt += depth; continue; }
                    const int c = t - int(firstCommon());
                    if (c >= 0) {
                        if (c == Drift || c >= LfoRate) continue;   // Drift moves per hit; the LFO knobs aren't destinations
                        commonModOn[size_t(c)] = true;
                        if (lfoCommonTarget < 0) lfoCommonTarget = c;
                    } else anyKnobMod = true;
                    routes[size_t(nRoutes++)] = { t, kp[size_t(l)][size_t(LkDepth1 + 2 * r)], l };
                }
            anyCommonMod = lfoCommonTarget >= 0;
            lfoPanTarget = commonModOn[Level] || commonModOn[Pan];
            lfo2Used = speedAmt != 0.f || depthAmt != 0.f;
            for (int i = 0; i < nRoutes; ++i) lfo2Used |= routes[size_t(i)].src == 1;
        }
        float lfo1Scale() const { return depthAmt != 0.f ? std::clamp(1.f + depthAmt * lfo2Out, 0.f, 2.f) : 1.f; }
        // the routes' movements now, from the LFOs' outputs
        void updateMods() {
            commonMod.fill(0.f);
            knobMod.fill(0.f);
            const float o1 = lfoOut * lfo1Scale();
            for (int i = 0; i < nRoutes; ++i) {
                const auto& r = routes[size_t(i)];
                const float amt = common(r.depthParam) * (r.src == 0 ? o1 : lfo2Out);
                const int c = r.target - int(firstCommon());
                if (c >= 0) commonMod[size_t(c)] += amt; else knobMod[size_t(r.target)] += amt;
            }
            if (anyKnobMod)   // machines that follow their knobs while notes ring (Poly, Wave) follow the LFOs too
                for (int k = 0; k < NumMachineParams; ++k)
                    liveKnobs[size_t(k)] = knobMod[size_t(k)] != 0.f ? std::clamp(values[size_t(k)] + 0.5f * knobMod[size_t(k)], 0.f, 1.f) : values[size_t(k)];
        }
        // common param including continuous LFO modulation
        float eff(int which) const {
            const float v = common(which);
            if (!commonModOn[size_t(which)]) return v;
            return modulated(firstCommon() + size_t(which), v, commonMod[size_t(which)]);
        }
    };

    void updateFx() {
        const float q = delayDivisions()[size_t(std::clamp(int(std::lround(fx[DlyTime])), 0, 11))].quarters;
        {
            DelaySettings d;
            d.time = float(q * 60.0 / tempo); d.feedback = fx[DlyFeedback]; d.pingPong = fx[DlyPingPong];
            d.lowcut = fx[DlyLowCut]; d.highcut = fx[DlyHighCut]; d.character = fx[DlyCharacter]; d.motion = fx[DlyMotion];
            delay.set(int(std::lround(fx[DlyType])), d);   // v0.23: Digital, Tape or Bucket
        }
        reverb.set(int(std::lround(fx[RevType])), fx[RevDecay], fx[RevPreDelay], fx[RevSize], fx[RevDamp], fx[RevLowCut], fx[RevCharacter], fx[RevMotion]);
        chorus.set(fx[ChoRate], fx[ChoDepth]);
        {
            const int m = int(std::lround(fx[ChoMode]));
            if ((m != 0) != (choMode != 0)) { chorus.clear(); bbd.clear(); }   // a send becomes a blend, or back
            choMode = m;
            bbd.set(m, fx[ChoRate], fx[ChoDepth], fx[ChoHiss], fx[ChoLevel]);
        }
        gated.set(fx[GateTime], fx[GateRelease], fx[GateSize], fx[GateTone], fx[GateLowCut]);
        tapeMachine.set(fx[TapeDrive] + 12.f * perf[PerfTape], fx[TapeBias], fx[TapeBump], fx[TapeHf], fx[TapeWow], fx[TapeHiss],
                        std::min(1.f, fx[TapeMix] + perf[PerfTape]));
        comp.set(fx[CmpThreshold], fx[CmpRatio], fx[CmpAttack], fx[CmpRelease], fx[CmpMakeup], fx[CmpMix], fx[CmpCharacter]);
        hw.set(fx[Circuit], fx[Noise]);
        {
            Limiter::Settings ls;
            ls.on = fx[LimOn] > 0.5f; ls.gainDb = fx[LimGain]; ls.ceilingDb = fx[LimCeiling]; ls.releaseMs = fx[LimRelease];
            ls.autoRelease = fx[LimAuto] > 0.5f; ls.truePeak = fx[LimTruePeak] > 0.5f; ls.clip = fx[LimClip];
            limiter.set(ls);
        }
        ducker.set(fx[DuckAmount], fx[DuckRelease]);
    }

    static std::unique_ptr<VoiceBase> makeVoice(CoreType t, uint32_t seed) {
        switch (t) {
            case CoreType::Body:    return std::make_unique<Voice<BodyCore>>(seed);
            case CoreType::Tom:     return std::make_unique<Voice<TomCore>>(seed);
            case CoreType::Cymbal:  return std::make_unique<Voice<CymbalCore>>(seed);
            case CoreType::Snare:   return std::make_unique<Voice<SnareCore>>(seed);
            case CoreType::Rim:     return std::make_unique<Voice<RimCore>>(seed);
            case CoreType::Clap:    return std::make_unique<Voice<ClapCore>>(seed);
            case CoreType::Metal:   return std::make_unique<Voice<MetalCore>>(seed);
            case CoreType::Cowbell: return std::make_unique<Voice<CowbellCore>>(seed);
            case CoreType::FmKick:  return std::make_unique<Voice<FmKickCore>>(seed);
            case CoreType::FmTom:   return std::make_unique<Voice<FmTomCore>>(seed);
            case CoreType::FmSnare: return std::make_unique<Voice<FmSnareCore>>(seed);
            case CoreType::FmMetal: return std::make_unique<Voice<FmMetalCore>>(seed);
            case CoreType::FmClap:  return std::make_unique<Voice<FmClapCore>>(seed);
            case CoreType::FmPerc:  return std::make_unique<Voice<FmPercCore>>(seed);
            case CoreType::Sample:  return std::make_unique<Voice<SampleCore>>(seed);
            case CoreType::KickTri: return std::make_unique<Voice<KickTriCore>>(seed);
            case CoreType::KickBridge: return std::make_unique<Voice<KickBridgeCore>>(seed);
            case CoreType::SnareTri: return std::make_unique<Voice<SnareTriCore>>(seed);
            case CoreType::SnareBridge: return std::make_unique<Voice<SnareBridgeCore>>(seed);
            case CoreType::Bass:    return std::make_unique<Voice<BassCore>>(seed);
            case CoreType::BassOta: return std::make_unique<Voice<BassOtaCore>>(seed);
            case CoreType::FmSynth: return std::make_unique<Voice<FmSynthCore>>(seed);
            case CoreType::Poly: return std::make_unique<Voice<PolyCore>>(seed);
            case CoreType::Wave: return std::make_unique<Voice<WaveCore>>(seed);
        }
        return nullptr;
    }

    // an LFO's settings from the common knobs (c: the first common knob's value)
    static Lfo::Settings lfoSettings(const float* c, int which = 0) {
        const auto& k = lfoKnobParams()[size_t(which)];
        Lfo::Settings st;
        st.rate  = int(std::lround(c[k[LkRate]]));
        st.wave  = LfoShape(std::clamp(int(std::lround(c[k[LkWave]])), 0, 6));
        st.fade  = c[k[LkFade]];
        st.phase = c[k[LkPhase]];
        st.mode  = LfoRun(std::clamp(int(std::lround(c[k[LkMode]])), 0, 4));
        st.hz    = c[k[LkSync]] > 0.5f;
        st.hzRate = c[k[LkHz]];
        return st;
    }

    static void computePan(Slot& s) {
        const float db = s.eff(Level);
        const float g = db <= -59.9f ? 0.f : std::pow(10.f, db / 20.f);
        const float a = (s.eff(Pan) + 1.f) * 0.25f * kPi;   // equal-power
        s.tL = g * std::cos(a); s.tR = g * std::sin(a);
    }

    std::vector<Slot> slots;
    std::array<float, NumFx> fx {};
    int choMode = 0;
    DelaySet delay;      // v0.23: Digital, Tape or Bucket
    ReverbSet reverb;    // v0.23: Hall or Plate
    Chorus chorus;       // Clean: the chorus of older versions, a send
    BbdChorus bbd;       // I, II, I+II and Free: the Chorus knob blends a track into it
    GatedReverb gated;
    TapeMachine tapeMachine;
    MasterEq masterEq;   // v0.26
    Compressor comp;
    Ducker ducker;
    Limiter limiter;     // v0.24: last in the chain
    Hardware hw;
    uint32_t unitSeed = 0x5EED1234u;
    double sr = 48000.0, tempo = 120.0;
    bool running = false;
    double songQ = 0.0, qps = 0.0;
    double arpQ = 0.0;          // the arp's clock, in quarters (the song's position while it plays)
    bool arpWasRunning = false;
    int swing = 50;
    int keyRoot = 0, keyScale = 0;
    float smoothC = 0.999f, master = 1.f, masterTarget = 1.f;
    uint64_t hitCounter = 0;
    int nextKey = -1;   // the key the next trigger plays (poly machines release by key)
    bool snapMaster = true;
    float fxGain = 1.f, fxFadeStep = 0.f;   // the stop fade on the effects
public:
    float* performValues() { return perf.data(); }   // NumPerform values, set before each render
private:
    std::array<float, NumPerform> perf {};
    float perfFilter = 0.f, perfPitch = 1.f;
    std::array<Svf, 4> perfSvf;
    struct Buzz { float env = 0.f, coeff = 0.f, level = 0.f, rise = 0.f, riseStep = 1.f; double ph = 0.0, hz = 60.0; Svf bp, hp; } buzz;
    Rng buzzRng { 0x5eedb022u };
    int snareSlot = -1;
    bool snareAudible = true;
    float muteStep = 1.f / 144.f;   // 3 ms (set in prepare)

    // How fast a hat closes when the other hat cuts it off (its Choke knob).
    static float chokeSeconds(const Slot& s) {
        const auto& m = s.def->machines[size_t(s.machine)];
        if (m.type == CoreType::Metal && m.params.size() > size_t(MetalCore::Choke))
            return machineToReal(m.params[MetalCore::Choke], s.values[MetalCore::Choke]) * 0.001f;
        return 0.008f;
    }
};

} // namespace drums

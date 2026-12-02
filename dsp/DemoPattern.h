#pragma once
// The pattern loaded into slot 1 of a fresh instance, to show the sequencer off.

#include "Kit.h"
#include "Sequencer.h"

#include <cstring>

namespace demo {

inline int slotIndex(const char* id) {
    const auto& s = drums::kitSlots();
    for (size_t i = 0; i < s.size(); ++i) if (s[i].id == id) return int(i);
    return 0;
}

// Index of a knob in a slot's list. Sound knobs are looked up by their Analog
// machine name ("tune", "decay"...) and map to the generic machine knobs.
inline int paramIndex(const char* slotId, const char* paramId) {
    const auto& d = drums::kitSlots()[size_t(slotIndex(slotId))];
    const auto& m = d.machines[0].params;
    for (size_t i = 0; i < m.size(); ++i) if (m[i].id == paramId) return int(i);
    for (size_t i = 0; i < d.params.size(); ++i) if (d.params[i].id == paramId) return int(i);
    return 0;
}

// The stored value for a knob given in real units (machine knobs are stored 0..1).
inline float knobValue(const char* slotId, const char* paramId, float real, int machine = 0) {
    const auto& d = drums::kitSlots()[size_t(slotIndex(slotId))];
    const int i = paramIndex(slotId, paramId);
    if (i < drums::NumMachineParams)
        if (const auto* sp = drums::machineSpec(d, machine, i)) return drums::machineToNorm(*sp, real);
    return real;
}

inline void load(seq::Pattern& P) {
    P = seq::Pattern {};
    P.swing = 54;
    auto trig = [&](const char* id, int step, int vel) -> seq::Step& {
        auto& s = P.tracks[slotIndex(id)].steps[step];
        s.on = 1; s.vel = uint8_t(vel);
        return s;
    };
    auto cond = [](const char* label) { return seq::findCondition(label); };

    // kick, with a pushed hit every second loop and a short locked decay on step 6
    trig("bd", 0, 120).setAccent(true);
    trig("bd", 6, 95).locks[paramIndex("bd", "decay")] = knobValue("bd", "decay", 180.f);
    trig("bd", 8, 115);
    trig("bd", 11, 90).cond = cond("2:2");

    // snare, a 50% ghost note, and a two-step roll that only plays on Fill
    trig("sd", 4, 110);
    trig("sd", 12, 115).setAccent(true);
    trig("sd", 10, 45).cond = cond("50%");
    auto& roll = trig("sd", 14, 60);
    roll.cond = cond("Fill"); roll.retrig = 1; roll.retrigRate = 4; roll.retrigLen = 8; roll.retrigFade = 70;

    // clap layered on the backbeat every second loop
    trig("cp", 12, 100).cond = cond("2:2");

    // hats: 8ths with accents, a 33% ghost, open hat on the "and" of 4
    for (int st = 0; st < 14; st += 2) trig("ch", st, st % 4 == 0 ? 100 : 72);
    trig("ch", 6, 72).locks[paramIndex("ch", "delay")] = 0.55f;      // one hat into the delay
    trig("ch", 9, 45).cond = cond("33%");
    trig("oh", 14, 90);

    // rim: one plain, one pitched up with a parameter lock and nudged late
    trig("rs", 3, 85);
    auto& rim = trig("rs", 10, 80);
    rim.locks[paramIndex("rs", "tune")] = knobValue("rs", "tune", 640.f);
    rim.micro = 6;
    rim.locks[paramIndex("rs", "delay")] = 0.45f;                     // and the high rim

    // cowbell every fourth loop, cymbal on the first loop only
    trig("cb", 7, 90).cond = cond("1:4");
    trig("cy", 0, 100).cond = cond("1st");

    // tom fill
    trig("ht", 12, 100).cond = cond("Fill");
    trig("mt", 13, 95).cond = cond("Fill");
    trig("lt", 14, 100).cond = cond("Fill");
}

} // namespace demo

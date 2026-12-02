#pragma once
// Converting older saves to the machine layout (v0.7).
//
// Before machines, each sound's own knobs came first in its list, in real
// units (Tune in Hz, Decay in ms...), then the common knobs. Now the first
// eight are machine knobs stored 0..1, then the common knobs. These helpers
// move indices and convert values, using each sound's Analog machine (its
// original sound) for the conversion.

#include "Kit.h"
#include "Sequencer.h"

namespace migrate {

inline int oldOwnCount(const drums::SlotDef& d) { return d.legacyOwn; }
constexpr int kLegacyCommon = 21;   // common knobs before v0.14 added the gated send

// Old knob index -> new knob index.
inline int newIndex(const drums::SlotDef& d, int oldIdx) {
    const int n = oldOwnCount(d);
    return oldIdx < n ? oldIdx : oldIdx - n + drums::NumMachineParams;
}

// Old LFO destination value (0 = none, 1.. = old knob index + 1) -> new.
inline float newLfoDest(const drums::SlotDef& d, float oldDest) {
    const int v = int(std::lround(oldDest));
    return v <= 0 ? 0.f : float(newIndex(d, v - 1) + 1);
}

// Old knob value (real units for the sound's own knobs) -> new stored value.
inline float newValue(const drums::SlotDef& d, int oldIdx, float v) {
    if (oldIdx < oldOwnCount(d)) return drums::machineToNorm(d.machines[0].params[size_t(oldIdx)], v);
    return v;
}

// Re-lay every step's parameter locks in place (State already holds the old
// layout, e.g. read from a v0.5/v0.6 save or upgraded from v0.3/v0.4).
inline void relayLocks(seq::State& st) {
    const auto& slots = drums::kitSlots();
    for (auto& P : st.patterns)
        for (size_t t = 0; t < slots.size() && t < size_t(seq::MaxTracks); ++t) {
            const auto& d = slots[t];
            const int lfoDestNew = drums::NumMachineParams + drums::LfoDest;
            for (auto& S : P.tracks[t].steps) {
                float old[seq::MaxParams];
                std::copy(std::begin(S.locks), std::end(S.locks), old);
                S.clearLocks();
                const int oldCount = oldOwnCount(d) + kLegacyCommon;
                for (int i = 0; i < oldCount && i < seq::MaxParams; ++i) {
                    if (!drums::isLocked(old[i])) continue;
                    const int ni = newIndex(d, i);
                    if (ni >= seq::MaxParams) continue;
                    S.locks[ni] = newValue(d, i, old[i]);
                    if (ni == lfoDestNew) S.locks[ni] = newLfoDest(d, old[i]);
                }
            }
        }
}

} // namespace migrate

#include "Undo.h"
#include "PluginProcessor.h"

// One knob move: its value before and after (normalised).
struct ParamAction : juce::UndoableAction {
    ParamAction(UndoHistory& h, juce::RangedAudioParameter* p, float a, float b) : history(h), param(p), before(a), after(b) {}
    bool perform() override { set(after); return true; }
    bool undo() override { set(before); return true; }
    int getSizeInUnits() override { return 1; }
    juce::UndoableAction* createCoalescedAction(juce::UndoableAction* next) override {
        if (auto* n = dynamic_cast<ParamAction*>(next); n != nullptr && n->param == param)
            return new ParamAction(history, param, before, n->after);
        return nullptr;
    }
    void set(float v) {
        const juce::ScopedValueSetter<bool> s(history.applying, true);
        param->beginChangeGesture();
        param->setValueNotifyingHost(v);
        param->endChangeGesture();
    }
    UndoHistory& history;
    juce::RangedAudioParameter* param;
    float before, after;
};

// A track's sample, before and after (v0.32). Held in memory: a 30 s take is
// about 6 MB, so these count for more than a knob move.
struct SampleAction : juce::UndoableAction {
    SampleAction(UndoHistory& h, int s, SampleBank::Snapshot b, SampleBank::Snapshot a) : history(h), slot(s), before(std::move(b)), after(std::move(a)) {}
    bool perform() override { if (first) { first = false; return true; } history.proc.samples().restore(slot, after); return true; }   // first time: already done
    bool undo() override { history.proc.samples().restore(slot, before); return true; }
    int getSizeInUnits() override { return 200; }
    UndoHistory& history;
    int slot;
    SampleBank::Snapshot before, after;
    bool first = true;
};

// One pattern edit: the pattern and the mutes, before and after.
struct PatternAction : juce::UndoableAction {
    struct Snap { std::unique_ptr<seq::Pattern> pattern = std::make_unique<seq::Pattern>(); std::array<uint8_t, seq::MaxTracks> mutes {}; };
    PatternAction(UndoHistory& h, int p) : history(h), index(p) {}
    bool perform() override { apply(after); return true; }
    bool undo() override { apply(before); return true; }
    int getSizeInUnits() override { return 50; }   // about 200 KB each: keep a few dozen
    juce::UndoableAction* createCoalescedAction(juce::UndoableAction* next) override {
        auto* n = dynamic_cast<PatternAction*>(next);
        if (n == nullptr || n->index != index || !mergeable) return nullptr;
        auto* m = new PatternAction(history, index);
        *m->before.pattern = *before.pattern; m->before.mutes = before.mutes;
        *m->after.pattern = *n->after.pattern; m->after.mutes = n->after.mutes;
        m->mergeable = n->mergeable;
        return m;
    }
    void apply(const Snap& s) {
        history.proc.editSequencer([&](seq::State& st) {
            st.patterns[size_t(index)] = *s.pattern;
            std::copy(s.mutes.begin(), s.mutes.end(), std::begin(st.mutes));
        });
    }
    static void take(const seq::State& st, int p, Snap& s) {
        *s.pattern = st.patterns[size_t(p)];
        std::copy(std::begin(st.mutes), std::end(st.mutes), s.mutes.begin());
    }
    UndoHistory& history;
    int index;
    bool mergeable = false;
    Snap before, after;
};

// One song edit: the whole song, before and after (it's small).
struct SongAction : juce::UndoableAction {
    SongAction(UndoHistory& h) : history(h) {}
    bool perform() override { apply(after); return true; }
    bool undo() override { apply(before); return true; }
    int getSizeInUnits() override { return 1; }
    juce::UndoableAction* createCoalescedAction(juce::UndoableAction* next) override {
        auto* n = dynamic_cast<SongAction*>(next);
        if (n == nullptr || !mergeable) return nullptr;
        auto* m = new SongAction(history);
        m->before = before; m->after = n->after; m->mergeable = n->mergeable;
        return m;
    }
    void apply(const seq::Song& s) { history.proc.editSong([&](seq::Song& sg) { sg = s; }); }
    UndoHistory& history;
    bool mergeable = false;
    seq::Song before, after;
};

UndoHistory::UndoHistory(DrumSynthProcessor& p) : proc(p)
{
    const auto& params = proc.getParameters();
    gestureStart.assign(size_t(params.size()), 0.f);
    for (auto* prm : params) prm->addListener(this);
}

UndoHistory::~UndoHistory()
{
    for (auto* prm : proc.getParameters()) prm->removeListener(this);
}

void UndoHistory::startStep(const juce::String& name)
{
    if (groupDepth == 0) manager.beginNewTransaction(name);
}

void UndoHistory::parameterGestureChanged(int index, bool starting)
{
    if (applying || !juce::MessageManager::existsAndIsCurrentThread()) return;
    auto* prm = dynamic_cast<juce::RangedAudioParameter*>(proc.getParameters()[index]);
    if (prm == nullptr || size_t(index) >= gestureStart.size()) return;
    if (starting) { gestureStart[size_t(index)] = prm->getValue(); return; }
    const float before = gestureStart[size_t(index)], after = prm->getValue();
    if (std::abs(after - before) < 1e-7f) return;
    startStep(prm->getName(64));
    last = {};
    // already applied: perform() just sets the same value again
    const juce::ScopedValueSetter<bool> s(applying, true);
    manager.perform(new ParamAction(*this, prm, before, after));
}

void UndoHistory::editPattern(int pattern, const juce::String& name, const std::function<void(seq::State&)>& fn, bool merge)
{
    auto* a = new PatternAction(*this, pattern);
    PatternAction::take(proc.sequencer().state(), pattern, a->before);
    proc.editSequencer(fn);
    PatternAction::take(proc.sequencer().state(), pattern, a->after);
    a->mergeable = merge;
    const auto now = juce::Time::getMillisecondCounter();
    const bool joins = merge && groupDepth == 0 && last.name == name && last.pattern == pattern && now - last.time < 1500;
    if (!joins) startStep(name);
    last = { merge ? name : juce::String(), pattern, now };
    manager.perform(a);
}

void UndoHistory::addSample(int slot, SampleBank::Snapshot before, SampleBank::Snapshot after)
{
    startStep("Record");
    last = {};
    manager.perform(new SampleAction(*this, slot, std::move(before), std::move(after)));
}

void UndoHistory::editSong(const juce::String& name, const std::function<void(seq::Song&)>& fn, bool merge)
{
    auto* a = new SongAction(*this);
    a->before = proc.sequencer().song();
    proc.editSong(fn);
    a->after = proc.sequencer().song();
    a->mergeable = merge;
    const auto now = juce::Time::getMillisecondCounter();
    const bool joins = merge && groupDepth == 0 && last.name == name && last.pattern == -2 && now - last.time < 1500;
    if (!joins) startStep(name);
    last = { merge ? name : juce::String(), -2, now };
    manager.perform(a);
}

void UndoHistory::beginGroup(const juce::String& name)
{
    if (groupDepth++ == 0) { manager.beginNewTransaction(name); last = {}; }
}

void UndoHistory::endGroup()
{
    groupDepth = std::max(0, groupDepth - 1);
}

void UndoHistory::undo()
{
    const juce::ScopedValueSetter<bool> s(applying, true);
    manager.undo();
    last = {};
}

void UndoHistory::redo()
{
    const juce::ScopedValueSetter<bool> s(applying, true);
    manager.redo();
    last = {};
}

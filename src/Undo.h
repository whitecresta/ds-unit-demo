#pragma once
// Undo and redo for what you do in the editor: knob moves (recorded from
// their gestures, so DAW automation never fills the history), pattern edits
// (snapshots of the pattern and the mutes; a drag becomes one step), and
// grouped actions such as switching machine or loading a preset.
// Message thread only.

#include "Sequencer.h"
#include "SampleBank.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_data_structures/juce_data_structures.h>

#include <array>
#include <functional>
#include <memory>

class DrumSynthProcessor;

class UndoHistory : private juce::AudioProcessorParameter::Listener {
public:
    explicit UndoHistory(DrumSynthProcessor& p);
    ~UndoHistory() override;

    bool canUndo() const { return manager.canUndo(); }
    bool canRedo() const { return manager.canRedo(); }
    juce::String undoName() const { return manager.getUndoDescription(); }
    juce::String redoName() const { return manager.getRedoDescription(); }
    void undo();
    void redo();
    void clear() { manager.clearUndoHistory(); last = {}; }

    // A change to the sequencer data. merge: consecutive edits with the same
    // name on the same pattern within a moment become one step (drags).
    void editPattern(int pattern, const juce::String& name, const std::function<void(seq::State&)>& fn, bool merge = false);
    // A change to the song (rows, song mode, loop).
    void editSong(const juce::String& name, const std::function<void(seq::Song&)>& fn, bool merge = false);

    // A track's sample replaced (a recording, v0.32): already done, undo puts the old one back.
    void addSample(int slot, SampleBank::Snapshot before, SampleBank::Snapshot after);

    // Several changes that undo as one (machine switch, preset load...).
    void beginGroup(const juce::String& name);
    void endGroup();
    struct Group {
        Group(UndoHistory& h, const juce::String& name) : history(h) { history.beginGroup(name); }
        ~Group() { history.endGroup(); }
        UndoHistory& history;
    };

private:
    friend struct ParamAction;
    friend struct PatternAction;
    friend struct SongAction;
    friend struct SampleAction;
    void parameterValueChanged(int, float) override {}
    void parameterGestureChanged(int index, bool starting) override;
    void startStep(const juce::String& name);

    DrumSynthProcessor& proc;
    juce::UndoManager manager { 6000, 60 };
    std::vector<float> gestureStart;
    int groupDepth = 0;
    bool applying = false;   // undoing or redoing: don't record what that does
    struct Last { juce::String name; int pattern = -1; juce::uint32 time = 0; } last;
};

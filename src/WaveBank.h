#pragma once
// Each track's own wavetable for the Wave machine's "User" table (v0.37):
// loaded from a file, or made from the track's sample. Handed to the audio
// thread the same way samples are (a try-lock per block, and a pool so the
// audio thread never frees one), saved inside the project and in sound presets.

#include "Kit.h"
#include "Pitch.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

class WaveBank : private juce::Timer {
public:
    static constexpr int MaxSlots = 16;
    WaveBank();
    ~WaveBank() override;

    std::shared_ptr<const drums::WaveTable> table(int slot) const;   // message thread (nullptr: none)
    juce::String name(int slot) const;
    int version(int slot) const { return slot >= 0 && slot < MaxSlots ? versions[size_t(slot)].load() : 0; }

    // A file: a wavetable WAV (frames of 2048 samples one after another, as many synths
    // write them, or the frame size its 'clm ' chunk gives), else any sound, cut into its
    // own cycles when it has a pitch. Returns an empty string, or why it failed.
    juce::String loadFile(int slot, const juce::File& file);
    // From audio already loaded (the track's sample): cut into its cycles when it has a pitch.
    void fromSound(int slot, const float* x, int n, double rate, const juce::String& name);
    void set(int slot, std::shared_ptr<const drums::WaveTable> t);
    void clear(int slot);

    // Audio thread: give the kit any tables that changed since the last call.
    void pull(drums::DrumKit& kit);
    // Any thread: a second kit (a bounce) gets every track's table as it is now.
    void pullInto(drums::DrumKit& kit, std::array<int, MaxSlots>& seen);

    // Project state: a <WaveTables> element with one <WaveTable> per track that has one.
    void writeState(juce::XmlElement& parent) const;
    void readState(const juce::XmlElement* tables);   // nullptr: clear every track
    std::unique_ptr<juce::XmlElement> tableXml(int slot) const;
    void loadTableXml(int slot, const juce::XmlElement& e);

    // decoding, for tests: the frames of a file (and its frame size), or nothing
    static std::shared_ptr<const drums::WaveTable> decode(const juce::File& file, juce::String& error);
    static std::shared_ptr<const drums::WaveTable> decodeAudio(const float* x, int n, double rate, int frameSize, const juce::String& name);
    static int clmFrameSize(const juce::File& file);   // the frame size a 'clm ' chunk gives, or 0

private:
    struct Handoff { juce::SpinLock lock; std::shared_ptr<const drums::WaveTable> t; int version = 0; };
    std::array<Handoff, MaxSlots> handoff;
    std::array<int, MaxSlots> pulled;
    std::array<std::shared_ptr<const drums::WaveTable>, MaxSlots> current;
    std::array<std::atomic<int>, MaxSlots> versions;
    std::vector<std::shared_ptr<const drums::WaveTable>> pool;
    juce::CriticalSection poolLock;
    void timerCallback() override;
    JUCE_DECLARE_NON_COPYABLE(WaveBank)
};

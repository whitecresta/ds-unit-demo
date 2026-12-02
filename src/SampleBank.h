#pragma once
// Each track's loaded sample: loading files (in the background), keeping them
// with the project (inside it, or as a link to the file), and handing them to
// the audio thread without locks or memory being freed there.
//
// Threads: everything here runs on the message thread, apart from pull(),
// which the audio thread calls once per block.

#include "Kit.h"
#include "Slicer.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>

class SampleBank : private juce::Timer {
public:
    static constexpr int MaxSlots = 16;
    static constexpr double MaxSeconds = 30.0;   // longer files are cut to this

    struct Info {
        juce::String name, path;    // file name, and where it came from
        bool embedded = true;       // saved inside the project (false: linked to the file)
        bool missing = false;       // linked file not found when the project loaded
        bool loading = false;
        bool trimmed = false;       // cut to MaxSeconds
        double seconds = 0.0, rate = 0.0;
        juce::String error;         // why the last load failed
        // the note the sample plays when it isn't retuned (v0.32): keys and Note
        // locks play relative to it. C3 (60) unless set or found.
        int root = 60;
        int rootFrom = 0;           // 0 default, 1 found from the sound, 2 set by hand
        // beat slicing (see dsp/Slicer.h)
        struct Slicing {
            bool on = false, sync = false;
            int syncMode = 0;           // how Sync keeps time: 0 Beats (moves slices, for drums), 1 Stretch (time stretching, for melodic loops)
            int mode = 0;               // 0: at the hits; 1-4: a grid of 1/4, 1/8, 1/16, 1/32 notes
            float sens = 0.5f;          // hit detection sensitivity
            int beats = 0;              // the sample's length in beats (0: work it out when it loads)
            int from = 0;               // where that came from (drums::slicer::BeatsFrom)
            std::vector<int> points;    // slice starts (frames), the first is 0
        } slicing;
    };
    using Slicing = Info::Slicing;
    enum SyncMode { Beats = 0, Stretch = 1 };
    static bool stretchOn(const Slicing& s) { return s.sync && s.syncMode == Stretch; }
    // Start, End and Loop snap to slices: slice mode, or Sync by moving slices
    static bool snaps(const Slicing& s) { return s.on || (s.sync && s.syncMode == Beats); }
    static constexpr const char* syncModeNames[] = { "Beats (drums)", "Stretch (melodic)" };
    static constexpr const char* sliceModeNames[] = { "Hits", "1/4", "1/8", "1/16", "1/32" };

    SampleBank();
    ~SampleBank() override;

    Info info(int slot) const;
    std::shared_ptr<const drums::SampleData> sample(int slot) const;
    // Bumps whenever a track's sample or its settings change (for the interface).
    int version(int slot) const { return versions[size_t(slot)].load(); }

    // Load a file into a track. loadAsync decodes on a background thread and
    // calls done (on the message thread) when finished.
    void loadAsync(int slot, const juce::File& file, std::function<void(bool)> done = {});
    bool loadNow(int slot, const juce::File& file);
    // A recording (resampling): kept inside the project; path is where a copy was saved (may be empty).
    void loadBuffer(int slot, const std::vector<float>& mono, double rate, const juce::String& name, const juce::String& path, int beats = 0);

    // Beat slicing. redetect: work the slice points out again from mode,
    // sensitivity and beats (otherwise s.points is used as it is).
    void setSlicing(int slot, Slicing s, bool redetect);
    static std::vector<int> detect(const drums::SampleData& d, const Slicing& s);
    // the tempo, for guessing how many beats a new loop is (any thread)
    void setTempoHint(double bpm) { tempoHint.store(bpm, std::memory_order_relaxed); }

    // Time stretching. A track in Sync > Stretch plays a copy of its sample
    // stretched to the project tempo and transposed by its Tune knob, made in
    // the background a moment after either settles. tuneFor gives a track's
    // Tune plus Fine in semitones (message thread; set by the processor).
    std::function<float(int slot)> tuneFor;
    bool stretching(int slot) const;           // a copy is being made, or is due
    void renderStretchNow(int slot);           // make the copy straight away (tests)
    void clear(int slot);
    void setEmbedded(int slot, bool embedded);

    // The sample's root note (v0.32). root(): any thread, including audio.
    int root(int slot) const { return slot >= 0 && slot < MaxSlots ? roots[size_t(slot)].load(std::memory_order_relaxed) : 60; }
    void setRoot(int slot, int note, int from);
    // Find the root from the sound itself. Returns the result (found or not) and sets the root if found.
    struct RootResult { bool found = false; int note = 60; float cents = 0.f; };
    RootResult findRoot(int slot);

    // A whole track's sample as it is now, to put back later (Undo of a recording).
    struct Snapshot { std::shared_ptr<const drums::SampleData> data; Info info; };
    Snapshot snapshot(int slot) const;
    void restore(int slot, const Snapshot& s);

    // Project state: a <Samples> element with one <Sample> per loaded track.
    void writeState(juce::XmlElement& parent) const;
    void readState(const juce::XmlElement* samples);   // nullptr: clear every track

    // One track's sample for a preset file (always kept inside it, so the
    // preset works on any computer), and back. nullptr: no sample.
    std::unique_ptr<juce::XmlElement> sampleXml(int slot) const;
    void loadSampleXml(int slot, const juce::XmlElement& sample);

    // Audio thread: give the kit any samples that changed since the last call.
    void pull(drums::DrumKit& kit);
    // Any thread: give a second kit (a bounce) every track's sample as it is
    // now. versions: what that kit has had so far (start with every entry -1).
    void pullInto(drums::DrumKit& kit, std::array<int, MaxSlots>& versions);

    static bool isAudioFile(const juce::String& path);
    static juce::String fileWildcard() { return "*.wav;*.aif;*.aiff;*.flac;*.ogg"; }

private:
    struct Decoded { std::shared_ptr<drums::SampleData> data; bool trimmed = false; juce::String error;
                     int tagBeats = 0; double tagBpm = 0.0; };   // a loop's length from the file's ACID or Apple Loops tag
    // the loop's length from the file's tag, else its name
    static void lengthFromFile(Info& i, const Decoded& d, const juce::String& fileName);
    static Decoded decode(std::unique_ptr<juce::AudioFormatReader> reader);
    static Decoded decodeFile(const juce::File& f);
    static juce::String encode(const drums::SampleData& s);
    static Decoded decodeEmbedded(const juce::String& base64);

    void install(int slot, std::shared_ptr<const drums::SampleData> data, Info newInfo);
    std::array<std::atomic<int>, MaxSlots> roots;   // C3 until set (the constructor)
    void publishSlices(int slot);   // under `lock`: the sample and its slices, or its stretched copy
    struct StretchCopy {
        std::shared_ptr<const drums::SampleData> copy;   // the latest copy
        double bpm = 0.0; float semis = 0.f; int beats = 0, source = -1;   // what it was made for
        double wantBpm = 0.0; float wantSemis = 0.f; juce::uint32 changedAt = 0;
        bool rendering = false;
    };
    std::array<StretchCopy, MaxSlots> stretches;
    std::array<int, MaxSlots> sources {};             // bumps whenever a track's sample changes
    int ticks = 0;
    void updateStretches();                           // timer: start any copies that are due
    void startStretch(int slot, double bpm, float semis);
    void finishStretch(int slot, int source, int beats, double bpm, float semis, std::shared_ptr<drums::SampleData> copy);
    juce::ThreadPool stretcher { juce::ThreadPoolOptions{}.withThreadName("Stretcher").withNumberOfThreads(1) };
    static void writeSlicing(juce::XmlElement& e, const Slicing& s);
    static bool readSlicing(const juce::XmlElement& e, Slicing& s);
    std::atomic<double> tempoHint { 120.0 };
    std::vector<std::shared_ptr<const drums::SliceMap>> slicePool;
    void bump(int slot) { versions[size_t(slot)].fetch_add(1); }
    void timerCallback() override;   // time stretching, and frees samples nothing uses any more

    mutable juce::CriticalSection lock;               // infos, data, pool (not the audio thread)
    std::array<Info, MaxSlots> infos;
    std::array<std::shared_ptr<const drums::SampleData>, MaxSlots> data;
    mutable std::array<juce::String, MaxSlots> encoded;   // cached embedded form
    std::vector<std::shared_ptr<const drums::SampleData>> pool;   // keeps every sample alive until unused
    std::array<int, MaxSlots> requests {};            // latest async load per track

    // handoff to the audio thread
    struct Handoff { juce::SpinLock lock; std::shared_ptr<const drums::SampleData> data; std::shared_ptr<const drums::SliceMap> slices; int version = 0; };
    std::array<Handoff, MaxSlots> handoff;
    std::array<int, MaxSlots> pulled {};              // audio thread's copy of handoff versions
    std::array<std::atomic<int>, MaxSlots> versions {};

    juce::ThreadPool loader { juce::ThreadPoolOptions{}.withThreadName("Sample loader").withNumberOfThreads(1) };

    JUCE_DECLARE_WEAK_REFERENCEABLE(SampleBank)
    JUCE_DECLARE_NON_COPYABLE(SampleBank)
};

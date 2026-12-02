#pragma once
#include "AppInfo.h"
#include "Demo.h"

#include "Kit.h"
#include "SampleBank.h"
#include "WaveBank.h"
#include "Undo.h"
#include "Sequencer.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

class DrumSynthProcessor : public juce::AudioProcessor, private juce::VST3ClientExtensions {
public:
    static constexpr int MaxSlots = 16;

    DrumSynthProcessor();
    ~DrumSynthProcessor() override { cancelBounce(); sampleBank.tuneFor = nullptr; }   // (tuneFor reads parameters that go first)

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    static BusesProperties makeBuses();
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return app::title; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // The audio input (v0.32) is a side-chain: hosts don't send the track's own sound through it.
    juce::VST3ClientExtensions* getVST3ClientExtensions() override { return this; }
    bool getPluginHasMainInput() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;
    void writeState(juce::MemoryBlock& destData);   // everything a project holds (getStateInformation, except in the demo)
    demo::Dropout demoPause;

    // ---- projects (v0.25): a project file holds what the DAW saves (patterns, song, sounds, samples).
    // Message thread.
    void newProject();                              // back to how a new instance starts (keeps this unit)
    bool saveProject(const juce::File& file);       // false if the file couldn't be written
    bool loadProject(const juce::File& file);       // false if it isn't a project
    juce::File projectFile() const { return currentProject; }   // none until saved or opened
    juce::String projectName() const;               // "Untitled" until saved or opened
    bool projectChanged();                          // anything different from the last save, open or New
    void markClean() { savedHash = stateHash(); }   // as it is now counts as unchanged (a demo just opened)
    juce::uint64 stateHash();                       // what a project holds (not the window's own settings)

    static juce::String paramId(const drums::SlotDef& slot, const drums::ParamSpec& spec) {
        return juce::String(slot.id) + "_" + juce::String(spec.id);
    }
    static constexpr const char* masterId = "master";
    static constexpr const char* tempoId = "tempo";
    static constexpr const char* fillId = "fill";
    static constexpr const char* accentId = "accent";

    // This copy's "unit": seeds the component tolerances. Saved with the project.
    uint32_t unitSeed() const { return seed.load(); }
    void testSetSeed(uint32_t s) { setSeed(s); }   // tests: the same unit in two instances
    void newUnit();
    static juce::String unitName(uint32_t s) { return "DS-" + juce::String(1000 + int(s % 9000u)); }

    // ---- editor <-> audio ------------------------------------------------
    void audition(int slot, float velocity) {
        if (slot >= 0 && slot < MaxSlots) pendingAudition[size_t(slot)].store(velocity);
    }
    // the pad was let go: a looping sample held at Inf decays
    // the mixer's meters: a track's peak since the last call (message thread)
    float trackMeter(int slot) const { return slot >= 0 && slot < kit.numSlots() ? kit.takeMeter(slot) : 0.f; }
    void auditionRelease(int slot) {
        if (slot >= 0 && slot < MaxSlots) pendingRelease[size_t(slot)].store(true);
    }
    uint32_t hitCount(int slot) const { return hits[size_t(slot)].load(std::memory_order_relaxed); }
    float compressorReductionDb() const { return compGr.load(std::memory_order_relaxed); }
    // the limiter's most gain reduction since the editor last asked (dB, 0 or below),
    // and the highest level going into it (after Gain and Clip) since then
    float takeLimiterReductionDb() { return limGr.exchange(0.f); }
    float takeLimiterInputPeakDb() { return limIn.exchange(-120.f); }
    // the main output's loudness (LUFS; below -100 for nothing yet) and its highest true peak (dBTP)
    struct Loudness { float momentary, shortTerm, integrated, truePeakMax; };
    Loudness loudness() const { return { lufsM.load(), lufsS.load(), lufsI.load(), tpMax.load() }; }
    // Reset: every reading starts again (the audio thread clears the meter; the readings clear now,
    // so Reset shows even when no audio is running)
    void resetLoudness() { loudnessReset.store(true); lufsM.store(-200.f); lufsS.store(-200.f); lufsI.store(-200.f); tpMax.store(-200.f); }
    std::atomic<float> lastBounceLufs { -200.f }, lastBounceTp { -200.f };   // what the last bounce measured
    float lfoOutput(int slot, int which = 0) const { return (which ? lfo2Out : lfoOut)[size_t(slot)].load(std::memory_order_relaxed); }
    float lfoPosition(int slot, int which = 0) const { return (which ? lfo2Pos : lfoPos)[size_t(slot)].load(std::memory_order_relaxed); }
    // The arp, as the editor draws it (v0.22): the notes it is working from, the
    // rhythm row's step, the last note and how many it has played.
    struct ArpView { std::array<int, 16> keys {}; int nKeys = 0, step = -1, lastNote = -1, played = 0; };
    ArpView arpView(int slot) const {
        ArpView v;
        const auto& a = arpShow[size_t(slot)];
        v.nKeys = a.nKeys.load(std::memory_order_relaxed);
        for (int i = 0; i < v.nKeys && i < 16; ++i) v.keys[size_t(i)] = a.keys[size_t(i)].load(std::memory_order_relaxed);
        v.step = a.step.load(std::memory_order_relaxed);
        v.lastNote = a.lastNote.load(std::memory_order_relaxed);
        v.played = a.played.load(std::memory_order_relaxed);
        return v;
    }
    // Meters: peak since the last call (the editor reads and resets them).
    float takePeak(int ch) { return peak[size_t(ch & 1)].exchange(0.f); }
    float currentTempo() const { return tempoNow.load(std::memory_order_relaxed); }
    float supplyGain() const { return supply.load(std::memory_order_relaxed); }

    // Sequencer data. The editor reads it freely and makes every change inside
    // editSequencer(), which holds the lock the audio thread uses.
    seq::Engine& sequencer() { return seqEngine; }
    // Edits also hold editLock, which saving holds while it copies the patterns:
    // the audio thread only reads them, so a save never makes it wait.
    template <class Fn> void editSequencer(Fn&& fn) {
        const juce::ScopedLock edit(editLock);
        const juce::SpinLock::ScopedLockType lock(seqLock);
        fn(seqEngine.state());
    }
    template <class Fn> void editSong(Fn&& fn) {
        const juce::ScopedLock edit(editLock);
        const juce::SpinLock::ScopedLockType lock(seqLock);
        fn(seqEngine.song());
    }
    // Each track remembers every machine's eight knobs, so switching machines
    // and back finds them as you left them. Kept with the project. Message thread.
    void storeMachineKnobs(int slot, int machine);
    bool recallMachineKnobs(int slot, int machine, std::array<float, drums::NumMachineParams>& out) const;

    // Standalone (no DAW playing): start playing from a song row.
    bool playFromRow(int row);

    // ---- resampling ------------------------------------------------------
    // Record the main output (source -1), one track's own sound, or the audio
    // input (InputSource, v0.32) into a track's Sample machine.
    // Start: Auto (playing: at the next bar; stopped: with the next sound),
    // OnSound (when the level crosses the threshold, keeping a moment from
    // before it) or AtOnce. Stop: after Length, on Silence (below the threshold
    // for a while) or when stopResample() is called (and at 30 s at most).
    enum class RecState { Idle, Armed, Recording, Done };
    static constexpr int recordQuarters[] = { 1, 2, 4, 8, 16 };
    static constexpr int InputSource = -2;
    enum RecStart { StartAuto = 0, StartOnSound = 1, StartAtOnce = 2 };
    enum RecStop { StopLength = 0, StopSilence = 1, StopPress = 2 };
    struct RecordOptions {
        int start = StartAuto, stop = StopLength;
        float thresholdDb = -40.f;   // for OnSound and Silence (and Catch)
        float silenceSec = 0.5f;     // how long below the threshold ends a take
    };
    void armResample(int target, int source, double quarters);   // Auto, Length (as before v0.32)
    void armResample(int target, int source, double quarters, RecordOptions opts);
    void cancelResample();
    void stopResample();             // end a take now, keeping what's recorded
    int resampleSource() const { return rec.source; }
    float resampleSeconds() const { return sampleRate > 0.0 ? float(rec.written.load() / sampleRate) : 0.f; }

    // ---- the audio input (v0.32) ------------------------------------------
    // A plugin's side-chain input, or the standalone app's audio input. Kept
    // mono: the left channel, the right, or both mixed.
    enum InputChannels { InLeft = 0, InRight = 1, InBoth = 2 };
    struct InputSettings { int channels = InBoth; float gainDb = 0.f; bool monitor = false, lowCut = false; };
    void setInputSettings(const InputSettings& s);   // message thread (also saved with the project)
    InputSettings inputSettings() const;
    bool inputConnected() const { return inputLive.load(std::memory_order_relaxed); }   // audio arrived in the last block
    // The standalone app opens the audio input only while it's wanted (v0.35): DirectSound
    // and some other drivers glitch when an input runs beside the output. The recording page
    // calls noteInputWanted() every frame while it's set to the input; a take from the input
    // also counts until it's done.
    void noteInputWanted() { inputWantedAt.store(juce::Time::getMillisecondCounter(), std::memory_order_relaxed); }
    bool inputWanted() const {
        if (rec.source == InputSource && rec.state.load() != int(RecState::Idle)) return true;
        const auto at = inputWantedAt.load(std::memory_order_relaxed);
        return at != 0 && juce::Time::getMillisecondCounter() - at < 1500u;
    }
    float takeInputPeak() { return inputPeak.exchange(0.f, std::memory_order_relaxed); }   // the loudest since the last call (after gain)
    // Keep what came in most recently, up to 30 s back, as a sample: the last
    // passage with sound in it, back to a gap of 2 s. Message thread.
    bool catchInput(int target, float thresholdDb);
    // Find a track's sample's root note from its sound, and set Fine to put it in tune
    // (one Undo step with the caller's group, if any). Returns what was found, for the screen.
    juce::String findSampleRoot(int slot);
    RecState resampleState() const { return RecState(rec.state.load()); }
    float resampleProgress() const;     // 0..1 while recording
    int resampleTarget() const { return rec.target; }
    juce::String takeResampleMessage() { auto m = rec.message; rec.message.clear(); return m; }
    void pollResample() { if (rec.state.load() == int(RecState::Done)) finishResample(); }   // message thread (a timer calls it)

    // ---- bounce to WAV (v0.24) -------------------------------------------
    // Renders a pattern or the song to a 24-bit stereo WAV, offline on a
    // background thread, with every knob, sample and setting as they are now,
    // at the session's sample rate and the current tempo. Latency is taken
    // out, so the file starts exactly on the downbeat.
    // A pattern is a seamless loop: one pass plays first and isn't kept, so
    // the tails from its end come round to the start; the file is tagged with
    // its tempo and length in beats. The song plays from its first row to its
    // last, then on until its tails have died away (at most 20 s).
    struct BounceSpec { bool song = false; int pattern = 0; int passes = 1; };
    bool startBounce(const BounceSpec& spec, const juce::File& file);   // message thread; false while one runs
    void cancelBounce();                                                // message thread (waits for it to stop)
    bool bouncing() const { return bounceJob != nullptr && !bounceJob->finished.load(); }
    float bounceProgress() const { return bounceJob ? bounceJob->progress.load() : 0.f; }
    // message thread: once a bounce has finished, its file (empty if it failed
    // or was cancelled) and a line saying what happened; false until then
    bool takeBounceResult(juce::File& file, juce::String& message);
    // the render itself (any thread; tests call it directly). How many frames it wrote, or -1.
    int64_t renderBounce(const BounceSpec& spec, const juce::File& file, std::atomic<float>* progress,
                         const std::function<bool()>& cancelled, juce::String& message);

    enum Transport { Stopped = 0, Internal = 1, Host = 2 };
    int transportState() const { return transport.load(); }
    void setInternalPlay(bool play) { internalPlay.store(play); }
    // Switches straight away when stopped; while playing, at the end of the pattern.
    void selectPattern(int p);

    // Samples for each track's Sample machine (message thread).
    SampleBank& samples() { return sampleBank; }
    WaveBank& waveTables() { return waveBank; }   // Wave's User tables (v0.37)
    // Undo and redo for the editor (kept here, so closing the window keeps the history).
    UndoHistory& history() { return *undoHistory; }
    float samplePosition(int slot) const { return kit.samplePosition(slot); }

    std::unique_ptr<seq::Pattern> clipboard;   // pattern copy/paste (editor only)
    // 16 steps copied (v0.34): a page of one track, with its notes, chords and locks (editor only)
    std::unique_ptr<std::array<seq::Step, 16>> stepClipboard;

    // Which machine each track is using: read by the parameters' value text, so
    // machine knobs show real units (in the plugin and in your DAW).
    using MachineState = std::array<std::atomic<int>, MaxSlots>;
    std::shared_ptr<MachineState> machineState = std::make_shared<MachineState>();
    static juce::String machineId(const drums::SlotDef& slot) { return juce::String(slot.id) + "_machine"; }
    static juce::String arpId(const drums::SlotDef& slot, const drums::ParamSpec& spec) { return juce::String(slot.id) + "_" + spec.id; }
    // MIDI in (v0.27): track N plays from channel N. With Auto on, channel 16
    // plays the selected track instead. -1: no track.
    int slotForChannel(int channel) const;
    static int channelForSlot(int slot) { return slot + 1; }
    bool midiAutoOn() const { return midiAuto.load(); }
    void setMidiAuto(bool on);
    void setMidiSelected(int t) { midiSelected.store(t); }   // the selected track (the editor's), for Auto
    // v0.39, the standalone app: a keyboard on any channel plays the selected track
    void setMidiOmni(bool on) { midiOmni.store(on, std::memory_order_relaxed); }
    bool midiOmniOn() const { return midiOmni.load(std::memory_order_relaxed); }
    // the last key that came in over MIDI: a count that goes up with each, and its note
    int midiKeyCount() const { return midiKeys.load(std::memory_order_relaxed); }
    int midiLastKey() const { return midiLastNote.load(std::memory_order_relaxed); }
    // the project's key and scale (the Notes panel's), for the chords built from it (v0.29)
    void setMusicalKey(int root, int scale) { keyRootA.store(root); keyScaleA.store(scale); }

    // ---- entering notes (v0.28) --------------------------------------------
    // A key from the editor (the on-screen keyboard or the computer's keys):
    // played on the track as a MIDI key would be.
    void uiKey(int slot, int note, float vel, bool down) {
        int a, an, b, bn;
        uiKeyFifo.prepareToWrite(1, a, an, b, bn);
        if (an > 0) { uiKeys[size_t(a)] = { slot, note, vel, down }; uiKeyFifo.finishedWrite(1); }
    }
    // While the editor is entering notes, MIDI keys on the selected track are
    // passed back to it, with where the track's playhead was when each came.
    struct KeyEntry { int slot = 0, note = 0; float vel = 0.f, pos = -1000.f; };   // vel 0: the key let go. pos: in steps, -1000 when stopped
    void setKeyEntry(bool on) { keyEntryOn.store(on); }
    bool takeKeyEntry(KeyEntry& e) {
        int a, an, b, bn;
        entryFifo.prepareToRead(1, a, an, b, bn);
        if (an <= 0) return false;
        e = entries[size_t(a)]; entryFifo.finishedRead(1);
        return true;
    }
    // A track's name: on screen ("1 Kick", "12 Bass", or the name you gave it)
    // and in the DAW's lists (fixed: "1 Kick", "Track 12").
    juce::String trackName(int t) const;
    juce::String customName(int t) const { return t >= 0 && t < MaxSlots ? customNames[size_t(t)] : juce::String(); }
    void setCustomName(int t, const juce::String& name);
    static juce::String paramLabel(int t);
    // the arpeggiator's progress on a track (tests; read on the audio thread's terms)
    int arpNotesPlayed(int slot) const { return kit.arpNotesPlayed(slot); }
    bool arpRunning(int slot) const { return kit.arpRunning(slot); }
    // Copy each track's Machine parameter into machineState (any thread; cheap).
    void syncMachines() {
        const auto& slots = drums::kitSlots();
        for (size_t s = 0; s < machineParams.size(); ++s)
            (*machineState)[s].store(juce::jlimit(0, int(slots[s].machines.size()) - 1,
                                                  int(std::lround(machineParams[s]->load(std::memory_order_relaxed)))));
    }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout(std::shared_ptr<MachineState> machines);
    static void convertOldParams(juce::XmlElement& xml);
    std::vector<std::atomic<float>*> machineParams;
    void triggerSlot(int slot, float velocity, const float* locks, float accent = 0.f, bool tie = false, const int8_t* chord = nullptr);
    void pushParams(drums::DrumKit& k, const seq::Engine& e);   // knobs and settings into a kit
    void recordBlock(const float* L, const float* R, int n, bool running, double ppq0, double pps);
    void readInput(const juce::AudioBuffer<float>& in, int n);   // audio thread: into inBuf, the meter and the Catch memory
    void finishResample();   // message thread
    // A finished take (recording or catch): trim, tidy, level, find its note, keep a copy, load it (undoable).
    void installTake(std::vector<float> data, int target, const juce::String& what, bool tidy, int beats);

    struct Recorder {
        std::vector<float> buf;
        std::atomic<int> state { 0 };
        std::atomic<int> written { 0 };
        std::atomic<bool> stopNow { false };
        int target = 0, source = -1, length = 0;
        double quarters = 4.0;
        RecordOptions opts;
        // audio thread
        float thr = 0.01f;          // threshold, linear
        int silenceFrames = 0, quietRun = 0;
        bool startedOnBar = false;
        std::vector<float> pre;     // a moment from just before a take starts on sound
        int preWrite = 0, preFilled = 0;
        juce::String message;
    } rec;
    // the audio input: settings (message thread writes), the signal (audio thread)
    std::atomic<int> inChannels { InBoth };
    std::atomic<float> inGainDb { 0.f };
    std::atomic<bool> inMonitor { false }, inLowCut { false };
    std::atomic<bool> inputLive { false };
    std::atomic<float> inputPeak { 0.f };
    std::vector<float> inBuf;                  // this block's input, mono, after gain and filters
    float inGain = 1.f;                        // smoothed
    struct HighPass { float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        void set(double hz, double sr) {   // 2nd-order Butterworth
            const double w = std::tan(juce::MathConstants<double>::pi * hz / sr), q = std::sqrt(2.0), n = 1.0 / (1.0 + q * w + w * w);
            b0 = float(n); b1 = float(-2.0 * n); b2 = float(n); a1 = float(2.0 * (w * w - 1.0) * n); a2 = float((1.0 - q * w + w * w) * n); }
        float process(float x) { const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; }
        void reset() { x1 = x2 = y1 = y2 = 0.f; } };
    HighPass dcBlock, lowCut;
    // the last 30 s of input, for Catch
    std::vector<float> inRing;
    std::atomic<juce::int64> inRingWritten { 0 };   // frames ever written (position = written % size)
    std::vector<float> tapL, tapR;   // one track's own sound, for resampling it
    struct BounceJob : juce::Thread {
        BounceJob(DrumSynthProcessor& o, BounceSpec s, juce::File f) : juce::Thread("DrumSynth bounce"), owner(o), spec(s), file(std::move(f)) {}
        void run() override {
            frames = owner.renderBounce(spec, file, &progress, [this] { return threadShouldExit(); }, message);
            finished.store(true);
        }
        DrumSynthProcessor& owner;
        BounceSpec spec;
        juce::File file;
        std::atomic<float> progress { 0.f };
        std::atomic<bool> finished { false };
        int64_t frames = -1;
        juce::String message;
    };
    std::unique_ptr<BounceJob> bounceJob;

    struct Poller : juce::Timer {
        std::function<void()> fn;
        void timerCallback() override { fn(); }
    } recPoller;
    std::atomic<double> pendingJump { -1.0 };
    std::atomic<uint32_t> inputWantedAt { 0 };   // see noteInputWanted()

    // kind: a hit (the sequencer, pads, MIDI keys), or a keyboard note on or off
    // for a track whose machine plays notes. A MIDI hit carries its key (note).
    enum HitKind { HitDrum, HitKeyOn, HitKeyOff, HitRelease };
    void playKeyHit(int slot, int note, float vel);
    struct UiKey { int slot = 0, note = 0; float vel = 0.f; bool down = false; };
    juce::AbstractFifo uiKeyFifo { 64 };
    std::array<UiKey, 64> uiKeys;
    juce::AbstractFifo entryFifo { 64 };
    std::array<KeyEntry, 64> entries;
    std::atomic<bool> keyEntryOn { false };
    std::atomic<int> keyRootA { 0 }, keyScaleA { 0 };
    void pushEntry(int slot, int note, float vel, int offset, int n);
    std::atomic<bool> midiAuto { false }, midiOmni { false };
    std::atomic<int> midiKeys { 0 }, midiLastNote { 60 };
    std::array<std::array<int8_t, 128>, 16> midiHeldSlot = [] { std::array<std::array<int8_t, 128>, 16> a; for (auto& c : a) c.fill(-1); return a; }();   // audio thread
    std::atomic<int> midiSelected { 0 };
    std::array<juce::String, MaxSlots> customNames;
    struct Hit { int offset; int slot; float vel; bool locked; std::array<float, seq::MaxParams> locks; bool accent = false;
                 int kind = HitDrum; int note = 0; bool tie = false;
                 std::array<int8_t, drums::MaxStepChord> chord {}; };   // the step's own chord (v0.29)

    void setSeed(uint32_t s) { seed.store(s); seedPending.store(true); apvts.state.setProperty("unitSeed", juce::int64(s), nullptr); }

    drums::DrumKit kit;
    SampleBank sampleBank;
    WaveBank waveBank;
    std::unique_ptr<UndoHistory> undoHistory;   // made last in the constructor, once every parameter exists
    seq::Engine seqEngine;
    juce::SpinLock seqLock;
    juce::CriticalSection editLock;   // see editSequencer()
    std::vector<seq::Event> events;
    std::vector<Hit> pending;

    std::vector<std::vector<std::atomic<float>*>> slotParams;
    std::vector<std::vector<std::atomic<float>*>> arpParams;    // per track: the arp's settings (utility tracks; empty elsewhere)
    std::vector<std::vector<std::atomic<float>*>> bassParams;   // per track: the OTA Bass's settings (utility tracks)
    std::vector<std::vector<std::atomic<float>*>> eqParams;     // per track: its EQ (v0.26)
    std::vector<std::atomic<float>*> faderParams;              // per track: its mixer fader (v0.26)
    std::atomic<float>* masterParam = nullptr;
    std::atomic<float>* tempoParam = nullptr;
    std::atomic<float>* fillParam = nullptr;
    std::atomic<float>* accentParam = nullptr;
    juce::File currentProject;
    juce::uint64 savedHash = 0;
        std::atomic<uint32_t> seed { 0 };
    std::atomic<bool> seedPending { false };
    std::vector<std::atomic<float>*> fxParamPtrs, performPtrs;
    std::atomic<float> compGr { 0.f };
    std::atomic<float> limGr { 0.f }, limIn { -120.f };
    drums::LoudnessMeter meter;   // the main output (audio thread)
    std::atomic<float> lufsM { -200.f }, lufsS { -200.f }, lufsI { -200.f }, tpMax { -200.f };
    std::atomic<bool> loudnessReset { false };
    // the separate outputs' delay, matching the limiter's lookahead on the main mix
    struct AuxDelay {
        std::vector<float> l, r; int len = 0, pos = 0;
        void process(float* L, float* R, int n) {
            if (len <= 0) return;
            for (int i = 0; i < n; ++i) {
                const float a = l[size_t(pos)], b = r[size_t(pos)];
                l[size_t(pos)] = L[i]; r[size_t(pos)] = R[i];
                L[i] = a; R[i] = b;
                if (++pos >= len) pos = 0;
            }
        }
    };
    std::array<AuxDelay, MaxSlots> auxDelay;
    std::array<std::atomic<float>, MaxSlots> lfoOut {}, lfoPos {}, lfo2Out {}, lfo2Pos {};
    struct ArpShow { std::array<std::atomic<int>, 16> keys {}; std::atomic<int> nKeys { 0 }, step { -1 }, lastNote { -1 }, played { 0 }; };
    std::array<ArpShow, MaxSlots> arpShow {};
    std::array<std::atomic<float>, 2> peak {};
    std::atomic<float> tempoNow { 120.f }, supply { 1.f };
    std::array<std::atomic<float>, MaxSlots> pendingAudition {};
    std::array<std::atomic<bool>, MaxSlots> pendingRelease {};
    int lastSongRowSeen = -1;   // to notice the song ending
    std::array<std::atomic<uint32_t>, MaxSlots> hits {};

    double sampleRate = 48000.0;
    std::atomic<bool> internalPlay { false };
    std::atomic<int> transport { Stopped };
    double internalPpq = 0.0;
    bool wasRunning = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumSynthProcessor)
};

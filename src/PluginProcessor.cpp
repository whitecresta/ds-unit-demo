#include "PluginProcessor.h"
#include "AppInfo.h"
#include "DemoPattern.h"
#include "Migrate.h"
#include "PluginEditor.h"

using drums::kitSlots;

DrumSynthProcessor::DrumSynthProcessor()
    : AudioProcessor(makeBuses()),
      apvts(*this, nullptr, "DrumSynth", createLayout(machineState))   // (the saved state's tag: keep it, whatever the product is called)
{
    jassert(kitSlots().size() <= MaxSlots);
    for ([[maybe_unused]] const auto& slot : kitSlots()) jassert(slot.params.size() <= size_t(seq::MaxParams));   // locks must fit
    for (const auto& slot : kitSlots()) {
        std::vector<std::atomic<float>*> ptrs;
        for (const auto& spec : slot.params)
            ptrs.push_back(apvts.getRawParameterValue(paramId(slot, spec)));
        slotParams.push_back(std::move(ptrs));
        machineParams.push_back(apvts.getRawParameterValue(machineId(slot)));
        std::vector<std::atomic<float>*> arp;   // the arpeggiator (every track since v0.27)
        for (const auto& spec : drums::arpParams()) arp.push_back(apvts.getRawParameterValue(arpId(slot, spec)));
        arpParams.push_back(std::move(arp));
        std::vector<std::atomic<float>*> bass;  // the keyboard machines' settings
        for (const auto& spec : drums::bassParams()) bass.push_back(apvts.getRawParameterValue(arpId(slot, spec)));
        bassParams.push_back(std::move(bass));
        std::vector<std::atomic<float>*> eq;    // the track's EQ (v0.26)
        for (const auto& spec : drums::eqParams()) eq.push_back(apvts.getRawParameterValue(arpId(slot, spec)));
        eqParams.push_back(std::move(eq));
        faderParams.push_back(apvts.getRawParameterValue(arpId(slot, drums::mixerParams()[0])));   // its mixer fader
    }
    masterParam = apvts.getRawParameterValue(masterId);
    tempoParam = apvts.getRawParameterValue(tempoId);
    fillParam = apvts.getRawParameterValue(fillId);
    accentParam = apvts.getRawParameterValue(accentId);
    for (const auto& spec : drums::fxParams()) fxParamPtrs.push_back(apvts.getRawParameterValue(spec.id));
    for (const auto& spec : drums::performParams()) performPtrs.push_back(apvts.getRawParameterValue(spec.id));
    for (auto& p : pendingAudition) p.store(-1.f);
    for (auto& p : pendingRelease) p.store(false);
    for (auto& h : hits) h.store(0);

    // every new instance is its own "unit", with its own component tolerances
    setSeed(uint32_t(juce::Random::getSystemRandom().nextInt64() & 0xFFFFFFFF) | 1u);
    kit.setUnitSeed(seed.load());

    seqEngine.setNumTracks(int(kitSlots().size()));
    demo::load(seqEngine.state().patterns[0]);
    events.reserve(4096);
    pending.reserve(4096);
    setInputSettings(InputSettings());   // the audio input's settings are part of every project (v0.32)
    undoHistory = std::make_unique<UndoHistory>(*this);
    // time stretching follows each Sample machine's Tune and Fine knobs
    sampleBank.tuneFor = [this](int s) -> float {
        if (s < 0 || s >= int(slotParams.size())) return 0.f;
        const auto& def = kitSlots()[size_t(s)];
        const int m = juce::jlimit(0, int(def.machines.size()) - 1, int(std::lround(machineParams[size_t(s)]->load(std::memory_order_relaxed))));
        if (def.machines[size_t(m)].type != drums::CoreType::Sample) return 0.f;
        const auto* tune = drums::machineSpec(def, m, drums::SampleCore::Tune);
        const auto* fine = drums::machineSpec(def, m, drums::SampleCore::Fine);
        if (tune == nullptr || fine == nullptr) return 0.f;
        return drums::machineToReal(*tune, slotParams[size_t(s)][drums::SampleCore::Tune]->load(std::memory_order_relaxed))
             + drums::machineToReal(*fine, slotParams[size_t(s)][drums::SampleCore::Fine]->load(std::memory_order_relaxed)) / 100.f;
    };
    recPoller.fn = [this] { pollResample(); };
    recPoller.startTimer(60);
    savedHash = stateHash();
}

juce::AudioProcessorValueTreeState::ParameterLayout DrumSynthProcessor::createLayout(std::shared_ptr<MachineState> machines)
{
    for (auto& m : *machines) m.store(0);
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    juce::NormalisableRange<float> masterRange(-60.f, 6.f);
    masterRange.setSkewForCentre(-12.f);
    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { masterId, 1 }, "Master", masterRange, -3.f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
            return v <= -59.9f ? juce::String("-inf dB") : juce::String(v, 1) + " dB"; })));

    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { tempoId, 1 }, "Tempo (when no DAW tempo)",
        juce::NormalisableRange<float>(40.f, 300.f, 0.1f), 120.f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
            return juce::String(v, 1) + " BPM"; })));

    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { fillId, 1 }, "Fill", false));

    layout.add(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { accentId, 1 }, "Accent", juce::NormalisableRange<float>(0.f, 1.f), 0.5f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction([](float v, int) {
            return "Accent " + juce::String(int(std::lround(v * 100.f))) + "%"; })));

    {
        auto group = std::make_unique<juce::AudioProcessorParameterGroup>("fx", "Effects", " | ");
        for (const auto& spec : drums::fxParams()) {
            juce::NormalisableRange<float> range(spec.min, spec.max, spec.step);
            if (spec.centre > spec.min && spec.centre < spec.max)
                range.setSkewForCentre(spec.centre);
            const drums::ParamSpec specCopy = spec;
            const juce::String prefix = spec.id.rfind("dly", 0) == 0 ? "Delay " : spec.id.rfind("rev", 0) == 0 ? "Reverb "
                                      : spec.id.rfind("cho", 0) == 0 ? "Chorus " : spec.id.rfind("cmp", 0) == 0 ? "Compressor "
                                      : spec.id.rfind("gate", 0) == 0 ? "Gated Reverb " : spec.id.rfind("tape", 0) == 0 ? "Tape "
                                      : spec.id.rfind("meq", 0) == 0 ? "Master EQ " : "";
            group->addChild(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID { spec.id, 1 }, prefix + spec.name, range, spec.def,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                    [specCopy](float v, int) { return juce::String(drums::formatValue(specCopy, v)); })));
        }
        layout.add(std::move(group));
    }
    {   // Perform: macro knobs that move the whole kit (v0.19)
        auto group = std::make_unique<juce::AudioProcessorParameterGroup>("perform", "Perform", " | ");
        for (const auto& spec : drums::performParams()) {
            const drums::ParamSpec specCopy = spec;
            group->addChild(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID { spec.id, 1 }, "Perform " + spec.name, juce::NormalisableRange<float>(spec.min, spec.max), spec.def,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                    [specCopy](float v, int) { return juce::String(drums::formatValue(specCopy, v)); })));
        }
        layout.add(std::move(group));
    }

    const auto& slots = kitSlots();
    for (size_t si = 0; si < slots.size(); ++si) {
        const auto& slot = slots[si];
        const juce::String label = paramLabel(int(si));
        auto group = std::make_unique<juce::AudioProcessorParameterGroup>(slot.id, label, " | ");
        juce::StringArray machineNames;
        for (const auto& m : slot.machines) machineNames.add(m.name);
        // room for machines to come (v0.31): the list's length never changes, so a DAW's
        // automation of Machine keeps pointing at the same machines as more are added
        while (machineNames.size() < drums::kReservedMachines) machineNames.add("(none yet)");
        group->addChild(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID { machineId(slot), 1 }, label + " Machine", machineNames, 0));
        const drums::SlotDef* def = &slot;
        for (size_t i = 0; i < slot.params.size(); ++i) {
            const auto& spec = slot.params[i];
            juce::NormalisableRange<float> range(spec.min, spec.max, spec.step);
            if (spec.centre > spec.min && spec.centre < spec.max)
                range.setSkewForCentre(spec.centre);
            const int idx = int(i);
            std::function<juce::String(float, int)> text;
            if (idx < drums::NumMachineParams)          // machine knob: real units for the current machine
                text = [machines, def, si, idx](float v, int) {
                    return juce::String(drums::knobText(*def, (*machines)[si].load(), idx, v)); };
            else if (spec.id.rfind("lfo", 0) == 0 && spec.id.find("_dest") != std::string::npos) {   // an LFO destination: the current machine's knob names
                const int lfo = spec.id.rfind("lfo2_", 0) == 0 ? 1 : 0;
                text = [machines, def, si, lfo](float v, int) {
                    const int t = drums::lfoTarget(lfo, v);
                    if (t == drums::LfoTargetSpeed) return juce::String("LFO 1 Speed");
                    if (t == drums::LfoTargetDepth) return juce::String("LFO 1 Depth");
                    return t < 0 ? juce::String("None") : juce::String(drums::knobName(*def, (*machines)[si].load(), t)); };
            }
            else {
                const drums::ParamSpec specCopy = spec;
                text = [specCopy](float v, int) { return juce::String(drums::formatValue(specCopy, v)); };
            }
            group->addChild(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID { paramId(slot, spec), 1 },
                label + (spec.id.rfind("lfo2_", 0) == 0 ? " LFO 2 " : spec.id.rfind("lfo_", 0) == 0 ? " LFO 1 " : " ") + spec.name,
                range, spec.def,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction(text)));
        }
        {   // the arpeggiator (v0.20) and the keyboard machines' settings (v0.21), on every track since v0.27
            for (const auto& spec : [] { auto v = drums::arpParams(); for (const auto& b : drums::bassParams()) v.push_back(b); return v; }()) {
                const drums::ParamSpec specCopy = spec;
                group->addChild(std::make_unique<juce::AudioParameterFloat>(
                    juce::ParameterID { arpId(slot, spec), 1 },
                    label + (spec.id.rfind("arp_", 0) == 0 ? " Arp " : spec.id.rfind("fm_", 0) == 0 ? " FM " : spec.id.rfind("poly_", 0) == 0 ? " Poly " : spec.id.rfind("wave_", 0) == 0 ? " Wave " : " Bass ") + spec.name,
                    juce::NormalisableRange<float>(spec.min, drums::reservedMax(spec), spec.step), spec.def,
                    juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                        [specCopy](float v, int) { return juce::String(drums::formatValue(specCopy, v)); })));
            }
        }
        for (const auto& spec : drums::mixerParams()) {   // its mixer fader (v0.26)
            juce::NormalisableRange<float> range(spec.min, spec.max, 0.f);
            range.setSkewForCentre(spec.centre);
            const drums::ParamSpec specCopy = spec;
            group->addChild(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID { arpId(slot, spec), 1 }, label + " " + spec.name, range, spec.def,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                    [specCopy](float v, int) { return juce::String(drums::formatValue(specCopy, v)); })));
        }
        for (const auto& spec : drums::eqParams()) {   // the track's EQ (v0.26)
            juce::NormalisableRange<float> range(spec.min, spec.max, spec.step);
            if (spec.centre > spec.min && spec.centre < spec.max) range.setSkewForCentre(spec.centre);
            const drums::ParamSpec specCopy = spec;
            group->addChild(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID { arpId(slot, spec), 1 }, label + " EQ " + spec.name, range, spec.def,
                juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                    [specCopy](float v, int) { return juce::String(drums::formatValue(specCopy, v)); })));
        }
        layout.add(std::move(group));
    }
    return layout;
}

// The main stereo output, plus one optional stereo output per track (off
// until the DAW switches it on). A track with its own output switched on
// leaves the main mix. One input (v0.32), for recording into a Sample track:
// a side-chain that a DAW switches on when you route audio to it, and on from
// the start in the standalone app, where it's the audio interface's input.
juce::AudioProcessor::BusesProperties DrumSynthProcessor::makeBuses()
{
    const bool app = juce::PluginHostType::getPluginLoadedAs() == juce::AudioProcessor::wrapperType_Standalone;
    auto b = BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), app)
                              .withOutput("Main", juce::AudioChannelSet::stereo(), true);
    for (int t = 0; t < int(drums::kitSlots().size()); ++t)
        b = b.withOutput(paramLabel(t), juce::AudioChannelSet::stereo(), false);
    return b;
}

bool DrumSynthProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
    for (int i = 1; i < layouts.outputBuses.size(); ++i) {
        const auto& set = layouts.outputBuses.getReference(i);
        if (!set.isDisabled() && set != juce::AudioChannelSet::stereo()) return false;
    }
    for (const auto& in : layouts.inputBuses)   // the input: off, mono or stereo
        if (!in.isDisabled() && in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo()) return false;
    return layouts.inputBuses.size() <= 1;
}

void DrumSynthProcessor::prepareToPlay(double sr, int block)
{
    sampleRate = sr;
    tapL.assign(size_t(juce::jmax(block, 8192)), 0.f);
    tapR.assign(size_t(juce::jmax(block, 8192)), 0.f);
    kit.setUnitSeed(seed.load());
    kit.prepare(sr);
    seedPending.store(false);
    // the voices' oversampling filter (about 0.3 ms) and the limiter's lookahead (1.5 ms)
    setLatencySamples(drums::Voice<drums::BodyCore>::latencySamples(sr) + kit.limiterLatency());
    // separate outputs skip the limiter: they wait as long as the main mix does, so they line up
    meter.prepare(sr);
    for (auto& d : auxDelay) { d.len = kit.limiterLatency(); d.l.assign(size_t(d.len), 0.f); d.r.assign(size_t(d.len), 0.f); d.pos = 0; }
    // the audio input: a block's worth, its filters, and 30 s for Catch (only when there's an input)
    inBuf.assign(size_t(juce::jmax(block, 8192)), 0.f);
    dcBlock.set(8.0, sr); lowCut.set(40.0, sr); dcBlock.reset(); lowCut.reset();
    const bool hasInput = getBusCount(true) > 0 && getBus(true, 0)->isEnabled();
    inRing.assign(hasInput ? size_t(SampleBank::MaxSeconds * sr) : 0, 0.f);
    inRingWritten.store(0);
    inGain = juce::Decibels::decibelsToGain(inGainDb.load());
}

void DrumSynthProcessor::selectPattern(int p)
{
    if (p < 0 || p >= seq::NumPatterns) return;
    const juce::SpinLock::ScopedLockType lock(seqLock);
    if (transport.load() != Stopped) seqEngine.queued.store(p == seqEngine.current.load() ? -1 : p);
    else { seqEngine.current.store(p); seqEngine.queued.store(-1); }
}

void DrumSynthProcessor::newUnit()
{
    setSeed(uint32_t(juce::Random::getSystemRandom().nextInt64() & 0xFFFFFFFF) | 1u);
}

// A track's name for the DAW's parameter and output lists, which can't follow
// its sound: "1 Kick" for tracks 1 to 11, "Track 12" to "Track 16".
juce::String DrumSynthProcessor::paramLabel(int t)
{
    const auto& d = drums::kitSlots()[size_t(t)];
    return d.utility ? "Track " + juce::String(t + 1) : juce::String(t + 1) + " " + juce::String(d.name);
}

// MIDI in (v0.27): track N on channel N. With Auto on, channel 16 plays
// whichever track is selected instead.
int DrumSynthProcessor::slotForChannel(int channel) const
{
    if (channel < 1 || channel > 16) return -1;
    if (midiOmni.load(std::memory_order_relaxed)) return juce::jlimit(0, kit.numSlots() - 1, midiSelected.load(std::memory_order_relaxed));
    if (channel > kit.numSlots()) return -1;
    if (channel == 16 && midiAuto.load(std::memory_order_relaxed)) return juce::jlimit(0, kit.numSlots() - 1, midiSelected.load(std::memory_order_relaxed));
    return channel - 1;
}

// A key on a track whose machine isn't a keyboard one: a Sample machine plays
// the key (its root note, C3 unless set, as recorded), any other machine just hits.
void DrumSynthProcessor::playKeyHit(int slot, int note, float vel)
{
    const auto& def = drums::kitSlots()[size_t(slot)];
    const int m = kit.machine(slot);
    const int root = sampleBank.root(slot);
    if (note == root || !drums::isSampleMachine(def, m)) { triggerSlot(slot, vel, nullptr, 0.f); return; }
    std::array<float, seq::MaxParams> locks;
    locks.fill(drums::kUnlocked);
    if (const auto* sp = drums::machineSpec(def, m, drums::SampleCore::Tune)) {
        const float now = drums::machineToReal(*sp, slotParams[size_t(slot)][drums::SampleCore::Tune]->load(std::memory_order_relaxed));
        locks[drums::SampleCore::Tune] = drums::machineToNorm(*sp, juce::jlimit(sp->min, sp->max, now + float(note - root)));
    }
    triggerSlot(slot, vel, locks.data(), 0.f);
}

// A MIDI key on the selected track, for the editor to write into the steps,
// with the track's playhead position at the key, in steps (for live recording; -1000 when stopped).
void DrumSynthProcessor::pushEntry(int slot, int note, float vel, int offset, int n)
{
    if (!keyEntryOn.load(std::memory_order_relaxed) || slot != midiSelected.load(std::memory_order_relaxed)) return;
    float pos = seqEngine.playPos[size_t(slot)].load(std::memory_order_relaxed);
    if (pos < 0.f) pos = -1000.f;   // stopped
    else pos -= float(n - offset) * seqEngine.stepsPerSample[size_t(slot)].load(std::memory_order_relaxed);   // playPos is at the block's end
    int a, an, b, bn;
    entryFifo.prepareToWrite(1, a, an, b, bn);
    if (an > 0) { entries[size_t(a)] = { slot, note, vel, pos }; entryFifo.finishedWrite(1); }
}

void DrumSynthProcessor::setMidiAuto(bool on)
{
    midiAuto.store(on);
    apvts.state.setProperty("midiAuto", on, nullptr);
}

// The track's name on screen: its own name if it was given one, otherwise its
// number and what it plays ("1 Kick", "12 Bass", "13 vox_ah" for a sample).
juce::String DrumSynthProcessor::trackName(int t) const
{
    if (t < 0 || t >= kit.numSlots()) return {};
    if (customNames[size_t(t)].isNotEmpty()) return juce::String(t + 1) + " " + customNames[size_t(t)];
    const auto& def = drums::kitSlots()[size_t(t)];
    const int m = juce::jlimit(0, int(def.machines.size()) - 1, (*machineState)[size_t(t)].load());
    juce::String sound = drums::soundName(def, m);
    if (drums::isSampleMachine(def, m)) {
        const auto n = sampleBank.info(t).name;
        if (n.isNotEmpty()) sound = juce::File::createFileWithoutCheckingPath(n).getFileNameWithoutExtension();
    }
    return juce::String(t + 1) + " " + sound;
}

void DrumSynthProcessor::setCustomName(int t, const juce::String& name)
{
    if (t < 0 || t >= kit.numSlots()) return;
    customNames[size_t(t)] = name.trim().substring(0, 24);
    apvts.state.setProperty("trackName" + juce::String(t + 1), customNames[size_t(t)], nullptr);
}

void DrumSynthProcessor::triggerSlot(int slot, float velocity, const float* locks, float accent, bool tie, const int8_t* chord)
{
    if (slot < 0) return;
    kit.trigger(slot, velocity, locks, accent, tie && kit.playsNotes(slot), false, chord);   // a tie plays legato on a keyboard machine
    hits[size_t(slot)].fetch_add(1, std::memory_order_relaxed);
}

// Every knob, machine and setting into a kit (the live one, or a bounce's), once per block.
void DrumSynthProcessor::pushParams(drums::DrumKit& k, const seq::Engine& e)
{
    k.setSnareAudible(e.state().audible(1));   // a muted snare doesn't buzz either
    for (int t = 0; t < int(drums::kitSlots().size()); ++t) k.setAudible(t, e.state().audible(t));   // Mute and Solo act at once
    syncMachines();
    for (size_t s = 0; s < machineParams.size(); ++s) k.setMachine(int(s), (*machineState)[s].load(std::memory_order_relaxed));
    for (size_t s = 0; s < slotParams.size(); ++s) {
        float* v = k.slotValues(int(s));
        for (size_t i = 0; i < slotParams[s].size(); ++i) v[i] = slotParams[s][i]->load(std::memory_order_relaxed);
        if (arpParams[s].size() == size_t(drums::NumArpParams)) {
            float* a = k.arpValues(int(s));
            for (size_t i = 0; i < arpParams[s].size(); ++i) a[i] = arpParams[s][i]->load(std::memory_order_relaxed);
        }
        if (bassParams[s].size() == size_t(drums::NumBassParams)) {
            float* b = k.bassValues(int(s));
            for (size_t i = 0; i < bassParams[s].size(); ++i) b[i] = bassParams[s][i]->load(std::memory_order_relaxed);
        }
        float* q = k.eqValues(int(s));
        for (size_t i = 0; i < eqParams[s].size(); ++i) q[i] = eqParams[s][i]->load(std::memory_order_relaxed);
        k.setFader(int(s), faderParams[s]->load(std::memory_order_relaxed));
    }
    k.setSwing(e.state().patterns[size_t(juce::jlimit(0, seq::NumPatterns - 1, e.current.load()))].swing);
    k.setKey(keyRootA.load(std::memory_order_relaxed), keyScaleA.load(std::memory_order_relaxed));
    k.setMasterDb(masterParam->load(std::memory_order_relaxed));
    float* fx = k.fxValues();
    for (size_t i = 0; i < fxParamPtrs.size(); ++i) fx[i] = fxParamPtrs[i]->load(std::memory_order_relaxed);
    float* perf = k.performValues();
    for (size_t i = 0; i < performPtrs.size(); ++i) perf[i] = performPtrs[i]->load(std::memory_order_relaxed);
}

void DrumSynthProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    // The audio input (v0.32) shares the buffer with the outputs: take it before clearing.
    // Only an input the host has switched on counts (an unrouted side-chain can hold old output).
    const bool haveIn = getTotalNumInputChannels() > 0 && getBusCount(true) > 0 && getBus(true, 0)->isEnabled()
                        && n > 0 && n <= int(inBuf.size());
    if (haveIn) readInput(getBusBuffer(buffer, true, 0), n);
    else { inputLive.store(false, std::memory_order_relaxed); if (n > 0 && n <= int(inBuf.size())) std::fill(inBuf.begin(), inBuf.begin() + n, 0.f); }
    buffer.clear();
    if (buffer.getNumChannels() < 2 || n <= 0) return;

    // Knob values, machines and samples into the engine, once per block.
    sampleBank.setTempoHint(currentTempo());
    sampleBank.pull(kit);
    waveBank.pull(kit);
    pushParams(kit, seqEngine);
    if (seedPending.exchange(false)) kit.setUnitSeed(seed.load());

    // ---- where are we in time? -------------------------------------------
    bool hostRunning = false;
    double hostPpq = 0.0, bpm = tempoParam->load();
    if (auto* ph = getPlayHead())
        if (const auto pos = ph->getPosition()) {
            if (const auto b = pos->getBpm()) if (*b > 1.0) bpm = *b;
            if (pos->getIsPlaying())
                if (const auto p = pos->getPpqPosition()) { hostRunning = true; hostPpq = *p; }
        }
    const double jump = pendingJump.exchange(-1.0);
    if (hostRunning) internalPlay.store(false);
    else if (jump >= 0.0) internalPlay.store(true);
    const bool internal = !hostRunning && internalPlay.load();
    const bool running = hostRunning || internal;
    bool restart = false;
    if (internal && !wasRunning) internalPpq = jump >= 0.0 ? jump : 0.0;
    else if (internal && jump >= 0.0) { internalPpq = jump; restart = true; }
    const double ppqPerSample = bpm / 60.0 / sampleRate;
    kit.setTempo(bpm);   // delay sync
    const double ppq0 = hostRunning ? hostPpq : internalPpq;
    transport.store(hostRunning ? Host : (internal ? Internal : Stopped));

    // ---- collect hits: sequencer, pad auditions, MIDI input ---------------
    pending.clear();
    {
        const juce::SpinLock::ScopedLockType lock(seqLock);
        seqEngine.fill.store(fillParam->load() > 0.5f);
        if (running && (!wasRunning || restart)) seqEngine.start(ppq0);
        if (!running && wasRunning) { seqEngine.stop(); kit.stopAll(); }   // stop means silence: nothing plays out
        events.clear();
        if (running) seqEngine.process(ppq0, ppqPerSample, n, events);
        // the end of a song that doesn't loop: loops held at Inf decay rather than drone on
        const int songRowNow = running && seqEngine.songActive() ? seqEngine.songRow.load() : -1;
        if (lastSongRowSeen >= 0 && songRowNow < 0 && running) kit.endHolds();
        lastSongRowSeen = songRowNow;
        for (const auto& e : events) {
            Hit h { e.offset, e.track, e.vel, false, {}, e.accent };
            h.tie = e.step && e.step->tie();
            if (e.step) for (int c = 0; c < drums::MaxStepChord; ++c) h.chord[size_t(c)] = e.step->chord[c];
            if (e.step && e.step->hasLocks()) {
                h.locked = true;
                std::copy(std::begin(e.step->locks), std::end(e.step->locks), h.locks.begin());
            }
            if (pending.size() < pending.capacity()) pending.push_back(h);
        }
    }
    wasRunning = running;
    if (internal) internalPpq += ppqPerSample * n;

    for (int s = 0; s < kit.numSlots(); ++s) {
        const float v = pendingAudition[size_t(s)].exchange(-1.f);
        if (v > 0.f && pending.size() < pending.capacity()) pending.push_back({ 0, s, v, false, {} });
    }
    for (int s = 0; s < kit.numSlots(); ++s)
        if (pendingRelease[size_t(s)].exchange(false) && pending.size() < pending.capacity()) {
            Hit h { 0, s, 0.f, false, {} }; h.kind = HitRelease; pending.push_back(h);
        }
    // a key, from MIDI or the editor: a keyboard machine plays it as a note
    // (legato, chords, the arp); a sample follows it (C3 as recorded); any
    // other machine just hits
    auto key = [&](int t, int slot, int note, float vel, bool down) {
        if (slot < 0 || slot >= kit.numSlots() || pending.size() >= pending.capacity()) return;
        Hit h { t, slot, vel, false, {} };
        h.note = note;
        if (kit.playsNotes(slot)) h.kind = down ? HitKeyOn : HitKeyOff;
        else if (!down) { h.kind = HitRelease; h.note = 0; }   // a looping sample held at Inf decays when its note ends
        pending.push_back(h);
    };
    {
        int a, an, b, bn;
        const int ready = uiKeyFifo.getNumReady();
        uiKeyFifo.prepareToRead(ready, a, an, b, bn);
        for (int i = 0; i < an; ++i) { const auto& k = uiKeys[size_t(a + i)]; key(0, k.slot, k.note, k.vel, k.down); }
        for (int i = 0; i < bn; ++i) { const auto& k = uiKeys[size_t(b + i)]; key(0, k.slot, k.note, k.vel, k.down); }
        uiKeyFifo.finishedRead(an + bn);
    }
    for (const auto meta : midi) {
        const auto msg = meta.getMessage();
        const int t = juce::jlimit(0, n - 1, meta.samplePosition);
        int slot = (msg.isNoteOn() || msg.isNoteOff()) ? slotForChannel(msg.getChannel()) : -1;
        if (msg.isNoteOn() || msg.isNoteOff()) {
            // a key is let go on the track it went down on, even if another track was selected since (v0.39)
            auto& held = midiHeldSlot[size_t(juce::jlimit(1, 16, msg.getChannel()) - 1)][size_t(msg.getNoteNumber() & 127)];
            if (msg.isNoteOn()) held = int8_t(slot);
            else { if (held >= 0) slot = held; held = -1; }
        }
        if (msg.isNoteOn()) { midiLastNote.store(msg.getNoteNumber(), std::memory_order_relaxed); midiKeys.fetch_add(1, std::memory_order_relaxed); }
        if (slot >= 0) {
            key(t, slot, msg.getNoteNumber(), msg.getFloatVelocity(), msg.isNoteOn());
            pushEntry(slot, msg.getNoteNumber(), msg.isNoteOn() ? juce::jmax(0.01f, msg.getFloatVelocity()) : 0.f, t, n);   // vel 0: let go
        } else if (msg.isChannelPressure()) {   // aftertouch on every key (Poly's Swell, v0.30)
            kit.pressure(slotForChannel(msg.getChannel()), -1, float(msg.getChannelPressureValue()) / 127.f);
        } else if (msg.isAftertouch()) {        // one key's pressure (polyphonic aftertouch, MPE-style keyboards)
            kit.pressure(slotForChannel(msg.getChannel()), msg.getNoteNumber(), float(msg.getAfterTouchValue()) / 127.f);
        } else if (msg.isPitchWheel()) {
            kit.pitchBend(slotForChannel(msg.getChannel()), float(msg.getPitchWheelValue() - 8192) / 8192.f);
        } else if (msg.isAllSoundOff() || msg.isAllNotesOff()) {
            kit.stopAll();
        } else if (msg.isProgramChange()) {
            selectPattern(msg.getProgramChangeNumber() % seq::NumPatterns);
        }
    }
    // Insertion sort: stable like std::stable_sort, but stable_sort asks the
    // heap for a scratch buffer, which the audio thread must never do.
    for (size_t i = 1; i < pending.size(); ++i) {
        const Hit h = pending[i];
        size_t j = i;
        for (; j > 0 && pending[j - 1].offset > h.offset; --j) pending[j] = pending[j - 1];
        pending[j] = h;
    }

    // ---- render, splitting the block at every hit -------------------------
    float* L = buffer.getWritePointer(0);
    float* R = buffer.getWritePointer(1);
    const float accentAmount = accentParam->load(std::memory_order_relaxed);
    int pos = 0;
    // song position for the LFOs at the start of each rendered segment
    // tracks whose own output is switched on
    drums::DrumKit::Outs outs;
    bool anyOwn = false;
    const int recState = rec.state.load(std::memory_order_acquire);
    const bool tapping = (recState == int(RecState::Armed) || recState == int(RecState::Recording))
                         && rec.source >= 0 && n <= int(tapL.size());
    if (tapping) {
        std::fill(tapL.begin(), tapL.begin() + n, 0.f); std::fill(tapR.begin(), tapR.begin() + n, 0.f);
        outs.tap = rec.source; outs.tapL = tapL.data(); outs.tapR = tapR.data();
        anyOwn = true;
    }
    for (int s = 0; s < kit.numSlots() && s + 1 < getBusCount(false); ++s) {
        auto* bus = getBus(false, s + 1);
        if (bus == nullptr || !bus->isEnabled() || bus->getNumberOfChannels() < 2) continue;
        auto b = getBusBuffer(buffer, false, s + 1);
        outs.L[size_t(s)] = b.getWritePointer(0); outs.R[size_t(s)] = b.getWritePointer(1);
        anyOwn = true;
    }
    auto renderTo = [&](int upto) {
        kit.setTransport(running, ppq0 + ppqPerSample * pos, ppqPerSample);
        if (anyOwn) {
            drums::DrumKit::Outs seg = outs;
            for (size_t s = 0; s < seg.L.size(); ++s) if (seg.L[s]) { seg.L[s] += pos; seg.R[s] += pos; }
            if (seg.tapL) { seg.tapL += pos; seg.tapR += pos; }
            kit.render(L + pos, R + pos, upto - pos, &seg);
        } else {
            kit.render(L + pos, R + pos, upto - pos);
        }
        pos = upto;
    };
    for (const auto& h : pending) {
        if (h.offset > pos) renderTo(h.offset);
        if (h.kind == HitKeyOn) { kit.noteOn(h.slot, h.note, h.vel); hits[size_t(h.slot)].fetch_add(1, std::memory_order_relaxed); }
        else if (h.kind == HitKeyOff) kit.noteOff(h.slot, h.note);
        else if (h.kind == HitRelease) kit.releaseHold(h.slot);
        else if (h.note != 0 && !h.locked) playKeyHit(h.slot, h.note, h.vel);
        else triggerSlot(h.slot, h.vel, h.locked ? h.locks.data() : nullptr, h.accent ? accentAmount : 0.f, h.tie, h.chord.data());
    }
    if (pos < n) renderTo(n);
    for (int s = 0; s < kit.numSlots(); ++s)   // separate outputs: the limiter's delay, so they line up with the main mix
        if (s < int(outs.L.size()) && outs.L[size_t(s)] && s < int(auxDelay.size())) auxDelay[size_t(s)].process(outs.L[size_t(s)], outs.R[size_t(s)], n);
    if (recState == int(RecState::Armed) || recState == int(RecState::Recording)) {
        if (tapping) recordBlock(tapL.data(), tapR.data(), n, running, ppq0, ppqPerSample);
        else if (rec.source == InputSource) recordBlock(inBuf.data(), inBuf.data(), n, running, ppq0, ppqPerSample);
        else if (rec.source == -1) recordBlock(L, R, n, running, ppq0, ppqPerSample);
    }
    if (haveIn && inMonitor.load(std::memory_order_relaxed))   // hear the input (after recording, so it never records itself)
        for (int i = 0; i < n; ++i) { L[i] += inBuf[size_t(i)]; R[i] += inBuf[size_t(i)]; }
    for (int s = 0; s < kit.numSlots(); ++s) {
        lfoOut[size_t(s)].store(kit.lfoOutput(s), std::memory_order_relaxed);
        lfoPos[size_t(s)].store(kit.lfoPosition(s), std::memory_order_relaxed);
        lfo2Out[size_t(s)].store(kit.lfoOutput(s, 1), std::memory_order_relaxed);
        lfo2Pos[size_t(s)].store(kit.lfoPosition(s, 1), std::memory_order_relaxed);
        if (!kit.playsNotes(s)) continue;
        auto& a = arpShow[size_t(s)];
        int keys[16];
        const int nk = kit.arpKeys(s, keys, 16);
        for (int i = 0; i < nk; ++i) a.keys[size_t(i)].store(keys[i], std::memory_order_relaxed);
        a.nKeys.store(nk, std::memory_order_relaxed);
        a.step.store(kit.arpRunning(s) ? kit.arpStep(s) : -1, std::memory_order_relaxed);
        a.lastNote.store(kit.arpLastNote(s), std::memory_order_relaxed);
        a.played.store(kit.arpNotesPlayed(s), std::memory_order_relaxed);
    }
    for (int ch = 0; ch < 2; ++ch) {
        const float pk = buffer.getMagnitude(ch, 0, n);
        if (pk > peak[size_t(ch)].load(std::memory_order_relaxed)) peak[size_t(ch)].store(pk, std::memory_order_relaxed);
    }
    tempoNow.store(float(bpm), std::memory_order_relaxed);
    supply.store(kit.supplyGain(), std::memory_order_relaxed);
    compGr.store(kit.compressorReductionDb(), std::memory_order_relaxed);
    limGr.store(std::min(limGr.load(std::memory_order_relaxed), kit.takeLimiterReductionDb()), std::memory_order_relaxed);
    limIn.store(std::max(limIn.load(std::memory_order_relaxed), kit.takeLimiterInputPeakDb()), std::memory_order_relaxed);
    // the main output's loudness and true peak
    if (loudnessReset.exchange(false)) meter.reset();
    if (buffer.getNumChannels() >= 1)
        meter.process(buffer.getReadPointer(0), buffer.getNumChannels() > 1 ? buffer.getReadPointer(1) : nullptr, n);
    lufsM.store(float(meter.momentaryLufs())); lufsS.store(float(meter.shortTermLufs()));
    lufsI.store(float(meter.integratedLufs())); tpMax.store(meter.truePeakMaxDb());
    if (demo::on) demoPause.process(buffer, getSampleRate());   // every output, after the meters
}

juce::AudioProcessorEditor* DrumSynthProcessor::createEditor()
{
    return new DrumSynthEditor(*this);
}

// ---- saving with the DAW project --------------------------------------------
void DrumSynthProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    if (demo::on) return;   // the demo saves nothing with a DAW's project (or when the app closes)
    writeState(destData);
}

void DrumSynthProcessor::writeState(juce::MemoryBlock& destData)
{
    auto xml = apvts.copyState().createXml();
    if (!xml) return;

    // Copy the pattern data while no edit can happen, compress it outside. The
    // audio thread only reads it, so it never waits for this (2 MB) copy.
    auto copy = std::make_unique<seq::State>();
    auto song = std::make_unique<seq::Song>();
    int current = 0;
    {
        const juce::ScopedLock edit(editLock);
        *copy = seqEngine.state();
        *song = seqEngine.song();
        current = seqEngine.current.load();
    }
    juce::MemoryOutputStream compressed;
    {
        juce::GZIPCompressorOutputStream gz(compressed, 9);
        gz.write(copy.get(), sizeof(seq::State));
    }
    auto* el = xml->createNewChildElement("Sequencer");
    el->setAttribute("bytes", int(sizeof(seq::State)));
    el->setAttribute("pattern", current);
    el->setAttribute("data", compressed.getMemoryBlock().toBase64Encoding());
    {
        auto* s = xml->createNewChildElement("Song");
        s->setAttribute("enabled", song->enabled);
        s->setAttribute("loop", song->loop);
        for (int i = 0; i < song->numRows; ++i) {
            auto* r = s->createNewChildElement("Row");
            r->setAttribute("pattern", song->rows[i].pattern);
            r->setAttribute("repeats", song->rows[i].repeats);
            r->setAttribute("mutes", int(song->rows[i].mutes));
        }
    }
    sampleBank.writeState(*xml);
    waveBank.writeState(*xml);
    copyXmlToBinary(*xml, destData);
}

void DrumSynthProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (!xml || !xml->hasTagName(apvts.state.getType())) return;
    if (undoHistory) undoHistory->clear();   // a different project: nothing to undo into

    if (auto* el = xml->getChildByName("Sequencer")) {
        juce::MemoryBlock packed;
        const int bytes = el->getIntAttribute("bytes");
        if (packed.fromBase64Encoding(el->getStringAttribute("data"))) {
            juce::MemoryInputStream in(packed, false);
            juce::GZIPDecompressorInputStream gz(in);
            auto loaded = std::make_unique<seq::State>();
            bool ok = false;
            static_assert(sizeof(seq::legacy::StateV4) == sizeof(seq::legacy::StateV3), "v0.5 to v0.28 saves share one size");
            static_assert(sizeof(seq::legacy::StateV5) != sizeof(seq::legacy::StateV4) && sizeof(seq::legacy::StateV5) != sizeof(seq::State), "each save layout has its own size");
            if (bytes == int(sizeof(seq::State))) {   // v0.38 on
                ok = gz.read(loaded.get(), sizeof(seq::State)) == int(sizeof(seq::State));
                ok = ok && loaded->magic == seq::State::kMagic;
            } else if (bytes == int(sizeof(seq::legacy::StateV5))) {
                // v0.29 to v0.37: 32 params with chords; the new params start unlocked
                auto old = std::make_unique<seq::legacy::StateV5>();
                ok = gz.read(old.get(), sizeof(seq::legacy::StateV5)) == int(sizeof(seq::legacy::StateV5))
                     && old->magic == seq::legacy::StateV5::kMagic;
                if (ok) seq::upgrade(*old, *loaded);
            } else if (bytes == int(sizeof(seq::legacy::StateV4))) {
                // v0.5 to v0.28: the same params, without chords
                auto old = std::make_unique<seq::legacy::StateV4>();
                ok = gz.read(old.get(), sizeof(seq::legacy::StateV4)) == int(sizeof(seq::legacy::StateV4));
                const bool v3 = ok && old->magic == seq::legacy::StateV3::kMagic;   // saved by v0.5 or v0.6
                ok = ok && (v3 || old->magic == seq::legacy::StateV4::kMagic);
                if (ok) { seq::upgrade(*old, *loaded); if (v3) migrate::relayLocks(*loaded); }
            } else if (bytes == int(sizeof(seq::legacy::StateV2))) {
                // saved by v0.3 or v0.4: grow the layout, then convert
                auto old = std::make_unique<seq::legacy::StateV2>();
                ok = gz.read(old.get(), sizeof(seq::legacy::StateV2)) == int(sizeof(seq::legacy::StateV2))
                     && old->magic == seq::legacy::StateV2::kMagic;
                if (ok) { seq::upgrade(*old, *loaded); migrate::relayLocks(*loaded); }
            }
            if (ok) {
                const juce::ScopedLock edit(editLock);
                const juce::SpinLock::ScopedLockType lock(seqLock);
                seqEngine.state() = *loaded;
                seqEngine.current.store(juce::jlimit(0, seq::NumPatterns - 1, el->getIntAttribute("pattern")));
                seqEngine.queued.store(-1);
            }
        }
        xml->removeChildElement(el, true);
    }
    {
        seq::Song song;   // older projects: no song
        if (auto* s = xml->getChildByName("Song")) {
            song.enabled = s->getBoolAttribute("enabled", false);
            song.loop = s->getBoolAttribute("loop", true);
            for (auto* r : s->getChildWithTagNameIterator("Row")) {
                if (song.numRows >= seq::Song::MaxRows) break;
                auto& row = song.rows[song.numRows++];
                row.pattern = uint8_t(juce::jlimit(0, seq::NumPatterns - 1, r->getIntAttribute("pattern")));
                row.repeats = uint8_t(juce::jlimit(1, 64, r->getIntAttribute("repeats", 1)));
                row.mutes = uint16_t(r->getIntAttribute("mutes") & 0xFFFF);
            }
            xml->removeChildElement(s, true);
        }
        editSong([&](seq::Song& sg) { sg = song; });
    }
    sampleBank.readState(xml->getChildByName("Samples"));   // older projects: none, so every track is cleared
    if (auto* el = xml->getChildByName("Samples")) xml->removeChildElement(el, true);
    waveBank.readState(xml->getChildByName("WaveTables"));   // older projects: none
    if (auto* el = xml->getChildByName("WaveTables")) xml->removeChildElement(el, true);
    convertOldParams(*xml);
    {   // projects from before v0.23 keep the chorus and reverb they had (Clean, no Motion)
        auto has = [&xml](const juce::String& id) {
            for (auto* c : xml->getChildIterator()) if (c->hasTagName("PARAM") && c->getStringAttribute("id") == id) return true;
            return false;
        };
        if (has("rev_decay"))
            for (const auto& [id, real] : drums::legacyFx())
                if (!has(id)) {
                    auto* c = xml->createNewChildElement("PARAM");
                    c->setAttribute("id", juce::String(id));
                    c->setAttribute("value", double(real));
                }
    }
    apvts.replaceState(juce::ValueTree::fromXml(*xml));
    syncMachines();
    midiAuto.store(bool(apvts.state.getProperty("midiAuto", false)));   // v0.27
    {   // the audio input's settings (v0.32)
        InputSettings in;
        in.channels = int(apvts.state.getProperty("inChannels", int(InBoth)));
        in.gainDb = float(apvts.state.getProperty("inGainDb", 0.0));
        in.monitor = bool(apvts.state.getProperty("inMonitor", false));
        in.lowCut = bool(apvts.state.getProperty("inLowCut", false));
        setInputSettings(in);
    }
    setMusicalKey(int(apvts.state.getProperty("keyRoot", 0)), int(apvts.state.getProperty("keyScale", 0)));   // v0.29
    midiSelected.store(int(apvts.state.getProperty("uiSelected", 0)));
    for (int t = 0; t < MaxSlots; ++t) customNames[size_t(t)] = apvts.state.getProperty("trackName" + juce::String(t + 1)).toString();
    // restore this project's unit (older projects keep the one they were given)
    if (apvts.state.hasProperty("unitSeed")) {
        const auto s = uint32_t(juce::int64(apvts.state.getProperty("unitSeed")) & 0xFFFFFFFF);
        if (s != 0) { seed.store(s); seedPending.store(true); }
    } else {
        apvts.state.setProperty("unitSeed", juce::int64(seed.load()), nullptr);
    }
    savedHash = stateHash();   // what was just loaded counts as saved
}

// ---- projects ---------------------------------------------------------------
juce::String DrumSynthProcessor::projectName() const
{
    return currentProject == juce::File() ? juce::String("Untitled") : currentProject.getFileNameWithoutExtension();
}

void DrumSynthProcessor::newProject()
{
    // a fresh instance's state, with this instance's unit
    juce::MemoryBlock fresh;
    {
        DrumSynthProcessor blank;
        blank.setSeed(seed.load());
        blank.writeState(fresh);
    }
    setStateInformation(fresh.getData(), int(fresh.getSize()));
    currentProject = juce::File();
    savedHash = stateHash();
}

bool DrumSynthProcessor::saveProject(const juce::File& file)
{
    juce::MemoryBlock data;
    if (demo::on) return false;
    writeState(data);
    if (data.isEmpty() || !file.getParentDirectory().createDirectory()) return false;
    juce::TemporaryFile temp(file);   // (a failed write never leaves half a project)
    if (!temp.getFile().replaceWithData(data.getData(), data.getSize()) || !temp.overwriteTargetFileWithTemporary()) return false;
    currentProject = file;
    savedHash = stateHash();
    return true;
}

bool DrumSynthProcessor::loadProject(const juce::File& file)
{
    juce::MemoryBlock data;
    if (!file.loadFileAsData(data) || data.getSize() < 8) return false;
    {   // only our own state: anything else is left alone
        auto xml = getXmlFromBinary(data.getData(), int(data.getSize()));
        if (!xml || !xml->hasTagName(apvts.state.getType())) return false;
    }
    setStateInformation(data.getData(), int(data.getSize()));
    currentProject = file;
    savedHash = stateHash();
    return true;
}

bool DrumSynthProcessor::projectChanged() { return stateHash() != savedHash; }

juce::uint64 DrumSynthProcessor::stateHash()
{
    juce::uint64 h = 14695981039346656037ull;   // FNV-1a
    auto add = [&h](const void* p, size_t n) {
        auto* b = static_cast<const juce::uint8*>(p);
        for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; }
    };
    auto addText = [&add](const juce::String& t) { add(t.toRawUTF8(), t.getNumBytesAsUTF8()); };
    {
        const juce::ScopedLock edit(editLock);
        const auto& st = seqEngine.state();   // field by field: the padding between them is not data
        add(&st.magic, sizeof(st.magic)); add(&st.version, sizeof(st.version)); add(st.mutes, sizeof(st.mutes));
        for (const auto& P : st.patterns) {
            add(&P.length, 1); add(&P.swing, 1);
            for (const auto& T : P.tracks) {
                add(&T.length, 1); add(&T.scale, 1);
                for (const auto& S : T.steps) { add(&S.on, 8); add(S.locks, sizeof(S.locks)); }
            }
        }
        const auto& song = seqEngine.song();
        add(&song.enabled, sizeof(song.enabled)); add(&song.loop, sizeof(song.loop));
        for (int i = 0; i < song.numRows; ++i) { const auto& r = song.rows[size_t(i)]; add(&r.pattern, sizeof(r.pattern)); add(&r.repeats, sizeof(r.repeats)); add(&r.mutes, sizeof(r.mutes)); }
    }
    const auto tree = apvts.copyState();
    for (int i = 0; i < tree.getNumProperties(); ++i) {
        const auto id = tree.getPropertyName(i).toString();
        if (id.startsWith("ui")) continue;   // the window's page, track and size
        addText(id); addText(tree.getProperty(tree.getPropertyName(i)).toString());
    }
    for (const auto& c : tree) { addText(c.getProperty("id").toString()); addText(c.getProperty("value").toString()); }
    juce::XmlElement samples("S");
    sampleBank.writeState(samples);
    waveBank.writeState(samples);
    addText(samples.toString());
    return h;
}

// Projects saved before machines (v0.6 and earlier) store each sound's own knobs
// under their own names ("bd_tune", in Hz...). Move them onto the machine knobs.
void DrumSynthProcessor::convertOldParams(juce::XmlElement& xml)
{
    auto find = [&xml](const juce::String& id) -> juce::XmlElement* {
        for (auto* c : xml.getChildIterator()) if (c->hasTagName("PARAM") && c->getStringAttribute("id") == id) return c;
        return nullptr;
    };
    for (const auto& slot : kitSlots()) {
        const auto& own = slot.machines[0].params;
        bool old = false;
        for (size_t i = 0; i < own.size(); ++i)
            if (auto* c = find(juce::String(slot.id) + "_" + juce::String(own[i].id))) {
                old = true;
                const float v = migrate::newValue(slot, int(i), float(c->getDoubleAttribute("value")));
                const auto newId = juce::String(slot.id) + "_m" + juce::String(int(i) + 1);
                auto* target = find(newId);
                if (!target) { target = xml.createNewChildElement("PARAM"); target->setAttribute("id", newId); }
                target->setAttribute("value", double(v));
                xml.removeChildElement(c, true);
            }
        if (old)
            if (auto* d = find(juce::String(slot.id) + "_lfo_dest"))
                d->setAttribute("value", double(migrate::newLfoDest(slot, float(d->getDoubleAttribute("value")))));
    }
}

#ifndef DRUMSYNTH_TEST_BUILD
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DrumSynthProcessor();
}
#endif

static_assert(drums::NumMachineParams + drums::NumCommon <= seq::MaxParams, "every knob must be lockable");

// ---- machine memory -----------------------------------------------------------
static juce::Identifier machineKey(int slot, int machine) { return juce::Identifier("s" + juce::String(slot) + "m" + juce::String(machine)); }

void DrumSynthProcessor::storeMachineKnobs(int slot, int machine)
{
    const auto& def = drums::kitSlots()[size_t(slot)];
    juce::StringArray vals;
    for (int i = 0; i < drums::NumMachineParams; ++i)
        vals.add(juce::String(apvts.getParameter(paramId(def, def.params[size_t(i)]))->getValue(), 6));
    apvts.state.getOrCreateChildWithName("MachineMemory", nullptr).setProperty(machineKey(slot, machine), vals.joinIntoString(","), nullptr);
}

bool DrumSynthProcessor::recallMachineKnobs(int slot, int machine, std::array<float, drums::NumMachineParams>& out) const
{
    const auto mem = apvts.state.getChildWithName("MachineMemory");
    if (!mem.isValid() || !mem.hasProperty(machineKey(slot, machine))) return false;
    juce::StringArray vals;
    vals.addTokens(mem.getProperty(machineKey(slot, machine)).toString(), ",", "");
    if (vals.size() != drums::NumMachineParams) return false;
    for (int i = 0; i < drums::NumMachineParams; ++i) out[size_t(i)] = juce::jlimit(0.f, 1.f, vals[i].getFloatValue());
    return true;
}

// ---- song --------------------------------------------------------------------
bool DrumSynthProcessor::playFromRow(int row)
{
    if (transport.load() == Host) return false;   // the DAW decides where it plays
    int64_t steps = 0;
    {
        const juce::SpinLock::ScopedLockType lock(seqLock);
        if (row < 0 || row >= seqEngine.song().numRows) return false;
        steps = seqEngine.rowStart(row);
    }
    pendingJump.store(double(steps) / 4.0);
    return true;
}

// ---- bounce to WAV (v0.24) ----------------------------------------------------
bool DrumSynthProcessor::startBounce(const BounceSpec& spec, const juce::File& file)
{
    if (demo::on || bouncing()) return false;
    cancelBounce();   // (a finished job: let it go)
    bounceJob = std::make_unique<BounceJob>(*this, spec, file);
    bounceJob->startThread(juce::Thread::Priority::low);
    return true;
}

void DrumSynthProcessor::cancelBounce()
{
    if (bounceJob) { bounceJob->stopThread(30000); bounceJob.reset(); }
}

bool DrumSynthProcessor::takeBounceResult(juce::File& file, juce::String& message)
{
    if (!bounceJob || !bounceJob->finished.load()) return false;
    bounceJob->stopThread(1000);
    file = bounceJob->frames > 0 ? bounceJob->file : juce::File();
    message = bounceJob->message;
    bounceJob.reset();
    return true;
}

int64_t DrumSynthProcessor::renderBounce(const BounceSpec& spec, const juce::File& file, std::atomic<float>* progress,
                                         const std::function<bool()>& cancelled, juce::String& message)
{
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    const double bpm = juce::jlimit(20.0, 400.0, double(currentTempo()));
    // the patterns and the song as they are now (copied as saving does: no edit can happen meanwhile)
    auto e = std::make_unique<seq::Engine>();
    {
        const juce::ScopedLock edit(editLock);
        e->state() = seqEngine.state();
        e->song() = seqEngine.song();
    }
    e->setNumTracks(int(drums::kitSlots().size()));
    double startQ = 0.0, lengthQ = 0.0;
    int pattern = juce::jlimit(0, seq::NumPatterns - 1, spec.pattern);
    if (spec.song) {
        if (e->song().numRows <= 0) { message = "The song has no rows yet"; return -1; }
        e->song().enabled = true;
        e->song().loop = false;   // once through, then silence (and the tails)
        lengthQ = double(e->songSteps()) / 4.0;
    } else {
        e->song().enabled = false;
        e->current.store(pattern); e->queued.store(-1);
        const double passQ = double(juce::jmax(1, int(e->state().patterns[size_t(pattern)].length))) / 4.0;
        startQ = passQ;   // a pass first, so the loop starts with the tails of its own end
        lengthQ = passQ * double(juce::jlimit(1, 64, spec.passes));
    }

    // a kit of its own: this unit, these samples (stretched copies made first)
    for (int tries = 0; tries < 400; ++tries) {
        bool waiting = false;
        for (int s = 0; s < SampleBank::MaxSlots; ++s) waiting = waiting || sampleBank.stretching(s);
        if (!waiting) break;
        if (cancelled()) { message = "Bounce cancelled"; return -1; }
        juce::Thread::sleep(50);
    }
    auto k = std::make_unique<drums::DrumKit>();
    k->setUnitSeed(seed.load());
    k->prepare(sr);
    k->setTempo(bpm);
    std::array<int, SampleBank::MaxSlots> versions; versions.fill(-1);
    std::array<int, WaveBank::MaxSlots> waveVersions; waveVersions.fill(-1);
    sampleBank.pullInto(*k, versions);
    waveBank.pullInto(*k, waveVersions);
    pushParams(*k, *e);

    const double spq = sr * 60.0 / bpm;   // samples per quarter note
    const int64_t latency = drums::Voice<drums::BodyCore>::latencySamples(sr) + k->limiterLatency();
    const int64_t from = int64_t(std::llround(startQ * spq)) + latency;
    const int64_t length = int64_t(std::llround(lengthQ * spq));
    const int64_t maxTail = spec.song ? int64_t(20.0 * sr) : 0;
    // A pattern loop is rendered after a pass of run-in (for the tails of its own end). The
    // file's first pass still counts as the first: 1st, A:B and the rest start there.
    const int64_t restartAt = spec.song ? -1 : int64_t(std::llround(startQ * spq));

    auto tmp = file.getSiblingFile(file.getFileNameWithoutExtension() + ".part");
    file.getParentDirectory().createDirectory();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(tmp);
    if (auto* fs = dynamic_cast<juce::FileOutputStream*>(stream.get()); fs == nullptr || !fs->openedOk()) { message = "Couldn't write to " + file.getParentDirectory().getFullPathName(); return -1; }
    static_cast<juce::FileOutputStream*>(stream.get())->setPosition(0);
    static_cast<juce::FileOutputStream*>(stream.get())->truncate();
    auto opts = juce::AudioFormatWriterOptions{}.withSampleRate(sr).withNumChannels(2).withBitsPerSample(24);
    if (!spec.song) {   // tag the loop: DAWs (and DrumSynth's Sample machine) read its tempo and length
        opts = opts.withMetadata(juce::WavAudioFormat::acidOneShot, "0").withMetadata(juce::WavAudioFormat::acidRootSet, "0")
                   .withMetadata(juce::WavAudioFormat::acidStretch, "1").withMetadata(juce::WavAudioFormat::acidDiskBased, "1")
                   .withMetadata(juce::WavAudioFormat::acidizerFlag, "1")
                   .withMetadata(juce::WavAudioFormat::acidBeats, juce::String(juce::roundToInt(lengthQ)))
                   .withMetadata(juce::WavAudioFormat::acidNumerator, "4").withMetadata(juce::WavAudioFormat::acidDenominator, "4")
                   .withMetadata(juce::WavAudioFormat::acidTempo, juce::String(bpm, 3));
    }
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor(stream, opts);
    if (!writer) { message = "Couldn't make the WAV file"; tmp.deleteFile(); return -1; }

    constexpr int B = 512;
    std::vector<float> L(B), R(B);
    std::vector<seq::Event> events;
    events.reserve(8192);
    const double pps = bpm / 60.0 / sr;
    const float accentAmount = accentParam->load(std::memory_order_relaxed);
    const float quiet = std::pow(10.f, -66.f / 20.f);
    e->start(0.0);
    int64_t pos = 0, written = 0, quietFor = 0;
    int bounceRow = -1;
    bool ok = true;
    auto loud = std::make_unique<drums::LoudnessMeter>();   // what the file measures
    loud->prepare(sr);
    for (;;) {
        if (cancelled()) { ok = false; message = "Bounce cancelled"; break; }
        sampleBank.pullInto(*k, versions);
        waveBank.pullInto(*k, waveVersions);
        pushParams(*k, *e);
        const double ppq0 = double(pos) * pps;
        events.clear();
        if (restartAt >= pos && restartAt < pos + B) {   // the loop's first pass starts here: its trig conditions count from 1
            const int n1 = int(restartAt - pos);
            e->process(ppq0, pps, n1, events);
            e->restartConditions();
            const size_t m = events.size();
            e->process(ppq0 + pps * double(n1), pps, B - n1, events);
            for (size_t i = m; i < events.size(); ++i) events[i].offset += n1;
        } else {
            e->process(ppq0, pps, B, events);
        }
        if (spec.song) {   // the song's end: loops held at Inf decay, as they do live
            const int row = e->songRow.load();
            if (bounceRow >= 0 && row < 0) k->endHolds();
            bounceRow = row;
        }
        std::stable_sort(events.begin(), events.end(), [](const seq::Event& a, const seq::Event& b) { return a.offset < b.offset; });
        std::fill(L.begin(), L.end(), 0.f); std::fill(R.begin(), R.end(), 0.f);
        int p = 0;
        auto renderTo = [&](int upto) {
            k->setTransport(true, ppq0 + pps * double(p), pps);
            k->render(L.data() + p, R.data() + p, upto - p);
            p = upto;
        };
        for (const auto& ev : events) {
            if (ev.offset > p) renderTo(juce::jlimit(p, B, ev.offset));
            k->trigger(ev.track, ev.vel, ev.step && ev.step->hasLocks() ? ev.step->locks : nullptr, ev.accent ? accentAmount : 0.f,
                       ev.step && ev.step->tie() && k->playsNotes(ev.track), false, ev.step ? ev.step->chord : nullptr);
        }
        if (p < B) renderTo(B);
        // keep the part of this block inside the bounce
        const int64_t a = std::max<int64_t>(pos, from), end = from + length + (spec.song ? maxTail : 0);
        const int64_t b = std::min<int64_t>(pos + B, end);
        bool done = pos + B >= end;
        if (b > a) {
            int i0 = int(a - pos), cnt = int(b - a);
            if (spec.song && a >= from + length) {   // the tail: stop once it has died away
                float pk = 0.f;
                for (int i = i0; i < i0 + cnt; ++i) pk = std::max({ pk, std::abs(L[size_t(i)]), std::abs(R[size_t(i)]) });
                quietFor = pk < quiet ? quietFor + cnt : 0;
                if (quietFor >= int64_t(0.5 * sr)) done = true;
                if (b >= end) {   // cut at the limit: a short fade, no click
                    for (int i = 0; i < cnt; ++i) { const float g = float(cnt - i) / float(cnt); L[size_t(i0 + i)] *= g; R[size_t(i0 + i)] *= g; }
                }
            }
            const float* ch[2] = { L.data() + i0, R.data() + i0 };
            loud->process(ch[0], ch[1], cnt);
            if (!writer->writeFromFloatArrays(ch, 2, cnt)) { ok = false; message = "Couldn't write the WAV file (disk full?)"; break; }
            written += cnt;
        }
        pos += B;
        if (progress) progress->store(float(juce::jlimit(0.0, 1.0, double(written) / double(std::max<int64_t>(1, length)))));
        if (done) break;
    }
    writer.reset();   // finishes the file
    if (!ok || written <= 0) { tmp.deleteFile(); if (message.isEmpty()) message = "Nothing was bounced"; return -1; }
    file.deleteFile();
    if (!tmp.moveFileTo(file)) { message = "Couldn't save " + file.getFullPathName(); tmp.deleteFile(); return -1; }
    const double secs = double(written) / sr;
    lastBounceLufs = float(loud->integratedLufs()); lastBounceTp = loud->truePeakMaxDb();
    message = "Bounced " + (spec.song ? juce::String("the song") : "pattern " + juce::String(pattern + 1))
            + ": " + juce::String(secs, 1) + " s, "
            + (loud->integratedLufs() > -100.0 ? juce::String(loud->integratedLufs(), 1) + " LUFS" : juce::String("silent"))
            + ", " + juce::String(loud->truePeakMaxDb(), 1) + " dBTP";
    return written;
}

// ---- resampling --------------------------------------------------------------
void DrumSynthProcessor::armResample(int target, int source, double quarters)
{
    armResample(target, source, quarters, RecordOptions());
}

void DrumSynthProcessor::armResample(int target, int source, double quarters, RecordOptions opts)
{
    cancelResample();
    opts.start = juce::jlimit(0, 2, opts.start);
    opts.stop = juce::jlimit(0, 2, opts.stop);
    opts.thresholdDb = juce::jlimit(-70.f, 0.f, opts.thresholdDb);
    opts.silenceSec = juce::jlimit(0.05f, 5.f, opts.silenceSec);
    const double bpm = juce::jmax(20.f, currentTempo());
    const double seconds = opts.stop == StopLength ? juce::jmin(SampleBank::MaxSeconds, quarters * 60.0 / bpm) : SampleBank::MaxSeconds;
    rec.buf.assign(size_t(seconds * sampleRate) + 1, 0.f);
    rec.length = int(seconds * sampleRate);
    rec.target = target; rec.source = source; rec.quarters = quarters; rec.opts = opts;
    // Auto when stopped waits for any sound from the kit; from the input it waits for the threshold, as On sound does
    const bool levelled = source == InputSource || opts.start == StartOnSound;
    rec.thr = levelled ? juce::Decibels::decibelsToGain(opts.thresholdDb) : 0.001f;
    rec.silenceFrames = juce::jmax(1, int(opts.silenceSec * sampleRate));
    rec.quietRun = 0;
    rec.startedOnBar = false;
    rec.pre.assign(levelled ? size_t(0.05 * sampleRate) + 1 : 0, 0.f);   // 50 ms from before the sound
    rec.preWrite = 0; rec.preFilled = 0;
    rec.stopNow.store(false);
    rec.written.store(0);
    rec.message.clear();
    rec.state.store(int(RecState::Armed), std::memory_order_release);
}

void DrumSynthProcessor::cancelResample()
{
    // the audio thread only writes while Armed or Recording; give it a moment to see Idle
    if (rec.state.exchange(int(RecState::Idle)) != int(RecState::Idle)) juce::Thread::sleep(20);
}

void DrumSynthProcessor::stopResample()
{
    const int st = rec.state.load();
    if (st == int(RecState::Recording)) rec.stopNow.store(true);
    else if (st == int(RecState::Armed)) cancelResample();
}

float DrumSynthProcessor::resampleProgress() const
{
    return rec.length > 0 ? juce::jlimit(0.f, 1.f, float(rec.written.load()) / float(rec.length)) : 0.f;
}

// Audio thread: the input, mono, through its gain and filters, into inBuf, the meter and the Catch memory.
void DrumSynthProcessor::readInput(const juce::AudioBuffer<float>& in, int n)
{
    const int chans = in.getNumChannels();
    if (chans <= 0) { std::fill(inBuf.begin(), inBuf.begin() + n, 0.f); inputLive.store(false, std::memory_order_relaxed); return; }
    const float* a = in.getReadPointer(0);
    const float* b = chans > 1 ? in.getReadPointer(1) : a;
    const int which = inChannels.load(std::memory_order_relaxed);
    const float target = juce::Decibels::decibelsToGain(inGainDb.load(std::memory_order_relaxed));
    const bool cut = inLowCut.load(std::memory_order_relaxed);
    float pk = 0.f;
    bool any = false;
    for (int i = 0; i < n; ++i) {
        const float x = which == InLeft ? a[i] : which == InRight ? b[i] : 0.5f * (a[i] + b[i]);
        any = any || x != 0.f;
        inGain += 0.002f * (target - inGain);   // smoothed, so turning Gain doesn't click
        float y = dcBlock.process(x * inGain);
        if (cut) y = lowCut.process(y);
        inBuf[size_t(i)] = y;
        pk = juce::jmax(pk, std::abs(y));
    }
    // the meter keeps the loudest until the editor reads it
    float old = inputPeak.load(std::memory_order_relaxed);
    while (pk > old && !inputPeak.compare_exchange_weak(old, pk, std::memory_order_relaxed)) {}
    inputLive.store(any, std::memory_order_relaxed);
    if (!inRing.empty()) {   // Catch: the last 30 s
        const auto size = juce::int64(inRing.size());
        auto w = inRingWritten.load(std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) inRing[size_t((w + i) % size)] = inBuf[size_t(i)];
        inRingWritten.store(w + n, std::memory_order_release);
    }
}

// Audio thread: wait for the start (the bar, a sound, or straight away), then copy until the stop.
void DrumSynthProcessor::recordBlock(const float* L, const float* R, int n, bool running, double ppq0, double pps)
{
    const int st = rec.state.load(std::memory_order_acquire);
    if (st != int(RecState::Armed) && st != int(RecState::Recording)) return;   // cancelled
    const auto mono = [&](int i) { return 0.5f * (L[i] + R[i]); };
    int from = 0;
    if (st == int(RecState::Armed)) {
        const int start = rec.opts.start;
        if (start == StartAuto && running) {   // a loop: from the next bar line
            const double bar = std::ceil(ppq0 / 4.0 - 1e-9) * 4.0;   // next bar line (or this one)
            from = int(std::ceil((bar - ppq0) / pps - 1e-6));
            if (from < 0 || from >= n) return;
            rec.startedOnBar = true;
        } else if (start != StartAtOnce) {   // on a sound
            from = -1;
            for (int i = 0; i < n; ++i) {
                if (std::abs(L[i]) > rec.thr || std::abs(R[i]) > rec.thr) { from = i; break; }
                if (!rec.pre.empty()) {   // a moment of what came just before
                    rec.pre[size_t(rec.preWrite)] = mono(i);
                    rec.preWrite = (rec.preWrite + 1) % int(rec.pre.size());
                    rec.preFilled = juce::jmin(rec.preFilled + 1, int(rec.pre.size()));
                }
            }
            if (from < 0) return;
            // the moment before goes first, oldest first
            const int size = int(rec.pre.size());
            for (int k = 0; k < rec.preFilled && k < rec.length; ++k)
                rec.buf[size_t(k)] = rec.pre[size_t((rec.preWrite - rec.preFilled + k + size) % juce::jmax(1, size))];
            rec.written.store(juce::jmin(rec.preFilled, rec.length));
        }
        rec.quietRun = 0;
        rec.state.store(int(RecState::Recording));
    }
    int w = rec.written.load();
    const bool silence = rec.opts.stop == StopSilence;
    const float quiet = rec.thr * 0.5f;   // a little below the threshold, so a note fading out doesn't stop and start
    bool done = false;
    int i = from;
    for (; i < n && w < rec.length; ++i) {
        const float x = mono(i);
        rec.buf[size_t(w++)] = x;
        if (silence) {
            if (std::abs(L[i]) < quiet && std::abs(R[i]) < quiet) { if (++rec.quietRun >= rec.silenceFrames) { done = true; ++i; break; } }
            else rec.quietRun = 0;
        }
    }
    rec.written.store(w);
    if (done || w >= rec.length || rec.stopNow.load(std::memory_order_relaxed)) rec.state.store(int(RecState::Done), std::memory_order_release);
}

// Message thread: the take into the track.
void DrumSynthProcessor::finishResample()
{
    const int frames = rec.written.load();
    std::vector<float> data(rec.buf.begin(), rec.buf.begin() + juce::jmin(frames, int(rec.buf.size())));
    rec.state.store(int(RecState::Idle));
    const auto& slots = kitSlots();
    const juce::String what = rec.source == InputSource ? juce::String("Input")
                            : rec.source < 0 ? juce::String("Mix") : juce::String(slots[size_t(rec.source)].name);
    // a loop recorded from the bar for its full length keeps every frame, so it stays in time;
    // anything else is trimmed and tidied (always from the input, as before from the kit)
    const bool loop = rec.startedOnBar && rec.opts.stop == StopLength && frames >= rec.length;
    const bool tidy = !loop && (rec.source == InputSource || rec.opts.start != StartAuto || rec.opts.stop != StopLength);
    installTake(std::move(data), rec.target, what, tidy, rec.opts.stop == StopLength ? juce::jmax(1, int(std::lround(rec.quarters))) : 0);
}

// The take: trimmed to its sound (a moment before, a short tail after) with
// fades, levelled to -1 dB, kept as a WAV in Recordings, loaded into the
// track as one undoable step, and (from the input) given its note.
void DrumSynthProcessor::installTake(std::vector<float> data, int target, const juce::String& what, bool tidy, int beats)
{
    float pk = 0.f;
    for (float x : data) pk = juce::jmax(pk, std::abs(x));
    if (data.size() < 16 || pk < 1.0e-4f) {
        rec.message = what == "Input" ? juce::String("Nothing recorded: the input was silent") : juce::String("Nothing to record: it was silent");
        return;
    }
    if (tidy) {
        const int sr = int(sampleRate);
        int a = 0, b = int(data.size()) - 1;
        while (a < b && std::abs(data[size_t(a)]) < pk * 0.01f) ++a;    // from 40 dB below the peak
        while (b > a && std::abs(data[size_t(b)]) < pk * 0.001f) --b;   // to 60 dB below it
        a = juce::jmax(0, a - sr / 100);                                 // 10 ms before
        b = juce::jmin(int(data.size()) - 1, b + sr * 3 / 100);          // 30 ms after
        data = std::vector<float>(data.begin() + a, data.begin() + b + 1);
        const int fin = juce::jmin(int(data.size()) / 4, sr / 500), fout = juce::jmin(int(data.size()) / 4, sr / 200);   // 2 ms in, 5 ms out
        for (int i = 0; i < fin; ++i) data[size_t(i)] *= float(i) / float(fin);
        for (int i = 0; i < fout; ++i) data[data.size() - 1 - size_t(i)] *= float(i) / float(fout);
    }
    const float gain = juce::Decibels::decibelsToGain(-1.f) / pk;   // peak at -1 dB
    for (auto& x : data) x *= gain;
    const int frames = int(data.size());

    const juce::String name = (what == "Input" ? juce::String("Input") : "Resample " + what) + " " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H.%M.%S");
    juce::File file;
    {
        auto dir = app::folder().getChildFile("Recordings");
        if (!demo::on && dir.createDirectory()) {   // (the demo keeps a take in the track, not as a file)
            file = dir.getChildFile(name + ".wav");
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(file);
            if (auto* fs = dynamic_cast<juce::FileOutputStream*>(stream.get()); fs == nullptr || !fs->openedOk()) file = juce::File();
            else if (auto w = wav.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(sampleRate).withNumChannels(1).withBitsPerSample(24))) {
                const float* ch[1] = { data.data() };
                if (!w->writeFromFloatArrays(ch, 1, frames)) file = juce::File();
            } else file = juce::File();
        }
    }
    // one undoable step: the sample (and its note and Fine, when found)
    UndoHistory::Group group(history(), what == "Input" ? "Record input" : "Resample");
    const auto before = sampleBank.snapshot(target);
    sampleBank.loadBuffer(target, data, sampleRate, file.existsAsFile() ? file.getFileName() : name + ".wav", file.getFullPathName(), beats);
    juce::String note;
    if (what == "Input") {   // a sung or played note plays in tune from the keys
        const auto f = findSampleRoot(target);
        if (f.startsWith("Root ")) note = ", " + f.substring(5);
    }
    history().addSample(target, before, sampleBank.snapshot(target));
    rec.message = "Recorded " + juce::String(double(frames) / sampleRate, 2) + " s from " + what.toLowerCase() + note;
}

juce::String DrumSynthProcessor::findSampleRoot(int slot)
{
    const auto r = sampleBank.findRoot(slot);
    if (!r.found) return "No clear note found. Root stays " + juce::String(drums::noteName(sampleBank.root(slot)));
    juce::String text = "Root " + juce::String(drums::noteName(r.note));
    const auto& def = kitSlots()[size_t(slot)];
    const int m = kit.machine(slot);
    if (std::abs(r.cents) >= 5.f && drums::isSampleMachine(def, m))   // (less is too little to hear)
        if (auto* fine = apvts.getParameter(paramId(def, def.params[size_t(drums::SampleCore::Fine)])))
            if (const auto* spec = drums::machineSpec(def, m, drums::SampleCore::Fine)) {
                // Fine puts it in tune: 20 cents sharp plays 20 cents lower
                fine->beginChangeGesture();
                fine->setValueNotifyingHost(drums::machineToNorm(*spec, juce::jlimit(-50.f, 50.f, -r.cents)));
                fine->endChangeGesture();
                text << ", " << juce::String(std::abs(juce::roundToInt(r.cents))) << " cents " << (r.cents > 0.f ? "sharp" : "flat") << ": Fine tunes it";
            }
    return text;
}

// Catch: what came in last, back to a gap of 2 s, from the 30 s memory.
bool DrumSynthProcessor::catchInput(int target, float thresholdDb)
{
    rec.message.clear();
    const auto size = juce::int64(inRing.size());
    const auto written0 = inRingWritten.load(std::memory_order_acquire);
    if (size == 0 || written0 == 0) { rec.message = "Nothing to catch: no input has arrived yet"; return false; }
    const auto have = juce::jmin(size, written0);
    std::vector<float> x(static_cast<size_t>(have));
    for (juce::int64 i = 0; i < have; ++i) x[size_t(i)] = inRing[size_t((written0 - have + i) % size)];
    // the audio thread kept writing while we copied: what it overwrote is the oldest part
    const auto moved = juce::jmin(have, inRingWritten.load(std::memory_order_acquire) - written0);
    if (moved > 0) x.erase(x.begin(), x.begin() + moved);
    const float thr = juce::Decibels::decibelsToGain(juce::jlimit(-70.f, 0.f, thresholdDb));
    const int win = juce::jmax(1, int(sampleRate / 100));   // 10 ms windows
    const int nw = int(x.size()) / win;
    auto loud = [&](int k) { float p = 0.f; for (int i = k * win; i < (k + 1) * win; ++i) p = juce::jmax(p, std::abs(x[size_t(i)])); return p >= thr; };
    int last = nw - 1;
    while (last >= 0 && !loud(last)) --last;
    if (last < 0) { rec.message = "Nothing to catch: the input was quiet"; return false; }
    int first = last, gap = 0;
    for (int k = last - 1; k >= 0; --k) {
        if (loud(k)) { first = k; gap = 0; }
        else if (++gap >= 200) break;   // 2 s of quiet: the passage starts after it
    }
    const int a = juce::jmax(0, first * win - win * 5), b = juce::jmin(int(x.size()), (last + 1) * win + win * 30);
    installTake(std::vector<float>(x.begin() + a, x.begin() + b), target, "Input", true, 0);
    return true;
}

void DrumSynthProcessor::setInputSettings(const InputSettings& in)
{
    inChannels.store(juce::jlimit(0, 2, in.channels));
    inGainDb.store(juce::jlimit(-24.f, 36.f, in.gainDb));
    inMonitor.store(in.monitor);
    inLowCut.store(in.lowCut);
    apvts.state.setProperty("inChannels", inChannels.load(), nullptr);
    apvts.state.setProperty("inGainDb", double(inGainDb.load()), nullptr);
    apvts.state.setProperty("inMonitor", in.monitor, nullptr);
    apvts.state.setProperty("inLowCut", in.lowCut, nullptr);
}

DrumSynthProcessor::InputSettings DrumSynthProcessor::inputSettings() const
{
    return { inChannels.load(), inGainDb.load(), inMonitor.load(), inLowCut.load() };
}

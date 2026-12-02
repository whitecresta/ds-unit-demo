#include <optional>
// Headless checks on the plugin processor, plus an optional editor screenshot.
//   ProcessorTest                 run the checks
//   ProcessorTest --snapshot f    also save a PNG of the editor (needs a display, e.g. xvfb-run)

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Generate.h"
#include "Slicer.h"
#include "Presets.h"
#include "DemoPattern.h"
#include "Demos.h"

#include <cstdio>

static int failures = 0;
// MIDI in since v0.27: track N on channel N. Tests name tracks by their old drum notes.
static int trackCh(int gmNote) {
    const auto& d = drums::kitSlots();
    for (size_t i = 0; i < d.size(); ++i) if (d[i].note == gmNote) return int(i) + 1;
    return 1;
}
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL: %s\n", msg); ++failures; } else std::printf("ok:   %s\n", msg); } while (0)

static float playNote(DrumSynthProcessor& p, int note, float seconds, double sr, int block)
{
    juce::AudioBuffer<float> buf(2, block);
    float peak = 0.f;
    const int blocks = int(seconds * sr / block);
    for (int b = 0; b < blocks; ++b) {
        juce::MidiBuffer midi;
        if (b == 0) midi.addEvent(juce::MidiMessage::noteOn(trackCh(note), 60, (juce::uint8) 110), 17);
        if (b == blocks - 1) midi.addEvent(juce::MidiMessage::noteOff(trackCh(note), 60), block - 1);   // a key on a keyboard machine is let go
        p.processBlock(buf, midi);
        peak = juce::jmax(peak, buf.getMagnitude(0, 0, block), buf.getMagnitude(1, 0, block));
    }
    return peak;
}

// A snare recorded in a small room: tone, snap and a short room tail. Stereo,
// so loading also checks the mono mixdown.
static void writeTestSample(const juce::File& f, double rate, double seconds)
{
    const int n = int(rate * seconds);
    juce::AudioBuffer<float> b(2, n);
    juce::Random rng(7);
    float lp = 0.f, room = 0.f;
    for (int i = 0; i < n; ++i) {
        const double t = i / rate;
        const float body = float(std::sin(2.0 * juce::MathConstants<double>::pi * 190.0 * t * (1.0 + 0.3 * std::exp(-t * 60.0))) * std::exp(-t * 18.0));
        const float noise = rng.nextFloat() * 2.f - 1.f;
        lp += 0.25f * (noise - lp);
        const float snap = (noise - lp) * float(std::exp(-t * 14.0));
        room += 0.05f * (noise - room);
        const float tail = room * 0.9f * float(std::exp(-t * 5.0)) * float(1.0 - std::exp(-t * 80.0));
        const float x = 0.55f * body + 0.45f * snap + tail;
        b.setSample(0, i, x * 0.9f);
        b.setSample(1, i, (0.55f * body + 0.38f * snap + tail * 1.1f) * 0.9f);
    }
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream>(f);
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(2).withBitsPerSample(24));
    w->writeFromAudioSampleBuffer(b, 0, n);
}

static void setMachine(DrumSynthProcessor& p, const char* id, int m)
{
    int slot = 0; for (size_t i = 0; i < drums::kitSlots().size(); ++i) if (drums::kitSlots()[i].id == id) slot = int(i);
    const auto& d = drums::kitSlots()[size_t(slot)];
    auto* mp = p.apvts.getParameter(juce::String(id) + "_machine");
    mp->setValueNotifyingHost(mp->convertTo0to1(float(m)));
    for (int i = 0; i < drums::NumMachineParams; ++i)
        if (const auto* sp = drums::machineSpec(d, m, i))
            p.apvts.getParameter(juce::String(id) + "_m" + juce::String(i + 1))->setValueNotifyingHost(drums::machineToNorm(*sp, sp->def));
}


// ---- allocations on the audio thread ----------------------------------------
// Every heap allocation in this program is counted while gInBlock is set, so a
// test can check that processBlock never asks for memory (on Windows that can
// stall the audio thread long enough to drop out). v0.33.
#include <cstdlib>
#include <new>
static std::atomic<long> gAudioAllocs { 0 };
static thread_local bool gInBlock = false;
static void* countedAlloc(std::size_t n) {
    if (gInBlock) ++gAudioAllocs;
    void* p = std::malloc(n ? n : 1); if (!p) throw std::bad_alloc(); return p;
}
void* operator new(std::size_t n) { return countedAlloc(n); }
void* operator new[](std::size_t n) { return countedAlloc(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { try { return countedAlloc(n); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { try { return countedAlloc(n); } catch (...) { return nullptr; } }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }

// ProcessorTest --bench: what each block costs at 48 kHz and 512 samples (v0.33).
// Mean, 99th percentile and worst block, as a share of the block's own duration.
// optional: seconds per case, and only the cases whose name contains a word
static int runBench(double secs = 20.0, juce::String only = {})
{
    const double sr = 48000.0;
    const int block = 512;
    const double budgetMs = 1000.0 * block / sr;
    auto bench = [&](const char* name, const std::function<void(DrumSynthProcessor&)>& setup, double seconds) {
        if (only.isNotEmpty() && !juce::String(name).containsIgnoreCase(only)) return;
        seconds = juce::jmin(seconds, secs);
        DrumSynthProcessor p;
        p.setPlayConfigDetails(0, 2, sr, block);
        p.prepareToPlay(sr, block);
        setup(p);
        juce::AudioBuffer<float> buf(2, block);
        juce::MidiBuffer none;
        for (int i = 0; i < 20; ++i) p.processBlock(buf, none);   // warm up
        std::vector<double> ms;
        std::vector<int> hitsIn;
        const int n = int(seconds * sr / block);
        auto totalHits = [&] { int h = 0; for (int t = 0; t < 16; ++t) h += int(p.hitCount(t)); return h; };
        for (int i = 0; i < n; ++i) {
            const int h0 = totalHits();
            const auto t0 = std::chrono::steady_clock::now();
            gInBlock = true; p.processBlock(buf, none); gInBlock = false;
            ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
            hitsIn.push_back(totalHits() - h0);
        }
        {   // cost by the number of hits in the block
            double c0 = 0, c1 = 0; int k0 = 0, k1 = 0, worstHits = 0; double w = 0;
            for (size_t i = 0; i < ms.size(); ++i) { if (hitsIn[i] == 0) { c0 += ms[i]; ++k0; } else if (hitsIn[i] >= 4) { c1 += ms[i]; ++k1; } if (ms[i] > w) { w = ms[i]; worstHits = hitsIn[i]; } }
            if (std::getenv("BENCH_HITS")) std::printf("    blocks with no hits %.1f%%, with 4 or more %.1f%% (%d blocks); the worst had %d hits\n",
                        k0 ? 100.0 * c0 / k0 / budgetMs : 0.0, k1 ? 100.0 * c1 / k1 / budgetMs : 0.0, k1, worstHits);
        }
        std::vector<double> sorted = ms; std::sort(sorted.begin(), sorted.end());
        double sum = 0; for (double v : ms) sum += v;
        const double mean = sum / double(ms.size()), p99 = sorted[size_t(double(sorted.size()) * 0.99)], worst = sorted.back();
        int over = 0; for (double v : ms) if (v > budgetMs * 0.5) ++over;
        if (gAudioAllocs.load() > 0) std::printf("    allocations in processBlock so far: %ld\n", gAudioAllocs.load());
        std::printf("%-22s mean %5.1f%%   99%% %5.1f%%   worst %5.1f%%   blocks over half the budget: %d of %d\n",
                    name, 100.0 * mean / budgetMs, 100.0 * p99 / budgetMs, 100.0 * worst / budgetMs, over, n);
    };
    bench("idle (stopped)", [](DrumSynthProcessor&) {}, 10.0);
    bench("new project, playing", [](DrumSynthProcessor& p) { p.setInternalPlay(true); }, 20.0);
    for (int d = 0; d < int(demos::names().size()); ++d)
        bench(demos::names()[size_t(d)].toRawUTF8(), [d](DrumSynthProcessor& p) { demos::load(p, d); p.setInternalPlay(true); }, 20.0);
    return 0;
}



// ---- a fake sound card like DirectSound: separate input and output devices (v0.35) ----
#include "../src/InputGate.h"
struct FakeDevice : juce::AudioIODevice
{
    static inline FakeDevice* current = nullptr;
    juce::AudioIODeviceCallback* cb = nullptr;
    juce::BigInteger ins; bool opened = false;
    float inputLevel = 0.f; juce::int64 frame = 0;
    FakeDevice(const juce::String& out, const juce::String& in) : juce::AudioIODevice(out + "|" + in, "Fake"), inName(in) { current = this; }
    ~FakeDevice() override { close(); if (current == this) current = nullptr; }
    juce::String inName;
    juce::StringArray getOutputChannelNames() override { return { "L", "R" }; }
    juce::StringArray getInputChannelNames() override { return inName.isEmpty() ? juce::StringArray() : juce::StringArray { "In 1", "In 2" }; }
    juce::Array<double> getAvailableSampleRates() override { return { 48000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 512 }; }
    int getDefaultBufferSize() override { return 512; }
    juce::String open(const juce::BigInteger& i, const juce::BigInteger&, double, int) override {
        ins = i; ins.setRange(getInputChannelNames().size(), 64, false); opened = true; return {};
    }
    void close() override { stop(); opened = false; }
    bool isOpen() override { return opened; }
    void start(juce::AudioIODeviceCallback* c) override { if (c != nullptr) { c->audioDeviceAboutToStart(this); cb = c; } }
    void stop() override { if (cb != nullptr) { auto* c = cb; cb = nullptr; c->audioDeviceStopped(); } }
    bool isPlaying() override { return cb != nullptr; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 512; }
    double getCurrentSampleRate() override { return 48000.0; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { juce::BigInteger b; b.setRange(0, 2, true); return b; }
    juce::BigInteger getActiveInputChannels() const override { return ins; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
    void pump(int blocks) {   // the sound card asks for audio, with a tone coming in on the input
        std::vector<float> a(512), b(512), l(512), r(512);
        for (int k = 0; k < blocks && cb != nullptr; ++k) {
            for (int i = 0; i < 512; ++i) a[size_t(i)] = b[size_t(i)] = inputLevel * float(std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * double(frame + i) / 48000.0));
            frame += 512;
            const float* inPtrs[2] = { a.data(), b.data() };
            float* outPtrs[2] = { l.data(), r.data() };
            const int nIn = ins.countNumberOfSetBits();
            cb->audioDeviceIOCallbackWithContext(inPtrs, nIn, outPtrs, 2, 512, {});
        }
    }
};
struct FakeType : juce::AudioIODeviceType
{
    FakeType() : juce::AudioIODeviceType("Fake") {}
    void scanForDevices() override {}
    juce::StringArray getDeviceNames(bool wantInputs) const override { return wantInputs ? juce::StringArray { "Mic A", "Mic B" } : juce::StringArray { "Speakers" }; }
    int getDefaultDeviceIndex(bool) const override { return 0; }
    int getIndexOfDevice(juce::AudioIODevice* d, bool asInput) const override {
        if (d == nullptr) return -1;
        const auto parts = juce::StringArray::fromTokens(d->getName(), "|", "");
        return getDeviceNames(asInput).indexOf(asInput ? parts[1] : parts[0]);
    }
    bool hasSeparateInputsAndOutputs() const override { return true; }
    juce::AudioIODevice* createDevice(const juce::String& out, const juce::String& in) override { return new FakeDevice(out, in); }
};

// ---- a fake sound card with several rates, for the rate follower (v0.39) ----
#include "../src/DeviceRate.h"
struct RateDevice : juce::AudioIODevice
{
    static inline double opened = 0.0;
    double rate = 44100.0; bool isOpened = false; juce::AudioIODeviceCallback* cb = nullptr;
    RateDevice(const juce::String& n) : juce::AudioIODevice(n, "Rates") {}
    ~RateDevice() override { close(); }
    juce::StringArray getOutputChannelNames() override { return { "L", "R" }; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return { 44100.0, 48000.0, 88200.0, 96000.0 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 512 }; }
    int getDefaultBufferSize() override { return 512; }
    juce::String open(const juce::BigInteger&, const juce::BigInteger&, double r, int) override { rate = r > 0 ? r : 44100.0; opened = rate; isOpened = true; return {}; }
    void close() override { stop(); isOpened = false; }
    bool isOpen() override { return isOpened; }
    void start(juce::AudioIODeviceCallback* c) override { if (c != nullptr) { c->audioDeviceAboutToStart(this); cb = c; } }
    void stop() override { if (cb != nullptr) { auto* c = cb; cb = nullptr; c->audioDeviceStopped(); } }
    bool isPlaying() override { return cb != nullptr; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return 512; }
    double getCurrentSampleRate() override { return rate; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { juce::BigInteger b; b.setRange(0, 2, true); return b; }
    juce::BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
};
struct RateType : juce::AudioIODeviceType
{
    RateType() : juce::AudioIODeviceType("Rates") {}
    void scanForDevices() override {}
    juce::StringArray getDeviceNames(bool wantInputs) const override { return wantInputs ? juce::StringArray() : juce::StringArray { "Card A", "Card B" }; }
    int getDefaultDeviceIndex(bool) const override { return 0; }
    int getIndexOfDevice(juce::AudioIODevice* d, bool) const override { return d ? getDeviceNames(false).indexOf(d->getName()) : -1; }
    bool hasSeparateInputsAndOutputs() const override { return false; }
    juce::AudioIODevice* createDevice(const juce::String& out, const juce::String&) override { return new RateDevice(out); }
};
static int runRateTest()
{
    int fails = 0;
    auto check = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; };
    juce::AudioDeviceManager dm;
    dm.addAudioDeviceType(std::make_unique<RateType>());
    dm.setCurrentAudioDeviceType("Rates", true);
    dm.initialise(0, 2, nullptr, true);
    DrumSynthProcessor p;
    juce::AudioProcessorPlayer player; player.setProcessor(&p); dm.addAudioCallback(&player);
    auto now = [&] { return dm.getCurrentAudioDevice() ? dm.getCurrentAudioDevice()->getCurrentSampleRate() : 0.0; };
    double card = 48000.0;
    auto sys = [&](juce::AudioDeviceManager&) { return card; };
    RateFollower f;
    check(now() == 44100.0, "rate: the app starts at 44.1 kHz, the card is at 48");
    check(f.sync(dm, sys) && now() == 48000.0 && p.getSampleRate() == 48000.0, "rate: it moves to the card's 48 kHz, and the plugin with it");
    check(!f.sync(dm, sys) && now() == 48000.0, "rate: and stays");
    { auto s = dm.getAudioDeviceSetup(); s.sampleRate = 96000.0; dm.setAudioDeviceSetup(s, true); }
    check(!f.sync(dm, sys) && now() == 96000.0, "rate: a rate picked by hand in Options stands");
    card = 44100.0;
    check(f.sync(dm, sys) && now() == 44100.0, "rate: the card's rate changes: the app follows");
    { auto s = dm.getAudioDeviceSetup(); s.outputDeviceName = "Card B"; s.sampleRate = 88200.0; dm.setAudioDeviceSetup(s, true); }
    check(f.sync(dm, sys) && now() == 44100.0, "rate: another device is picked: the app takes its rate");
    card = 192000.0;
    check(!f.sync(dm, sys) && now() == 44100.0, "rate: a rate the driver doesn't offer is left alone");
    card = 0.0;
    check(!f.sync(dm, sys) && now() == 44100.0, "rate: when the system can't say, nothing changes");
    dm.removeAudioCallback(&player);
    dm.closeAudioDevice();
    std::printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails ? 1 : 0;
}

// The demo build (-DDSUNIT_DEMO=ON): nothing saved, nothing exported, and the pause on schedule.
static int runDemoTest(const juce::String& shot = {})
{
    int fails = 0;
    auto check = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; };
    if (!demo::on) { std::printf("not a demo build: nothing to check\n"); return 0; }
    const double sr = 48000.0; const int block = 480;
    DrumSynthProcessor p;
    p.setRateAndBufferSizeDetails(sr, block);
    p.prepareToPlay(sr, block);

    juce::MemoryBlock daw; p.getStateInformation(daw);
    check(daw.getSize() == 0, "demo: nothing is saved with a DAW's project");
    juce::MemoryBlock whole; p.writeState(whole);
    check(whole.getSize() > 1000, "demo: New project and Open still have the whole state to work with");
    const auto f = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dsunit-demo-test.dsproj");
    f.deleteFile();
    check(!p.saveProject(f) && !f.existsAsFile(), "demo: Save project writes no file");
    DrumSynthProcessor::BounceSpec spec; spec.pattern = 0; spec.passes = 1;
    const auto wav = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("dsunit-demo-test.wav");
    wav.deleteFile();
    check(!p.startBounce(spec, wav) && !p.bouncing(), "demo: Bounce doesn't start");

    // a kick four times a second for 100 s, measured in half-second windows
    juce::AudioBuffer<float> buf(p.getTotalNumOutputChannels(), block);
    std::vector<float> win;   // each window's peak
    float pk = 0.f; int inWin = 0;
    for (int b = 0; b < int(100.0 * sr / block); ++b) {
        juce::MidiBuffer midi;
        if (b % 25 == 0) midi.addEvent(juce::MidiMessage::noteOn(1, 36, 0.9f), 0);
        if (b % 25 == 12) midi.addEvent(juce::MidiMessage::noteOff(1, 36), 0);
        buf.clear();
        p.processBlock(buf, midi);
        pk = std::max(pk, buf.getMagnitude(0, 0, block));
        if (++inWin == 50) { win.push_back(pk); pk = 0.f; inWin = 0; }
    }
    auto quietest = [&](double from, double to) { float m = 1e9f; for (int i = int(from * 2); i < int(to * 2); ++i) m = std::min(m, win[size_t(i)]); return m; };
    auto loudest  = [&](double from, double to) { float m = 0.f;  for (int i = int(from * 2); i < int(to * 2); ++i) m = std::max(m, win[size_t(i)]); return m; };
    std::printf("  peaks: before %.3f, in the pause %.6f, after %.3f\n", loudest(80, 86.5), loudest(87.5, 89.5), loudest(90.5, 99));
    check(quietest(1, 86.5) > 0.01f, "demo: it plays normally for the first 87 seconds");
    check(loudest(87.5, 89.5) == 0.f, "demo: the output is silent from 87 to 90 seconds");
    check(quietest(90.5, 99) > 0.01f, "demo: and comes back afterwards");
    if (shot.isNotEmpty()) {   // a picture of the window, to look at the DEMO tag
        std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
        const auto img = ed->createComponentSnapshot(ed->getLocalBounds());
        juce::File out(shot); out.deleteFile();
        if (auto os = out.createOutputStream()) juce::PNGImageFormat().writeImageToStream(img, *os);
    }
    p.releaseResources();
    std::printf(fails ? "\n%d FAILED\n" : "\ndemo checks passed\n", fails);
    return fails ? 1 : 0;
}

static int runInputGateTest()
{
    int fails = 0;
    auto check = [&](bool ok, const char* what) { std::printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++fails; };
    juce::AudioDeviceManager dm;
    dm.addAudioDeviceType(std::make_unique<FakeType>());
    dm.setCurrentAudioDeviceType("Fake", true);
    const auto err = dm.initialise(2, 2, nullptr, true);
    DrumSynthProcessor p;
    {   // as the app starts it: the input switched on
        auto L = p.getBusesLayout(); L.inputBuses.getReference(0) = juce::AudioChannelSet::stereo(); p.setBusesLayout(L);
    }
    juce::AudioProcessorPlayer player;
    player.setProcessor(&p);
    dm.addAudioCallback(&player);
    juce::PropertySet props;
    InputGate gate;
    auto dev = [] { return FakeDevice::current; };
    std::printf("  started: %s, input %s\n", err.isEmpty() ? "ok" : err.toRawUTF8(), dm.getAudioDeviceSetup().inputDeviceName.toRawUTF8());
    gate.sync(dm, &props, false, 1000);
    check(!InputGate::isOpen(dm), "gate: at startup the input is closed");
    dev()->pump(4);

    // the user picks Mic B in Options, with the recording page not open (JUCE hands it over with no channels on)
    auto setup = dm.getAudioDeviceSetup();
    setup.inputDeviceName = "Mic B"; setup.useDefaultInputChannels = true;
    dm.setAudioDeviceSetup(setup, true);
    dev()->pump(4);
    gate.sync(dm, &props, false, 2000);
    gate.sync(dm, &props, false, 9000);
    {
        const auto s1 = dm.getAudioDeviceSetup();
        std::printf("  chose Mic B: input '%s', channels %s, remembered '%s'\n", s1.inputDeviceName.toRawUTF8(),
                    s1.inputChannels.toString(2).toRawUTF8(), props.getValue("recordInputDevice").toRawUTF8());
    }
    check(InputGate::isOpen(dm) && dm.getAudioDeviceSetup().inputDeviceName == "Mic B" && dm.getAudioDeviceSetup().inputChannels.countNumberOfSetBits() == 2
              && props.getValue("recordInputDevice") == "Mic B",
          "gate: an input chosen in Options stays chosen, with its channels on, and is remembered");
    dev()->inputLevel = 0.5f; dev()->pump(4);
    check(p.inputConnected(), "gate: sound from an input chosen in Options reaches DS-Unit");
    dev()->inputLevel = 0.f;

    // the app restarts with that setup saved: closed at startup, back when the recording page opens
    InputGate restarted;
    restarted.sync(dm, &props, false, 10000);
    check(!InputGate::isOpen(dm), "gate: after a restart the saved input starts closed");
    p.noteInputWanted();
    restarted.sync(dm, &props, p.inputWanted(), 11000);
    const auto s2 = dm.getAudioDeviceSetup();
    std::printf("  reopened: input '%s', %d channels, device sees %d, plugin has %d inputs\n", s2.inputDeviceName.toRawUTF8(),
                s2.inputChannels.countNumberOfSetBits(), dev() ? dev()->ins.countNumberOfSetBits() : -1, p.getTotalNumInputChannels());
    check(InputGate::isOpen(dm) && s2.inputDeviceName == "Mic B", "gate: the recording page reopens the input you chose");
    dev()->inputLevel = 0.5f;
    for (int i = 0; i < 20; ++i) { p.noteInputWanted(); restarted.sync(dm, &props, p.inputWanted(), 11000u + juce::uint32(i * 10)); dev()->pump(1); }
    const float pk = p.takeInputPeak();
    std::printf("  input peak %.3f, connected %d\n", pk, int(p.inputConnected()));
    check(p.inputConnected() && pk > 0.1f, "gate: sound from the reopened input reaches DS-Unit");
    auto& gate2 = restarted;
    DrumSynthProcessor::RecordOptions o; o.start = DrumSynthProcessor::StartAtOnce; o.stop = DrumSynthProcessor::StopLength;
    p.armResample(11, DrumSynthProcessor::InputSource, 4.0, o);
    for (int i = 0; i < 40; ++i) { gate2.sync(dm, &props, p.inputWanted(), 12000u + juce::uint32(i * 10)); dev()->pump(1); }
    std::printf("  take state %d after 40 blocks\n", int(p.resampleState()));
    check(p.resampleState() == DrumSynthProcessor::RecState::Recording || p.resampleState() == DrumSynthProcessor::RecState::Done,
          "gate: a take from the input records");
    p.cancelResample();
    // leaving the recording page: the input it opened closes a few seconds later
    juce::Thread::sleep(1600);   // (the page stops asking)
    gate2.sync(dm, &props, p.inputWanted(), 20000);
    const bool waits = InputGate::isOpen(dm);
    gate2.sync(dm, &props, p.inputWanted(), 23500);
    check(waits && !InputGate::isOpen(dm) && props.getValue("recordInputDevice") == "Mic B",
          "gate: leaving the recording page closes the input it opened, a few seconds later, still remembering it");
    dm.removeAudioCallback(&player);
    player.setProcessor(nullptr);
    dm.closeAudioDevice();
    return fails;
}

// ProcessorTest --guibench: how long the window takes to draw, whole, while it plays.
static int runGuiBench()
{
    DrumSynthProcessor p;
    p.setPlayConfigDetails(0, 2, 48000.0, 512);
    p.prepareToPlay(48000.0, 512);
    demos::load(p, 0); p.setInternalPlay(true);
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    juce::AudioBuffer<float> buf(2, 512); juce::MidiBuffer none;
    for (int scale : { 1, 2 }) {
        std::vector<double> ms;
        for (int i = 0; i < 40; ++i) {
            for (int b = 0; b < 3; ++b) p.processBlock(buf, none);
            if (auto* t = dynamic_cast<juce::Timer*>(ed.get())) t->timerCallback();
            const auto t0 = std::chrono::steady_clock::now();
            juce::Image img(juce::Image::ARGB, ed->getWidth() * scale, ed->getHeight() * scale, true);
            { juce::Graphics g(img); g.addTransform(juce::AffineTransform::scale(float(scale))); ed->paintEntireComponent(g, true); }
            ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
        }
        std::sort(ms.begin(), ms.end());
        std::printf("whole window %dx%d at %dx: median %.1f ms, worst %.1f ms\n", ed->getWidth(), ed->getHeight(), scale, ms[ms.size() / 2], ms.back());
    }
    return 0;
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    if (argc > 1 && juce::String(argv[1]) == "--guibench") return runGuiBench();
    if (argc > 1 && juce::String(argv[1]) == "--demo") { juce::ScopedJuceInitialiser_GUI init; return runDemoTest(argc > 2 ? juce::String(argv[2]) : juce::String()); }
    if (argc > 1 && juce::String(argv[1]) == "--rate") { juce::ScopedJuceInitialiser_GUI init; return runRateTest(); }
    if (argc > 1 && juce::String(argv[1]) == "--gate") { juce::ScopedJuceInitialiser_GUI init; return runInputGateTest(); }
    if (argc > 1 && juce::String(argv[1]) == "--bench")
        return runBench(argc > 2 ? juce::String(argv[2]).getDoubleValue() : 20.0, argc > 3 ? juce::String(argv[3]) : juce::String());
    const double sr = 44100.0;
    const int block = 256;


    DrumSynthProcessor proc;
    proc.setPlayConfigDetails(0, 2, sr, block);
    proc.prepareToPlay(sr, block);

    const auto& params = proc.getParameters();
    int expected = 4 + int(drums::fxParams().size()) + int(drums::performParams().size()) + int(drums::kitSlots().size());   // master, tempo, fill, accent, effects, perform, machines
    for (const auto& s : drums::kitSlots()) expected += int(s.params.size()) + int(drums::arpParams().size() + drums::bassParams().size())   // + the arp and the keyboard machines' settings (every track since v0.27)
                                                + int(drums::eqParams().size() + drums::mixerParams().size());   // + every track's EQ and fader (v0.26)
    CHECK(params.size() == expected, ("parameter count " + juce::String(params.size())).toRawUTF8());
    {   // v0.31: the lists that grow have room, so their ranges never change again
        auto* mc = dynamic_cast<juce::AudioParameterChoice*>(proc.apvts.getParameter("u1_machine"));
        auto* ch = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter("u1_arp_chord"));
        auto* al = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter("u1_fm_algo"));
        auto* w1 = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter("u1_poly_w1"));
        CHECK(mc && mc->choices.size() == drums::kReservedMachines && int(drums::kitSlots()[11].machines.size()) < drums::kReservedMachines
              && ch && ch->getNormalisableRange().end == 23.f && al && al->getNormalisableRange().end == 11.f && w1 && w1->getNormalisableRange().end == 7.f,
              "parameter layout: Machine has room for 40 machines, Chord for 24, the FM algorithms for 12, Poly's waves for 8");
    }

    for (const auto& s : drums::kitSlots()) {
        if (s.utility) continue;   // below
        const float peak = playNote(proc, s.note, 2.5f, sr, block);
        const juce::String msg = juce::String(s.name) + " plays from note " + juce::String(s.note)
                               + " (peak " + juce::String(juce::Decibels::gainToDecibels(peak), 1) + " dB)";
        CHECK(peak > 0.01f && peak < 1.0f, msg.toRawUTF8());
    }
    {   // v0.26: the snare's own EQ and the master EQ both reach the output
        auto setReal = [&](const juce::String& id, float v) { auto* prm = proc.apvts.getParameter(id); prm->setValueNotifyingHost(prm->convertTo0to1(v)); };
        const auto& sd = drums::kitSlots()[1];
        auto energy = [&] {
            juce::AudioBuffer<float> buf(2, block); double e = 0;
            for (int b = 0; b < int(0.4 * sr / block); ++b) {
                juce::MidiBuffer m; if (b == 0) m.addEvent(juce::MidiMessage::noteOn(trackCh(sd.note), 60, (juce::uint8) 100), 0);
                proc.processBlock(buf, m);
                for (int i = 0; i < block; ++i) e += double(buf.getSample(0, i)) * buf.getSample(0, i);
            }
            return 10.0 * std::log10(e + 1e-20);
        };
        energy();
        const double plain = energy();
        setReal(juce::String(sd.id) + "_eq_lo_gain", -12.f); setReal(juce::String(sd.id) + "_eq_lo_freq", 600.f); setReal(juce::String(sd.id) + "_eq_mid_gain", -12.f);
        energy(); const double trackCut = energy();
        setReal(juce::String(sd.id) + "_eq_lo_gain", 0.f); setReal(juce::String(sd.id) + "_eq_lo_freq", 120.f); setReal(juce::String(sd.id) + "_eq_mid_gain", 0.f);
        setReal("meq_lowcut", 300.f); setReal("meq_lo_gain", -12.f);
        energy(); const double masterCut = energy();
        setReal("meq_lowcut", 10.f); setReal("meq_lo_gain", 0.f);
        energy(); const double back = energy();
        {   // the snare's mixer fader: -6 dB is 6 dB down, the bottom is silence
            const auto fid = DrumSynthProcessor::arpId(sd, drums::mixerParams()[0]);
            setReal(fid, -6.f); energy(); const double minus6 = energy();
            setReal(fid, -60.f);
            { juce::AudioBuffer<float> buf(2, block); for (int b = 0; b < int(4.0 * sr / block); ++b) { juce::MidiBuffer none; proc.processBlock(buf, none); } }   // (the reverb's tail from before)
            const double off = energy();
            setReal(fid, 0.f);
            char fm[160]; std::snprintf(fm, sizeof fm, "Mixer: the snare's fader at -6 dB takes it down %.1f dB, and at -inf silences it (%.0f dB)", plain - minus6, off - plain);
            CHECK(std::abs(plain - minus6 - 6.0) < 1.0 && off - plain < -60.0, fm);
        }
        { juce::AudioBuffer<float> buf(2, block); for (int b = 0; b < int(3.0 * sr / block); ++b) { juce::MidiBuffer none; proc.processBlock(buf, none); } }   // let the tails go
        char m[200]; std::snprintf(m, sizeof m, "EQ: cutting the snare's body on its own EQ (%+.1f dB) or the master EQ (%+.1f dB) thins it, and flat is as before (%+.2f dB)",
                                   trackCut - plain, masterCut - plain, back - plain);
        // two hits of the snare never match exactly: its noise is new every hit and the circuit character drifts
        // (with nothing changed, hits wander by up to 0.16 dB), so "as before" allows half a dB. An EQ left
        // cutting would be 9 dB or more down.
        CHECK(trackCut < plain - 3.0 && masterCut < plain - 3.0 && std::abs(back - plain) < 0.5, m);
    }
    // utility tracks: an empty Sample by default; every borrowed voice plays from their notes
    {
        int u = 0, slotU = 0;
        for (size_t i = 0; i < drums::kitSlots().size(); ++i) if (drums::kitSlots()[i].utility) { ++u; if (u == 1) slotU = int(i); }
        const auto& d = drums::kitSlots()[size_t(slotU)];
        CHECK(u == 5 && slotU == 11 && drums::kitSlots().size() == 16 && drums::isSampleMachine(d, 0) && d.machines.size() == 26 && drums::bassMachineIndex(d) == 21 && drums::bassOtaMachineIndex(d) == 22
              && drums::fmSynthMachineIndex(d) == 23 && drums::polyMachineIndex(d) == 24 && drums::waveMachineIndex(d) == 25,
              "tracks 12 to 16 start on Sample, with 20 drum voices to borrow (16 Analog and FM, then the Tri and Bridge kick and snare), then Bass, Bass OTA, FM Synth, Poly and Wave");
        // v0.27: every track has every machine, its own first (so old projects keep theirs)
        bool all = true;
        for (const auto& t : drums::kitSlots()) {
            const int n = int(t.machines.size());   // 26, or 28 on the mid and high toms (which also get the low tom's voices)
            all = all && (n == 26 || ((t.id == "mt" || t.id == "ht") && n == 28)) && drums::bassMachineIndex(t) == n - 5 && drums::bassOtaMachineIndex(t) == n - 4
                      && drums::fmSynthMachineIndex(t) == n - 3 && drums::polyMachineIndex(t) == n - 2 && drums::waveMachineIndex(t) == n - 1 && drums::sampleMachineIndex(t) >= 0;
            if (!t.utility) all = all && t.machines[0].name == "Analog" && t.machines[1].name == "FM" && t.machines[2].name == "Sample";
            if (t.id == "bd" || t.id == "sd") all = all && t.machines[3].name == "Tri" && t.machines[4].name == "Bridge";
            int fmSnare = 0; for (const auto& m : t.machines) fmSnare += m.name == "FM Snare" ? 1 : 0;
            all = all && fmSnare == (t.id == "sd" ? 0 : 1);
        }
        CHECK(all, "all 16 tracks: every machine (their own, Sample, every other drum's voices, Bass, Bass OTA, FM Synth, Poly, Wave)");
        const float empty = playNote(proc, d.note, 0.5f, sr, block);
        juce::StringArray quiet, loud;
        for (int m = 1; m < int(d.machines.size()); ++m) {
            setMachine(proc, d.id.c_str(), m);
            const float pk = playNote(proc, d.note, 2.5f, sr, block);
            if (pk < 0.01f) quiet.add(d.machines[size_t(m)].name);
            if (pk >= 1.0f) loud.add(d.machines[size_t(m)].name);
        }
        CHECK(empty < 1e-4f && quiet.isEmpty() && loud.isEmpty(),
              ("utility tracks: silent until given a sample, and all 16 borrowed voices play" + (quiet.isEmpty() ? juce::String() : " (quiet: " + quiet.joinIntoString(", ") + ")")).toRawUTF8());
        setMachine(proc, d.id.c_str(), drums::sampleMachineIndex(d));
        std::vector<float> click(size_t(sr * 0.2)); for (size_t i = 0; i < click.size(); ++i) click[i] = float(std::sin(i * 0.05) * std::exp(-double(i) / 2000.0) * 0.8);
        proc.samples().loadBuffer(slotU, click, sr, "click.wav", "");
        { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < 4; ++i) proc.processBlock(b, none); }
        CHECK(playNote(proc, d.note, 0.5f, sr, block) > 0.05f, "utility tracks: a loaded sample plays");
        {   // v0.26: a looping sample with Hold at Inf (its default) loops while held, then decays when let go
            std::vector<float> tone(size_t(sr * 0.5)); for (size_t i = 0; i < tone.size(); ++i) tone[i] = float(0.5 * std::sin(i * 0.05));
            proc.samples().loadBuffer(slotU, tone, sr, "tone.wav", "");
            auto* loopKnob = proc.apvts.getParameter(juce::String(d.id) + "_m5");
            loopKnob->setValueNotifyingHost(0.5f);
            juce::AudioBuffer<float> b(2, block);
            auto run = [&](float seconds, std::optional<juce::MidiMessage> msg) {
                float pk = 0.f;
                for (int i = 0; i < int(seconds * sr / block); ++i) { juce::MidiBuffer m; if (i == 0 && msg) m.addEvent(*msg, 0); proc.processBlock(b, m); pk = std::max(pk, b.getMagnitude(0, block)); }
                return pk;
            };
            for (int i = 0; i < 4; ++i) { juce::MidiBuffer none; proc.processBlock(b, none); }
            run(1.5f, juce::MidiMessage::noteOn(trackCh(d.note), 60, (juce::uint8) 110));
            const float looping = run(0.2f, std::nullopt);              // 1.5 s in: well past the half-second sample
            run(1.5f, juce::MidiMessage::noteOff(trackCh(d.note), 60));        // its Decay (300 ms) and more
            const float after = run(0.2f, std::nullopt);
            char m[180]; std::snprintf(m, sizeof m, "a looping sample with Hold at Inf keeps looping while its note is held (%.3f) and dies away once let go (%.6f)", looping, after);
            CHECK(looping > 0.05f && after < 1e-4f, m);
            // the song's end lets it go too: a bounce of a song that starts it doesn't drone on to the 20 s limit
            DrumSynthProcessor q; q.prepareToPlay(sr, block);
            q.samples().loadBuffer(slotU, tone, sr, "tone.wav", "");
            q.apvts.getParameter(juce::String(d.id) + "_m5")->setValueNotifyingHost(0.5f);
            setMachine(q, d.id.c_str(), drums::sampleMachineIndex(d));
            q.history().editPattern(0, "test", [slotU](seq::State& st) { st.patterns[0] = seq::Pattern {}; st.patterns[0].tracks[size_t(slotU)].steps[0].on = 1; });
            q.editSong([](seq::Song& sg) { sg.enabled = true; sg.numRows = 1; sg.rows[0] = { 0, 1, 0 }; });
            const auto sf = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("DrumSynthLoopEnd.wav");
            DrumSynthProcessor::BounceSpec spec; spec.song = true; juce::String msg;
            const int64_t frames = q.renderBounce(spec, sf, nullptr, [] { return false; }, msg);
            sf.deleteFile();
            char m2[160]; std::snprintf(m2, sizeof m2, "a song that ends while a sample loops at Inf: its bounce ends %.2f s after the last bar (not 20 s)", frames / sr - 2.0);
            CHECK(frames > 0 && frames / sr < 2.0 + 3.0, m2);
            loopKnob->setValueNotifyingHost(0.f);
        }
        proc.samples().clear(slotU);
    }

    // the Bass on utility track 1 plays from MIDI channel 2: the key's pitch, legato, silence on release
    {
        int slotU = -1;
        for (size_t i = 0; i < drums::kitSlots().size() && slotU < 0; ++i) if (drums::kitSlots()[i].utility) slotU = int(i);
        const auto& d = drums::kitSlots()[size_t(slotU)];
        setMachine(proc, d.id.c_str(), drums::bassMachineIndex(d));
        auto* decayKnob = proc.apvts.getParameter(juce::String(d.id) + "_m7");
        if (decayKnob) decayKnob->setValueNotifyingHost(1.f);   // the longest Decay: a held key keeps sounding
        auto play = [&](std::vector<juce::MidiMessage> msgs, float seconds, std::vector<float>* keep = nullptr) {
            float pk = 0.f;
            for (int b = 0; b < int(seconds * sr / block); ++b) {
                juce::AudioBuffer<float> buf(2, block); juce::MidiBuffer m;
                if (b == 0) for (auto& msg : msgs) m.addEvent(msg, 5);
                proc.processBlock(buf, m);
                pk = std::max(pk, buf.getMagnitude(0, 0, block));
                if (keep) for (int i = 0; i < block; ++i) keep->push_back(buf.getSample(0, i));
            }
            return pk;
        };
        std::vector<float> a3;
        const float on = play({ juce::MidiMessage::noteOn(12, 45, (juce::uint8) 100) }, 0.5f, &a3);   // A2: 110 Hz
        // its pitch, from zero crossings after the attack
        int cross = 0; for (size_t i = size_t(0.2 * sr); i < a3.size(); ++i) if (a3[i - 1] < 0.f && a3[i] >= 0.f) ++cross;
        const double hz = cross / (double(a3.size()) / sr - 0.2);
        const float held = play({ juce::MidiMessage::noteOn(12, 52, (juce::uint8) 100) }, 0.2f);
        const float back = play({ juce::MidiMessage::noteOff(12, 52) }, 0.2f);
        play({ juce::MidiMessage::noteOff(12, 45) }, 0.3f);
        const float after = play({}, 0.1f);
        char msg[200];
        std::snprintf(msg, sizeof msg, "Bass from MIDI channel 2: plays A2 at %.0f Hz (110), legato and back (%.2f, %.2f), silent once released (%.5f)", hz, held, back, after);
        CHECK(on > 0.02f && on < 1.f && std::abs(hz - 110.0) < 6.0 && held > 0.01f && back > 0.01f && after < 1e-3f, msg);
        {   // v0.26: Mute silences a note that is already sounding, at once, without a click
            const float ringing = play({ juce::MidiMessage::noteOn(12, 45, (juce::uint8) 100) }, 0.3f);
            const int pat = proc.sequencer().current.load();
            proc.history().editPattern(pat, "Mute", [slotU](seq::State& s) { s.setMuted(slotU, true); });
            juce::AudioBuffer<float> buf(2, block); juce::MidiBuffer none;
            proc.processBlock(buf, none);
            float jump = 0.f; for (int i = 1; i < block; ++i) jump = std::max(jump, std::abs(buf.getSample(0, i) - buf.getSample(0, i - 1)));
            proc.processBlock(buf, none);
            const float muted = buf.getMagnitude(0, 0, block);
            const float back2 = play({ juce::MidiMessage::noteOff(12, 45), juce::MidiMessage::noteOn(12, 47, (juce::uint8) 100) }, 0.2f);
            play({ juce::MidiMessage::noteOff(12, 47) }, 0.4f);
            proc.history().editPattern(pat, "Mute", [slotU](seq::State& s) { s.setMuted(slotU, false); });
            char mm[220]; std::snprintf(mm, sizeof mm, "Mute: a held bass note (%.3f) goes silent in the next block (%.6f), with no click (largest step %.3f), and a key played while muted still sounds (%.3f)", ringing, muted, jump, back2);
            CHECK(ringing > 0.02f && muted < 1e-4f && jump < 0.1f && back2 > 0.01f, mm);
        }
        // the arp: keys held on channel 2 arpeggiate in time; the sequencer's trigs start it too
        {
            auto setArp = [&](const char* id, float real) { auto* prm = proc.apvts.getParameter(juce::String(d.id) + "_" + id); prm->setValueNotifyingHost(prm->convertTo0to1(real)); };
            setArp("arp_mode", float(drums::ArpUp)); setArp("arp_rate", float(drums::ArpSixteenth)); setArp("arp_chord", 3.f);
            play({}, 0.05f);
            const int before = proc.arpNotesPlayed(slotU);
            play({ juce::MidiMessage::noteOn(12, 45, (juce::uint8) 100) }, 0.5f);
            const int during = proc.arpNotesPlayed(slotU) - before;
            play({ juce::MidiMessage::noteOff(12, 45) }, 0.3f);
            const bool stopped = !proc.arpRunning(slotU);
            char m[160]; std::snprintf(m, sizeof m, "Arp: a key held on channel 12 plays its minor arp in 16ths (%d notes in half a second at 120), and stops when let go", during);
            CHECK(during >= 3 && during <= 5 && stopped, m);
            setArp("arp_mode", 0.f); setArp("arp_chord", 0.f);
        }
        if (decayKnob) decayKnob->setValueNotifyingHost(drums::machineToNorm(*drums::machineSpec(d, drums::bassMachineIndex(d), drums::BassCore::Decay), 350.f));
        // a drum note on channel 10 still plays the track as a hit
        CHECK(playNote(proc, d.note, 1.f, sr, block) > 0.02f, "Bass: the track's drum note (channel 10) still plays it");
        setMachine(proc, d.id.c_str(), drums::sampleMachineIndex(d));
        auto* ft = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter("bd_ftype"));
        CHECK(ft != nullptr && ft->getNormalisableRange().end == 5.f && ft->getText(ft->convertTo0to1(4.f), 20) == "Ladder" && ft->getText(1.f, 20) == "OTA",
              "every track's Filter has the Ladder and OTA types");
    }
    // v0.27: MIDI in by channel, Auto on channel 16, the Bass on a drum track, track names
    {
        auto peakOn = [&](int ch, int note, float secs) {
            float pk = 0.f; juce::AudioBuffer<float> buf(2, block);
            const int blocks = int(secs * sr / block);
            for (int b = 0; b < blocks; ++b) {
                juce::MidiBuffer m;
                if (b == 0) m.addEvent(juce::MidiMessage::noteOn(ch, note, (juce::uint8) 110), 0);
                if (b == blocks - 1) m.addEvent(juce::MidiMessage::noteOff(ch, note), block - 1);
                proc.processBlock(buf, m); pk = std::max(pk, buf.getMagnitude(0, 0, block));
            }
            return pk;
        };
        const uint32_t hitsBefore = proc.hitCount(0);
        peakOn(1, 72, 0.4f);
        const bool kickOnCh1 = proc.hitCount(0) == hitsBefore + 1;
        CHECK(kickOnCh1 && proc.slotForChannel(1) == 0 && proc.slotForChannel(11) == 10 && proc.slotForChannel(16) == 15 && proc.slotForChannel(17) < 0,
              "MIDI in: channel 1 plays track 1 whatever the key, and channel N plays track N");
        proc.setMidiSelected(3);
        proc.setMidiAuto(true);
        const bool autoOn = proc.slotForChannel(16) == 3;
        proc.setMidiAuto(false);
        CHECK(autoOn && proc.slotForChannel(16) == 15, "MIDI in: with Auto on, channel 16 plays the selected track");
        {   // v0.39, the app: a keyboard on any channel plays the selected track; a held key is let go where it went down
            proc.setMidiOmni(true);
            proc.setMidiSelected(1);
            const uint32_t snare = proc.hitCount(1), kick = proc.hitCount(0);
            const int keys = proc.midiKeyCount();
            juce::AudioBuffer<float> buf(2, block);
            { juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOn(7, 64, (juce::uint8) 100), 0); proc.processBlock(buf, m); }
            CHECK(proc.hitCount(1) == snare + 1 && proc.hitCount(0) == kick && proc.slotForChannel(7) == 1 && proc.slotForChannel(1) == 1,
                  "MIDI in, the app: a key on any channel plays the selected track");
            CHECK(proc.midiKeyCount() == keys + 1 && proc.midiLastKey() == 64, "and the display can show the key that came in");
            // Poly on track 13: hold a key, select another track, let go: the note still ends
            const int u = 12;
            setMachine(proc, "u1", drums::polyMachineIndex(drums::kitSlots()[size_t(u)])); proc.syncMachines();
            proc.setMidiSelected(u);
            { juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100), 0); proc.processBlock(buf, m); }
            for (int i = 0; i < int(0.3 * sr / block); ++i) { juce::MidiBuffer m; proc.processBlock(buf, m); }
            proc.setMidiSelected(0);
            { juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOff(1, 60), 0); proc.processBlock(buf, m); }
            float tail = 1.f;
            for (int i = 0; i < int(4.0 * sr / block); ++i) { juce::MidiBuffer m; proc.processBlock(buf, m); tail = buf.getMagnitude(0, 0, block); }
            CHECK(tail < 1e-3f, "a key held while you select another track is still let go (no stuck note)");
            proc.setMidiOmni(false);
            setMachine(proc, "u1", 0); proc.syncMachines();
            proc.setMidiSelected(3);
            CHECK(proc.slotForChannel(7) == 6, "switched off, channel N plays track N again");
        }
        // the Bass on track 1 (a drum track since v0.27) plays its keys on channel 1
        setMachine(proc, "bd", drums::bassMachineIndex(drums::kitSlots()[0]));
        std::vector<float> keep;
        {
            juce::AudioBuffer<float> buf(2, block);
            for (int b = 0; b < int(0.5 * sr / block); ++b) {
                juce::MidiBuffer m; if (b == 0) m.addEvent(juce::MidiMessage::noteOn(1, 57, (juce::uint8) 100), 0);   // A3: 220 Hz
                proc.processBlock(buf, m);
                for (int i = 0; i < block; ++i) keep.push_back(buf.getSample(0, i));
            }
            juce::MidiBuffer off; off.addEvent(juce::MidiMessage::noteOff(1, 57), 0); proc.processBlock(buf, off);
        }
        int cross = 0; for (size_t i = size_t(0.2 * sr); i < keep.size(); ++i) if (keep[i - 1] < 0.f && keep[i] >= 0.f) ++cross;
        const double hz = cross / (double(keep.size()) / sr - 0.2);
        char bm[160]; std::snprintf(bm, sizeof bm, "the Bass on track 1: plays a key from channel 1 at its pitch (%.0f Hz, 220)", hz);
        CHECK(std::abs(hz - 220.0) < 12.0, bm);
        CHECK(proc.trackName(0) == "1 Bass" && proc.trackName(11).startsWith("12 "), ("track names follow the sound: " + proc.trackName(0)).toRawUTF8());
        {   // v0.30: Poly on track 1, played on channel 1: pitch bend and aftertouch reach it
            setMachine(proc, "bd", drums::polyMachineIndex(drums::kitSlots()[0]));
            auto setS = [&](const char* id, float real) { auto* prm = proc.apvts.getParameter(juce::String("bd_") + id); prm->setValueNotifyingHost(prm->convertTo0to1(real)); };
            setS("poly_w1", 4.f); setS("poly_w2", 4.f); setS("poly_detune", 0.f); setS("poly_vib", 0.f); setS("poly_bend", 2.f); setS("poly_glide", 0.f);
            auto pitchOf = [&](std::vector<juce::MidiMessage> msgs, double secs) {
                std::vector<float> out;
                juce::AudioBuffer<float> buf(2, block);
                for (int b = 0; b < int(secs * sr / block); ++b) {
                    juce::MidiBuffer m; if (b == 0) for (auto& mm : msgs) m.addEvent(mm, 0);
                    proc.processBlock(buf, m);
                    for (int i = 0; i < block; ++i) out.push_back(buf.getSample(0, i));
                }
                int cross = 0; for (size_t i = size_t(0.2 * sr); i < out.size(); ++i) if (out[i - 1] < 0.f && out[i] >= 0.f) ++cross;
                return cross / (double(out.size()) / sr - 0.2);
            };
            const double plain = pitchOf({ juce::MidiMessage::noteOn(1, 69, (juce::uint8) 100) }, 0.6);
            const double bent = pitchOf({ juce::MidiMessage::pitchWheel(1, 16383) }, 0.6);
            { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer m; m.addEvent(juce::MidiMessage::pitchWheel(1, 8192), 0); m.addEvent(juce::MidiMessage::noteOff(1, 69), 0); proc.processBlock(b, m); }
            for (int i = 0; i < int(2.5 * sr / block); ++i) { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer m; proc.processBlock(b, m); }
            char pm[200]; std::snprintf(pm, sizeof pm, "Poly on track 1: a key on channel 1 plays A4 (%.1f Hz), and the bend wheel takes it up two semitones (%.1f Hz)", plain, bent);
            CHECK(std::abs(plain - 440.0) < 8.0 && std::abs(bent - 493.9) < 10.0, pm);
            CHECK(proc.trackName(0) == "1 Poly", "a track on Poly is named for it");
            setS("poly_w1", 0.f); setS("poly_w2", 0.f); setS("poly_detune", 9.f); setS("poly_vib", 0.15f);
        }
        {   // v0.37: Wave on track 1: a key plays its pitch, its own table comes back with the project and in a sound preset
            setMachine(proc, "bd", drums::waveMachineIndex(drums::kitSlots()[0]));
            auto setS = [&](const char* id, float real) { auto* prm = proc.apvts.getParameter(juce::String("bd_") + id); prm->setValueNotifyingHost(prm->convertTo0to1(real)); };
            setS("wave_table", 1.f); setS("wave_hit", 0.f); setS("wave_pitch", 0.f);
            std::vector<float> out;
            juce::AudioBuffer<float> buf(2, block);
            for (int b = 0; b < int(0.6 * sr / block); ++b) {
                juce::MidiBuffer m; if (b == 0) m.addEvent(juce::MidiMessage::noteOn(1, 57, (juce::uint8) 100), 0);
                proc.processBlock(buf, m);
                for (int i = 0; i < block; ++i) out.push_back(buf.getSample(0, i));
            }
            { juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOff(1, 57), 0); proc.processBlock(buf, m); }
            for (int i = 0; i < int(1.0 * sr / block); ++i) { juce::MidiBuffer m; proc.processBlock(buf, m); }
            int cross = 0; for (size_t i = size_t(0.2 * sr); i < out.size(); ++i) if (out[i - 1] < 0.f && out[i] >= 0.f) ++cross;
            const double hz = cross / (double(out.size()) / sr - 0.2);
            char wm[160]; std::snprintf(wm, sizeof wm, "Wave on track 1: a key on channel 1 plays A3 (%.1f Hz, 220)", hz);
            CHECK(std::abs(hz - 220.0) < 8.0, wm);
            CHECK(proc.trackName(0) == "1 Wave", "a track on Wave is named for it");
            CHECK(proc.apvts.getParameter("bd_wave_table")->getName(64).contains("Wave"), "its settings show as Wave in the DAW");

            std::vector<float> saw(3 * 2048);
            for (int f = 0; f < 3; ++f) for (int i = 0; i < 2048; ++i) saw[size_t(f * 2048 + i)] = float(i) / 1024.f - 1.f;
            proc.waveTables().set(0, drums::WaveTable::fromFrames("Saws", saw.data(), 3));
            setS("wave_table", 0.f);
            juce::MemoryBlock saved; proc.getStateInformation(saved);
            DrumSynthProcessor other; other.setStateInformation(saved.getData(), int(saved.getSize()));
            const auto t = other.waveTables().table(0);
            bool same = t && t->frames == 3 && t->name == "Saws";
            if (same) for (size_t i = 0; i < t->raw.size(); ++i) same = same && std::abs(t->raw[i] - proc.waveTables().table(0)->raw[i]) < 1e-3f;
            CHECK(same, "a track's own wavetable comes back with the project");
            CHECK(!other.waveTables().table(3), "and only where there was one");

            setS("wave_mode", 1.f); setS("wave_sub", 0.4f);
            auto sound = presets::soundXml(proc, 0);
            setS("wave_mode", 0.f); setS("wave_sub", 0.f); proc.waveTables().clear(0);
            const bool ok = presets::loadSound(proc, 0, *sound);
            CHECK(ok && proc.apvts.getRawParameterValue("bd_wave_mode")->load() > 0.5f && std::abs(proc.apvts.getRawParameterValue("bd_wave_sub")->load() - 0.4f) < 0.01f,
                  "a Wave sound preset keeps its track settings");
            CHECK(proc.waveTables().table(0) && proc.waveTables().table(0)->name == "Saws", "and its own table");
            proc.waveTables().clear(0);
            setS("wave_mode", 0.f); setS("wave_sub", 0.f); setS("wave_table", 1.f);
        }
        setMachine(proc, "bd", 0);
        proc.syncMachines();
        CHECK(proc.trackName(0) == "1 Kick" && DrumSynthProcessor::paramLabel(0) == "1 Kick" && DrumSynthProcessor::paramLabel(15) == "Track 16",
              "track 1 is 1 Kick on its Analog machine; the DAW sees 1 Kick and Track 16");
        // a name you give a track, and Auto, are saved with the project
        proc.setCustomName(4, "Shaker");
        proc.setMidiAuto(true);
        juce::MemoryBlock saved; proc.getStateInformation(saved);
        DrumSynthProcessor other; other.setStateInformation(saved.getData(), int(saved.getSize()));
        CHECK(other.trackName(4) == "5 Shaker" && other.midiAutoOn(), "a track's own name and the Auto channel come back with the project");
        proc.setCustomName(4, ""); proc.setMidiAuto(false);
        CHECK(proc.trackName(4) == "5 Low Tom", "an empty name goes back to the sound's");
    }

    // v0.23: the chorus's modes and the reverb's types
    {
        auto setReal = [](DrumSynthProcessor& p, const char* id, float v) { auto* prm = p.apvts.getParameter(id); prm->setValueNotifyingHost(prm->convertTo0to1(v)); };
        auto raw = [](DrumSynthProcessor& p, const char* id) { return p.apvts.getRawParameterValue(id)->load(); };
        DrumSynthProcessor fresh;
        CHECK(int(raw(fresh, "cho_mode")) == 1 && raw(fresh, "rev_motion") > 0.2f && int(raw(fresh, "rev_type")) == 0 && raw(fresh, "dly_motion") > 0.2f,
              "a new project starts on the BBD chorus (mode I), the Hall with Motion and the Digital delay with Motion");
        // a project saved before v0.23: its state has none of the new settings
        juce::MemoryBlock mb; fresh.getStateInformation(mb);
        auto xml = juce::AudioProcessor::getXmlFromBinary(mb.getData(), int(mb.getSize()));
        for (const char* id : { "cho_mode", "cho_hiss", "rev_motion", "rev_type", "rev_char", "dly_type", "dly_char", "dly_motion" })
            for (auto* c : xml->getChildIterator())
                if (c->hasTagName("PARAM") && c->getStringAttribute("id") == id) { xml->removeChildElement(c, true); break; }
        juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary(*xml, old);
        DrumSynthProcessor loaded; loaded.setStateInformation(old.getData(), int(old.getSize()));
        CHECK(int(raw(loaded, "cho_mode")) == 0 && raw(loaded, "rev_motion") == 0.f && raw(loaded, "cho_hiss") == 0.f && int(raw(loaded, "rev_type")) == 0
              && raw(loaded, "dly_motion") == 0.f && int(raw(loaded, "dly_type")) == 0,
              "an older project keeps the chorus, reverb and delay it had (Clean chorus; Hall and Digital without Motion)");

        // the blend: at Chorus 0 nothing changes; at 100% the track goes through the chorus at about the same level
        auto render = [&](float mode, float send) {
            DrumSynthProcessor p; p.testSetSeed(1234u); p.prepareToPlay(sr, block);
            setReal(p, "cho_mode", mode); setReal(p, "sd_chorus", send); setReal(p, "cho_hiss", 0.f);
            std::vector<float> out;
            juce::AudioBuffer<float> buf(2, block);
            for (int b = 0; b < int(1.0 * sr / block); ++b) {
                juce::MidiBuffer midi;
                if (b == 2) midi.addEvent(juce::MidiMessage::noteOn(trackCh(38), 60, (juce::uint8) 110), 0);
                p.processBlock(buf, midi);
                for (int i = 0; i < block; ++i) out.push_back(buf.getSample(0, i));
            }
            return out;
        };
        auto rmsOf = [](const std::vector<float>& v) { double e = 0; for (float x : v) e += double(x) * x; return std::sqrt(e / double(v.size())); };
        const auto clean0 = render(0.f, 0.f), bbd0 = render(1.f, 0.f), bbd1 = render(1.f, 1.f);
        bool same = clean0.size() == bbd0.size();
        for (size_t i = 0; same && i < clean0.size(); ++i) same = clean0[i] == bbd0[i];
        double diff = 0; for (size_t i = 0; i < bbd1.size(); ++i) diff += double(bbd1[i] - bbd0[i]) * (bbd1[i] - bbd0[i]);
        const double lvl = 20 * std::log10(rmsOf(bbd1) / rmsOf(bbd0));
        char m[200]; std::snprintf(m, sizeof m, "the chorus blend: Chorus 0 changes nothing; at 100%% the snare goes through it, %.1f dB against dry", lvl);
        CHECK(same && diff > 1e-4 && std::abs(lvl) < 3.0, m);

        // every reverb and delay type plays the demo cleanly
        bool ok = true;
        for (int t = 0; t < 3; ++t) {
            DrumSynthProcessor p; p.prepareToPlay(sr, block);
            setReal(p, "rev_type", float(t % 2)); setReal(p, "rev_char", 0.6f);
            setReal(p, "dly_type", float(t)); setReal(p, "dly_char", 0.6f);
            setReal(p, "sd_reverb", 0.6f); setReal(p, "ch_reverb", 0.4f); setReal(p, "sd_delay", 0.5f); setReal(p, "ch_delay", 0.5f);
            p.setInternalPlay(true);
            juce::AudioBuffer<float> buf(2, block); juce::MidiBuffer none; float peak = 0.f; bool finite = true;
            for (int b = 0; b < int(3.0 * sr / block); ++b) {
                p.processBlock(buf, none);
                for (int c = 0; c < 2; ++c) for (int i = 0; i < block; ++i) { const float x = buf.getSample(c, i); finite = finite && std::isfinite(x); peak = std::max(peak, std::abs(x)); }
            }
            ok = ok && finite && peak > 0.05f && peak < 2.f;
        }
        CHECK(ok, "the demo plays cleanly through each reverb type (Hall, Plate) and delay type (Digital, Tape, Bucket)");
    }

    // v0.24: the master limiter and Bounce
    {
        auto setReal = [](DrumSynthProcessor& p, const char* id, float v) { auto* prm = p.apvts.getParameter(id); prm->setValueNotifyingHost(prm->convertTo0to1(v)); };
        auto raw = [](DrumSynthProcessor& p, const char* id) { return p.apvts.getRawParameterValue(id)->load(); };
        {
            DrumSynthProcessor fresh; fresh.prepareToPlay(sr, block);
            CHECK(int(raw(fresh, "lim_on")) == 1 && fresh.getLatencySamples() == drums::Voice<drums::BodyCore>::latencySamples(sr) + int(std::lround(0.0015 * sr)) + drums::TruePeakDetector::kDelay,
                  "a new project has the limiter on; the latency reported includes its 1.5 ms lookahead (and the true-peak detector's 6 samples)");
            juce::MemoryBlock mb; fresh.getStateInformation(mb);
            auto xml = juce::AudioProcessor::getXmlFromBinary(mb.getData(), int(mb.getSize()));
            for (const char* id : { "lim_on", "lim_gain", "lim_ceiling", "lim_release" })
                for (auto* c : xml->getChildIterator())
                    if (c->hasTagName("PARAM") && c->getStringAttribute("id") == id) { xml->removeChildElement(c, true); break; }
            juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary(*xml, old);
            DrumSynthProcessor loaded; loaded.setStateInformation(old.getData(), int(old.getSize()));
            CHECK(int(raw(loaded, "lim_on")) == 0, "an older project opens with the limiter off, so it sounds as it did");
        }
        {   // pushed hard, nothing passes the ceiling
            DrumSynthProcessor p; p.prepareToPlay(sr, block);
            setReal(p, "lim_gain", 18.f); setReal(p, "lim_ceiling", -1.f); setReal(p, "master", 6.f);
            p.setInternalPlay(true);
            juce::AudioBuffer<float> buf(2, block); juce::MidiBuffer none; float peak = 0.f;
            for (int b = 0; b < int(4.0 * sr / block); ++b) { p.processBlock(buf, none); peak = std::max({ peak, buf.getMagnitude(0, 0, block), buf.getMagnitude(1, 0, block) }); }
            char m[160]; std::snprintf(m, sizeof m, "the limiter: the demo with +18 dB into it and the master at +6 dB peaks at %.2f dB (ceiling -1 dB)", 20.0 * std::log10(peak));
            CHECK(peak <= std::pow(10.f, -1.f / 20.f) + 1e-5f && peak > 0.5f, m);
            CHECK(p.takeLimiterReductionDb() < -3.f, "and it reports its gain reduction");
        }
        {   // Bounce: the pattern as a loop, on the grid, the length of the pattern
            DrumSynthProcessor p; p.testSetSeed(777u); p.prepareToPlay(sr, block);
            const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("DrumSynthBounceTest");
            dir.deleteRecursively(); dir.createDirectory();
            auto readWav = [](const juce::File& f, juce::AudioBuffer<float>& out, double& rate, juce::StringPairArray& meta) {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatReader> r(wav.createReaderFor(new juce::FileInputStream(f), true));
                if (!r) return false;
                out.setSize(int(r->numChannels), int(r->lengthInSamples)); r->read(&out, 0, int(r->lengthInSamples), 0, true, true);
                rate = r->sampleRate; meta = r->metadataValues;
                return r->bitsPerSample == 24;
            };
            // (trig conditions aside: the bounce's first pass counts as the first, the live one below doesn't)
            auto noConditions = [](seq::State& s) { for (auto& T : s.patterns[0].tracks) for (auto& st : T.steps) st.cond = 0; };
            p.history().editPattern(0, "test", noConditions);
            const double bpm = p.currentTempo();
            const int len = p.sequencer().state().patterns[0].length;
            DrumSynthProcessor::BounceSpec spec; spec.pattern = 0; spec.passes = 2;
            juce::String msg;
            const auto f = dir.getChildFile("loop.wav");
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            const int64_t frames = p.renderBounce(spec, f, nullptr, [] { return false; }, msg);
            std::printf("      bounce speed: %.0fx real time\n", (double(frames) / sr) / ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0));
            const int64_t want = std::llround(2.0 * len / 4.0 * 60.0 / bpm * sr);
            juce::AudioBuffer<float> b; double rate = 0; juce::StringPairArray meta;
            const bool read = readWav(f, b, rate, meta);
            std::printf("      bounce: %lld frames (%lld for two passes at %.1f BPM); %s\n", (long long) frames, (long long) want, bpm, msg.toRawUTF8());
            CHECK(read && frames == want && b.getNumSamples() == int(want) && b.getNumChannels() == 2 && rate == sr,
                  "Bounce: a pattern's loop is exactly its length (two passes here), 24-bit stereo at the session's rate");
            CHECK(meta.getValue(juce::WavAudioFormat::acidBeats, "") == juce::String(len * 2 / 4) && std::abs(meta.getValue(juce::WavAudioFormat::acidTempo, "0").getDoubleValue() - bpm) < 0.01,
                  "and it is tagged with its tempo and length in beats, so a DAW (or the Sample machine) knows it is a loop");
            // the same thing played live, latency taken out: the bounce's first pass is the live second pass (the first is its run-in)
            DrumSynthProcessor live; live.testSetSeed(777u); live.prepareToPlay(sr, block);
            live.history().editPattern(0, "test", noConditions);
            live.setInternalPlay(true);
            const int lat = live.getLatencySamples();
            const int64_t passLen = want / 2, need = passLen + lat + passLen + block;
            std::vector<float> lv; lv.reserve(size_t(need));
            juce::AudioBuffer<float> buf(2, block); juce::MidiBuffer none;
            while (int64_t(lv.size()) < need) { live.processBlock(buf, none); for (int i = 0; i < block; ++i) lv.push_back(buf.getSample(0, i)); }
            // where the bounce's second pass best lines up with the live second pass (in samples)
            const float* bo = b.getReadPointer(0);
            auto corr = [&](int lag) { double c = 0; for (int64_t i = 0; i < passLen - 24; i += 3) c += double(bo[i]) * lv[size_t(passLen + lat + lag + i)]; return c; };
            int bestLag = 0; double best = -1e30;
            for (int lag = -24; lag <= 24; ++lag) { const double c = corr(lag); if (c > best) { best = c; bestLag = lag; } }
            double eb = 0, el = 0; for (int64_t i = 0; i < passLen; ++i) { eb += double(bo[i]) * bo[i]; el += double(lv[size_t(passLen + lat + i)]) * lv[size_t(passLen + lat + i)]; }
            const double levelDiff = 10.0 * std::log10(eb / el);
            std::printf("      against playing it live: lined up at %+d samples, level %+.2f dB\n", bestLag, levelDiff);
            CHECK(bestLag == 0 && std::abs(levelDiff) < 0.1, "it sounds as the pattern plays live, on the same samples (latency taken out)");
            // seamless: the step from the last sample back to the first is like any other step
            // (the demo as it is, conditions and all: stripped, its cymbal lands right on the seam's first sample)
            DrumSynthProcessor orig; orig.testSetSeed(777u); orig.prepareToPlay(sr, block);
            const auto of = dir.getChildFile("demo.wav"); juce::String om;
            orig.renderBounce(spec, of, nullptr, [] { return false; }, om);
            juce::AudioBuffer<float> ob; juce::StringPairArray ometa; double orate = 0;
            readWav(of, ob, orate, ometa);
            const float* oo = ob.getReadPointer(0);
            double typical = 0; for (int i = 1; i < ob.getNumSamples(); ++i) typical += std::abs(oo[i] - oo[i - 1]); typical /= double(ob.getNumSamples() - 1);
            const double wrap = std::abs(oo[0] - oo[ob.getNumSamples() - 1]);
            std::printf("      the loop's seam: %.4f (a typical step %.4f)\n", wrap, typical);
            CHECK(wrap < 8.0 * typical + 0.01, "the loop is seamless: its tails come round to the start");
            {   // v0.26: a kick marked 1st plays in the loop's first pass only (it used to be lost to the run-in pass)
                uint8_t first = 0;
                for (size_t c = 0; c < seq::conditions().size(); ++c) if (seq::conditions()[c].type == seq::CondType::First) first = uint8_t(c);
                DrumSynthProcessor q; q.testSetSeed(777u); q.prepareToPlay(sr, block);
                q.history().editPattern(0, "test", [first](seq::State& s) {
                    s.patterns[0] = seq::Pattern {}; s.patterns[0].tracks[0].steps[0].on = 1; s.patterns[0].tracks[0].steps[0].vel = 110; s.patterns[0].tracks[0].steps[0].cond = first; });
                const auto qf = dir.getChildFile("first.wav"); juce::String qm;
                q.renderBounce(spec, qf, nullptr, [] { return false; }, qm);
                juce::AudioBuffer<float> qb; juce::StringPairArray qmeta; double qr = 0;
                const bool qread = readWav(qf, qb, qr, qmeta);
                const int half = qb.getNumSamples() / 2, beat = int(60.0 / bpm * sr);
                const float p1 = qread ? qb.getMagnitude(0, 0, beat) : 0.f, p2 = qread ? qb.getMagnitude(0, half, beat) : 1.f;
                char qmsg[160]; std::snprintf(qmsg, sizeof qmsg, "Bounce: a 1st trig on step 1 is in the loop's first pass (%.3f) and not its second (%.5f)", p1, p2);
                CHECK(qread && p1 > 0.05f && p2 < 0.01f, qmsg);
            }
            // the song, through the background job: start to end, then its tails
            p.editSong([](seq::Song& sg) { sg.numRows = 2; sg.rows[0] = { 0, 1, 0 }; sg.rows[1] = { 0, 2, 0 }; });
            DrumSynthProcessor::BounceSpec songSpec; songSpec.song = true;
            const auto sf = dir.getChildFile("song.wav");
            CHECK(p.startBounce(songSpec, sf) && p.bouncing() && !p.startBounce(songSpec, sf), "a bounce runs in the background, one at a time");
            juce::File got; juce::String smsg;
            for (int i = 0; i < 2000 && !p.takeBounceResult(got, smsg); ++i) juce::Thread::sleep(10);
            juce::AudioBuffer<float> sb; juce::StringPairArray smeta;
            const bool sread = got == sf && readWav(sf, sb, rate, smeta);
            const int64_t songLen = std::llround(3.0 * len / 4.0 * 60.0 / bpm * sr);
            std::printf("      song: %.2f s for %.2f s of rows; %s\n", sb.getNumSamples() / sr, songLen / sr, smsg.toRawUTF8());
            const float endPeak = sread ? sb.getMagnitude(sb.getNumSamples() - int(0.1 * sr), int(0.1 * sr)) : 1.f;
            CHECK(sread && sb.getNumSamples() > songLen + int(0.4 * sr) && sb.getNumSamples() < songLen + int(20.5 * sr) && endPeak < 0.001f,
                  "the song bounces from its first row to its last, then until its tails die away");
            // cancelling stops it and leaves no file
            const auto cf = dir.getChildFile("cancelled.wav");
            p.startBounce(songSpec, cf); p.cancelBounce();
            CHECK(!p.bouncing() && !cf.existsAsFile() && !cf.getSiblingFile("cancelled.part").existsAsFile(), "a cancelled bounce leaves nothing behind");
            dir.deleteRecursively();
        }
    }

    // silence after everything has decayed
    {
        juce::AudioBuffer<float> buf(2, block); juce::MidiBuffer none;
        for (int i = 0; i < int(8 * sr / block); ++i) proc.processBlock(buf, none);
        proc.processBlock(buf, none);
        CHECK(buf.getMagnitude(0, block) < 1e-6f, "silent once all sounds have finished");
    }

    // a knob change reaches the sound: kick at minimum level is silent
    if (auto* lvl = proc.apvts.getParameter("bd_level")) {
        lvl->setValueNotifyingHost(0.f);
        { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < 40; ++i) proc.processBlock(b, none); }
        CHECK(playNote(proc, 36, 0.5f, sr, block) < 1e-6f, "kick level at minimum is silent");
        lvl->setValueNotifyingHost(lvl->getDefaultValue());
    }

    // state save / restore
    {
        auto* tune = proc.apvts.getParameter("sd_m1");   // snare Tune (machine knob 1)
        tune->setValueNotifyingHost(0.8f);
        juce::MemoryBlock mb; proc.getStateInformation(mb);
        tune->setValueNotifyingHost(0.1f);
        proc.setStateInformation(mb.getData(), int(mb.getSize()));
        CHECK(std::abs(tune->getValue() - 0.8f) < 1e-4f, "state restores snare tune");
        std::printf("      snare tune shows as \"%s\"\n", tune->getCurrentValueAsText().toRawUTF8());
        tune->setValueNotifyingHost(tune->getDefaultValue());
    }

    // value text for a few knobs
    for (auto id : { "bd_m1", "bd_m5", "cp_m3", "ch_m1", "lt_pan", "cb_m2", "bd_lfo_dest", "master" })
        if (auto* prm = proc.apvts.getParameter(id))
            std::printf("      %-12s %s\n", id, prm->getCurrentValueAsText().toRawUTF8());

    // sequencer: the demo pattern plays on the internal clock
    {
        const auto before = proc.hitCount(0);
        proc.setInternalPlay(true);
        juce::AudioBuffer<float> buf(2, block); juce::MidiBuffer none;
        float peak = 0.f;
        for (int i = 0; i < int(4.0 * sr / block); ++i) { proc.processBlock(buf, none); peak = juce::jmax(peak, buf.getMagnitude(0, block)); }
        CHECK(proc.transportState() == DrumSynthProcessor::Internal, "internal clock runs when Play is pressed");
        CHECK(proc.hitCount(0) - before >= 6 && peak > 0.1f && peak <= 1.0f, ("demo pattern plays: " + juce::String(int(proc.hitCount(0) - before))
              + " kicks in 4 s, peak " + juce::String(juce::Decibels::gainToDecibels(peak), 1) + " dB").toRawUTF8());
        proc.selectPattern(2);
        CHECK(proc.sequencer().queued.load() == 2 && proc.sequencer().current.load() == 0, "pattern change is queued while playing");
        for (int i = 0; i < int(2.1 * sr / block); ++i) proc.processBlock(buf, none);
        CHECK(proc.sequencer().current.load() == 2, "queued pattern starts at the end of the pattern");
        proc.setInternalPlay(false);
        proc.processBlock(buf, none);
        CHECK(proc.transportState() == DrumSynthProcessor::Stopped, "Stop stops the internal clock");
        proc.selectPattern(0);
        CHECK(proc.sequencer().current.load() == 0, "pattern changes immediately when stopped");
    }

    // MIDI out: a pattern written as a MIDI file, read back
    {
        DrumSynthProcessor t; t.setPlayConfigDetails(0, 2, sr, block); t.prepareToPlay(sr, block);
        int ch = 0; for (size_t i = 0; i < drums::kitSlots().size(); ++i) if (drums::kitSlots()[i].id == "ch") ch = int(i);
        t.editSequencer([ch](seq::State& st) {
            auto& P = st.patterns[5]; P = seq::Pattern {}; P.length = 16;
            for (int k = 0; k < 16; k += 4) { P.tracks[0].steps[k].on = 1; P.tracks[0].steps[k].vel = 100; }
            for (int k = 1; k < 16; k += 2) { P.tracks[ch].steps[k].on = 1; P.tracks[ch].steps[k].vel = 64; }
        });
        const auto f = ui::writePatternMidi(t, 5, juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ds_test.mid"));
        juce::MidiFile mf; bool ok = false;
        if (auto in = f.createInputStream()) ok = mf.readFrom(*in);
        int kicks = 0, hats = 0; std::vector<double> kickAt; bool tempo = false;
        if (ok && mf.getNumTracks() > 0)
            for (const auto* ev : *mf.getTrack(0)) {
                const auto& m = ev->message;
                if (m.isTempoMetaEvent()) tempo = true;
                if (m.isNoteOn() && m.getChannel() == 1) { ++kicks; kickAt.push_back(m.getTimeStamp()); }
                if (m.isNoteOn() && m.getChannel() == 8) ++hats;
            }
        std::printf("      MIDI: %d kicks, %d hats, kicks at ticks %s\n", kicks, hats,
                    kickAt.size() == 4 ? (juce::String(kickAt[0]) + ", " + juce::String(kickAt[1]) + ", " + juce::String(kickAt[2]) + ", " + juce::String(kickAt[3])).toRawUTF8() : "?");
        CHECK(ok && tempo && kicks == 4 && hats == 8 && kickAt.size() == 4 && kickAt[1] == 960.0 && kickAt[3] == 2880.0,
              "MIDI out: a one-bar pattern comes out as one bar of notes on the tracks' channels, on the beat");
        f.deleteFile();

        // a Bass line: its notes come out pitched, on channel 2, held to the next note
        int u1 = 0; for (size_t i = 0; i < drums::kitSlots().size(); ++i) if (drums::kitSlots()[i].id == "u1") u1 = int(i);
        const auto& ud = drums::kitSlots()[size_t(u1)];
        setMachine(t, "u1", drums::bassMachineIndex(ud));
        const auto* noteSpec = drums::machineSpec(ud, drums::bassMachineIndex(ud), drums::BassCore::Note);
        t.editSequencer([u1, noteSpec](seq::State& st) {
            auto& P = st.patterns[6]; P = seq::Pattern {}; P.length = 16;
            const int line[] = { 36, 36, 48, 39 };
            for (int k = 0; k < 4; ++k) { auto& s = P.tracks[u1].steps[k * 2]; s.on = 1; s.vel = 100; s.locks[0] = drums::machineToNorm(*noteSpec, float(line[k])); }
        });
        const auto g = ui::writePatternMidi(t, 6, juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ds_bass.mid"));
        juce::MidiFile bf; bool bok = false;
        if (auto in = g.createInputStream()) bok = bf.readFrom(*in);
        juce::String got; int lenOk = 0;
        if (bok && bf.getNumTracks() > 0) {
            auto* tr = bf.getTrack(0);
            for (int i = 0; i < tr->getNumEvents(); ++i) {
                const auto& m = tr->getEventPointer(i)->message;
                if (!m.isNoteOn() || m.getChannel() != 12) continue;
                got << m.getNoteNumber() << " ";
                if (auto* off = tr->getEventPointer(i)->noteOffObject) {
                    const double len = off->message.getTimeStamp() - m.getTimeStamp();
                    if (len > 200 && len < 240) ++lenOk;   // a 16th (240 ticks) less a hair
                }
            }
        }
        std::printf("      Bass notes out: %s\n", got.toRawUTF8());
        CHECK(bok && got.trim() == "36 36 48 39" && lenOk == 4, "MIDI out: a Bass line comes out pitched on channel 12, a 16th each");
        g.deleteFile();
        setMachine(t, "u1", drums::sampleMachineIndex(ud));
    }

    // Stop means silence: a held sample, a full-feedback delay and a long reverb all stop with the sequencer
    {
        DrumSynthProcessor t; t.setPlayConfigDetails(0, 2, sr, block); t.prepareToPlay(sr, block);
        int u1 = 0; for (size_t i = 0; i < drums::kitSlots().size(); ++i) if (drums::kitSlots()[i].id == "u1") u1 = int(i);
        std::vector<float> tone(size_t(6.0 * sr));
        for (size_t i = 0; i < tone.size(); ++i) tone[i] = 0.5f * float(std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * double(i) / sr));
        t.samples().loadBuffer(u1, tone, sr, "tone.wav", "");
        auto set = [&](const juce::String& id, float real) { auto* prm = t.apvts.getParameter(id); prm->setValueNotifyingHost(prm->convertTo0to1(real)); };
        t.apvts.getParameter("u1_m7")->setValueNotifyingHost(1.f);   // Hold: forever
        set("u1_delay", 1.f); set("u1_reverb", 1.f); set("dly_feedback", 1.f); set("rev_decay", 12.f);
        t.editSequencer([u1](seq::State& st) { st.patterns[0].tracks[size_t(u1)].steps[0].on = 1; });
        juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none;
        t.setInternalPlay(true);
        float playing = 0.f;
        for (int i = 0; i < int(1.5 * sr / block); ++i) { t.processBlock(b, none); playing = std::max(playing, b.getMagnitude(0, block)); }
        t.setInternalPlay(false);
        std::vector<float> after;
        for (int i = 0; i < int(2.0 * sr / block); ++i) { t.processBlock(b, none); for (int k = 0; k < block; ++k) after.push_back(b.getSample(0, k)); }
        float tail = 0.f, fadeStep = 0.f, lastStep = 0.f;
        for (size_t i = size_t(0.03 * sr); i < after.size(); ++i) tail = std::max(tail, std::abs(after[i]));
        float late = 0.f;   // after 100 ms: nothing at all (no echo, no reverb)
        for (size_t i = size_t(0.1 * sr); i < after.size(); ++i) late = std::max(late, std::abs(after[i]));
        for (size_t i = 1; i < size_t(0.03 * sr); ++i) fadeStep = std::max(fadeStep, std::abs(after[i] - after[i - 1]));
        for (size_t i = 1; i < size_t(0.03 * sr); ++i) lastStep = std::max(lastStep, std::abs(after[i]));
        std::printf("      playing peak %.1f dB; after stop: from 30 ms %.1f dB, from 100 ms %.1f dB\n", juce::Decibels::gainToDecibels(playing), juce::Decibels::gainToDecibels(tail, -150.f), juce::Decibels::gainToDecibels(late, -200.f));
        CHECK(playing > 0.1f && tail < 0.002f && late < 1e-5f, "stop: a held sample, the delay at full feedback and a 12 s reverb are gone 30 ms after Stop, and fully silent after 100 ms");
        CHECK(fadeStep < 0.1f, "stop: the cut is a fade (no click)");
        t.audition(u1, 0.9f);
        float again = 0.f;
        for (int i = 0; i < int(0.3 * sr / block); ++i) { t.processBlock(b, none); again = std::max(again, b.getMagnitude(0, block)); }
        CHECK(again > 0.1f, "stop: pads still play straight after stopping");
        juce::MidiBuffer off; off.addEvent(juce::MidiMessage::allSoundOff(1), 0);
        t.processBlock(b, off);
        float afterOff = 0.f;
        for (int i = 0; i < int(0.5 * sr / block); ++i) { t.processBlock(b, none); if (i * block > int(0.1 * sr)) afterOff = std::max(afterOff, b.getMagnitude(0, block)); }
        CHECK(afterOff < 1e-5f, "stop: MIDI All Sound Off silences everything too");
    }

    // sequencer data is saved and restored with the project
    {
        proc.editSequencer([](seq::State& s) { s.patterns[5].tracks[3].steps[37].on = 1; s.patterns[5].tracks[3].steps[37].locks[2] = 0.25f;
                                               s.patterns[5].tracks[3].length = 48; s.mutes[7] = 1; });
        juce::MemoryBlock mb; proc.getStateInformation(mb);
        std::printf("      saved state is %d KB\n", int(mb.getSize() / 1024));
        proc.editSequencer([](seq::State& s) { s.patterns[5] = seq::Pattern {}; s.mutes[7] = 0; });
        proc.setStateInformation(mb.getData(), int(mb.getSize()));
        const auto& P = proc.sequencer().state().patterns[5];
        CHECK(P.tracks[3].steps[37].on && std::abs(P.tracks[3].steps[37].locks[2] - 0.25f) < 1e-6f && P.tracks[3].length == 48
              && proc.sequencer().state().mutes[7] == 1, "patterns, locks, lengths and mutes survive save/load");
        CHECK(proc.sequencer().state().patterns[0].tracks[0].steps[0].isOn() && proc.sequencer().state().patterns[0].tracks[0].steps[0].accent(), "demo pattern (with its accents) survives save/load");
        proc.editSequencer([](seq::State& s) { s.patterns[5] = seq::Pattern {}; s.mutes[7] = 0; });
    }

    // a project saved by v0.3/v0.4 (24 locks per step) loads and converts
    {
        auto old = std::make_unique<seq::legacy::StateV2>();
        old->patterns[4].tracks[0].steps[3].on = 3;                 // trig + accent
        old->patterns[4].tracks[0].steps[3].locks[4] = 250.f;       // kick Decay lock
        old->patterns[4].tracks[0].length = 32;
        juce::MemoryOutputStream z;
        { juce::GZIPCompressorOutputStream gz(z, 9); gz.write(old.get(), sizeof(seq::legacy::StateV2)); }
        auto xml = proc.apvts.copyState().createXml();
        auto* el = xml->createNewChildElement("Sequencer");
        el->setAttribute("bytes", int(sizeof(seq::legacy::StateV2)));
        el->setAttribute("pattern", 4);
        el->setAttribute("data", z.getMemoryBlock().toBase64Encoding());
        juce::MemoryBlock mb; DrumSynthProcessor::copyXmlToBinary(*xml, mb);
        proc.setStateInformation(mb.getData(), int(mb.getSize()));
        const auto& st = proc.sequencer().state().patterns[4].tracks[0];
        const float decayMs = drums::machineToReal(drums::kitSlots()[0].machines[0].params[4], st.steps[3].locks[4]);
        CHECK(proc.sequencer().current.load() == 4 && st.steps[3].isOn() && st.steps[3].accent() && std::abs(decayMs - 250.f) < 0.5f
              && !drums::isLocked(st.steps[3].locks[30]) && st.length == 32, "a v0.4 project's patterns load and convert");
        proc.editSequencer([](seq::State& s2) { s2.patterns[4] = seq::Pattern {}; demo::load(s2.patterns[0]); });
        proc.selectPattern(0);
    }

    // a project saved by v0.5/v0.6 (sounds' own knob names, real units) converts to machine knobs
    {
        auto xml = proc.apvts.copyState().createXml();
        auto drop = [&](const juce::String& id) { for (auto* c : xml->getChildIterator()) if (c->getStringAttribute("id") == id) { xml->removeChildElement(c, true); return; } };
        drop("sd_m1"); drop("sd_m2");
        auto add = [&](const juce::String& id, double v) { auto* c = xml->createNewChildElement("PARAM"); c->setAttribute("id", id); c->setAttribute("value", v); };
        add("sd_tune", 300.0);                       // snare Tune, Hz
        for (auto* c : xml->getChildIterator()) if (c->getStringAttribute("id") == "sd_lfo_dest") c->setAttribute("value", 12.0);  // old: Cutoff
        auto old = std::make_unique<seq::legacy::StateV3>();
        auto& stp = old->patterns[0].tracks[1].steps[4];
        stp.on = 1; stp.locks[1] = 12.f;             // snare Sweep lock, semitones (old index 1)
        stp.locks[6 + drums::Cutoff] = 900.f;        // snare Cutoff lock (old index 6 + 5)
        juce::MemoryOutputStream z;
        { juce::GZIPCompressorOutputStream gz(z, 9); gz.write(old.get(), sizeof(seq::legacy::StateV3)); }
        auto* el = xml->createNewChildElement("Sequencer");
        el->setAttribute("bytes", int(sizeof(seq::legacy::StateV3))); el->setAttribute("pattern", 0);
        el->setAttribute("data", z.getMemoryBlock().toBase64Encoding());
        juce::MemoryBlock mb; DrumSynthProcessor::copyXmlToBinary(*xml, mb);
        proc.setStateInformation(mb.getData(), int(mb.getSize()));
        const auto& sd = drums::kitSlots()[1];
        const float tune = drums::machineToReal(sd.machines[0].params[0], proc.apvts.getRawParameterValue("sd_m1")->load());
        const float dest = proc.apvts.getRawParameterValue("sd_lfo_dest")->load();
        const auto& ns = proc.sequencer().state().patterns[0].tracks[1].steps[4];
        const float sweep = drums::machineToReal(sd.machines[0].params[1], ns.locks[1]);
        CHECK(std::abs(tune - 300.f) < 0.5f && int(dest) == drums::NumMachineParams + drums::Cutoff + 1
              && std::abs(sweep - 12.f) < 0.05f && ns.locks[drums::NumMachineParams + drums::Cutoff] == 900.f
              && proc.sequencer().state().magic == seq::State::kMagic,
              "a v0.6 project converts: snare Tune, LFO destination and locks land on the right knobs");
        proc.editSequencer([](seq::State& s2) { demo::load(s2.patterns[0]); });
        proc.apvts.getParameter("sd_lfo_dest")->setValueNotifyingHost(0.f);
    }

    // machines: switching the snare to FM changes its sound and its knobs' meaning
    {
        auto hit = [&]() {
            juce::AudioBuffer<float> buf(2, block); juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOn(trackCh(38), 60, (juce::uint8) 110), 0);
            double e = 0; std::vector<float> first;
            for (int i = 0; i < int(0.3 * sr / block); ++i) {
                proc.processBlock(buf, m); m.clear();
                for (int k = 0; k < block; ++k) first.push_back(buf.getSample(0, k));
                e += buf.getRMSLevel(0, 0, block);
            }
            return first;
        };
        auto* mp = proc.apvts.getParameter("sd_machine");
        const auto analog = hit();
        mp->setValueNotifyingHost(mp->convertTo0to1(1.f));
        const auto& sd = drums::kitSlots()[1];
        for (int i = 0; i < drums::NumMachineParams; ++i)   // load FM defaults, as the editor does
            proc.apvts.getParameter("sd_m" + juce::String(i + 1))->setValueNotifyingHost(drums::machineToNorm(sd.machines[1].params[size_t(i)], sd.machines[1].params[size_t(i)].def));
        { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; proc.processBlock(b, none); }
        const auto fm = hit();
        double diff = 0, en = 0; for (size_t i = 0; i < fm.size(); ++i) { diff += std::pow(fm[i] - analog[i], 2.0); en += fm[i] * fm[i]; }
        const auto bodyText = proc.apvts.getParameter("sd_m3")->getCurrentValueAsText();
        const auto bodyName = juce::String(drums::knobName(sd, drums::MachineFm, 2));
        CHECK(en > 1e-3 && diff > en * 0.3 && bodyName == "Body" && bodyText == "55%",
              ("FM snare sounds different and its third knob reads as " + bodyName + " " + bodyText).toRawUTF8());
        mp->setValueNotifyingHost(0.f);
        for (int i = 0; i < drums::NumMachineParams && i < int(sd.machines[0].params.size()); ++i)
            proc.apvts.getParameter("sd_m" + juce::String(i + 1))->setValueNotifyingHost(drums::machineToNorm(sd.machines[0].params[size_t(i)], sd.machines[0].params[size_t(i)].def));
    }

    // ---- Sample machine ------------------------------------------------------
    const auto tmp = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("drumsynth_test");
    tmp.createDirectory();
    const auto wavFile = tmp.getChildFile("snare_room_02.wav");
    writeTestSample(wavFile, 44100.0, 0.82);
    {
        juce::MemoryBlock before; proc.getStateInformation(before);
        auto& bank = proc.samples();
        proc.apvts.getParameter("sd_reverb")->setValueNotifyingHost(0.f);
        const bool ok = bank.loadNow(1, wavFile);
        const auto info = bank.info(1);
        CHECK(ok && info.name == "snare_room_02.wav" && std::abs(info.seconds - 0.82) < 0.001 && info.embedded && !info.missing,
              "a stereo WAV loads into the snare track (0.82 s, kept in the project by default)");
        setMachine(proc, "sd", drums::MachineSample);
        const float peak = playNote(proc, 38, 0.3f, sr, block);
        const float pos = proc.samplePosition(1);
        CHECK(peak > 0.1f && pos > 0.3f && pos < 0.4f,
              ("the Sample machine plays it (peak " + juce::String(juce::Decibels::gainToDecibels(peak), 1)
               + " dB), playhead at " + juce::String(pos, 3) + " after 0.3 s").toRawUTF8());
        playNote(proc, 0, 1.5f, sr, block);   // let it finish

        // saved inside the project: a new instance gets the same sound back
        juce::MemoryBlock embedded; proc.getStateInformation(embedded);
        {
            DrumSynthProcessor p2; p2.setPlayConfigDetails(0, 2, sr, block); p2.prepareToPlay(sr, block);
            p2.setStateInformation(embedded.getData(), int(embedded.getSize()));
            const auto a = bank.sample(1), b = p2.samples().sample(1);
            float diff = 1.f;
            if (a && b && a->frames == b->frames) { diff = 0.f; for (int i = 0; i < a->frames; ++i) diff = std::max(diff, std::abs(a->at(i) - b->at(i))); }
            const float peak2 = playNote(p2, 38, 0.6f, sr, block), peak1 = playNote(proc, 38, 0.6f, sr, block);
            CHECK(diff < 1e-5f && std::abs(juce::Decibels::gainToDecibels(peak2) - juce::Decibels::gainToDecibels(peak1)) < 0.5f,
                  ("kept in the project: reloads without the file (largest difference " + juce::String(diff, 7) + "), plays at "
                   + juce::String(juce::Decibels::gainToDecibels(peak2), 1) + " vs " + juce::String(juce::Decibels::gainToDecibels(peak1), 1) + " dB").toRawUTF8());
            playNote(proc, 0, 1.5f, sr, block);
        }
        // linked: only the path is saved; reloads from the file, and says so when the file has gone
        bank.setEmbedded(1, false);
        juce::MemoryBlock linked; proc.getStateInformation(linked);
        {
            DrumSynthProcessor p3; p3.setPlayConfigDetails(0, 2, sr, block); p3.prepareToPlay(sr, block);
            p3.setStateInformation(linked.getData(), int(linked.getSize()));
            const auto i3 = p3.samples().info(1);
            CHECK(linked.getSize() + 20000 < embedded.getSize() && !i3.embedded && p3.samples().sample(1) != nullptr && playNote(p3, 38, 0.3f, sr, block) > 0.1f,
                  ("linked: the project is " + juce::String(int(embedded.getSize() - linked.getSize()) / 1024) + " KB smaller and reloads from the file").toRawUTF8());
        }
        {
            const auto moved = tmp.getChildFile("moved.wav");
            wavFile.moveFileTo(moved);
            DrumSynthProcessor p4; p4.setPlayConfigDetails(0, 2, sr, block); p4.prepareToPlay(sr, block);
            p4.setStateInformation(linked.getData(), int(linked.getSize()));
            const auto i4 = p4.samples().info(1);
            CHECK(i4.missing && i4.name == "snare_room_02.wav" && p4.samples().sample(1) == nullptr && playNote(p4, 38, 0.3f, sr, block) < 1e-4f,
                  "linked file moved: the track says which file is missing and stays silent");
            moved.moveFileTo(wavFile);
        }
        bank.setEmbedded(1, true);

        // AIFF (and AIFF-C), as well as WAV
        {
            const auto aif = tmp.getChildFile("snare_room_02.aif");
            {
                juce::AudioFormatManager fm; fm.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(wavFile));
                juce::AudioBuffer<float> b(int(r->numChannels), int(r->lengthInSamples));
                r->read(&b, 0, b.getNumSamples(), 0, true, true);
                aif.deleteFile();
                std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream>(aif);
                juce::AiffAudioFormat fmt;
                auto w = fmt.createWriterFor(os, juce::AudioFormatWriterOptions{}.withSampleRate(r->sampleRate).withNumChannels(2).withBitsPerSample(16));
                w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
            }
            DrumSynthProcessor pa;
            const bool ok = pa.samples().loadNow(5, aif);
            const auto ia = pa.samples().info(5);
            CHECK(ok && ia.name == "snare_room_02.aif" && std::abs(ia.seconds - 0.82) < 0.001,
                  ("an AIFF file loads (" + juce::String(ia.seconds, 2) + " s)").toRawUTF8());
            aif.deleteFile();
        }

        // odd sample rates, long files and files that aren't audio
        {
            const auto odd = tmp.getChildFile("odd_rate.wav");
            writeTestSample(odd, 37800.0, 0.3);
            DrumSynthProcessor p5; p5.setPlayConfigDetails(0, 2, sr, block); p5.prepareToPlay(sr, block);
            p5.samples().loadNow(2, odd);
            juce::MemoryBlock m5; p5.getStateInformation(m5);
            odd.deleteFile();
            DrumSynthProcessor p6; p6.setStateInformation(m5.getData(), int(m5.getSize()));
            const auto i6 = p6.samples().info(2);
            CHECK(p6.samples().sample(2) != nullptr && std::abs(i6.rate - 37800.0) < 0.5,
                  "a 37.8 kHz file (which FLAC can't store) is kept in the project anyway");
            const auto longFile = tmp.getChildFile("long.wav");
            writeTestSample(longFile, 22050.0, 31.0);
            p6.samples().loadNow(3, longFile);
            const auto i7 = p6.samples().info(3);
            const auto junk = tmp.getChildFile("notes.wav");
            junk.replaceWithText("not audio");
            const bool junkOk = p6.samples().loadNow(4, junk);
            CHECK(i7.trimmed && std::abs(i7.seconds - 30.0) < 0.01 && !junkOk && p6.samples().info(4).error.isNotEmpty(),
                  "a 31 s file is cut to 30 s; a file that isn't audio is refused with a reason");
            longFile.deleteFile(); junk.deleteFile();
        }

        // a project from before samples clears the tracks
        proc.setStateInformation(before.getData(), int(before.getSize()));
        CHECK(bank.info(1).name.isEmpty() && bank.sample(1) == nullptr && int(proc.apvts.getRawParameterValue("sd_machine")->load()) == 0,
              "loading a project without samples clears them");
        playNote(proc, 0, 0.5f, sr, block);
    }

    // ---- undo ----------------------------------------------------------------
    {
        auto& h = proc.history();
        h.clear();
        auto* cut = proc.apvts.getParameter("sd_cutoff");
        const float before = cut->getValue();
        cut->beginChangeGesture(); cut->setValueNotifyingHost(0.2f); cut->setValueNotifyingHost(0.3f); cut->endChangeGesture();
        const bool recorded = h.canUndo();
        h.undo();
        const float undone = cut->getValue();
        h.redo();
        const float redone = cut->getValue();
        h.undo();
        cut->setValueNotifyingHost(0.7f);   // automation: no gesture
        const bool automationIgnored = h.canRedo();   // a recorded change would have cleared Redo
        cut->setValueNotifyingHost(before);
        CHECK(recorded && std::abs(undone - before) < 1e-5f && std::abs(redone - 0.3f) < 1e-5f && automationIgnored && h.redoName() == cut->getName(64),
              "undo: a knob move undoes and redoes as one step; automation isn't recorded");

        h.clear();
        const auto stepOn = [&](int i) { return proc.sequencer().state().patterns[0].tracks[3].steps[size_t(i)].isOn(); };
        const bool was3 = stepOn(3);
        h.editPattern(0, "Edit track", [](seq::State& st) { st.patterns[0].tracks[3].steps[3].on = 1; st.patterns[0].tracks[3].steps[3].vel = 50; });
        h.editPattern(0, "Velocity", [](seq::State& st) { st.patterns[0].tracks[3].steps[3].vel = 60; }, true);
        h.editPattern(0, "Velocity", [](seq::State& st) { st.patterns[0].tracks[3].steps[3].vel = 70; }, true);
        h.editPattern(0, "Velocity", [](seq::State& st) { st.patterns[0].tracks[3].steps[3].vel = 80; }, true);
        h.undo();   // the whole velocity drag
        const int velAfterOne = proc.sequencer().state().patterns[0].tracks[3].steps[3].vel;
        h.undo();   // the trig
        CHECK(velAfterOne == 50 && stepOn(3) == was3 && !h.canUndo(),
              "undo: a drag on a step is one undo step, and the trig before it is another");
        h.clear();
    }

    // ---- v0.25: projects ---------------------------------------------------------
    {
        DrumSynthProcessor p;
        p.setPlayConfigDetails(0, 2, sr, block);
        p.prepareToPlay(sr, block);
        const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ds_projects");
        dir.deleteRecursively(); dir.createDirectory();
        const auto file = dir.getChildFile("Song A.dsproj");
        const uint32_t unit = p.unitSeed();
        CHECK(p.projectName() == "Untitled" && !p.projectChanged(), "projects: a new instance is Untitled and unchanged");
        p.apvts.state.setProperty("uiKnobPage", 3, nullptr);
        CHECK(!p.projectChanged(), "projects: moving around the window is not a change");
        auto* tune = p.apvts.getParameter("sd_m1");
        tune->setValueNotifyingHost(0.83f);
        p.editSequencer([](seq::State& s) { s.patterns[2].tracks[1].steps[7].on = 1; });
        CHECK(p.projectChanged(), "projects: a knob or a trig is a change");
        CHECK(p.saveProject(file) && file.existsAsFile() && !p.projectChanged() && p.projectName() == "Song A", "projects: Save writes the file and clears the change");
        tune->setValueNotifyingHost(0.2f);
        p.editSequencer([](seq::State& s) { s.patterns[2].tracks[1].steps[7].on = 0; });
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        p.newProject();
        const double newMs = juce::Time::getMillisecondCounterHiRes() - t0;
        DrumSynthProcessor fresh;
        fresh.testSetSeed(unit);
        const bool sameAsFresh = p.stateHash() == fresh.stateHash() && std::abs(tune->getValue() - fresh.apvts.getParameter("sd_m1")->getValue()) < 1e-6f;
        std::printf("      New project took %.0f ms\n", newMs);
        CHECK(sameAsFresh && p.unitSeed() == unit && p.projectName() == "Untitled" && !p.projectChanged(),
              "projects: New project is a fresh start, on the same unit");
        CHECK(p.loadProject(file) && std::abs(tune->getValue() - 0.83f) < 1e-3f && p.sequencer().state().patterns[2].tracks[1].steps[7].on == 1
              && p.projectName() == "Song A" && !p.projectChanged() && !p.history().canUndo(),
              "projects: Open brings it back, unchanged, with nothing to undo");
        {   // playing, with the window open, changes nothing that is saved
            std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
            p.setInternalPlay(true);
            juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none;
            for (int i = 0; i < int(3.0 * sr / block); ++i) p.processBlock(b, none);
            p.setInternalPlay(false);
            for (int i = 0; i < 8; ++i) p.processBlock(b, none);
            CHECK(!p.projectChanged(), "projects: playing it with the window open is not a change");
        }
        const auto junk = dir.getChildFile("junk.dsproj");
        junk.replaceWithText("not a project");
        CHECK(!p.loadProject(junk) && p.projectName() == "Song A" && std::abs(tune->getValue() - 0.83f) < 1e-3f, "projects: a file that isn't a project is refused and nothing changes");
        dir.deleteRecursively();
    }

    // ---- presets ---------------------------------------------------------------
    {
        auto& h = proc.history();
        auto* tune = proc.apvts.getParameter("sd_m1");
        auto* rev = proc.apvts.getParameter("rev_decay");
        const float t0 = tune->getValue(), r0 = rev->getValue();
        auto sound = presets::soundXml(proc, 1);
        auto kit = presets::kitXml(proc);
        tune->setValueNotifyingHost(0.9f); rev->setValueNotifyingHost(0.95f);
        const bool ok = presets::loadSound(proc, 1, *sound);
        const bool refused = !presets::loadSound(proc, 0, *sound);   // an analog snare sound on the kick track
        CHECK(ok && refused && std::abs(tune->getValue() - t0) < 1e-5f,
              "a sound saves and loads back exactly, and won't load onto a different drum");
        presets::loadKit(proc, *kit);
        CHECK(std::abs(rev->getValue() - r0) < 1e-5f, "a kit brings back the shared effects too");
        h.clear();
        presets::loadKit(proc, *presets::factoryKit(proc, 1));
        bool allFm = true;
        bool utilityKept = true;
        for (const auto& d : drums::kitSlots()) {
            const int m = int(proc.apvts.getRawParameterValue(juce::String(d.id) + "_machine")->load());
            if (d.utility) utilityKept = utilityKept && drums::isSampleMachine(d, m);
            else allFm = allFm && m == drums::MachineFm;
        }
        h.undo();
        bool allBack = true;
        for (const auto& d : drums::kitSlots()) if (!d.utility) allBack = allBack && int(proc.apvts.getRawParameterValue(juce::String(d.id) + "_machine")->load()) == drums::MachineAnalog;
        CHECK(allFm && allBack, "the factory FM kit puts every drum track on FM, and one Undo takes it all back");
        CHECK(utilityKept, "factory kits leave the utility tracks as they were");

        // the v0.19 kits: each loads its machines and effects, and plays cleanly
        {
            const int expectKick[] = { drums::MachineTri, drums::MachineBridge, drums::MachineTri, drums::MachineTri, drums::MachineBridge };
            bool allOk = true; juce::String report;
            for (int i = 4; i < presets::factoryKitNames().size(); ++i) {
                DrumSynthProcessor q; q.setPlayConfigDetails(0, 2, sr, block); q.prepareToPlay(sr, block);
                presets::loadKit(q, *presets::factoryKit(q, i));
                const int kick = int(q.apvts.getRawParameterValue("bd_machine")->load());
                q.setInternalPlay(true);
                juce::AudioBuffer<float> b2(2, block); juce::MidiBuffer none2; float pk = 0.f; bool finite = true;
                for (int n = 0; n < int(3.0 * sr / block); ++n) { q.processBlock(b2, none2); pk = juce::jmax(pk, b2.getMagnitude(0, block));
                    for (int c = 0; c < 2; ++c) for (int k = 0; k < block; ++k) finite &= std::isfinite(b2.getSample(c, k)); }
                const bool ok = kick == expectKick[i - 4] && finite && pk > 0.1f && pk <= 1.0f;
                allOk &= ok;
                report += presets::factoryKitNames()[i] + juce::String(" ") + juce::String(juce::Decibels::gainToDecibels(pk), 1) + " dB" + (ok ? "" : " (!)") + "; ";
            }
            std::printf("      new kits: %s\n", report.toRawUTF8());
            CHECK(allOk, "the five new factory kits load their Tri and Bridge machines and play the demo cleanly");
        }

        // a sample sound carries its audio and loads onto any track
        proc.samples().loadNow(1, wavFile);
        setMachine(proc, "sd", drums::MachineSample);
        auto smp = presets::soundXml(proc, 1);
        const bool onTom = presets::loadSound(proc, 4, *smp);
        const auto tomSample = proc.samples().sample(4);
        CHECK(onTom && tomSample != nullptr && std::abs(tomSample->seconds() - 0.82) < 0.001
              && int(proc.apvts.getRawParameterValue("lt_machine")->load()) == drums::MachineSample,
              "a sample sound brings its audio with it and loads onto another track");

        // files: save, list, delete
        const auto f = presets::saveSound(proc, 1, "Test Room Snare");
        bool listed = false;
        for (const auto& e : presets::listSounds(7)) if (e.name == "Test Room Snare" && e.sample) listed = true;   // sample sounds show on every track
        const auto kf = presets::saveKit(proc, "Test Kit");
        bool kitListed = false;
        for (const auto& e : presets::listKits()) if (e.name == "Test Kit") kitListed = true;
        CHECK(f.existsAsFile() && listed && kf.existsAsFile() && kitListed && presets::listKits()[0].factory == 0,
              ("sounds and kits save to " + presets::rootFolder().getFullPathName() + " and show up in the lists").toRawUTF8());
        f.deleteFile(); kf.deleteFile();
        proc.samples().clear(1); proc.samples().clear(4);
        setMachine(proc, "sd", drums::MachineAnalog); setMachine(proc, "lt", drums::MachineAnalog);
        presets::loadKit(proc, *presets::factoryKit(proc, 0));
        h.clear();
    }

    // ---- separate outputs ------------------------------------------------------
    {
        DrumSynthProcessor po;
        auto layout = po.getBusesLayout();
        layout.outputBuses.getReference(2) = juce::AudioChannelSet::stereo();   // the snare's own output
        const bool accepted = po.setBusesLayout(layout);
        po.prepareToPlay(sr, block);
        po.apvts.getParameter("sd_reverb")->setValueNotifyingHost(0.f);
        juce::AudioBuffer<float> buf(po.getTotalNumOutputChannels(), block);
        juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOn(trackCh(38), 60, (juce::uint8) 110), 0);
        float mainPk = 0.f, ownPk = 0.f;
        for (int i = 0; i < int(0.3 * sr / block); ++i) {
            po.processBlock(buf, m); m.clear();
            mainPk = std::max(mainPk, buf.getMagnitude(0, 0, block)); ownPk = std::max(ownPk, buf.getMagnitude(2, 0, block));
        }
        CHECK(accepted && buf.getNumChannels() == 4 && ownPk > 0.05f && mainPk < 1e-4f,
              ("separate output: the snare plays on its own output (" + juce::String(juce::Decibels::gainToDecibels(ownPk), 1)
               + " dB) and leaves the main mix").toRawUTF8());
    }

    // unit identity: kept with the project, and swappable
    {
        const auto s0 = proc.unitSeed();
        juce::MemoryBlock mb; proc.getStateInformation(mb);
        proc.newUnit();
        const auto s1 = proc.unitSeed();
        proc.setStateInformation(mb.getData(), int(mb.getSize()));
        CHECK(s1 != s0 && proc.unitSeed() == s0, ("unit " + DrumSynthProcessor::unitName(s0) + " is restored with the project; Swap Unit gives a different one ("
              + DrumSynthProcessor::unitName(s1) + ")").toRawUTF8());
        DrumSynthProcessor other;
        CHECK(other.unitSeed() != s0, "a new instance is a different unit");
    }

    // accents through the plugin: an accented trig is louder
    {
        auto level = [&](bool accent) {
            proc.editSequencer([accent](seq::State& st) {
                st.patterns[9] = seq::Pattern {};
                st.patterns[9].tracks[1].steps[0].on = 1;
                st.patterns[9].tracks[1].steps[0].vel = 90;
                st.patterns[9].tracks[1].steps[0].setAccent(accent);
            });
            proc.selectPattern(9);
            proc.setInternalPlay(true);
            juce::AudioBuffer<float> buf(2, block); juce::MidiBuffer none; double e = 0;
            for (int i = 0; i < int(0.4 * sr / block); ++i) { proc.processBlock(buf, none); e += buf.getRMSLevel(0, 0, block); }
            proc.setInternalPlay(false); proc.processBlock(buf, none);
            for (int i = 0; i < int(1.0 * sr / block); ++i) proc.processBlock(buf, none);   // let it ring out
            return juce::Decibels::gainToDecibels(e);
        };
        const float plain = level(false), acc = level(true);
        CHECK(acc - plain > 2.f, ("accented snare is " + juce::String(acc - plain, 1) + " dB louder at Accent 50%").toRawUTF8());
        proc.editSequencer([](seq::State& st) { st.patterns[9] = seq::Pattern {}; });
        proc.selectPattern(0);
    }


    // ---- v0.14: gated reverb, song, generation, resampling -----------------------
    {
        auto run = [&](DrumSynthProcessor& p, double seconds) {
            juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none;
            for (int i = 0; i < int(seconds * sr / block); ++i) p.processBlock(b, none);
        };
        // gated reverb: the snare's gated send makes a tail that stops
        {
            DrumSynthProcessor p; p.setPlayConfigDetails(0, 2, sr, block); p.prepareToPlay(sr, block);
            auto tail = [&](float gate) {
                p.apvts.getParameter("sd_gate")->setValueNotifyingHost(gate);
                p.apvts.getParameter("sd_reverb")->setValueNotifyingHost(0.f);
                run(p, 1.5);
                juce::AudioBuffer<float> b(2, block); float early = 0.f, late = 0.f;
                for (int i = 0; i < int(0.8 * sr / block); ++i) {
                    juce::MidiBuffer m; if (i == 0) m.addEvent(juce::MidiMessage::noteOn(trackCh(38), 60, (juce::uint8) 110), 0);
                    p.processBlock(b, m);
                    const double t = double(i * block) / sr;
                    if (t > 0.18 && t < 0.24) early = juce::jmax(early, b.getRMSLevel(0, 0, block));
                    if (t > 0.45 && t < 0.6) late = juce::jmax(late, b.getRMSLevel(0, 0, block));
                }
                return std::pair<float, float>(early, late);
            };
            const auto dry = tail(0.f), wet = tail(0.6f);
            CHECK(wet.first > dry.first * 2.f && wet.second < wet.first * 0.05f,
                  ("gated reverb: a big tail behind the snare (" + juce::String(juce::Decibels::gainToDecibels(wet.first), 1)
                   + " dB at 200 ms) that's gone by 450 ms").toRawUTF8());
        }
        // song: rows play patterns in order, undo, saved with the project, play from a row
        {
            DrumSynthProcessor p; p.setPlayConfigDetails(0, 2, sr, block); p.prepareToPlay(sr, block);
            auto& h = p.history();
            h.editSong("Song", [](seq::Song& s) { s.enabled = true; s.numRows = 3; s.rows[0] = { 0, 1, 0 }; s.rows[1] = { 2, 1, 0 }; s.rows[2] = { 5, 2, 0x0003 }; });
            p.setInternalPlay(true);
            run(p, 2.1);    // one bar is 2 s at 120 BPM: into row 2
            const bool row2 = p.sequencer().songRow.load() == 1 && p.sequencer().current.load() == 2;
            run(p, 2.0);
            const bool row3 = p.sequencer().songRow.load() == 2 && p.sequencer().current.load() == 5;
            p.setInternalPlay(false); run(p, 0.1);
            CHECK(row2 && row3, "song: playing moves through the rows and their patterns");
            juce::MemoryBlock mb; p.getStateInformation(mb);
            DrumSynthProcessor q; q.setStateInformation(mb.getData(), int(mb.getSize()));
            const auto& qs = q.sequencer().song();
            CHECK(qs.enabled && qs.numRows == 3 && qs.rows[2].pattern == 5 && qs.rows[2].repeats == 2 && qs.rows[2].mutes == 3 && qs.loop,
                  "song: rows, repeats and mutes are saved with the project");
            h.editSong("Delete row", [](seq::Song& s) { s.numRows = 2; });
            h.undo();
            CHECK(p.sequencer().song().numRows == 3, "song: Undo brings back a deleted row");
            const bool started = p.playFromRow(2);
            run(p, 0.05);
            CHECK(started && p.transportState() == DrumSynthProcessor::Internal && p.sequencer().songRow.load() == 2 && p.sequencer().current.load() == 5,
                  "song: Play from row starts the standalone clock at that row");
            p.setInternalPlay(false); run(p, 0.1);
            DrumSynthProcessor old; old.setStateInformation(mb.getData(), int(mb.getSize()));   // and older projects have no song
            juce::MemoryBlock noSong; { auto x = juce::AudioProcessor::getXmlFromBinary(mb.getData(), int(mb.getSize()));
                                        x->removeChildElement(x->getChildByName("Song"), true); juce::AudioProcessor::copyXmlToBinary(*x, noSong); }
            old.setStateInformation(noSong.getData(), int(noSong.getSize()));
            CHECK(old.sequencer().song().numRows == 0 && !old.sequencer().song().enabled, "song: a project from before songs opens with song mode off");
        }
        // generation through undo: one step, exactly reversible
        {
            DrumSynthProcessor p;
            const auto before = p.sequencer().state().patterns[0];
            gen::StyleOptions o; o.style = 2; o.seed = 77;
            p.history().editPattern(0, "Generate pattern", [&](seq::State& st) { gen::stylePattern(st.patterns[0], o); });
            const bool changed = std::memcmp(&before, &p.sequencer().state().patterns[0], sizeof(seq::Pattern)) != 0;
            p.history().undo();
            CHECK(changed && std::memcmp(&before, &p.sequencer().state().patterns[0], sizeof(seq::Pattern)) == 0,
                  "generate: a new pattern is one undo step, and Undo restores the old one exactly");
        }
        // resampling: the mix, starting with the next sound when stopped
        {
            DrumSynthProcessor p; p.setPlayConfigDetails(0, 2, sr, block); p.prepareToPlay(sr, block);
            run(p, 0.2);
            p.armResample(2, -1, 2.0);   // into the rim, one beat... 2 beats = 1 s at 120 BPM
            run(p, 0.3);
            const bool waiting = p.resampleState() == DrumSynthProcessor::RecState::Armed;
            p.audition(0, 0.9f);
            run(p, 1.2);
            const bool done = p.resampleState() == DrumSynthProcessor::RecState::Done;
            p.pollResample();
            const auto info = p.samples().info(2);
            const auto smp = p.samples().sample(2);
            const float firstMs = smp ? std::abs(smp->at(int(0.002 * sr))) : 0.f;
            CHECK(waiting && done && smp != nullptr && std::abs(info.seconds - 1.0) < 0.01 && info.name.startsWith("Resample Mix")
                  && std::abs(juce::Decibels::gainToDecibels(smp->peak) + 1.f) < 0.2f && firstMs > 0.01f,
                  ("resample: waits for a sound, records 1 s of the mix from the kick's first moment, levelled to -1 dB ("
                   + juce::String(info.seconds, 3) + " s)").toRawUTF8());
            const juce::File copy(info.path);
            CHECK(copy.existsAsFile() && copy.getParentDirectory().getFileName() == "Recordings" && info.embedded,
                  "resample: kept inside the project, with a copy in Documents/DrumSynth/Recordings");
            copy.deleteFile();
            // one track, while playing: starts on the bar, and only that track
            p.armResample(1, 7, 4.0);    // the closed hat, one bar, into the snare
            p.setInternalPlay(true);
            run(p, 2.3);
            p.setInternalPlay(false); run(p, 0.1);
            p.pollResample();
            const auto hat = p.samples().sample(1);
            const auto hinfo = p.samples().info(1);
            // the demo's closed hat starts on the first 16th: the recording opens on it
            CHECK(hat != nullptr && std::abs(hat->seconds() - 2.0) < 0.01 && hinfo.name.startsWith("Resample Closed Hat"),
                  "resample: one track's own sound, one bar from the bar line while playing");
            juce::File(hinfo.path).deleteFile();
            p.armResample(3, -1, 4.0); p.cancelResample();
            run(p, 0.5);
            CHECK(p.resampleState() == DrumSynthProcessor::RecState::Idle && p.samples().sample(3) == nullptr, "resample: Cancel stops it");
            run(p, 6.0);   // let the reverb die away
            p.armResample(3, -1, 1.0);
            run(p, 0.3);   // stopped, nothing playing: still waiting
            CHECK(p.resampleState() == DrumSynthProcessor::RecState::Armed, "resample: when stopped it waits for sound rather than recording silence");
            p.cancelResample();
        }
    }


    // ---- v0.32: recording from the audio input -----------------------------------
    {
        // a processor with its input switched on (as a DAW does when audio is routed to it)
        auto withInput = [&](DrumSynthProcessor& p) { p.setPlayConfigDetails(2, 2, sr, block); p.prepareToPlay(sr, block); };
        juce::int64 clock = 0;
        // play `seconds` of sig (frame -> value) into the input; returns the main output's loudest
        auto feed = [&](DrumSynthProcessor& p, double seconds, const std::function<float(juce::int64)>& sig, bool leftOnly = false) {
            juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none;
            float out = 0.f;
            for (int i = 0; i < int(seconds * sr / block); ++i) {
                for (int k = 0; k < block; ++k) { const float v = sig(clock + k); b.setSample(0, k, v); b.setSample(1, k, leftOnly ? 0.f : v); }
                clock += block;
                p.processBlock(b, none);
                out = juce::jmax(out, b.getMagnitude(0, 0, block));
            }
            return out;
        };
        auto silence = [](juce::int64) { return 0.f; };
        auto toneAt = [&](double hz, float amp) { return [=](juce::int64 f) { return amp * float(std::sin(2.0 * juce::MathConstants<double>::pi * hz * double(f) / sr)); }; };
        const int u1 = 11;   // track 12, a Sample track
        {
            DrumSynthProcessor p;
            const auto layout = p.getBusesLayout();
            auto mono = layout; mono.inputBuses.getReference(0) = juce::AudioChannelSet::mono();
            auto quad = layout; quad.inputBuses.getReference(0) = juce::AudioChannelSet::quadraphonic();
            CHECK(p.getBusCount(true) == 1 && !p.getBus(true, 0)->isEnabled() && p.checkBusesLayoutSupported(mono) && !p.checkBusesLayoutSupported(quad),
                  "input: one input, off until the host switches it on (a side-chain in a DAW), mono or stereo");
        }
        {   // v0.35: when the app needs the input open (it closes it otherwise: DirectSound glitched with it open)
            DrumSynthProcessor p; p.setPlayConfigDetails(0, 2, sr, block); p.prepareToPlay(sr, block);
            const bool idle = !p.inputWanted();
            p.noteInputWanted();
            const bool page = p.inputWanted();
            juce::Thread::sleep(1600);
            const bool after = !p.inputWanted();
            DrumSynthProcessor::RecordOptions o; o.start = DrumSynthProcessor::StartOnSound; o.stop = DrumSynthProcessor::StopSilence;
            p.armResample(u1, DrumSynthProcessor::InputSource, 4.0, o);
            const bool armed = p.inputWanted();
            p.cancelResample();
            const bool cancelled = !p.inputWanted();
            p.armResample(u1, -1, 4.0, o);   // recording the mix doesn't need it
            const bool mix = !p.inputWanted();
            p.cancelResample();
            CHECK(idle && page && after && armed && cancelled && mix,
                  "input: wanted only while the recording page is set to the input (and 1.5 s after), or a take from it is armed or running");
        }
        {   // an input that isn't switched on is never read, whatever is in the buffer
            DrumSynthProcessor p; p.setPlayConfigDetails(0, 2, sr, block); p.prepareToPlay(sr, block);
            DrumSynthProcessor::RecordOptions o; o.start = DrumSynthProcessor::StartOnSound; o.stop = DrumSynthProcessor::StopSilence;
            p.armResample(u1, DrumSynthProcessor::InputSource, 4.0, o);
            feed(p, 0.5, toneAt(220.0, 0.5f));
            CHECK(!p.inputConnected() && p.resampleState() == DrumSynthProcessor::RecState::Armed,
                  "input: with the input switched off, old audio in the buffer isn't taken for input (an unrouted side-chain)");
            p.cancelResample();
        }
        {   // one sung-like note: starts on the sound, stops on the silence after it, trimmed, levelled, its note found and tuned
            DrumSynthProcessor p; withInput(p);
            feed(p, 0.2, silence);
            const auto& udef = drums::kitSlots()[size_t(u1)];
            const auto* fineSpec = drums::machineSpec(udef, drums::sampleMachineIndex(udef), drums::SampleCore::Fine);
            auto* fine = p.apvts.getParameter(DrumSynthProcessor::paramId(udef, udef.params[size_t(drums::SampleCore::Fine)]));
            const float fineBefore = fine->getValue();
            DrumSynthProcessor::RecordOptions o; o.start = DrumSynthProcessor::StartOnSound; o.stop = DrumSynthProcessor::StopSilence;
            o.thresholdDb = -40.f; o.silenceSec = 0.4f;
            p.armResample(u1, DrumSynthProcessor::InputSource, 4.0, o);
            feed(p, 0.5, silence);
            const bool waiting = p.resampleState() == DrumSynthProcessor::RecState::Armed;
            const double sharp = 220.0 * std::pow(2.0, 0.15 / 12.0);   // MIDI 57, 15 cents sharp
            const juce::int64 on = clock;
            feed(p, 0.8, [&](juce::int64 f) { const double t = double(f - on) / sr; return float(0.25 * std::min(1.0, t / 0.005) * std::sin(2.0 * juce::MathConstants<double>::pi * sharp * t)); });
            const bool recording = p.resampleState() == DrumSynthProcessor::RecState::Recording;
            feed(p, 0.6, silence);
            const bool done = p.resampleState() == DrumSynthProcessor::RecState::Done;
            p.pollResample();
            const auto info = p.samples().info(u1);
            const auto smp = p.samples().sample(u1);
            const float fineNow = fineSpec ? drums::machineToReal(*fineSpec, fine->getValue()) : 0.f;
            std::printf("      take %.3f s, root %d (from %d), Fine %.1f, peak %.2f dB, message: %s\n", info.seconds, info.root, info.rootFrom, fineNow,
                        smp ? juce::Decibels::gainToDecibels(smp->peak) : -100.f, p.takeResampleMessage().toRawUTF8());
            CHECK(waiting && recording && done, "input: On sound waits for the level, records, and On silence ends the take once the sound stops");
            CHECK(smp != nullptr && info.seconds > 0.8 && info.seconds < 1.0 && std::abs(juce::Decibels::gainToDecibels(smp->peak) + 1.f) < 0.2f,
                  "input: the take is the note (0.8 s) with a moment either side, down to 60 dB below its peak, levelled to -1 dB");
            CHECK(smp != nullptr && std::abs(smp->at(0)) < 1e-4f && std::abs(smp->at(smp->frames - 1)) < 1e-3f,
                  "input: the take fades in and out, so it never clicks");
            CHECK(info.root == 57 && info.rootFrom == 1 && std::abs(fineNow + 15.f) < 3.f, "input: the note is found (MIDI 57), and Fine tunes it (15 cents sharp: Fine -15)");
            CHECK(info.name.startsWith("Input") && juce::File(info.path).existsAsFile(), "input: a copy goes in Recordings, named Input and the time");
            juce::File(info.path).deleteFile();
            // the keys play from the root: MIDI 57 is the take as recorded, 69 an octave up
            auto playKey = [&](int note) {
                juce::AudioBuffer<float> b(2, block); juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOn(u1 + 1, note, 1.f), 0);
                std::vector<float> out;
                for (int i = 0; i < int(0.4 * sr / block); ++i) { b.clear(); p.processBlock(b, m); m.clear(); out.insert(out.end(), b.getReadPointer(0), b.getReadPointer(0) + block); }
                juce::MidiBuffer off; off.addEvent(juce::MidiMessage::noteOff(u1 + 1, note), 0);
                for (int i = 0; i < int(0.6 * sr / block); ++i) { b.clear(); p.processBlock(b, off); off.clear(); }
                int crossings = 0;
                for (size_t i = size_t(0.1 * sr) + 1; i < size_t(0.3 * sr); ++i) if ((out[i - 1] < 0.f) != (out[i] < 0.f)) ++crossings;
                return double(crossings) / 2.0 / 0.2;   // Hz
            };
            const double at57 = playKey(57), at69 = playKey(69);
            std::printf("      key 57: %.1f Hz, key 69: %.1f Hz\n", at57, at69);
            CHECK(std::abs(at57 - 220.0) < 6.0 && std::abs(at69 - 440.0) < 10.0, "input: its root key plays it in tune as recorded (220 Hz once tuned), an octave up plays 440 Hz");
            // one Undo puts the track back as it was: no sample, C3, Fine where it was
            p.history().undo();
            CHECK(p.samples().sample(u1) == nullptr && p.samples().root(u1) == 60 && std::abs(fine->getValue() - fineBefore) < 1e-4f,
                  "input: one Undo takes the recording back, with its note and Fine");
            p.history().redo();
            CHECK(p.samples().sample(u1) != nullptr && p.samples().root(u1) == 57, "input: Redo puts it back");
            // the root is saved with the project
            juce::MemoryBlock mb; p.getStateInformation(mb);
            DrumSynthProcessor q; q.setStateInformation(mb.getData(), int(mb.getSize()));
            CHECK(q.samples().root(u1) == 57 && q.samples().info(u1).rootFrom == 1, "input: the root is saved with the project");
        }
        {   // monitoring, channels and gain
            DrumSynthProcessor p; withInput(p);
            const float quiet = feed(p, 0.3, toneAt(300.0, 0.3f));
            DrumSynthProcessor::InputSettings in; in.monitor = true; p.setInputSettings(in);
            const float heard = feed(p, 0.3, toneAt(300.0, 0.3f));
            CHECK(quiet < 1e-4f && heard > 0.25f, "input: it's silent in the output unless Monitor is on");
            in.monitor = false; in.channels = DrumSynthProcessor::InRight; p.setInputSettings(in);
            feed(p, 0.3, toneAt(300.0, 0.3f), true);   // a mic on the left only (a moment for the filters to settle)
            p.takeInputPeak();
            feed(p, 0.2, toneAt(300.0, 0.3f), true);
            const float rightPk = p.takeInputPeak();
            in.channels = DrumSynthProcessor::InLeft; in.gainDb = 6.f; p.setInputSettings(in);
            feed(p, 0.3, toneAt(300.0, 0.3f), true);
            const float leftPk = p.takeInputPeak();
            std::printf("      right %.5f, left %.4f\n", rightPk, leftPk);
            CHECK(rightPk < 1e-4f && std::abs(leftPk - 0.3f * 1.995f) < 0.03f, "input: Left and Right pick a channel, and Gain sets the level (6 dB: 0.3 becomes 0.6)");
            in = {}; in.lowCut = true; p.setInputSettings(in);
            feed(p, 0.3, toneAt(20.0, 0.5f)); p.takeInputPeak();
            feed(p, 0.3, toneAt(20.0, 0.5f));
            const float rumble = p.takeInputPeak();
            CHECK(rumble < 0.5f * 0.25f, "input: Low cut takes rumble down (20 Hz by more than 12 dB)");
            juce::MemoryBlock mb; p.getStateInformation(mb);
            DrumSynthProcessor q; q.setStateInformation(mb.getData(), int(mb.getSize()));
            CHECK(q.inputSettings().lowCut && !q.inputSettings().monitor, "input: its settings are saved with the project");
        }
        {   // At once and When I stop: Stop keeps what's recorded
            DrumSynthProcessor p; withInput(p);
            DrumSynthProcessor::RecordOptions o; o.start = DrumSynthProcessor::StartAtOnce; o.stop = DrumSynthProcessor::StopPress;
            p.armResample(u1, DrumSynthProcessor::InputSource, 4.0, o);
            feed(p, 0.6, toneAt(150.0, 0.4f));
            const bool still = p.resampleState() == DrumSynthProcessor::RecState::Recording;
            p.stopResample();
            feed(p, 0.05, toneAt(150.0, 0.4f));
            p.pollResample();
            const auto info = p.samples().info(u1);
            CHECK(still && info.seconds > 0.55 && info.seconds < 0.7, "input: When I stop keeps recording until Stop, and keeps the take");
            juce::File(info.path).deleteFile();
        }
        {   // Catch: the last passage, back to a pause of 2 s
            DrumSynthProcessor p; withInput(p);
            feed(p, 0.4, toneAt(200.0, 0.3f));   // an earlier phrase
            feed(p, 3.0, silence);
            feed(p, 0.3, toneAt(200.0, 0.3f));   // the one you want: two notes with a short gap
            feed(p, 0.5, silence);
            feed(p, 0.3, toneAt(300.0, 0.3f));
            feed(p, 1.0, silence);
            const bool ok = p.catchInput(u1, -40.f);
            const auto info = p.samples().info(u1);
            const auto caughtMsg = p.takeResampleMessage();
            std::printf("      caught %.3f s: %s\n", info.seconds, caughtMsg.toRawUTF8());
            CHECK(info.root == 60 && !caughtMsg.contains("cents"), "input: a caught phrase of two different notes gets no root, so Fine is left alone");
            CHECK(ok && info.seconds > 1.1 && info.seconds < 1.3, "input: Catch keeps the last passage (two notes and the gap between, 1.1 s), not the phrase before the pause");
            juce::File(info.path).deleteFile();
            DrumSynthProcessor quiet; withInput(quiet);
            feed(quiet, 1.0, silence);
            CHECK(!quiet.catchInput(u1, -40.f) && quiet.samples().sample(u1) == nullptr, "input: Catch with nothing played keeps nothing");
        }
        {   // the kit's own recordings are as before: a bar from the bar line keeps every frame
            DrumSynthProcessor p; p.setPlayConfigDetails(0, 2, sr, block); p.prepareToPlay(sr, block);
            p.armResample(1, -1, 4.0);
            p.setInternalPlay(true);
            feed(p, 2.4, silence);
            p.setInternalPlay(false);
            p.pollResample();
            const auto info = p.samples().info(1);
            CHECK(std::abs(info.seconds - 2.0) < 0.005 && info.root == 60, "resample: a bar of the mix from the bar line is exactly a bar, untrimmed, root C3");
            juce::File(info.path).deleteFile();
        }
    }


    // ---- v0.16: beat slicing --------------------------------------------------
    {
        // a one-bar groove at 120 BPM, recorded from the kit itself
        auto makeLoop = [&](std::vector<double>& times) {
            DrumSynthProcessor src; src.setPlayConfigDetails(0, 2, sr, block); src.prepareToPlay(sr, block);
            src.apvts.getParameter("hw_circuit")->setValueNotifyingHost(0.f);
            const int notes[] = { 36, 42, 38, 42, 36, 36, 42, 38, 42 };
            const double at[] = { 0.0, 0.25, 0.5, 0.75, 1.0, 1.125, 1.25, 1.5, 1.75 };
            std::vector<float> mono(size_t(2.0 * sr));
            juce::AudioBuffer<float> b(2, block);
            int next = 0;
            for (int pos = 0; pos < int(mono.size()); pos += block) {
                juce::MidiBuffer m;
                while (next < 9 && at[next] * sr < pos + block) { m.addEvent(juce::MidiMessage::noteOn(trackCh(notes[next]), 60, (juce::uint8) 110), juce::jmax(0, int(at[next] * sr) - pos)); ++next; }
                b.clear(); src.processBlock(b, m);
                for (int i = 0; i < block && pos + i < int(mono.size()); ++i) mono[size_t(pos + i)] = 0.5f * (b.getSample(0, i) + b.getSample(1, i));
            }
            times.assign(std::begin(at), std::end(at));
            return mono; };
        std::vector<double> times;
        const auto mono = makeLoop(times);

        DrumSynthProcessor p; p.setPlayConfigDetails(0, 2, sr, block); p.prepareToPlay(sr, block);
        p.samples().loadBuffer(2, mono, sr, "groove.wav", "", 4);
        setMachine(p, "rs", drums::MachineSample);
        auto info = p.samples().info(2);
        CHECK(info.slicing.beats == 4 && int(info.slicing.points.size()) == 9 && !info.slicing.on,
              ("slicing: a loaded loop is sliced at its 9 hits straight away, ready for slice mode (" + juce::String(int(info.slicing.points.size())) + " slices)").toRawUTF8());

        // Sync: the loop at 90 BPM through the processor lasts 4 beats at 90 (2.67 s), hits in the right places
        auto sc = info.slicing; sc.on = true; sc.sync = true;
        p.samples().setSlicing(2, sc, false);
        p.apvts.getParameter("rs_m7")->setValueNotifyingHost(1.f);   // Hold: forever
        auto* tempo = p.apvts.getParameter("tempo");
        tempo->setValueNotifyingHost(tempo->convertTo0to1(90.f));
        juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none;
        for (int i = 0; i < 8; ++i) p.processBlock(b, none);   // hand over the slices
        std::vector<float> out;
        for (int pos = 0; pos < int(3.0 * sr); pos += block) {
            juce::MidiBuffer m; if (pos == 0) m.addEvent(juce::MidiMessage::noteOn(trackCh(37), 60, (juce::uint8) 127), 0);
            b.clear(); p.processBlock(b, m);
            for (int i = 0; i < block; ++i) out.push_back(b.getSample(0, i));
        }
        auto outData = drums::SampleData::fromMono(out.data(), int(out.size()), sr);
        const auto oh = drums::slicer::detectHits(*outData, 0.6f);
        int ok = 0;
        for (double t : times) for (int pt : oh) if (std::abs(pt / sr - t * 120.0 / 90.0) < 0.012) { ++ok; break; }
        CHECK(ok == 9, ("slicing: Sync at 90 BPM puts all 9 hits at their new times (" + juce::String(ok) + ")").toRawUTF8());

        // Sync > Stretch: a melodic loop on Utility 1, time stretched to the tempo, then transposed by Tune
        {
            DrumSynthProcessor t; t.setPlayConfigDetails(0, 2, sr, block); t.prepareToPlay(sr, block);
            int u1 = 0; for (size_t i = 0; i < drums::kitSlots().size(); ++i) if (drums::kitSlots()[i].id == "u1") u1 = int(i);
            const auto& ud = drums::kitSlots()[size_t(u1)];
            const double notes[4] = { 220.0, 277.18, 329.63, 440.0 };
            std::vector<float> arp(size_t(2.0 * sr));
            for (size_t i = 0; i < arp.size(); ++i) {
                const double tt = double(i) / sr; const int bt = std::min(3, int(tt / 0.5)); const double u = tt - bt * 0.5;
                arp[i] = float(0.6 * std::sin(2.0 * juce::MathConstants<double>::pi * notes[bt] * u) * std::exp(-u * 3.0) * std::min(1.0, u / 0.003));
            }
            t.samples().loadBuffer(u1, arp, sr, "keys 120.wav", "", 4);
            auto set = [&](const char* id, float v) { t.apvts.getParameter(id)->setValueNotifyingHost(v); };
            set("u1_m3", 0.f); set("u1_m4", 1.f); set("u1_m5", 0.f); set("u1_m7", 1.f);
            auto us = t.samples().info(u1).slicing; us.sync = true; us.syncMode = SampleBank::Stretch;
            t.samples().setSlicing(u1, us, false);
            auto* tp = t.apvts.getParameter("tempo"); tp->setValueNotifyingHost(tp->convertTo0to1(96.f));
            juce::AudioBuffer<float> b2(2, block); juce::MidiBuffer none2;
            auto settle = [&] { for (int i = 0; i < 8; ++i) t.processBlock(b2, none2); t.samples().renderStretchNow(u1); for (int i = 0; i < 8; ++i) t.processBlock(b2, none2); };
            auto capture = [&] {
                std::vector<float> o;
                for (int pos = 0; pos < int(3.2 * sr); pos += block) {
                    juce::MidiBuffer m; if (pos == 0) m.addEvent(juce::MidiMessage::noteOn(trackCh(ud.note), 60, (juce::uint8) 127), 0);
                    b2.clear(); t.processBlock(b2, m);
                    for (int i = 0; i < block; ++i) o.push_back(b2.getSample(0, i));
                }
                return o;
            };
            auto lastAbove = [&](const std::vector<float>& o) { float pk = 0; for (float v : o) pk = std::max(pk, std::abs(v));
                for (size_t i = o.size(); i-- > 0;) if (std::abs(o[i]) > pk * 0.02f) return double(i) / sr; return 0.0; };
            auto hz = [&](const std::vector<float>& o, double t0, double t1) {
                int n = 0; double first = -1, last = 0;
                for (size_t i = size_t(t0 * sr) + 1; i < size_t(t1 * sr); ++i)
                    if (o[i - 1] < 0.f && o[i] >= 0.f) { const double z = (double(i - 1) + o[i - 1] / double(o[i - 1] - o[i])) / sr; if (first < 0) first = z; else ++n; last = z; }
                return n / std::max(1e-9, last - first);
            };
            settle();
            CHECK(!t.samples().stretching(u1), "stretch: the copy is made once the tempo is known");
            const auto o = capture();
            const double len = lastAbove(o), f = hz(o, 0.625 + 0.15, 0.625 + 0.45);
            CHECK(std::abs(len - 2.5) < 0.05 && std::abs(f / notes[1] - 1.0) < 0.01,
                  ("stretch: a one-bar loop at 120 plays over one bar at 96 BPM at its own pitch (" + juce::String(len, 2) + " s, " + juce::String(f, 1) + " Hz)").toRawUTF8());
            const auto* tuneSpec = drums::machineSpec(ud, drums::sampleMachineIndex(ud), drums::SampleCore::Tune);
            set("u1_m1", drums::machineToNorm(*tuneSpec, 5.f));
            settle();
            const auto o5 = capture();
            const double len5 = lastAbove(o5), f5 = hz(o5, 0.625 + 0.15, 0.625 + 0.45);
            CHECK(std::abs(len5 - 2.5) < 0.05 && std::abs(f5 / (notes[1] * std::pow(2.0, 5.0 / 12.0)) - 1.0) < 0.012,
                  ("stretch: Tune +5 transposes the loop and keeps its length (" + juce::String(len5, 2) + " s, " + juce::String(f5, 1) + " Hz)").toRawUTF8());
            juce::MemoryBlock smb; t.getStateInformation(smb);
            DrumSynthProcessor q2; q2.setStateInformation(smb.getData(), int(smb.getSize()));
            CHECK(q2.samples().info(u1).slicing.sync && q2.samples().info(u1).slicing.syncMode == SampleBank::Stretch,
                  "stretch: Sync's mode is saved with the project");
        }

        // saved with the project, and in a sample sound
        juce::MemoryBlock mb; p.getStateInformation(mb);
        DrumSynthProcessor q; q.setStateInformation(mb.getData(), int(mb.getSize()));
        const auto qi = q.samples().info(2);
        CHECK(qi.slicing.on && qi.slicing.sync && qi.slicing.points == info.slicing.points && qi.slicing.beats == 4,
              "slicing: slice mode, Sync, beats and slices are saved with the project");
        auto xml = p.samples().sampleXml(2);
        DrumSynthProcessor r; r.samples().loadSampleXml(5, *xml);
        CHECK(r.samples().info(5).slicing.points == info.slicing.points && r.samples().info(5).slicing.on, "slicing: a saved sample sound keeps its slices");
        // older projects: slices worked out on load, slice mode off
        {
            auto x = juce::AudioProcessor::getXmlFromBinary(mb.getData(), int(mb.getSize()));
            if (auto* smp = x->getChildByName("Samples")) for (auto* e : smp->getChildIterator()) e->removeAttribute("slices");
            juce::MemoryBlock old; juce::AudioProcessor::copyXmlToBinary(*x, old);
            DrumSynthProcessor o; o.setStateInformation(old.getData(), int(old.getSize()));
            CHECK(!o.samples().info(2).slicing.on && o.samples().info(2).slicing.points.size() == 9, "slicing: a project from before slicing opens with slice mode off and slices ready");
        }
        // how long a loop is: from its hits, its file's tag, or its name
        {
            DrumSynthProcessor t; t.setPlayConfigDetails(0, 2, sr, block); t.prepareToPlay(sr, block);
            t.samples().loadBuffer(3, mono, sr, "untitled.wav", "");   // no length given: worked out from the hits
            const auto hi = t.samples().info(3).slicing;
            CHECK(hi.beats == 4 && hi.from == int(drums::slicer::BeatsFrom::Hits), "slicing: an untagged loop's length (4 beats) is worked out from its hits");
            auto writeLoop = [&](const juce::File& f, double seconds, std::unordered_map<juce::String, juce::String> meta) {
                f.deleteFile();
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream>(f);
                auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions{}.withSampleRate(sr).withNumChannels(1).withBitsPerSample(24).withMetadataValues(meta));
                std::vector<float> x(size_t(seconds * sr));
                for (size_t i = 0; i < x.size(); ++i) x[i] = mono[i % mono.size()];   // any audio will do
                const float* chs[1] = { x.data() };
                w->writeFromFloatArrays(chs, 1, int(x.size()));
            };
            const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory);
            const auto tagged = dir.getChildFile("ds_loop_tagged.wav");
            writeLoop(tagged, 4.0, { { juce::WavAudioFormat::acidBeats, "8" }, { juce::WavAudioFormat::acidTempo, "120" },
                                     { juce::WavAudioFormat::acidNumerator, "4" }, { juce::WavAudioFormat::acidDenominator, "4" },
                                     { juce::WavAudioFormat::acidOneShot, "0" }, { juce::WavAudioFormat::acidRootSet, "0" },
                                     { juce::WavAudioFormat::acidStretch, "1" }, { juce::WavAudioFormat::acidDiskBased, "0" },
                                     { juce::WavAudioFormat::acidizerFlag, "1" }, { juce::WavAudioFormat::acidRootNote, "60" } });
            t.samples().loadNow(4, tagged);
            const auto ti = t.samples().info(4).slicing;
            CHECK(ti.beats == 8 && ti.from == int(drums::slicer::BeatsFrom::FileTag), ("slicing: a loop's ACID tag gives its length (" + juce::String(ti.beats) + " beats)").toRawUTF8());
            const auto named = dir.getChildFile("Amen break 172 BPM.wav");
            writeLoop(named, 8.0 * 60.0 / 172.0, {});
            t.samples().loadNow(5, named);
            const auto ni = t.samples().info(5).slicing;
            CHECK(ni.beats == 8 && ni.from == int(drums::slicer::BeatsFrom::FileName), "slicing: a tempo in the file name gives the length (172 BPM: 8 beats)");
            juce::MemoryBlock tb; t.getStateInformation(tb);
            DrumSynthProcessor t2; t2.setStateInformation(tb.getData(), int(tb.getSize()));
            CHECK(t2.samples().info(5).slicing.from == int(drums::slicer::BeatsFrom::FileName), "slicing: where the length came from is saved too");
            tagged.deleteFile(); named.deleteFile();
        }
        // a grid
        sc.mode = 3; p.samples().setSlicing(2, sc, true);
        CHECK(p.samples().info(2).slicing.points.size() == 16, "slicing: Every 1/16 cuts a 4-beat loop into 16");
        // a recording knows its length
        p.armResample(4, -1, 8.0);
        p.audition(0, 0.9f);
        for (int i = 0; i < int(5.7 * sr / block); ++i) p.processBlock(b, none);   // 8 beats at 90 BPM
        p.pollResample();
        CHECK(p.samples().info(4).slicing.beats == 8, "slicing: a 2-bar recording is set to 8 beats");
        juce::File(p.samples().info(4).path).deleteFile();
    }
    // v0.28: the Notes panel (run headless, and again for the screenshot)
    auto notesChecks = [&](DrumSynthProcessor& proc, DrumSynthEditor* e, std::function<void(const char*)> takeShot) {
        const auto before = std::make_unique<seq::State>(proc.sequencer().state());   // put back afterwards
        {   // v0.28: the Notes panel, on track 12 playing the Bass
            const int t = 11;
            const auto& def = drums::kitSlots()[size_t(t)];
            auto run = [&](int blocks) { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < blocks; ++i) proc.processBlock(b, none); };
            proc.editSequencer([t](seq::State& st) { for (auto& stp : st.patterns[0].tracks[t].steps) stp.resetTrig(); });
            e->testSelectTrack(t);
            {   // every track's menu lists every one of its machines
                bool all = true;
                for (int tt = 0; tt < 16; ++tt) { e->testSelectTrack(tt); all = all && e->testMenuComplete(); }
                e->testSelectTrack(t);
                CHECK(all, "every track's machine menu lists every machine it has (Poly included)");
            }
            e->testSetMachine(drums::bassMachineIndex(def), t);
            run(1); e->testTick();
            ui::Melody m; m.root = 9; m.scale = 1; m.mode = ui::Melody::Hold; m.put(proc);   // A natural minor
            e->testKeys(true);
            auto step = [&](int k) -> const seq::Step& { return proc.sequencer().state().patterns[0].tracks[t].steps[size_t(k)]; };
            e->testHoldStep(4); e->testKey(60); e->testHoldStep(-1);
            CHECK(step(4).isOn() && e->testStepNote(4) == 60, "Notes, Hold: a key played while a step is held puts its note on it");
            e->testKey(62);
            CHECK(e->testStepNote(4) == 60, "Notes, Hold: a key with no step held just plays");
            m.inKey = true; m.put(proc);
            e->testHoldStep(5); e->testKey(61); e->testHoldStep(-1);
            CHECK(e->testStepNote(5) == 60, "Notes, In key: C#3 outside A minor goes on as C3, the nearest note in it");
            m.inKey = false; m.mode = ui::Melody::Step; m.put(proc);
            e->testCursor(8);
            e->testKey(57); e->testKey(64); e->testRest(); e->testTie();
            CHECK(e->testStepNote(8) == 57 && e->testStepNote(9) == 64 && !step(10).isOn() && step(11).isOn() && step(11).tie()
                  && e->testStepNote(11) == 64 && !step(9).tie(),
                  "Notes, Step record: keys fill steps in turn, Rest leaves one empty, Tie carries the last note on");
            m.mode = ui::Melody::Hold; m.put(proc);
            e->testLane(0, 69);
            const bool drawn = step(0).isOn() && e->testStepNote(0) == 69;
            e->testLane(0, 69);
            CHECK(drawn && !step(0).isOn(), "Notes, the lane: a click puts a note on a step, and a second click takes it away");
            m.mode = ui::Melody::Live; m.put(proc);
            e->testEntry(72, -1000.f);
            const bool stoppedNothing = !step(3).isOn();
            proc.setInternalPlay(true); run(1);
            e->testEntry(72, 2.8f);   // just before step 3 (the fourth): it lands there
            proc.setInternalPlay(false); run(1);
            CHECK(stoppedNothing && step(2).isOn() == false && e->testStepNote(3) == 72,
                  "Notes, Live record: a key lands on the nearest step while playing, and only plays while stopped");
            m.mode = ui::Melody::Hold; m.put(proc);
            e->testHoldStep(6);
            { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer mb; mb.addEvent(juce::MidiMessage::noteOn(12, 62, (juce::uint8) 90), 0);
              mb.addEvent(juce::MidiMessage::noteOff(12, 62), 40); proc.processBlock(b, mb); }
            e->testTick(); e->testHoldStep(-1);
            CHECK(e->testStepNote(6) == 62 && step(6).vel == 90, "Notes, MIDI: a key on the track's channel goes in too, at its velocity");
            if (takeShot) takeShot("notes");
            // the key, scale and a tie come back with the project
            juce::MemoryBlock saved; proc.getStateInformation(saved);
            DrumSynthProcessor other; other.setStateInformation(saved.getData(), int(saved.getSize()));
            const auto back = ui::Melody::get(other);
            CHECK(back.root == 9 && back.scale == 1 && other.sequencer().state().patterns[0].tracks[t].steps[11].tie(),
                  "Notes: the key, the scale and ties are saved with the project");
            {   // a tied trig plays legato: the note goes on without a new attack
                const seq::Step noteStep = step(8);   // a note from the step record above
                auto attackAt4 = [&](bool tie) {
                    proc.editSequencer([&](seq::State& st) {
                        for (int k = 0; k < seq::MaxTracks; ++k) for (auto& stp : st.patterns[0].tracks[k].steps) stp.resetTrig();
                        auto& T = st.patterns[0].tracks[t];
                        T.steps[0] = noteStep; T.steps[0].setTie(false);
                        T.steps[4] = T.steps[0]; T.steps[4].setTie(tie);
                    });
                    proc.setInternalPlay(true);
                    std::vector<float> out;
                    juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none;
                    for (int i = 0; i < int(0.7 * sr / block); ++i) { proc.processBlock(b, none); for (int j = 0; j < block; ++j) out.push_back(std::abs(b.getSample(0, j))); }
                    proc.setInternalPlay(false); run(int(0.3 * sr / block));
                    const double spb = 60.0 / proc.apvts.getRawParameterValue(DrumSynthProcessor::tempoId)->load() / 4.0;   // a step
                    const size_t at = size_t(4.0 * spb * sr), w = size_t(0.03 * sr);
                    float before = 0.f, after = 0.f;
                    for (size_t i = at - w; i < at; ++i) before = std::max(before, out[i]);
                    for (size_t i = at; i < at + w && i < out.size(); ++i) after = std::max(after, out[i]);
                    return after / std::max(before, 1e-6f);
                };
                const float struck = attackAt4(false), tied = attackAt4(true);
                char tm[200]; std::snprintf(tm, sizeof tm, "Notes, Tie: a tied trig carries the Bass on (level x%.2f at the step) where a plain one strikes again (x%.2f)", tied, struck);
                CHECK(struck > 1.3f && tied < 1.1f, tm);
            }
            {   // v0.29: chords, on the FM Synth
                proc.editSequencer([t](seq::State& st) { for (auto& stp : st.patterns[0].tracks[t].steps) stp.resetTrig(); });
                e->testSetMachine(drums::fmSynthMachineIndex(def), t);
                run(1); e->testTick();
                m.mode = ui::Melody::Hold; m.inKey = false; m.put(proc);
                e->testHoldStep(13); e->testChord({ 57, 60, 64 }); e->testHoldStep(-1);
                CHECK(e->testStepNotes(13) == std::vector<int>({ 57, 60, 64 }) && step(13).chord[0] == 3 && step(13).chord[1] == 7,
                      "Chords, Hold: keys played together while a step is held go on it as a chord (A C E)");
                m.mode = ui::Melody::Step; m.put(proc);
                e->testCursor(0);
                e->testChord({ 53, 57, 60 }); e->testKey(55);
                CHECK(e->testStepNotes(0) == std::vector<int>({ 53, 57, 60 }) && e->testStepNotes(1) == std::vector<int>({ 55 }),
                      "Chords, Step record: a chord fills one step and moves the cursor on once");
                m.mode = ui::Melody::Hold; m.put(proc);
                e->testLane(1, 59, true); e->testLane(1, 62, true);
                const bool added = e->testStepNotes(1) == std::vector<int>({ 55, 59, 62 });
                e->testLane(1, 59);
                CHECK(added && e->testStepNotes(1) == std::vector<int>({ 55, 62 }), "Chords, the lane: Shift-click adds a note, a click on one takes just that one away");
                e->testLane(1, 52);
                CHECK(e->testStepNotes(1) == std::vector<int>({ 52 }), "Chords, the lane: a plain click on an empty cell puts a single note there");
                m.mode = ui::Melody::Step; m.put(proc);
                e->testCursor(4); e->testChord({ 55, 59, 62 }); e->testTie();
                CHECK(step(5).tie() && e->testStepNotes(5) == std::vector<int>({ 55, 59, 62 }), "Chords, Tie: carries the whole chord on");
                m.mode = ui::Melody::Hold; m.put(proc);
                // on the Bass the same step plays only its own note
                e->testSetMachine(drums::bassMachineIndex(def), t); run(1); e->testTick();
                CHECK(e->testStepNotes(13).size() == 1, "Chords: the Bass plays only a chord step's own note");
                e->testSetMachine(drums::fmSynthMachineIndex(def), t); run(1); e->testTick();
                // a chord comes back with the project
                juce::MemoryBlock saved2; proc.getStateInformation(saved2);
                DrumSynthProcessor other2; other2.setStateInformation(saved2.getData(), int(saved2.getSize()));
                const auto& back13 = other2.sequencer().state().patterns[0].tracks[t].steps[13];
                CHECK(back13.isOn() && back13.chord[0] == 3 && back13.chord[1] == 7 && back13.chord[2] == 0, "Chords are saved with the project");
                if (takeShot) { e->testCursor(6); takeShot("chords"); }
                // and a project from before chords (v0.28) still opens, step for step
                {
                    auto xml = juce::AudioProcessor::getXmlFromBinary(saved2.getData(), int(saved2.getSize()));
                    auto old = std::make_unique<seq::legacy::StateV4>();
                    const auto& cur = proc.sequencer().state();
                    for (int pp = 0; pp < seq::NumPatterns; ++pp)
                        for (int tt = 0; tt < seq::MaxTracks; ++tt) {
                            auto& OT = old->patterns[pp].tracks[tt]; const auto& CT = cur.patterns[pp].tracks[tt];
                            OT.length = CT.length; OT.scale = CT.scale;
                            for (int k = 0; k < seq::MaxSteps; ++k) {
                                auto& OS = OT.steps[k]; const auto& CS = CT.steps[k];
                                OS.on = CS.on; OS.vel = CS.vel; OS.micro = CS.micro; OS.cond = CS.cond;
                                for (int i = 0; i < 32; ++i) OS.locks[i] = CS.locks[i];   // the old layout had room for 32
                            }
                        }
                    juce::MemoryOutputStream z;
                    { juce::GZIPCompressorOutputStream gz(z, 9); gz.write(old.get(), sizeof(seq::legacy::StateV4)); }
                    auto* el = xml->getChildByName("Sequencer");
                    el->setAttribute("bytes", int(sizeof(seq::legacy::StateV4)));
                    el->setAttribute("data", z.getMemoryBlock().toBase64Encoding());
                    juce::MemoryBlock oldBlob; juce::AudioProcessor::copyXmlToBinary(*xml, oldBlob);
                    DrumSynthProcessor other3; other3.setStateInformation(oldBlob.getData(), int(oldBlob.getSize()));
                    const auto& s5 = other3.sequencer().state().patterns[0].tracks[t].steps[5];
                    const auto& s13 = other3.sequencer().state().patterns[0].tracks[t].steps[13];
                    CHECK(s5.isOn() && s5.tie() && s13.isOn() && s13.chordSize() == 0 && std::abs(s13.locks[0] - step(13).locks[0]) < 1e-6f
                          && sizeof(seq::State) > sizeof(seq::legacy::StateV4),
                          "a project saved before chords opens with every step, tie and lock as it was (and no chords)");
                }
                // and one from v0.29 to v0.37 (32 lockable knobs, chords): chords and locks come over, the new knobs unlocked
                {
                    auto v5 = std::make_unique<seq::legacy::StateV5>();
                    const auto& cur = proc.sequencer().state();
                    for (int pp = 0; pp < seq::NumPatterns; ++pp)
                        for (int tt = 0; tt < seq::MaxTracks; ++tt) {
                            auto& OT = v5->patterns[pp].tracks[tt]; const auto& CT = cur.patterns[pp].tracks[tt];
                            OT.length = CT.length; OT.scale = CT.scale;
                            for (int k = 0; k < seq::MaxSteps; ++k) {
                                auto& OS = OT.steps[k]; const auto& CS = CT.steps[k];
                                OS.on = CS.on; OS.vel = CS.vel; OS.micro = CS.micro; OS.cond = CS.cond;
                                for (int i = 0; i < 32; ++i) OS.locks[i] = CS.locks[i];
                                for (int i = 0; i < seq::MaxChordNotes; ++i) OS.chord[i] = CS.chord[i];
                            }
                        }
                    v5->patterns[0].tracks[t].steps[13].locks[31] = 0.75f;
                    juce::MemoryOutputStream z5;
                    { juce::GZIPCompressorOutputStream gz(z5, 9); gz.write(v5.get(), sizeof(seq::legacy::StateV5)); }
                    auto xml5 = juce::AudioProcessor::getXmlFromBinary(saved2.getData(), int(saved2.getSize()));
                    auto* el5 = xml5->getChildByName("Sequencer");
                    el5->setAttribute("bytes", int(sizeof(seq::legacy::StateV5)));
                    el5->setAttribute("data", z5.getMemoryBlock().toBase64Encoding());
                    juce::MemoryBlock blob5; juce::AudioProcessor::copyXmlToBinary(*xml5, blob5);
                    DrumSynthProcessor other5; other5.setStateInformation(blob5.getData(), int(blob5.getSize()));
                    const auto& b13 = other5.sequencer().state().patterns[0].tracks[t].steps[13];
                    CHECK(b13.isOn() && b13.chord[0] == 3 && b13.chord[1] == 7 && std::abs(b13.locks[31] - 0.75f) < 1e-6f
                          && !drums::isLocked(b13.locks[40]) && std::abs(b13.locks[0] - step(13).locks[0]) < 1e-6f,
                          "a project from v0.29 to v0.37 opens with its chords and locks, the new LFO knobs unlocked");
                }
            }
            e->testKeys(false);
            proc.editSequencer([t](seq::State& st) { for (auto& stp : st.patterns[0].tracks[t].steps) stp.resetTrig(); });
            e->testSetMachine(drums::sampleMachineIndex(def), t);
            proc.editSequencer([&](seq::State& st) { st = *before; });
            run(1);
        }
    };
    {
        DrumSynthProcessor np;
        np.prepareToPlay(sr, block);
        std::unique_ptr<juce::AudioProcessorEditor> ed(np.createEditor());
        if (auto* e = dynamic_cast<DrumSynthEditor*>(ed.get())) notesChecks(np, e, nullptr);
    }
    {   // v0.39: Live record keeps how long the keys were held (Poly and Wave), with ties past 16 steps
        DrumSynthProcessor np;
        np.prepareToPlay(sr, block);
        std::unique_ptr<juce::AudioProcessorEditor> ed(np.createEditor());
        if (auto* e = dynamic_cast<DrumSynthEditor*>(ed.get())) {
            const int t = 12;
            const auto& def = drums::kitSlots()[size_t(t)];
            auto run = [&](int blocks) { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < blocks; ++i) np.processBlock(b, none); };
            np.editSequencer([t](seq::State& st) { for (auto& tr : st.patterns[0].tracks) for (auto& stp : tr.steps) stp.resetTrig(); st.patterns[0].tracks[t].length = 64; });
            e->testSelectTrack(t);
            const int pm = drums::polyMachineIndex(def);
            e->testSetMachine(pm, t);
            run(1); e->testTick();
            ui::Melody m; m.root = 0; m.scale = 0; m.inKey = false; m.mode = ui::Melody::Live; m.put(np);
            e->testKeys(true);
            np.setInternalPlay(true); run(1);
            auto step = [&](int k) -> const seq::Step& { return np.sequencer().state().patterns[0].tracks[t].steps[k]; };
            const auto* hs = drums::machineSpec(def, pm, drums::PolyCore::Hold);
            auto hold = [&](int k) { return drums::isLocked(step(k).locks[drums::PolyCore::Hold]) ? drums::machineToReal(*hs, step(k).locks[drums::PolyCore::Hold]) : -1.f; };
            // a chord held for six steps
            e->testKeyDown(60, 3.9f); e->testKeyDown(64, 4.0f); e->testKeyDown(67, 4.05f);
            e->testKeyUp(60, 9.8f); e->testKeyUp(64, 9.9f);
            const bool notYet = hold(4) < 0.f;
            e->testKeyUp(67, 10.02f);
            char msg[200]; std::snprintf(msg, sizeof msg, "Live record: a chord held for six steps is written with a Hold of six (%.2f)", double(hold(4)));
            CHECK(notYet && step(4).isOn() && step(4).chord[0] == 4 && step(4).chord[1] == 7 && std::abs(hold(4) - 6.f) < 0.05f, msg);
            // a quick tap just ahead of its step stays short
            e->testKeyDown(72, 19.8f); e->testKeyUp(72, 19.95f);
            CHECK(step(20).isOn() && hold(20) > 0.f && hold(20) <= 0.3f, "Live record: a quick tap is a short note");
            // a pad held for 40 steps: 16, a tie for 16 more, a tie for the last 8
            e->testKeyDown(48, 24.f); e->testKeyDown(55, 24.1f);
            e->testKeyUp(48, 0.f); e->testKeyUp(55, 0.1f);   // (the loop came round: step 64 is step 0)
            std::snprintf(msg, sizeof msg, "Live record: a chord held for 40 steps is 16 steps, then ties for 16 and 8 (%.1f, %.1f, %.1f)", double(hold(24)), double(hold(40)), double(hold(56)));
            CHECK(std::abs(hold(24) - 16.f) < 0.05f && step(40).isOn() && step(40).tie() && std::abs(hold(40) - 16.f) < 0.05f
                  && step(56).tie() && std::abs(hold(56) - 8.f) < 0.3f && step(56).chord[0] == 7 && !step(24).tie(), msg);
            np.setInternalPlay(false); run(2);
            // and it plays back that way: sounding through step 60, quiet again before the loop ends
            np.editSequencer([t](seq::State& st) { for (int k = 0; k < 24; ++k) st.patterns[0].tracks[t].steps[k].resetTrig(); });
            for (const char* id : { "u2_delay", "u2_reverb", "u2_chorus", "u2_gate" }) if (auto* prm = np.apvts.getParameter(id)) prm->setValueNotifyingHost(0.f);
            if (auto* prm = np.apvts.getParameter(DrumSynthProcessor::paramId(def, def.params[drums::PolyCore::Release]))) prm->setValueNotifyingHost(0.f);
            np.setInternalPlay(true);
            const double stepSec = 60.0 / np.currentTempo() / 4.0;
            std::vector<float> out; juce::AudioBuffer<float> b(2, block);
            while (double(out.size()) / sr < 64.0 * stepSec) { juce::MidiBuffer none; np.processBlock(b, none); for (int i = 0; i < block; ++i) out.push_back(b.getSample(0, i)); }
            np.setInternalPlay(false);
            auto lvl = [&](double s0, double s1) { double s = 0; const size_t a = size_t(s0 * stepSec * sr), z = std::min(out.size(), size_t(s1 * stepSec * sr)); for (size_t i = a; i < z; ++i) s += double(out[i]) * out[i]; return std::sqrt(s / double(std::max<size_t>(1, z - a))); };
            std::snprintf(msg, sizeof msg, "and plays back held: level at steps 30, 45, 60 is %.3f, %.3f, %.3f, at step 20 %.4f", lvl(29, 31), lvl(44, 46), lvl(59, 61), lvl(18, 22));
            CHECK(lvl(29, 31) > 0.01 && lvl(44, 46) > 0.5 * lvl(29, 31) && lvl(59, 61) > 0.5 * lvl(29, 31) && lvl(18, 22) < 0.05 * lvl(29, 31), msg);
        }
    }
    {   // v0.34: copying 16 steps, onto the next 16 or anywhere
        DrumSynthProcessor cp;
        cp.prepareToPlay(sr, block);
        std::unique_ptr<juce::AudioProcessorEditor> ed(cp.createEditor());
        if (auto* e = dynamic_cast<DrumSynthEditor*>(ed.get())) {
            e->testSelectTrack(11);
            const int pat = cp.sequencer().current.load();
            cp.editSequencer([pat](seq::State& st) {
                auto& T = st.patterns[pat].tracks[11];
                for (auto& x : T.steps) x.resetTrig();
                T.length = 16; st.patterns[pat].length = 16;
                T.steps[0].on = 1; T.steps[0].locks[0] = 0.25f;
                T.steps[5].on = 1 | 2; T.steps[5].vel = 90;
                T.steps[15].on = 1 | 4; T.steps[15].micro = 7;
            });
            e->testShowStepPage(0);
            const auto labels = e->testStepCopyLabels();
            const bool showing = e->testStepCopyShowing();
            e->testCopyStepsToNext();
            const auto& T = cp.sequencer().state().patterns[pat].tracks[11];
            const bool copied = T.steps[16].isOn() && T.steps[16].locks[0] == 0.25f && T.steps[21].accent() && T.steps[21].vel == 90
                                && T.steps[31].tie() && T.steps[31].micro == 7 && !T.steps[17].isOn();
            std::printf("      labels %s, length now %d (pattern %d), page %d\n", labels.toRawUTF8(), int(T.length),
                        int(cp.sequencer().state().patterns[pat].length), e->testStepPage());
            CHECK(showing && labels == "Copy 1-16|Paste onto 1-16|Copy to 17-32", "with no trig selected, the step row offers Copy 1-16, Paste onto 1-16 and Copy to 17-32");
            CHECK(copied && T.length == 32 && cp.sequencer().state().patterns[pat].length == 32 && e->testStepPage() == 1,
                  "Copy to 17-32 copies the trigs, locks, accents, ties and timing, grows the track and pattern to 32, and shows 17-32");
            cp.history().undo(); e->testTick();
            const auto& U = cp.sequencer().state().patterns[pat].tracks[11];
            CHECK(U.length == 16 && !U.steps[16].isOn() && U.steps[0].isOn(), "one Undo takes the copy back, length and all");
            cp.editSequencer([pat](seq::State& st) { st.patterns[pat].tracks[11].length = 40; st.patterns[pat].length = 40; });
            e->testShowStepPage(0); e->testCopySteps();
            e->testShowStepPage(2); e->testPasteSteps();
            const auto& V = cp.sequencer().state().patterns[pat].tracks[11];
            CHECK(V.length == 48 && V.steps[32].isOn() && V.steps[37].accent() && V.steps[47].tie() && !V.steps[16].isOn(),
                  "Copy, then Paste onto 33-48 of a 40-step track, puts the steps there and grows the track to 48");
            cp.editSequencer([pat](seq::State& st) { st.patterns[pat].tracks[11].length = 64; st.patterns[pat].length = 64; });
            e->testShowStepPage(3);
            const bool lastPage = e->testStepCopyLabels().endsWith("Copy to next 16");
            e->testCopyStepsToNext();
            CHECK(lastPage && cp.sequencer().state().patterns[pat].tracks[11].length == 64 && e->testStepPage() == 3, "on 49-64 there's no next 16 to copy to");
            e->testSelect(11, { 32 });
            const bool hidden = !e->testStepCopyShowing();
            e->testSelect(11, {});
            e->testKeys(true);
            const bool withNotes = e->testStepCopyShowing();
            CHECK(hidden && withNotes, "they make way for the trig editor, and stay above the Notes panel");
        }
    }
    const long allocsBeforeDemos = gAudioAllocs.load();
    {   // v0.31: the demo projects play, every track they set up sounds, and nothing clips
        const juce::String renderDir = argc > 2 && juce::String(argv[1]) == "--demos" ? juce::String(argv[2]) : juce::String();
        for (int d = 0; d < demos::names().size(); ++d) {
            DrumSynthProcessor dp;
            dp.prepareToPlay(sr, block);
            demos::load(dp, d);
            const bool clean = !dp.projectChanged();
            if (renderDir.isNotEmpty()) dp.testSetSeed(12345);   // the same unit every time, so renders can be compared
            std::array<uint32_t, 16> h0 {}; for (int t = 0; t < 16; ++t) h0[size_t(t)] = dp.hitCount(t);
            dp.setInternalPlay(true);
            const double bpm = dp.apvts.getRawParameterValue(DrumSynthProcessor::tempoId)->load();
            const int blocks = int((4 * 4 * 60.0 / bpm + 0.5) * sr / block);   // four bars
            juce::AudioBuffer<float> buf(2, block);
            std::vector<float> L, R; float peak = 0.f; bool finite = true;
            for (int i = 0; i < blocks + int(3.0 * sr / block); ++i) {
                if (i == blocks) dp.setInternalPlay(false);
                juce::MidiBuffer none;
                gInBlock = true; dp.processBlock(buf, none); gInBlock = false;
                for (int k = 0; k < block; ++k) {
                    const float a = buf.getSample(0, k), c = buf.getSample(1, k);
                    finite = finite && std::isfinite(a) && std::isfinite(c);
                    peak = std::max(peak, std::max(std::abs(a), std::abs(c)));
                    L.push_back(a); R.push_back(c);
                }
            }
            juce::StringArray silent;
            for (int t = 11; t < 16; ++t) {
                const bool used = [&] { const auto& T = dp.sequencer().state().patterns[0].tracks[t]; for (int k = 0; k < T.length; ++k) if (T.steps[k].isOn()) return true; return false; }();
                if (used && dp.hitCount(t) == h0[size_t(t)]) silent.add(dp.trackName(t));
            }
            double e = 0; for (float v : L) e += double(v) * v;
            const double rmsDb = 10.0 * std::log10(e / double(L.size()) + 1e-20);
            char dm[300]; std::snprintf(dm, sizeof dm, "demo \"%s\": plays every track it uses, %.1f dB RMS, peak %.2f%s",
                                        demos::names()[d].toRawUTF8(), rmsDb, peak, silent.isEmpty() ? "" : (" (silent: " + silent.joinIntoString(", ") + ")").toRawUTF8());
            CHECK(clean && finite && silent.isEmpty() && peak < 1.001f && rmsDb > -40.0, dm);
            if (renderDir.isNotEmpty()) {
                juce::File f = juce::File(renderDir).getChildFile("demo" + juce::String(d + 1) + ".wav");
                f.deleteFile();
                juce::WavAudioFormat wav;
                if (auto out = std::unique_ptr<juce::AudioFormatWriter>(wav.createWriterFor(new juce::FileOutputStream(f), sr, 2, 24, {}, 0))) {
                    juce::AudioBuffer<float> all(2, int(L.size()));
                    all.copyFrom(0, 0, L.data(), int(L.size())); all.copyFrom(1, 0, R.data(), int(R.size()));
                    out->writeFromAudioSampleBuffer(all, 0, all.getNumSamples());
                }
            }
        }
    }
    {   // v0.33: playing every demo, the audio thread never asked for memory
        const long n = gAudioAllocs.load() - allocsBeforeDemos;
        if (n > 0) std::printf("    %ld allocations inside processBlock\n", n);
        CHECK(n == 0, "the demos play without allocating memory on the audio thread");
    }
    {   // v0.31: zooming in on a sample, and markers on zero crossings
        DrumSynthProcessor zp;
        zp.prepareToPlay(sr, block);
        const int t = 11;
        std::vector<float> tone(static_cast<size_t>(sr) + 0);   // a 1 s sine at 100 Hz: it crosses zero every 240 frames
        for (size_t i = 0; i < tone.size(); ++i) tone[i] = float(std::sin(2.0 * juce::MathConstants<double>::pi * 100.0 * double(i) / sr + 0.3));
        zp.samples().loadBuffer(t, tone, sr, "tone.wav", "");
        std::unique_ptr<juce::AudioProcessorEditor> ed(zp.createEditor());
        auto* e = dynamic_cast<DrumSynthEditor*>(ed.get());
        e->testSelectTrack(t); e->testPage(0); e->testTick();
        auto* sv = e->testSampleView();
        if (sv == nullptr) CHECK(false, "the sample view shows for a Sample track");
        else {
            sv->testZoomIn(); sv->testZoomIn(); sv->testZoomIn();   // x64, around Start
            const auto v = sv->testView();
            const float x0 = sv->testPosToX(v.x), x1 = sv->testPosToX(v.y);
            CHECK(std::abs((v.y - v.x) - 1.f / 64.f) < 1e-4f && v.x <= 1e-6f && std::abs(sv->testXToPos(0.5f * (x0 + x1)) - 0.5f * (v.x + v.y)) < 1e-5f,
                  "Sample zoom: + zooms in around Start, and the waveform maps to just that part");
            // drag Start a few pixels along, zoomed in: it moves by a fraction of a millisecond, then lands on a zero crossing
            const float before = zp.apvts.getRawParameterValue(juce::String(drums::kitSlots()[size_t(t)].id) + "_m3")->load();
            sv->testDragMarker(0, 0.f, sv->testPosToX(before) + 40.f);
            const float after = zp.apvts.getRawParameterValue(juce::String(drums::kitSlots()[size_t(t)].id) + "_m3")->load();
            const int frame = juce::roundToInt(after * float(tone.size()));
            const double movedMs = double(after - before) * 1000.0;
            char zm[200]; std::snprintf(zm, sizeof zm, "Sample zoom: a 40-pixel drag at x64 moves Start %.2f ms, onto a zero crossing (%.3f there)", movedMs, std::abs(tone[size_t(frame)]));
            CHECK(movedMs > 0.5 && movedMs < 15.0 && std::abs(tone[size_t(frame)]) < 0.02f, zm);
            sv->testZoom(0.f, 1.f);
            CHECK(sv->testView().y - sv->testView().x > 0.999f, "All shows the whole sample again");
        }
    }
    {   // v0.32: the recording page for the audio input, and Find for the root
        const bool snaps = argc > 2 && juce::String(argv[1]) == "--snapshot";
        DrumSynthProcessor ip;
        ip.setPlayConfigDetails(2, 2, sr, block);
        ip.prepareToPlay(sr, block);
        const int t = 11;
        std::vector<float> tone(static_cast<size_t>(sr));   // a sawtooth at 110 Hz (MIDI 45), 10 cents flat
        double ph = 0.0;
        for (size_t i = 0; i < tone.size(); ++i) { ph += 110.0 * std::pow(2.0, -0.1 / 12.0) / sr; ph -= std::floor(ph); tone[i] = float(0.6 * (2.0 * ph - 1.0)); }
        ip.samples().loadBuffer(t, tone, sr, "bass.wav", "");
        std::unique_ptr<juce::AudioProcessorEditor> ed(ip.createEditor());
        ed->setVisible(true);
        auto* e = dynamic_cast<DrumSynthEditor*>(ed.get());
        e->testSelectTrack(t); e->testPage(0); e->testTick();
        auto shotOf = [&](const char* name) {
            if (!snaps) return;
            const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
            juce::File out(juce::String(argv[2]) + "_" + name + ".png"); out.deleteFile();
            juce::FileOutputStream os(out); juce::PNGImageFormat().writeImageToStream(img, os);
            std::printf("      saved %s\n", out.getFullPathName().toRawUTF8());
        };
        if (auto* sv = e->testSampleView()) {
            sv->testFindRoot();
            const auto& def = drums::kitSlots()[size_t(t)];
            auto* fine = ip.apvts.getParameter(DrumSynthProcessor::paramId(def, def.params[size_t(drums::SampleCore::Fine)]));
            const auto* fs = drums::machineSpec(def, drums::sampleMachineIndex(def), drums::SampleCore::Fine);
            const float fineAfter = drums::machineToReal(*fs, fine->getValue());
            std::printf("      Find: %s, Fine %.1f, \"%s\"\n", sv->testRootText().toRawUTF8(), fineAfter, sv->testFootNote().toRawUTF8());
            shotOf("sample_root");
            CHECK(ip.samples().root(t) == 45 && sv->testRootText() == "Root A1" && std::abs(fineAfter - 10.f) < 3.f,
                  "Find: a bass note at 110 Hz, 10 cents flat, is Root A1 (MIDI 45), and Fine goes up 10 cents");
            ip.history().undo();
            CHECK(std::abs(drums::machineToReal(*fs, fine->getValue())) < 0.01f && ip.samples().root(t) == 60, "Find: Undo puts Fine and the root back");
            ip.history().redo();
            CHECK(ip.samples().root(t) == 45, "Find: Redo finds it again");
            {   // a note entered on the sample is Tune from its root: A2 (MIDI 57) on a sample rooted on A1 is Tune 12
                e->testKeys(true);
                auto m = ui::Melody::get(ip); m.mode = ui::Melody::Hold; m.inKey = false; m.put(ip);
                e->testHoldStep(2); e->testKey(57); e->testHoldStep(-1);
                const auto* ts = drums::machineSpec(def, drums::sampleMachineIndex(def), drums::SampleCore::Tune);
                const auto& st = ip.sequencer().state().patterns[ip.sequencer().current.load()].tracks[t].steps[2];
                const float tune = drums::isLocked(st.locks[drums::SampleCore::Tune]) ? drums::machineToReal(*ts, st.locks[drums::SampleCore::Tune]) : -99.f;
                CHECK(st.isOn() && std::abs(tune - 12.f) < 0.01f && e->testStepNote(2) == 57,
                      "Notes on a sample: a note is Tune from the sample's root (A2 on a sample rooted on A1 is Tune 12), and reads back as A2");
                e->testKeys(false);
            }
            sv->testResample(true);
            sv->testRecordFrom(1); sv->testRecordModes(0, 0);
            const bool mixPage = sv->testShown(0) && !sv->testShown(1) && !sv->testShown(2) && !sv->testShown(3) && !sv->testShown(4);
            sv->testRecordFrom(100);
            e->testTick();
            const bool inputPage = sv->testShown(0) && sv->testShown(1) && sv->testShown(3) && sv->testShown(4);
            shotOf("record_input");
            sv->testRecordModes(1, 1);
            const bool silencePage = !sv->testShown(0) && sv->testShown(1) && sv->testShown(2);
            CHECK(mixPage && inputPage && silencePage,
                  "Record: the mix shows only Length; the input adds the level, its channel, gain, meter and Catch; On silence swaps Length for the gap");
            // a take from the page: Record, a note into the input, silence
            sv->testRecord();
            juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none;
            for (int i = 0; i < int(1.1 * sr / block); ++i) {
                for (int k = 0; k < block; ++k) { const float v = i < int(0.3 * sr / block) ? 0.3f * float(std::sin(2.0 * juce::MathConstants<double>::pi * 330.0 * double(i * block + k) / sr)) : 0.f; b.setSample(0, k, v); b.setSample(1, k, v); }
                ip.processBlock(b, none);
                if (i == 5) { e->testTick(); shotOf("record_recording"); }
            }
            for (int i = 0; i < 4; ++i) { ip.pollResample(); e->testTick(); }
            std::printf("      Record from the page: \"%s\", root %d\n", sv->testFootNote().toRawUTF8(), ip.samples().root(t));
            shotOf("record_done");
            CHECK(ip.samples().info(t).name.startsWith("Input") && ip.samples().root(t) == 64, "Record: Record on the page takes the note from the input, and finds it (330 Hz: MIDI 64)");
            juce::File(ip.samples().info(t).path).deleteFile();
        } else CHECK(false, "the sample view shows for a Sample track");
    }
    if (argc > 2 && juce::String(argv[1]) == "--snapshot") {
        auto shot = [&](juce::Component& c, const juce::String& name) {
            const auto img = c.createComponentSnapshot(c.getLocalBounds(), true, 1.0f);
            juce::File out(juce::String(argv[2]) + "_" + name + ".png");
            out.deleteFile();
            juce::FileOutputStream os(out);
            juce::PNGImageFormat().writeImageToStream(img, os);
            std::printf("      saved %s\n", out.getFullPathName().toRawUTF8());
        };
        {
            proc.apvts.state.setProperty("uiSelected", 0, nullptr);
            proc.apvts.state.setProperty("uiKnobPage", 0, nullptr);
            // show off solo and accents: solo kick and snare, accent two kicks
            proc.editSequencer([](seq::State& st) { st.setSoloed(0, true); st.setSoloed(1, true); st.setMuted(9, true);
                                                    st.patterns[0].tracks[0].steps[0].setAccent(true);
                                                    st.patterns[0].tracks[0].steps[8].setAccent(true); });
            std::unique_ptr<juce::AudioProcessorEditor> ed(proc.createEditor());
            ed->setVisible(true);
            shot(*ed, "normal");
            proc.editSequencer([](seq::State& st) { for (int t = 0; t < seq::MaxTracks; ++t) st.mutes[t] = 0; });
            if (auto* e = dynamic_cast<DrumSynthEditor*>(ed.get())) {
                // a pad always opens its Sound page; the space bar plays and stops
                e->testSelect(0, {}); e->testPage(3); e->testPressPad(1);
                const bool soundPage = e->testKnobPage() == 0;
                static_cast<juce::Component*>(e)->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
                { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; proc.processBlock(b, none); }
                const bool playing = proc.transportState() == DrumSynthProcessor::Internal;
                static_cast<juce::Component*>(e)->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
                { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; proc.processBlock(b, none); }
                CHECK(soundPage && playing && proc.transportState() == DrumSynthProcessor::Stopped,
                      "clicking a pad opens its Sound page; the space bar starts and stops the machine");
                notesChecks(proc, e, [&](const char* n) { shot(*ed, n); });
                e->testSelect(2, { 10 });  shot(*ed, "locks");    // rim: pitch lock
                e->testSelect(1, { 14 });  shot(*ed, "trig");     // snare: fill roll
                e->testSelect(1, {});      e->testPage(1); shot(*ed, "fxpage");
                e->testSelect(7, { 6 });   e->testPage(1); shot(*ed, "fxlock");   // closed hat: delay-send lock
                e->testSelect(0, {});      e->testPage(2); shot(*ed, "delay");
                // compressor working, so the meter shows something
                proc.apvts.getParameter("cmp_threshold")->setValueNotifyingHost(proc.apvts.getParameter("cmp_threshold")->convertTo0to1(-24.f));
                proc.setInternalPlay(true);
                { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < int(1.0 * sr / block); ++i) proc.processBlock(b, none); }
                proc.setInternalPlay(false);
                e->testPage(7); shot(*ed, "dynamics");
                {   // v0.24: the Limiter page, pushed so its meter moves, with 5 s of history
                    auto* g = proc.apvts.getParameter("lim_gain"); const float g0 = g->getValue();
                    auto* c = proc.apvts.getParameter("lim_clip"); const float c0 = c->getValue();
                    g->setValueNotifyingHost(g->convertTo0to1(9.f));
                    c->setValueNotifyingHost(0.3f);
                    e->testPage(11);
                    proc.resetLoudness();
                    proc.setInternalPlay(true);
                    { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none;
                      const int perTick = juce::jmax(1, int(sr / 30.0 / block));
                      for (int i = 0; i < int(6.0 * sr / block); ++i) { proc.processBlock(b, none); if (i % perTick == 0) e->testTick(); } }
                    proc.setInternalPlay(false);
                    const float shownGr = e->testShownLimGr();
                    const bool showing = e->testLimiterMeterShowing();
                    shot(*ed, "limiter");
                    const auto L = proc.loudness();
                    std::printf("      limiter page: short-term %.1f, integrated %.1f LUFS, true peak max %.2f dBTP, reduction shown %.1f dB\n", L.shortTerm, L.integrated, L.truePeakMax, shownGr);
                    CHECK(e->testKnobPage() == 11 && showing, "the Limiter page opens with its meter, target and Reset");
                    CHECK(L.integrated > -20.f && L.integrated < -3.f && L.truePeakMax <= -0.95f, "it reads the output's loudness, and true peak stays under the -1 dB ceiling");
                    {
                        const bool hit = e->testResetHit();
                        e->testPressReset();
                        const auto R0 = proc.loudness();
                        const bool cleared = e->testHistoryClear();
                        { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < int(sr / block); ++i) proc.processBlock(b, none); }
                        const auto R1 = proc.loudness();
                        std::printf("      reset: hit %d cleared %d, now %.1f %.1f %.1f %.1f, after 1 s %.1f %.1f %.1f %.1f\n", int(hit), int(cleared), R0.integrated, R0.shortTerm, R0.momentary, R0.truePeakMax, R1.integrated, R1.shortTerm, R1.momentary, R1.truePeakMax);
                        CHECK(hit && cleared && R0.integrated < -100.f && R0.shortTerm < -100.f && R0.momentary < -100.f && R0.truePeakMax < -100.f
                              && R1.integrated < -50.f && R1.truePeakMax < -40.f,
                              "Limiter Reset clears every reading and the graph at once (after it, only the fading tail counts)");
                    }
                    CHECK(shownGr < -0.5f, "with Gain pushed, its gain reduction shows");
                    {   // v0.26.1: at other window sizes the timer still repaints the whole meter, where it's drawn
                        bool covered = true;
                        for (float sc : { 0.75f, 1.25f, 1.5f, 2.f }) {
                            ed->setSize(juce::roundToInt(1180 * sc), juce::roundToInt(608 * sc));
                            e->testTick();
                            if (!e->testLastMeterRepaint().contains(e->testMeterOnScreen())) covered = false;
                        }
                        ed->setSize(1180, 608); e->testTick();
                        CHECK(covered, "at 75% to 200% window size, the Limiter meter repaints where it is drawn");
                    }
                    proc.resetLoudness();
                    { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; proc.processBlock(b, none); }
                    CHECK(proc.loudness().integrated < -100.f, "Reset starts integrated again");
                    e->testPage(10 > 11 ? 0 : 7);
                    CHECK(!e->testLimiterMeterShowing(), "and its buttons go when you leave the page");
                    g->setValueNotifyingHost(g0); c->setValueNotifyingHost(c0);
                }
                e->testPage(9); shot(*ed, "circuit");
                e->testPage(8); shot(*ed, "tape");
                {   // v0.26: the EQ pages, with a few bands moved
                    auto setReal = [&](const juce::String& id, float v) { auto* prm = proc.apvts.getParameter(id); prm->setValueNotifyingHost(prm->convertTo0to1(v)); };
                    const juce::String t = drums::kitSlots()[0].id;
                    setReal(t + "_eq_lo_gain", 4.f); setReal(t + "_eq_mid_gain", -5.f); setReal(t + "_eq_mid_freq", 400.f); setReal(t + "_eq_hi_gain", 3.f);
                    e->testPage(12); shot(*ed, "eq");
                    setReal("meq_lowcut", 30.f); setReal("meq_m1_gain", -3.f); setReal("meq_m2_gain", 2.5f); setReal("meq_m2_width", 0.8f); setReal("meq_hi_gain", 2.f);
                    e->testPage(13); shot(*ed, "master_eq");
                    CHECK(e->testMixerPanel() && e->testMixerPanel()->isVisible(), "Mixer: a kit page opens the mixer");
                    // the mixer with a few faders and pans moved, and a track muted
                    const auto& ks = drums::kitSlots();
                    const float fl[] = { 0.f, -1.5f, -8.f, -4.f, -6.f, -6.f, -7.f, -9.f, -10.f, -12.f, -14.f, -3.f, -6.f, -60.f, -60.f };
                    for (size_t i = 0; i < ks.size() && i < 15; ++i) setReal(DrumSynthProcessor::arpId(ks[i], drums::mixerParams()[0]), fl[i]);
                    setReal(DrumSynthProcessor::paramId(ks[3], ks[3].params[size_t(std::find_if(ks[3].params.begin(), ks[3].params.end(), [](const drums::ParamSpec& sp) { return sp.id == "pan"; }) - ks[3].params.begin())]), -0.3f);
                    e->testPage(4); shot(*ed, "mixer");
                    CHECK(e->testMixerPanel()->testStripCount() == int(ks.size()), "Mixer: a strip for every track");
                    e->testPage(0);
                    CHECK(!e->testMixerPanel()->isVisible(), "Mixer: a track page closes it");
                    for (size_t i = 0; i < ks.size() && i < 15; ++i) setReal(DrumSynthProcessor::arpId(ks[i], drums::mixerParams()[0]), 0.f);
                    setReal(DrumSynthProcessor::paramId(ks[3], ks[3].params[size_t(std::find_if(ks[3].params.begin(), ks[3].params.end(), [](const drums::ParamSpec& sp) { return sp.id == "pan"; }) - ks[3].params.begin())]), 0.f);
                    for (auto id : { t + "_eq_lo_gain", t + "_eq_mid_gain", t + "_eq_mid_freq", t + "_eq_hi_gain", juce::String("meq_lowcut"), juce::String("meq_m1_gain"),
                                     juce::String("meq_m2_gain"), juce::String("meq_m2_width"), juce::String("meq_hi_gain") }) {
                        auto* prm = proc.apvts.getParameter(id); prm->setValueNotifyingHost(prm->getDefaultValue());
                    }
                }
                e->testPage(5); shot(*ed, "gated");
                // v0.23: the reverb's types and the chorus's modes
                {
                    auto setReal = [&](const char* id, float v) { auto* prm = proc.apvts.getParameter(id); prm->setValueNotifyingHost(prm->convertTo0to1(v)); };
                    const char* types[] = { "digital", "tape", "bucket" };
                    const char* charNames[] = { "Age", "Wear", "Grit" };
                    bool labels = true;
                    for (int t = 0; t < 3; ++t) {
                        setReal("dly_type", float(t)); e->testPage(3);
                        shot(*ed, juce::String("delay_") + types[t]);
                        labels = labels && e->testHasKnobLabel(charNames[t]) && e->testKnobHasChips(0);
                    }
                    CHECK(labels, "Delay page: Type is buttons, and the Character knob is named Age, Wear or Grit with the type");
                    setReal("dly_type", 0.f);
                    setReal("rev_type", 1.f); e->testPage(4); shot(*ed, "reverb_plate");
                    CHECK(e->testKnobHasChips(0) && e->testHasKnobLabel("Age"), "Reverb page: Hall and Plate are buttons, with Age and Motion");
                    setReal("rev_type", 0.f);
                    setReal("cho_mode", 2.f); e->testPage(6); shot(*ed, "chorus");
                    CHECK(e->testKnobHasChips(0), "Chorus page: Mode is buttons");
                    setReal("cho_mode", 1.f);
                }
                // machine views: FM on the mid tom, the analog snare's scope
                setMachine(proc, "mt", drums::MachineFm);
                { const auto& st = drums::kitSlots()[5].machines[drums::MachineFm].starts[1];   // its "Skin" start, nudged along the pad
                  for (int i = 0; i < drums::NumMachineParams; ++i)
                      proc.apvts.getParameter("mt_m" + juce::String(i + 1))->setValueNotifyingHost(
                          drums::machineToNorm(drums::kitSlots()[5].machines[drums::MachineFm].params[size_t(i)], st.v[size_t(i)]));
                  proc.apvts.getParameter("mt_m4")->setValueNotifyingHost(0.42f); }
                e->testSelect(5, {}); e->testPage(0); e->testPage(0); shot(*ed, "machine_fm");
                setMachine(proc, "bd", drums::MachineFm);
                e->testSelect(0, {}); e->testPage(0); e->testPage(0); shot(*ed, "machine_fm_kick");
                setMachine(proc, "bd", drums::MachineAnalog);
                setMachine(proc, "ch", drums::MachineFm);
                e->testSelect(7, {}); e->testPage(0); e->testPage(0); shot(*ed, "machine_fm_hat");
                setMachine(proc, "ch", drums::MachineAnalog);
                e->testSelect(1, {}); e->testPage(0); e->testPage(0); e->testPage(0); e->testPage(0); shot(*ed, "machine_scope");
                e->testSelect(4, {}); e->testPage(0); e->testPage(0); shot(*ed, "analog_tom");
                e->testSelect(9, {}); e->testPage(0); e->testPage(0); shot(*ed, "analog_cymbal");
                e->testSelect(0, {}); e->testPage(0);
                proc.apvts.getParameter("bd_m5")->setValueNotifyingHost(proc.apvts.getParameter("bd_m5")->getValue() + 0.02f);   // display draws Decay in dots
                e->testPage(0); shot(*ed, "machine_analog");
                // trig locks from the picture: with a trig selected, dragging a handle locks it and leaves the knob alone
                {
                    auto* decay = proc.apvts.getParameter("bd_m5");
                    const float before = decay->getValue();
                    const auto pat = proc.sequencer().current.load();
                    auto lockAt = [&](int st) { return proc.sequencer().state().patterns[pat].tracks[0].steps[size_t(st)].locks[4]; };
                    proc.editSequencer([pat](seq::State& s) { s.patterns[pat].tracks[0].steps[3].locks[4] = drums::kUnlocked; s.patterns[pat].tracks[0].steps[5].locks[4] = drums::kUnlocked; });
                    e->testSelect(0, { 3, 5 });
                    auto* env = dynamic_cast<ui::EnvelopeView*>(e->testMachineView());   // (selecting rebuilds the view)
                    bool ok = env != nullptr;
                    if (ok) {
                        const auto h = env->testHandle(3);   // DecayEnd
                        env->testDrag(h, h.translated(-80.f, 0.f));
                    }
                    e->testTick(); shot(*ed, "machine_lockdrag");
                    const float l3 = lockAt(3), l5 = lockAt(5);
                    CHECK(ok && drums::isLocked(l3) && std::abs(l3 - l5) < 1e-6f && l3 < before - 0.01f && std::abs(decay->getValue() - before) < 1e-6f,
                          "trig lock: dragging the envelope with trigs selected locks Decay on them and leaves the knob alone");
                    proc.history().undo();
                    CHECK(!drums::isLocked(lockAt(3)) && !drums::isLocked(lockAt(5)), "trig lock: one Undo takes the dragged lock back off");
                    e->testSelect(0, {});
                    env = dynamic_cast<ui::EnvelopeView*>(e->testMachineView());
                    ok = ok && env != nullptr;
                    if (ok) { const auto h = env->testHandle(3); env->testDrag(h, h.translated(-40.f, 0.f)); }
                    CHECK(ok && decay->getValue() < before - 0.005f && !drums::isLocked(lockAt(3)), "with no trigs selected the same drag moves the knob");
                    decay->setValueNotifyingHost(before);
                }
                // the v0.19 machines: Tri and Bridge kick and snare, and the hats' new knobs
                e->testSetMachine(drums::MachineTri, 0); e->testSelect(0, {}); e->testPage(0); shot(*ed, "machine_tri_kick");
                e->testSetMachine(drums::MachineBridge, 0); e->testSelect(0, {}); e->testPage(0); shot(*ed, "machine_bridge_kick");
                e->testSetMachine(drums::MachineTri, 1); e->testSelect(1, {}); e->testPage(0); shot(*ed, "machine_tri_snare");
                e->testSetMachine(drums::MachineBridge, 1); e->testSelect(1, {}); e->testPage(0); shot(*ed, "machine_bridge_snare");
                e->testSelect(7, {}); e->testPage(0); shot(*ed, "machine_hat_grit");
                e->testSetMachine(drums::MachineAnalog, 0); e->testSetMachine(drums::MachineAnalog, 1);
                e->testSelect(0, {}); e->testPage(0);
                // Grid and Perform
                e->testGrid(true); shot(*ed, "grid");
                {
                    const int pat = proc.sequencer().current.load();
                    const bool before = proc.sequencer().state().patterns[pat].tracks[2].steps[3].isOn();
                    auto& g = *e->gridPanelForTest();
                    const auto r = g.cellForTest(2, 3);
                    g.mouseDown(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), r.getCentre(), juce::ModifierKeys(), 1.f, 0.f, 0.f, 0.f, 0.f,
                                                 &g, &g, juce::Time::getCurrentTime(), r.getCentre(), juce::Time::getCurrentTime(), 1, false));
                    const bool after = proc.sequencer().state().patterns[pat].tracks[2].steps[3].isOn();
                    proc.history().undo();
                    const bool undone = proc.sequencer().state().patterns[pat].tracks[2].steps[3].isOn();
                    CHECK(after != before && undone == before, "Grid: clicking a step adds or removes the trig, and Undo takes it back");
                }
                e->testGrid(false);
                proc.apvts.getParameter("perf_filter")->setValueNotifyingHost(0.3f);
                e->testPerform(true); shot(*ed, "perform");
                proc.apvts.getParameter("perf_filter")->setValueNotifyingHost(0.5f);
                e->testPerform(false);
                // LFO page: a slow sine on the closed hat's cutoff, running
                auto set = [&](const char* id, float v) { auto* prm = proc.apvts.getParameter(id); prm->setValueNotifyingHost(prm->convertTo0to1(v)); };
                set("ch_ftype", 1.f); set("ch_lfo_dest", float(demo::paramIndex("ch", "cutoff") + 1)); set("ch_lfo_depth", -0.7f);
                set("ch_lfo_wave", 1.f); set("ch_lfo_rate", 2.f);
                proc.setInternalPlay(true);
                { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < int(1.3 * sr / block); ++i) proc.processBlock(b, none); }
                e->testSelect(7, {}); e->testPage(2); shot(*ed, "lfo");
                // v0.22: the LFO page is the wave itself; its tab drops on knobs; knobs it moves wear a ring
                {
                    auto raw = [&](const char* id) { return proc.apvts.getRawParameterValue(id)->load(); };
                    auto* lp = e->testLfoPanel();
                    CHECK(lp != nullptr, "the LFO page shows the wave, not knobs");
                    if (lp) {
                        const float d0 = raw("ch_lfo_depth");
                        lp->testDragWave(0.f, 30.f);   // down: towards and past the line
                        const float d1 = raw("ch_lfo_depth");
                        proc.history().undo();
                        const float d2 = raw("ch_lfo_depth");
                        char m[160]; std::snprintf(m, sizeof m, "dragging the wave down moves Depth (%.2f -> %.2f) and Undo takes it back (%.2f)", d0, d1, d2);
                        CHECK(d1 < d0 - 0.2f && std::abs(d2 - d0) < 1e-3f, m);
                        const float p0 = raw("ch_lfo_phase");
                        lp->testDragWave(-60.f, 0.f);
                        CHECK(std::abs(raw("ch_lfo_phase") - p0) > 0.1f, "dragging it sideways moves Phase");
                        proc.history().undo();
                        lp->testFade(0.25f);
                        CHECK(std::abs(raw("ch_lfo_fade") + 0.5f) < 0.01f, "the Fade strip left of centre fades in");
                        proc.history().undo();
                    }
                    // with a step selected the panel writes locks, not the sound
                    e->testSelect(7, { 6 }); e->testPage(2);
                    if (auto* ll = e->testLfoPanel()) {
                        const float base = raw("ch_lfo_depth");
                        ll->testDragWave(0.f, -20.f);
                        const auto& st = proc.sequencer().state().patterns[proc.sequencer().current.load()].tracks[7].steps[6];
                        const size_t li = drums::kitSlots()[7].params.size() - drums::NumCommon + drums::LfoDepth;
                        shot(*ed, "lfo_lock");
                        CHECK(drums::isLocked(st.locks[li]) && std::abs(raw("ch_lfo_depth") - base) < 1e-4f, "with a step selected, dragging the wave locks Depth on that step");
                        proc.history().undo();
                    }
                    e->testSelect(7, {}); e->testPage(1);
                    for (int f = 0; f < 4; ++f) { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < int(sr / 20 / block); ++i) proc.processBlock(b, none); e->testPage(1); }
                    shot(*ed, "lfo_ring");
                    CHECK(e->testKnobHasChips(0) && std::abs(e->testModRing(1) + 0.7f) < 1e-3f && e->testModRing(2) == 0.f,
                          "Filter & FX: the filter type is chips, and the Cutoff knob the LFO moves wears its ring");
                    const float destBefore = raw("ch_lfo_dest");
                    e->testDropLfo(2);   // Resonance
                    const int resIdx = demo::paramIndex("ch", "res");
                    CHECK(int(std::lround(raw("ch_lfo_dest2"))) == resIdx + 1 && std::abs(raw("ch_lfo_dest") - destBefore) < 1e-3f
                          && e->testModRing(2) != 0.f && e->testModRing(1) != 0.f,
                          "dropping the LFO tab on Resonance adds it as the LFO's second destination: both knobs wear a ring");
                    e->testDropLfo(2);
                    CHECK(raw("ch_lfo_dest3") < 0.5f, "dropping it again on a knob it already moves changes nothing");
                    proc.history().undo();
                    CHECK(raw("ch_lfo_dest2") < 0.5f && std::abs(raw("ch_lfo_dest") - destBefore) < 1e-3f, "Undo takes the second destination away");
                    e->testPage(0);
                    e->testDropLfo(0);
                    CHECK(int(std::lround(raw("ch_lfo_dest2"))) == 1, "the LFO tab drops on a Sound-page knob too");
                    proc.history().undo();
                    // v0.38: LFO 2. The page shows one LFO at a time; its tab drops the one shown
                    e->testPage(2);
                    if (auto* l1 = e->testLfoPanel()) {
                        CHECK(l1->lfoShown() == 0, "the LFO page opens on LFO 1");
                        l1->testPickLfo(1);
                    }
                    auto* l2 = e->testLfoPanel();
                    CHECK(l2 != nullptr && l2->lfoShown() == 1 && e->testLfoShown() == 1, "the LFO 2 chip shows LFO 2");
                    if (l2) {
                        l2->testDest(0, 1);   // LFO 1 Speed
                        l2->testDepth(0, 0.6);
                        l2->testSync(1); l2->testHz(3.f);
                        CHECK(raw("ch_lfo2_dest") > 0.5f && std::abs(raw("ch_lfo2_depth") - 0.6f) < 1e-3f && raw("ch_lfo2_sync") > 0.5f
                              && std::abs(raw("ch_lfo2_hz") - 3.f) < 0.01f && std::abs(raw("ch_lfo_depth2")) < 1e-6f,
                              "LFO 2's page sets LFO 2's own knobs (here: on LFO 1's speed, free at 3 Hz)");
                        for (int i = 0; i < int(sr / 4 / block); ++i) { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; proc.processBlock(b, none); }
                        e->testTick();
                        shot(*ed, "lfo2");
                    }
                    e->testShowLfo(0);
                    shot(*ed, "lfo1_pushed");
                    e->testShowLfo(1);
                    e->testPage(1);
                    e->testDropLfo(2);   // LFO 2 shown: Resonance becomes LFO 2's second destination
                    CHECK(int(std::lround(raw("ch_lfo2_dest2"))) == resIdx + 1 + drums::kLfo2Extra && raw("ch_lfo_dest2") < 0.5f,
                          "with LFO 2 shown, the tab drops LFO 2");
                    for (int u = 0; u < 5; ++u) proc.history().undo();
                    e->testShowLfo(0);
                }
                e->testSelect(0, {}); e->testPage(0);
                for (int f = 0; f < 9; ++f) {   // let the meters and afterglow move like the real thing
                    juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none;
                    for (int i = 0; i < int(sr / 30 / block) + 1; ++i) proc.processBlock(b, none);
                    e->testPage(0);
                }
                shot(*ed, "playing");
                proc.setInternalPlay(false);
                { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < int(2.0 * sr / block); ++i) proc.processBlock(b, none); }

                // the Sample machine on the snare, trimmed, with a loop, mid-hit
                proc.samples().loadNow(1, wavFile);
                setMachine(proc, "sd", drums::MachineSample);
                auto setN = [&](const char* id, float v) { proc.apvts.getParameter(id)->setValueNotifyingHost(v); };
                setN("sd_m3", 0.03f); setN("sd_m4", 0.78f); setN("sd_m5", 0.42f);
                e->testSelect(1, {}); e->testPage(0); e->testPage(0);
                playNote(proc, 38, 0.18f, sr, block);
                e->testPage(0); shot(*ed, "machine_sample");

                // beat slicing on the snare's sample, and To steps
                {
                    {   // a one-bar groove from the kit, as the snare's sample
                        drums::DrumKit kit; kit.prepare(sr);
                        const char* ids[] = { "bd", "ch", "sd", "ch", "bd", "bd", "ch", "sd", "ch", "rs" };
                        const double at[] = { 0.0, 0.25, 0.5, 0.75, 1.0, 1.125, 1.25, 1.5, 1.75, 1.875 };
                        std::vector<float> Lb(size_t(2.0 * sr)), Rb(Lb.size()), mono(Lb.size());
                        int next = 0;
                        for (size_t i = 0; i < Lb.size(); i += 32) {
                            while (next < 10 && at[next] * sr <= double(i)) {
                                int slotI = 0; for (size_t k = 0; k < drums::kitSlots().size(); ++k) if (drums::kitSlots()[k].id == ids[next]) slotI = int(k);
                                kit.trigger(slotI, 0.85f); ++next; }
                            kit.render(Lb.data() + i, Rb.data() + i, int(std::min<size_t>(32, Lb.size() - i)));
                        }
                        for (size_t i = 0; i < Lb.size(); ++i) mono[i] = 0.5f * (Lb[i] + Rb[i]);
                        proc.samples().loadBuffer(1, mono, sr, "groove 120.wav", "", 4);
                        setN("sd_m3", 0.f); setN("sd_m4", 1.f); setN("sd_m5", 0.f);
                    }
                    auto sc = proc.samples().info(1).slicing; sc.on = true; sc.sync = false; sc.mode = 0; sc.sens = 0.5f;
                    proc.samples().setSlicing(1, sc, true);
                    e->testSelect(1, {}); e->testPage(0); e->testPage(0);
                    e->testSlice(true, true);
                    playNote(proc, 38, 0.1f, sr, block);
                    e->testPage(0); shot(*ed, "slices");
                    const int nSlices = int(proc.samples().info(1).slicing.points.size());
                    e->testSlicesToSteps(1);
                    const auto& T = proc.sequencer().state().patterns[size_t(proc.sequencer().current.load())].tracks[1];
                    int trigs = 0; bool locked = true;
                    for (int k = 0; k < T.length; ++k) if (T.steps[size_t(k)].isOn()) { ++trigs; locked = locked && drums::isLocked(T.steps[size_t(k)].locks[2]); }
                    CHECK(trigs >= 1 && trigs <= nSlices && locked && proc.history().undoName() == "Slices to steps",
                          ("slicing: To steps writes one trig per slice, each locked to its slice (" + juce::String(trigs) + " of " + juce::String(nSlices) + ")").toRawUTF8());
                    shot(*ed, "slices_steps");
                    proc.history().undo();
                    e->testSlice(false, true, SampleBank::Stretch);
                    shot(*ed, "stretch");
                    e->testSlice(false, false);
                }
                // an empty Sample track, with a file being dragged over its pad
                setMachine(proc, "lt", drums::MachineSample);
                e->testSelect(4, {}); e->testPage(0); e->testPage(0);
                e->testDragOverPad(9, wavFile.getFullPathName());   // over the Cymbal pad
                shot(*ed, "sample_drop");
                e->fileDragExit({});

                // Clear empties a track's sample: the track goes silent and Clear greys out
                {
                    std::vector<float> tone(size_t(sr * 0.3));
                    for (size_t i = 0; i < tone.size(); ++i) tone[i] = 0.6f * float(std::sin(double(i) * 0.03) * std::exp(-double(i) / 6000.0));
                    proc.samples().loadBuffer(4, tone, sr, "tom hit.wav", "");
                    { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < 4; ++i) proc.processBlock(b, none); }
                    e->testSelect(4, {}); e->testPage(0); e->testPage(0);
                    auto hush = [&] {   // whatever earlier checks left ringing: All Sound Off, then let it settle
                        juce::AudioBuffer<float> b(2, block); juce::MidiBuffer m; m.addEvent(juce::MidiMessage::allSoundOff(10), 0);
                        proc.processBlock(b, m);
                        juce::MidiBuffer none; for (int i = 0; i < int(0.3 * sr / block); ++i) proc.processBlock(b, none);
                    };
                    hush();
                    const float before = playNote(proc, 41, 0.3f, sr, block);
                    if (auto* sv = e->testSampleView()) { sv->testZoomIn(); sv->testZoomIn(); shot(*ed, "sample_zoom"); sv->testZoomIn(); sv->testZoomIn(); shot(*ed, "sample_zoom_close"); sv->testZoom(0.f, 1.f); }
                    shot(*ed, "sample_clear");
                    const bool cleared = e->testClearSample();
                    hush();
                    const float after = playNote(proc, 41, 0.3f, sr, block);   // all that's left is the snare wires the tom hit sets buzzing
                    const bool again = e->testClearSample();
                    char m[160]; std::snprintf(m, sizeof m, "Sample: Clear empties the track (%.3f before, %.6f after) and greys out once it's empty", before, after);
                    CHECK(cleared && before > 0.05f && proc.samples().sample(4) == nullptr && proc.samples().info(4).name.isEmpty()
                          && after < 0.05f * before && !again, m);
                }

                // the browser
                presets::saveSound(proc, 1, "Room Snare");
                presets::saveKit(proc, "Late Night");
                presets::saveKit(proc, "Warehouse");
                e->testSelect(1, {}); e->testBrowser(true, false); shot(*ed, "browser_sounds");
                e->testBrowser(true, true); shot(*ed, "browser_kits");
                e->testBrowser(false, false);
                presets::sampleSoundsFolder().getChildFile("Room Snare.dssound").deleteFile();
                presets::kitsFolder().getChildFile("Late Night.dskit").deleteFile();
                presets::kitsFolder().getChildFile("Warehouse.dskit").deleteFile();


                // v0.14: Generate, Song, resampling
                e->testSelect(1, {}); e->testPage(0);
                e->testGenerator(true);
                e->testGeneratePanel().testGenerate(0, true, 42);
                e->testSelectTrack(1);
                shot(*ed, "generate");
                const bool genUndo = proc.history().canUndo() && proc.history().undoName() == "Generate pattern";
                proc.history().undo(); e->testGenerator(false);
                CHECK(genUndo, "the Generate panel writes a pattern as one undo step");
                proc.history().editSong("Song", [](seq::Song& s) {
                    s.enabled = true; s.numRows = 5;
                    s.rows[0] = { 0, 2, 0x07FC }; s.rows[1] = { 0, 4, 0x0600 }; s.rows[2] = { 1, 2, 0 }; s.rows[3] = { 0, 4, 0 }; s.rows[4] = { 2, 1, 0x0001 }; });
                e->testSong(true);
                e->testSongPanel().testSelect(1);
                proc.playFromRow(1);
                { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < int(0.6 * sr / block); ++i) proc.processBlock(b, none); }
                e->testSong(true);
                shot(*ed, "song");
                {   // v0.26: a row whose pattern has a track longer than its Pattern length is flagged, and Fit lengths fixes it
                    const auto keep = proc.sequencer().state().patterns[1];
                    proc.editSequencer([](seq::State& st) { auto& T = st.patterns[1].tracks[12]; T.length = 64; T.steps[40].on = 1; st.patterns[1].length = 16; });
                    e->testSongPanel().refresh();
                    const bool shown = e->testSongPanel().testFitShown();
                    shot(*ed, "song_short");
                    e->testSongPanel().testFit();
                    const bool fitted = proc.sequencer().state().patterns[1].length == 64 && !e->testSongPanel().testFitShown();
                    proc.history().undo();
                    const bool undone = proc.sequencer().state().patterns[1].length == 16;
                    CHECK(shown && fitted && undone, "Song: a row that cuts a long track short shows Fit lengths, which sets the pattern to its longest track (one undo step)");
                    proc.editSequencer([keep](seq::State& st) { st.patterns[1] = keep; });
                    e->testSongPanel().refresh();
                }
                proc.setInternalPlay(false);
                { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < int(1.0 * sr / block); ++i) proc.processBlock(b, none); }
                e->testSong(false);
                proc.history().editSong("Song off", [](seq::Song& s) { s = seq::Song {}; });
                setMachine(proc, "rs", drums::MachineSample);
                e->testSelect(2, {}); e->testPage(0); e->testPage(0);
                e->testResampleView(true);
                proc.armResample(2, -1, 4.0);
                e->testPage(0);
                shot(*ed, "resample");
                proc.cancelResample();
                e->testResampleView(false);
                setMachine(proc, "rs", drums::MachineAnalog);

                // machine memory: switching machines and back keeps each machine's knobs
                {
                    auto* m1 = proc.apvts.getParameter("bd_m1");
                    auto* m3 = proc.apvts.getParameter("bd_m3");
                    const float m1Before = m1->getValue(), m3Before = m3->getValue();
                    e->testSetMachine(drums::MachineAnalog, 0);
                    m1->setValueNotifyingHost(0.123f);                 // the analog kick's tune
                    e->testSetMachine(drums::MachineSample, 0);
                    const bool sampleDefault = std::abs(m1->getValue() - 0.123f) > 0.01f;
                    m3->setValueNotifyingHost(0.25f);                  // the sample's Start marker
                    e->testSetMachine(drums::MachineAnalog, 0);
                    const bool analogBack = std::abs(m1->getValue() - 0.123f) < 1e-4f;
                    e->testSetMachine(drums::MachineSample, 0);
                    const bool sampleBack = std::abs(m3->getValue() - 0.25f) < 1e-4f;
                    CHECK(sampleDefault && analogBack && sampleBack,
                          "machines: switching to Sample and back finds the analog kick and the sample's markers as they were left");
                    juce::MemoryBlock mb; proc.getStateInformation(mb);
                    DrumSynthProcessor q; q.setStateInformation(mb.getData(), int(mb.getSize()));
                    std::array<float, drums::NumMachineParams> got {};
                    CHECK(q.recallMachineKnobs(0, drums::MachineAnalog, got) && std::abs(got[0] - 0.123f) < 1e-4f,
                          "machines: each machine's settings are saved with the project");
                    proc.history().undo();                             // undo the last switch: back on Analog
                    CHECK(std::abs(m1->getValue() - 0.123f) < 1e-4f, "machines: Undo of a switch puts the knobs back too");
                    e->testSetMachine(drums::MachineAnalog, 0);
                    m1->setValueNotifyingHost(m1Before); m3->setValueNotifyingHost(m3Before);
                }

                // a utility track on a borrowed voice
                {
                    int u1 = 0; for (size_t i = 0; i < drums::kitSlots().size(); ++i) if (drums::kitSlots()[i].id == "u1") u1 = int(i);
                    const auto& d = drums::kitSlots()[size_t(u1)];
                    int fmCow = 1; for (size_t m = 0; m < d.machines.size(); ++m) if (d.machines[m].name == "FM Cowbell") fmCow = int(m);
                    e->testSelect(u1, {}); e->testPage(0);
                    e->testSetMachine(fmCow, u1);
                    e->testSelect(u1, {}); e->testPage(0); e->testPage(0);
                    playNote(proc, d.note, 0.1f, sr, block);
                    shot(*ed, "utility");
                    // the Bass machine, and the Filter page with the Ladder
                    e->testSetMachine(drums::bassMachineIndex(d), u1);
                    e->testSelect(u1, {}); e->testPage(0); e->testPage(0);
                    playNote(proc, d.note, 0.1f, sr, block);
                    shot(*ed, "bass");
                    e->testPage(10);
                    CHECK(e->testKnobPage() == 10, "the Arp page opens on a track on the Bass");
                    if (auto* ap = e->testArpPanel()) {
                        auto arpRaw = [&](const char* id) { return proc.apvts.getRawParameterValue(juce::String(d.id) + "_" + id)->load(); };
                        auto arpSet = [&](const char* id, float real) { auto* prm = proc.apvts.getParameter(juce::String(d.id) + "_" + id); prm->setValueNotifyingHost(prm->convertTo0to1(real)); };
                        arpSet("arp_mode", float(drums::ArpUpDown)); arpSet("arp_chord", 5.f); arpSet("arp_oct", 2.f);
                        ap->testStep(2, false); ap->testStep(5, true); ap->testStep(10, true); ap->testGate(0.7f);
                        CHECK(int(arpRaw("arp_rests")) == 4 && int(arpRaw("arp_accents")) == (32 | 1024) && std::abs(arpRaw("arp_gate") - 0.7f) < 0.02f,
                              "Arp page: click a step to rest it, Shift-click to accent it; drag a note's end for Gate");
                        ap->testKey(5);
                        const int mask = int(arpRaw("arp_custom"));
                        CHECK(int(arpRaw("arp_chord")) == drums::ArpChordCustom && mask == (1 | 8 | 128 | 1024 | 32), "a key on the keyboard makes the chord Custom: Minor 7 plus the fourth");
                        proc.history().undo();
                        CHECK(int(arpRaw("arp_chord")) == 5, "and one Undo takes the chord back to Minor 7");
                        ap->testLength(12);
                        // hold a key, so the notes light as they play
                        { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOn(12, 45, (juce::uint8) 100), 0); proc.processBlock(b, m); }
                        for (int f = 0; f < 6; ++f) { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer none; for (int i = 0; i < int(sr / 20 / block); ++i) proc.processBlock(b, none); e->testPage(10); }
                        shot(*ed, "bass_arp");   // the Arp page
                        CHECK(ap->testCells() == 14, "the note strip shows one pass: Minor 7 over two octaves, up and down (14 notes)");
                        { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOff(12, 45), 0); proc.processBlock(b, m); }
                        for (const char* id : { "arp_mode", "arp_chord", "arp_oct", "arp_rests", "arp_accents", "arp_gate", "arp_len" }) {
                            auto* prm = proc.apvts.getParameter(juce::String(d.id) + "_" + id); prm->setValueNotifyingHost(prm->getDefaultValue());
                        }
                    } else CHECK(false, "the Arp page shows its panel");
                    // Ladder -> OTA: the line's knobs come along, knob 3 is the OTA's own
                    {
                        e->testPage(0);
                        auto knob = [&](int i) { return proc.apvts.getParameter(juce::String(d.id) + "_m" + juce::String(i + 1))->getValue(); };
                        proc.apvts.getParameter(juce::String(d.id) + "_m1")->setValueNotifyingHost(0.4f);   // a note
                        proc.apvts.getParameter(juce::String(d.id) + "_m4")->setValueNotifyingHost(0.33f);  // a cutoff
                        const float note = knob(0), cut = knob(3);
                        e->testSwitchBassModel(u1);
                        const int mNow = int(std::lround(proc.apvts.getRawParameterValue(juce::String(d.id) + "_machine")->load()));
                        const bool kept = std::abs(knob(0) - note) < 1e-4f && std::abs(knob(3) - cut) < 1e-4f;
                        e->testSelect(u1, {}); e->testPage(0); e->testPage(0);
                        e->testSetBass("bass_sub", 2.f); e->testSetBass("bass_pwm", 2.f);
                        playNote(proc, d.note, 0.1f, sr, block);
                        shot(*ed, "bass_ota");
                        CHECK(mNow == drums::bassOtaMachineIndex(d) && kept, "the Ladder / OTA switch moves to the OTA model and keeps the line's knobs");
                        e->testSwitchBassModel(u1);
                        const int back = int(std::lround(proc.apvts.getRawParameterValue(juce::String(d.id) + "_machine")->load()));
                        CHECK(back == drums::bassMachineIndex(d) && std::abs(knob(0) - note) < 1e-4f, "and back to the Ladder model");
                        e->testSetMachine(drums::bassMachineIndex(d), u1);
                    }
                    if (auto* ft = proc.apvts.getParameter("u1_ftype")) {
                        ft->setValueNotifyingHost(1.f);
                        e->testPage(1); shot(*ed, "bass_filter");
                        ft->setValueNotifyingHost(0.f);
                    }
                    // v0.30: Poly: its view shows its settings as bars
                    {
                        e->testSetMachine(drums::polyMachineIndex(d), u1);
                        e->testSelect(u1, {}); e->testPage(0); e->testPage(0);
                        CHECK(e->testPolyBars() == drums::PolyGlide + 1 - drums::PolyW1, "Poly: its view shows every track setting as a bar");
                        playNote(proc, d.note, 0.1f, sr, block);
                        shot(*ed, "poly");
                    }
                    // v0.37: Wave: its table, its settings as bars, a table made from the track's sample
                    {
                        e->testSetMachine(drums::waveMachineIndex(d), u1);
                        e->testSelect(u1, {}); e->testPage(0); e->testPage(0);
                        CHECK(e->testWaveBars() == drums::NumBassParams - drums::WvTable, "Wave: its view shows every track setting as a bar");
                        auto* fv = e->testFmView();
                        CHECK(fv != nullptr, "and it has its own view");
                        if (fv) {
                            fv->tableFromSample();
                            CHECK(fv->testWaveNote().contains("no sample"), ("with no sample, From Sample says so: " + fv->testWaveNote()).toRawUTF8());
                            std::vector<float> tone(48000);
                            for (size_t i = 0; i < tone.size(); ++i) tone[i] = 0.5f * float(std::sin(2 * juce::MathConstants<double>::pi * 110.0 * double(i) / 48000.0) + 0.3 * std::sin(2 * juce::MathConstants<double>::pi * 330.0 * double(i) / 48000.0));
                            proc.samples().loadBuffer(u1, tone, 48000.0, "tone.wav", {});
                            fv->tableFromSample();
                            const auto t = proc.waveTables().table(u1);
                            CHECK(t && t->frames > 8 && proc.apvts.getRawParameterValue(juce::String(d.id) + "_wave_table")->load() < 0.5f,
                                  ("From Sample makes the track's own table and plays it: " + fv->testWaveNote()).toRawUTF8());
                            e->testTick();
                            playNote(proc, d.note, 0.1f, sr, block);
                            shot(*ed, "wave_user");
                            proc.samples().clear(u1); proc.waveTables().clear(u1);
                            if (auto* prm = proc.apvts.getParameter(juce::String(d.id) + "_wave_table")) prm->setValueNotifyingHost(prm->convertTo0to1(5.f));
                            for (const auto& [k, v] : { std::pair<int, float> { 1, 0.6f }, { 2, 0.4f } })   // Position and Warp
                                if (auto* prm = proc.apvts.getParameter(DrumSynthProcessor::paramId(d, d.params[size_t(k)]))) prm->setValueNotifyingHost(v);
                            e->testTick();
                            shot(*ed, "wave");
                        }
                    }
                    // v0.24: the FM Synth: its view, the algorithm pictures, a chord from a trig, keys
                    {
                        const int fm = drums::fmSynthMachineIndex(d);
                        e->testSetMachine(fm, u1);
                        e->testSelect(u1, {}); e->testPage(0); e->testPage(0);
                        auto setting = [&](const char* id) { return proc.apvts.getRawParameterValue(juce::String(d.id) + "_" + id)->load(); };
                        CHECK(e->testAlgo() == 0, "FM Synth: its view shows the algorithms as pictures, Stack lit by default");
                        e->testSetSynth("fm_algo", float(drums::FmPairs)); e->testSetSynth("fm_char", 1.f);
                        CHECK(e->testAlgo() == drums::FmPairs && int(setting("fm_algo")) == drums::FmPairs, "FM Synth: picking Pairs lights its picture");
                        playNote(proc, d.note, 0.1f, sr, block);
                        shot(*ed, "fmsynth");
                        // a trig with Chord Major plays three notes at once, about as loud as one
                        auto arpSet = [&](const char* id, float real) { auto* prm = proc.apvts.getParameter(juce::String(d.id) + "_" + id); prm->setValueNotifyingHost(prm->convertTo0to1(real)); };
                        auto level = [&](float chord) {
                            arpSet("arp_chord", chord);
                            { juce::AudioBuffer<float> b(2, block); juce::MidiBuffer m; m.addEvent(juce::MidiMessage::allSoundOff(1), 0);
                              for (int i = 0; i < int(sr / block); ++i) { proc.processBlock(b, m); m.clear(); } }
                            double e2 = 0; int n = 0;
                            juce::AudioBuffer<float> b(2, block); juce::MidiBuffer m; m.addEvent(juce::MidiMessage::noteOn(trackCh(d.note), 60, (juce::uint8) 100), 0);
                            for (int i = 0; i < int(0.3 * sr / block); ++i) { proc.processBlock(b, m); m.clear(); for (int j = 0; j < block; ++j) { e2 += double(b.getSample(0, j)) * b.getSample(0, j); ++n; } }
                            return 10.0 * std::log10(e2 / double(n) + 1e-20);
                        };
                        const double one = level(0.f), three = level(4.f);
                        std::printf("      FM Synth: one note %.1f dB, Chord Major %.1f dB\n", one, three);
                        CHECK(one > -40.0 && std::abs(three - one) < 3.0, "FM Synth: a trig with a Chord plays it at once, about as loud as one note");
                        arpSet("arp_chord", 0.f);
                        CHECK(e->testArpPoly(), "FM Synth: the Arp page opens, and knows Off plays the Chord at once");
                        shot(*ed, "fmsynth_arp");
                        e->testPage(0);
                        e->testSetSynth("fm_algo", 0.f); e->testSetSynth("fm_char", 0.f);
                    }
                    e->testSetMachine(drums::sampleMachineIndex(d), u1);
                    e->testSelect(0, {});
                }

                // the light skin
                e->testSkin(1);
                e->testSelect(0, {}); e->testPage(0); e->testPage(0); shot(*ed, "light_kick");
                e->testSelect(1, {}); e->testPage(0); e->testPage(0); shot(*ed, "light_sample");
                e->testSelect(5, {}); e->testPage(0); e->testPage(0); shot(*ed, "light_fm");
                e->testSelect(0, {}); e->testPage(1); shot(*ed, "light_fx");
                e->testSelect(7, {}); e->testPage(2); shot(*ed, "light_lfo");
                {
                    int u1 = 0; for (size_t i = 0; i < drums::kitSlots().size(); ++i) if (drums::kitSlots()[i].id == "u1") u1 = int(i);
                    const auto& d = drums::kitSlots()[size_t(u1)];
                    e->testSetMachine(drums::bassMachineIndex(d), u1);
                    e->testSelect(u1, {}); e->testPage(10); shot(*ed, "light_arp");
                    e->testSetMachine(drums::sampleMachineIndex(d), u1);
                }
                e->testSelect(0, {});
                e->testPage(0);
                e->testSkin(0);
            }
        }
    }

    std::printf(failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}

#include "SampleBank.h"
#include "Pitch.h"
#include "Stretch.h"

SampleBank::SampleBank() {
    for (auto& r : roots) r.store(60); startTimer(50); }

SampleBank::~SampleBank()
{
    stopTimer();
    loader.removeAllJobs(true, 5000);
    stretcher.removeAllJobs(true, 5000);
}

SampleBank::Info SampleBank::info(int slot) const
{
    const juce::ScopedLock sl(lock);
    return infos[size_t(slot)];
}

std::shared_ptr<const drums::SampleData> SampleBank::sample(int slot) const
{
    const juce::ScopedLock sl(lock);
    return data[size_t(slot)];
}

bool SampleBank::isAudioFile(const juce::String& path)
{
    return juce::File(path).hasFileExtension("wav;aif;aiff;flac;ogg");
}

// ---------------------------------------------------------------------------
SampleBank::Decoded SampleBank::decode(std::unique_ptr<juce::AudioFormatReader> reader)
{
    Decoded d;
    if (reader == nullptr) { d.error = "Not an audio file this can read"; return d; }
    if (reader->sampleRate < 1000.0 || reader->numChannels < 1) { d.error = "Unusual file format"; return d; }
    const auto maxFrames = juce::int64(MaxSeconds * reader->sampleRate);
    const auto frames = int(std::min(reader->lengthInSamples, maxFrames));
    d.trimmed = reader->lengthInSamples > maxFrames;
    if (frames < 4) { d.error = "The file is empty"; return d; }
    const int ch = int(std::min(2u, reader->numChannels));
    juce::AudioBuffer<float> buf(ch, frames);
    if (!reader->read(&buf, 0, frames, 0, true, ch > 1)) { d.error = "Couldn't read the file"; return d; }
    std::vector<float> mono(static_cast<size_t>(frames));
    for (int i = 0; i < frames; ++i) {
        float x = 0.f;
        for (int c = 0; c < ch; ++c) x += buf.getSample(c, i);
        mono[size_t(i)] = x / float(ch);   // stereo files are mixed to mono
    }
    d.data = drums::SampleData::fromMono(mono.data(), frames, reader->sampleRate);
    // loop libraries often say how long a loop is: ACID WAVs and Apple Loops AIFFs
    const auto& md = reader->metadataValues;
    d.tagBeats = juce::jmax(md.getValue(juce::WavAudioFormat::acidBeats, "0").getIntValue(),
                            md.getValue(juce::AiffAudioFormat::appleBeats, "0").getIntValue());
    d.tagBpm = md.getValue(juce::WavAudioFormat::acidTempo, "0").getDoubleValue();
    if (d.tagBeats > 64) d.tagBeats = 0;
    return d;
}

void SampleBank::lengthFromFile(Info& i, const Decoded& d, const juce::String& fileName)
{
    using drums::slicer::BeatsFrom;
    if (!d.data) return;
    if (d.tagBeats > 0) { i.slicing.beats = d.tagBeats; i.slicing.from = int(BeatsFrom::FileTag); return; }
    if (d.tagBpm >= 40.0 && d.tagBpm <= 300.0) { i.slicing.beats = drums::slicer::beatsForBpm(d.data->seconds(), d.tagBpm); i.slicing.from = int(BeatsFrom::FileTag); return; }
    const double bpm = drums::slicer::bpmFromName(fileName.toStdString());
    if (bpm > 0.0) { i.slicing.beats = drums::slicer::beatsForBpm(d.data->seconds(), bpm); i.slicing.from = int(BeatsFrom::FileName); }
}

SampleBank::Decoded SampleBank::decodeFile(const juce::File& f)
{
    if (!f.existsAsFile()) { Decoded d; d.error = "File not found"; return d; }
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    return decode(std::unique_ptr<juce::AudioFormatReader>(fm.createReaderFor(f)));
}

// A sample kept inside the project: FLAC (lossless, 24-bit), as base64 text.
juce::String SampleBank::encode(const drums::SampleData& s)
{
    juce::MemoryBlock mb;
    auto write = [&](juce::AudioFormat& format) {
        mb.reset();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream>(mb, false);
        auto w = format.createWriterFor(stream, juce::AudioFormatWriterOptions{}
                                                    .withSampleRate(s.rate).withNumChannels(1).withBitsPerSample(24));
        if (w == nullptr) return false;
        const float* ch[1] = { s.data.data() + drums::SampleData::Guard };
        const bool ok = w->writeFromFloatArrays(ch, 1, s.frames);
        w.reset();   // flushes into mb
        return ok;
    };
    juce::FlacAudioFormat flac;
    juce::WavAudioFormat wav;   // for sample rates FLAC can't store
    if (!write(flac) && !write(wav)) return {};
    return mb.toBase64Encoding();
}

SampleBank::Decoded SampleBank::decodeEmbedded(const juce::String& base64)
{
    juce::MemoryBlock mb;
    if (!mb.fromBase64Encoding(base64)) { Decoded d; d.error = "Damaged sample data"; return d; }
    juce::AudioFormatManager fm;
    fm.registerFormat(new juce::FlacAudioFormat(), true);
    fm.registerFormat(new juce::WavAudioFormat(), false);
    return decode(std::unique_ptr<juce::AudioFormatReader>(
        fm.createReaderFor(std::make_unique<juce::MemoryInputStream>(mb, true))));
}

// ---------------------------------------------------------------------------
void SampleBank::install(int slot, std::shared_ptr<const drums::SampleData> d, Info newInfo)
{
    const juce::ScopedLock sl(lock);
    if (d) {
        newInfo.seconds = d->seconds(); newInfo.rate = d->rate; pool.push_back(d);
        auto& sc = newInfo.slicing;
        // a new sample: work out its beats and find its hits; a saved one keeps its slices
        bool valid = !sc.points.empty() && sc.points.front() == 0 && std::is_sorted(sc.points.begin(), sc.points.end())
                     && sc.points.back() < d->frames;
        if (sc.beats <= 0) {
            double confidence = 0.0;
            sc.beats = drums::slicer::estimateBeats(*d, tempoHint.load(), &confidence);
            sc.from = int(confidence >= 0.55 ? drums::slicer::BeatsFrom::Hits : drums::slicer::BeatsFrom::Length);
        }
        if (!valid) sc.points = detect(*d, sc);
    }
    newInfo.root = juce::jlimit(0, 127, newInfo.root);
    roots[size_t(slot)].store(newInfo.root);
    infos[size_t(slot)] = std::move(newInfo);
    data[size_t(slot)] = d;
    encoded[size_t(slot)].clear();
    ++sources[size_t(slot)];   // any stretched copy is of the old sample
    stretches[size_t(slot)].copy = nullptr;
    publishSlices(slot);
}

std::vector<int> SampleBank::detect(const drums::SampleData& d, const Slicing& s)
{
    if (s.mode <= 0) return drums::slicer::detectHits(d, s.sens);
    const int perBeat = s.mode == 1 ? 1 : s.mode == 2 ? 2 : s.mode == 3 ? 4 : 8;
    return drums::slicer::grid(d, juce::jlimit(1, drums::SliceMap::MaxSlices, s.beats * perBeat));
}

void SampleBank::publishSlices(int slot)
{
    const auto& sc = infos[size_t(slot)].slicing;
    auto m = std::make_shared<drums::SliceMap>();
    m->points = sc.points.empty() ? std::vector<int> { 0 } : sc.points;
    m->beats = juce::jlimit(1, 64, sc.beats);
    m->on = sc.on; m->sync = sc.sync;
    auto play = data[size_t(slot)];
    if (play && stretchOn(sc)) {
        // Stretch: the copy if there is one for this sample and length; until then
        // the sample itself, which the core speeds up or slows down to keep time
        const auto& st = stretches[size_t(slot)];
        m->stretch = true;
        if (st.copy && st.source == sources[size_t(slot)] && st.beats == m->beats) {
            const double scale = double(st.copy->frames) / play->frames;
            for (auto& p : m->points) p = int(std::lround(p * scale));   // slices where they fall in the copy
            m->renderedSemis = st.semis;
            m->renderedBeatSec = float(60.0 / st.bpm);
            play = st.copy;
        } else {
            m->renderedBeatSec = float(drums::stretch::sourceBeatSeconds(*play, m->beats));
        }
    }
    slicePool.push_back(m);   // freed by the timer once nothing uses it, never on the audio thread
    {
        auto& h = handoff[size_t(slot)];
        const juce::SpinLock::ScopedLockType hl(h.lock);
        h.data = play;
        h.slices = m;
        ++h.version;
    }
    bump(slot);
}

void SampleBank::setSlicing(int slot, Slicing s, bool redetect)
{
    if (slot < 0 || slot >= MaxSlots) return;
    const juce::ScopedLock sl(lock);
    const auto& d = data[size_t(slot)];
    s.beats = juce::jlimit(1, 64, s.beats);
    s.sens = juce::jlimit(0.f, 1.f, s.sens);
    s.mode = juce::jlimit(0, 4, s.mode);
    s.syncMode = juce::jlimit(0, 1, s.syncMode);
    if (d && (redetect || s.points.empty())) s.points = detect(*d, s);
    infos[size_t(slot)].slicing = std::move(s);
    publishSlices(slot);
}

void SampleBank::writeSlicing(juce::XmlElement& e, const Slicing& s)
{
    e.setAttribute("slice", s.on);
    e.setAttribute("sync", s.sync);
    e.setAttribute("syncMode", s.syncMode);
    e.setAttribute("sliceMode", s.mode);
    e.setAttribute("sens", double(s.sens));
    e.setAttribute("beats", s.beats);
    e.setAttribute("beatsFrom", s.from);
    juce::StringArray pts;
    for (int p : s.points) pts.add(juce::String(p));
    e.setAttribute("slices", pts.joinIntoString(","));
}

bool SampleBank::readSlicing(const juce::XmlElement& e, Slicing& s)
{
    if (!e.hasAttribute("slices")) return false;   // saved before slicing: worked out on load
    s.on = e.getBoolAttribute("slice", false);
    s.sync = e.getBoolAttribute("sync", false);
    s.syncMode = juce::jlimit(0, 1, e.getIntAttribute("syncMode", 0));
    s.mode = juce::jlimit(0, 4, e.getIntAttribute("sliceMode", 0));
    s.sens = juce::jlimit(0.f, 1.f, float(e.getDoubleAttribute("sens", 0.5)));
    s.beats = juce::jlimit(1, 64, e.getIntAttribute("beats", 4));
    s.from = juce::jlimit(0, 5, e.getIntAttribute("beatsFrom", 0));
    juce::StringArray pts; pts.addTokens(e.getStringAttribute("slices"), ",", "");
    s.points.clear();
    for (auto& t : pts) s.points.push_back(t.getIntValue());
    return true;
}

bool SampleBank::loadNow(int slot, const juce::File& file)
{
    if (slot < 0 || slot >= MaxSlots) return false;
    auto d = decodeFile(file);
    const bool embedded = info(slot).embedded || info(slot).name.isEmpty();
    if (d.data == nullptr) {
        const juce::ScopedLock sl(lock);
        infos[size_t(slot)].error = d.error;
        infos[size_t(slot)].loading = false;
        bump(slot);
        return false;
    }
    Info i; i.name = file.getFileName(); i.path = file.getFullPathName(); i.embedded = embedded; i.trimmed = d.trimmed;
    lengthFromFile(i, d, file.getFileName());
    install(slot, d.data, i);
    return true;
}

void SampleBank::loadBuffer(int slot, const std::vector<float>& mono, double rate, const juce::String& name, const juce::String& path, int beats)
{
    if (slot < 0 || slot >= MaxSlots || mono.size() < 4) return;
    auto d = drums::SampleData::fromMono(mono.data(), int(mono.size()), rate);
    Info i; i.name = name; i.path = path; i.embedded = true;
    i.slicing.beats = beats > 0 ? beats : 0;   // a recording knows its length; 0: work it out
    if (beats > 0) i.slicing.from = int(drums::slicer::BeatsFrom::Recording);
    {
        const juce::ScopedLock sl(lock);
        ++requests[size_t(slot)];   // a file still loading into this track is no longer wanted
    }
    install(slot, d, i);
}

void SampleBank::loadAsync(int slot, const juce::File& file, std::function<void(bool)> done)
{
    if (slot < 0 || slot >= MaxSlots) return;
    int request;
    {
        const juce::ScopedLock sl(lock);
        request = ++requests[size_t(slot)];
        infos[size_t(slot)].loading = true;
        infos[size_t(slot)].error.clear();
    }
    bump(slot);
    juce::WeakReference<SampleBank> self(this);
    loader.addJob([self, slot, file, request, done] {
        auto d = std::make_shared<Decoded>(decodeFile(file));
        juce::MessageManager::callAsync([self, slot, file, request, done, d] {
            auto* bank = self.get();
            if (bank == nullptr) return;
            {
                const juce::ScopedLock sl(bank->lock);
                if (request != bank->requests[size_t(slot)]) return;   // a newer load replaced this one
            }
            if (d->data == nullptr) {
                {
                    const juce::ScopedLock sl(bank->lock);
                    bank->infos[size_t(slot)].loading = false;
                    bank->infos[size_t(slot)].error = d->error;
                }
                bank->bump(slot);
            } else {
                Info i; i.name = file.getFileName(); i.path = file.getFullPathName(); i.trimmed = d->trimmed;
                lengthFromFile(i, *d, file.getFileName());
                i.embedded = bank->info(slot).embedded || bank->info(slot).name.isEmpty();
                bank->install(slot, d->data, i);
            }
            if (done) done(d->data != nullptr);
        });
    });
}

void SampleBank::clear(int slot)
{
    {
        const juce::ScopedLock sl(lock);
        ++requests[size_t(slot)];
    }
    install(slot, nullptr, Info {});
}

void SampleBank::setEmbedded(int slot, bool embedded)
{
    {
        const juce::ScopedLock sl(lock);
        infos[size_t(slot)].embedded = embedded;
    }
    bump(slot);
}

// ---------------------------------------------------------------------------
// Root note (v0.32)
void SampleBank::setRoot(int slot, int note, int from)
{
    if (slot < 0 || slot >= MaxSlots) return;
    {
        const juce::ScopedLock sl(lock);
        auto& i = infos[size_t(slot)];
        i.root = juce::jlimit(0, 127, note); i.rootFrom = juce::jlimit(0, 2, from);
        roots[size_t(slot)].store(i.root);
    }
    bump(slot);
}

SampleBank::RootResult SampleBank::findRoot(int slot)
{
    RootResult r;
    std::shared_ptr<const drums::SampleData> d;
    {
        const juce::ScopedLock sl(lock);
        if (slot < 0 || slot >= MaxSlots) return r;
        d = data[size_t(slot)];
    }
    if (d == nullptr || d->frames < 64) return r;
    const auto p = drums::detectPitch(d->data.data() + drums::SampleData::Guard, d->frames, d->rate);
    if (!p.found) return r;
    r.found = true; r.note = juce::jlimit(0, 127, p.note()); r.cents = p.cents();
    setRoot(slot, r.note, 1);
    return r;
}

SampleBank::Snapshot SampleBank::snapshot(int slot) const
{
    const juce::ScopedLock sl(lock);
    if (slot < 0 || slot >= MaxSlots) return {};
    return { data[size_t(slot)], infos[size_t(slot)] };
}

void SampleBank::restore(int slot, const Snapshot& s)
{
    if (slot < 0 || slot >= MaxSlots) return;
    {
        const juce::ScopedLock sl(lock);
        ++requests[size_t(slot)];   // cancel any load in flight
    }
    install(slot, s.data, s.info);
    bump(slot);
}

// ---------------------------------------------------------------------------
void SampleBank::writeState(juce::XmlElement& parent) const
{
    auto* el = parent.createNewChildElement("Samples");
    const juce::ScopedLock sl(lock);
    for (int s = 0; s < MaxSlots; ++s) {
        const auto& i = infos[size_t(s)];
        if (i.name.isEmpty()) continue;
        auto* e = el->createNewChildElement("Sample");
        e->setAttribute("slot", s);
        e->setAttribute("name", i.name);
        e->setAttribute("path", i.path);
        e->setAttribute("embedded", i.embedded);
        writeSlicing(*e, i.slicing);
        e->setAttribute("root", i.root); e->setAttribute("rootFrom", i.rootFrom);
        const auto& d = data[size_t(s)];
        if (i.embedded && d) {
            if (encoded[size_t(s)].isEmpty()) encoded[size_t(s)] = encode(*d);   // once per sample
            e->setAttribute("data", encoded[size_t(s)]);
        }
    }
}

void SampleBank::loadSampleXml(int s, const juce::XmlElement& e)
{
    if (s < 0 || s >= MaxSlots) return;
    {
        const juce::ScopedLock sl(lock);
        ++requests[size_t(s)];   // cancel any load in flight
    }
    Info i;
    i.name = e.getStringAttribute("name");
    i.path = e.getStringAttribute("path");
    i.embedded = e.getBoolAttribute("embedded", true);
    if (!readSlicing(e, i.slicing)) i.slicing.beats = 0;   // older: guess
    i.root = juce::jlimit(0, 127, e.getIntAttribute("root", 60));   // older: C3
    i.rootFrom = juce::jlimit(0, 2, e.getIntAttribute("rootFrom", 0));
    Decoded d;
    if (e.hasAttribute("data")) d = decodeEmbedded(e.getStringAttribute("data"));
    if (d.data == nullptr && i.path.isNotEmpty()) d = decodeFile(juce::File(i.path));   // linked, or embedded data unusable
    if (d.data == nullptr) i.missing = true;
    i.trimmed = d.trimmed;
    if (i.slicing.beats <= 0) lengthFromFile(i, d, i.name);   // saved before slicing: its tag or name, if any
    install(s, d.data, i);
}

std::unique_ptr<juce::XmlElement> SampleBank::sampleXml(int slot) const
{
    const juce::ScopedLock sl(lock);
    const auto& i = infos[size_t(slot)];
    const auto& d = data[size_t(slot)];
    if (i.name.isEmpty() || d == nullptr) return nullptr;
    auto e = std::make_unique<juce::XmlElement>("Sample");
    e->setAttribute("name", i.name);
    e->setAttribute("path", i.path);
    e->setAttribute("embedded", i.embedded);
    writeSlicing(*e, i.slicing);
    e->setAttribute("root", i.root); e->setAttribute("rootFrom", i.rootFrom);
    if (encoded[size_t(slot)].isEmpty()) encoded[size_t(slot)] = encode(*d);
    e->setAttribute("data", encoded[size_t(slot)]);   // always: a preset carries its sound
    return e;
}

void SampleBank::readState(const juce::XmlElement* samples)
{
    std::array<bool, MaxSlots> seen {};
    if (samples != nullptr)
        for (auto* e : samples->getChildWithTagNameIterator("Sample")) {
            const int s = e->getIntAttribute("slot", -1);
            if (s < 0 || s >= MaxSlots) continue;
            seen[size_t(s)] = true;
            loadSampleXml(s, *e);
        }
    for (int s = 0; s < MaxSlots; ++s)
        if (!seen[size_t(s)] && info(s).name.isNotEmpty()) clear(s);
}

// ---------------------------------------------------------------------------
void SampleBank::pull(drums::DrumKit& kit)
{
    const int n = std::min(MaxSlots, kit.numSlots());
    for (int s = 0; s < n; ++s) {
        auto& h = handoff[size_t(s)];
        const juce::SpinLock::ScopedTryLockType tl(h.lock);
        if (!tl.isLocked() || h.version == pulled[size_t(s)]) continue;   // try again next block
        kit.setSample(s, h.data);   // the pool still holds the old one, so nothing is freed here
        kit.setSlices(s, h.slices);
        pulled[size_t(s)] = h.version;
    }
}

void SampleBank::pullInto(drums::DrumKit& kit, std::array<int, MaxSlots>& versions)
{
    const int n = std::min(MaxSlots, kit.numSlots());
    for (int s = 0; s < n; ++s) {
        auto& h = handoff[size_t(s)];
        const juce::SpinLock::ScopedLockType sl(h.lock);   // (not the audio thread: it may wait)
        if (h.version == versions[size_t(s)]) continue;
        kit.setSample(s, h.data);
        kit.setSlices(s, h.slices);
        versions[size_t(s)] = h.version;
    }
}

// ---------------------------------------------------------------------------
// Time stretching

bool SampleBank::stretching(int slot) const
{
    const juce::ScopedLock sl(lock);
    const auto& st = stretches[size_t(slot)];
    if (!data[size_t(slot)] || !stretchOn(infos[size_t(slot)].slicing)) return false;
    return st.rendering || !st.copy || st.source != sources[size_t(slot)]
        || std::abs(st.bpm - st.wantBpm) > 0.005 || std::abs(st.semis - st.wantSemis) > 0.005f;
}

void SampleBank::updateStretches()
{
    const double bpm = std::round(juce::jlimit(20.0, 400.0, tempoHint.load()) * 100.0) / 100.0;
    const auto now = juce::Time::getMillisecondCounter();
    for (int s = 0; s < MaxSlots; ++s) {
        const float semis = tuneFor ? std::round(tuneFor(s) * 100.f) / 100.f : 0.f;
        const juce::ScopedLock sl(lock);
        auto& st = stretches[size_t(s)];
        const auto& d = data[size_t(s)];
        if (!d || !stretchOn(infos[size_t(s)].slicing)) { st.copy = nullptr; continue; }   // the pool keeps it until no voice plays it
        if (std::abs(bpm - st.wantBpm) > 0.005 || std::abs(semis - st.wantSemis) > 0.005f) {
            st.wantBpm = bpm; st.wantSemis = semis; st.changedAt = now;   // wait for it to settle
        }
        const int beats = juce::jlimit(1, 64, infos[size_t(s)].slicing.beats);
        const bool current = st.copy && st.source == sources[size_t(s)] && st.beats == beats
                             && std::abs(st.bpm - st.wantBpm) <= 0.005 && std::abs(st.semis - st.wantSemis) <= 0.005f;
        // a first copy straight away; after a change, once nothing has moved for a moment
        const bool settled = !st.copy || now - st.changedAt >= 250;
        if (!current && !st.rendering && settled) startStretch(s, st.wantBpm, st.wantSemis);
    }
}

void SampleBank::startStretch(int slot, double bpm, float semis)   // under `lock`
{
    auto& st = stretches[size_t(slot)];
    st.rendering = true;
    auto src = data[size_t(slot)];
    const int source = sources[size_t(slot)];
    const int beats = juce::jlimit(1, 64, infos[size_t(slot)].slicing.beats);
    juce::WeakReference<SampleBank> self(this);
    stretcher.addJob([self, slot, src, source, beats, bpm, semis] {
        auto copy = drums::stretch::render(*src, beats, bpm, semis);
        juce::MessageManager::callAsync([self, slot, source, beats, bpm, semis, copy] {
            if (auto* bank = self.get()) bank->finishStretch(slot, source, beats, bpm, semis, copy);
        });
    });
    bump(slot);
}

void SampleBank::finishStretch(int slot, int source, int beats, double bpm, float semis, std::shared_ptr<drums::SampleData> copy)
{
    {
        const juce::ScopedLock sl(lock);
        auto& st = stretches[size_t(slot)];
        st.rendering = false;
        if (copy && source == sources[size_t(slot)] && beats == juce::jlimit(1, 64, infos[size_t(slot)].slicing.beats)
            && stretchOn(infos[size_t(slot)].slicing)) {
            pool.push_back(copy);   // so it is never freed on the audio thread
            st.copy = copy; st.bpm = bpm; st.semis = semis; st.beats = beats; st.source = source;
            publishSlices(slot);
        }
    }
    bump(slot);
}

void SampleBank::renderStretchNow(int slot)
{
    const double bpm = std::round(juce::jlimit(20.0, 400.0, tempoHint.load()) * 100.0) / 100.0;
    const float semis = tuneFor ? std::round(tuneFor(slot) * 100.f) / 100.f : 0.f;
    std::shared_ptr<const drums::SampleData> src;
    int source, beats;
    {
        const juce::ScopedLock sl(lock);
        src = data[size_t(slot)];
        if (!src || !stretchOn(infos[size_t(slot)].slicing)) return;
        source = sources[size_t(slot)];
        beats = juce::jlimit(1, 64, infos[size_t(slot)].slicing.beats);
        stretches[size_t(slot)].wantBpm = bpm; stretches[size_t(slot)].wantSemis = semis;
    }
    finishStretch(slot, source, beats, bpm, semis, drums::stretch::render(*src, beats, bpm, semis));
}

void SampleBank::timerCallback()
{
    updateStretches();
    if (++ticks < 40) return;   // every two seconds:
    ticks = 0;
    // a sample only the pool holds is used by no track, no voice and no handoff
    const juce::ScopedLock sl(lock);
    pool.erase(std::remove_if(pool.begin(), pool.end(), [](const auto& p) { return p.use_count() == 1; }), pool.end());
    slicePool.erase(std::remove_if(slicePool.begin(), slicePool.end(), [](const auto& p) { return p.use_count() == 1; }), slicePool.end());
}

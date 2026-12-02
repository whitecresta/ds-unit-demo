#include "WaveBank.h"

WaveBank::WaveBank()
{
    pulled.fill(-1);
    for (auto& v : versions) v.store(0);
    startTimer(2000);
}

WaveBank::~WaveBank() { stopTimer(); }

std::shared_ptr<const drums::WaveTable> WaveBank::table(int slot) const
{
    if (slot < 0 || slot >= MaxSlots) return nullptr;
    return current[size_t(slot)];
}

juce::String WaveBank::name(int slot) const
{
    const auto t = table(slot);
    return t ? juce::String(t->name) : juce::String();
}

void WaveBank::set(int slot, std::shared_ptr<const drums::WaveTable> t)
{
    if (slot < 0 || slot >= MaxSlots) return;
    if (t) { const juce::ScopedLock sl(poolLock); pool.push_back(t); }   // so the audio thread never frees it
    current[size_t(slot)] = t;
    auto& h = handoff[size_t(slot)];
    {
        const juce::SpinLock::ScopedLockType l(h.lock);
        h.t = std::move(t);
        ++h.version;
    }
    ++versions[size_t(slot)];
}

void WaveBank::clear(int slot) { set(slot, nullptr); }

void WaveBank::pull(drums::DrumKit& kit)
{
    const int n = std::min(MaxSlots, kit.numSlots());
    for (int s = 0; s < n; ++s) {
        auto& h = handoff[size_t(s)];
        const juce::SpinLock::ScopedTryLockType tl(h.lock);
        if (!tl.isLocked() || h.version == pulled[size_t(s)]) continue;   // try again next block
        kit.setWaveTable(s, h.t);   // the pool still holds the old one, so nothing is freed here
        pulled[size_t(s)] = h.version;
    }
}

void WaveBank::pullInto(drums::DrumKit& kit, std::array<int, MaxSlots>& seen)
{
    const int n = std::min(MaxSlots, kit.numSlots());
    for (int s = 0; s < n; ++s) {
        auto& h = handoff[size_t(s)];
        const juce::SpinLock::ScopedLockType l(h.lock);
        if (h.version == seen[size_t(s)]) continue;
        kit.setWaveTable(s, h.t);
        seen[size_t(s)] = h.version;
    }
}

void WaveBank::timerCallback()
{
    // a table only the pool holds is used by no track, no kit and no handoff
    const juce::ScopedLock sl(poolLock);
    pool.erase(std::remove_if(pool.begin(), pool.end(), [](const auto& p) { return p.use_count() == 1; }), pool.end());
}

// ---------------------------------------------------------------------------
// Files

int WaveBank::clmFrameSize(const juce::File& file)
{
    // a WAV's chunks: RIFF, size, WAVE, then id + size + data, each padded to an even length
    juce::FileInputStream in(file);
    if (!in.openedOk()) return 0;
    char id[4];
    if (in.read(id, 4) != 4 || std::memcmp(id, "RIFF", 4) != 0) return 0;
    in.readInt();
    if (in.read(id, 4) != 4 || std::memcmp(id, "WAVE", 4) != 0) return 0;
    while (!in.isExhausted()) {
        if (in.read(id, 4) != 4) break;
        const auto size = juce::int64(juce::uint32(in.readInt()));
        const auto next = in.getPosition() + size + (size & 1);
        if (std::memcmp(id, "clm ", 4) == 0 && size > 3 && size < 4096) {
            juce::MemoryBlock b;
            in.readIntoMemoryBlock(b, juce::pointer_sized_int(size));
            const auto text = b.toString();   // "<!>2048 ..." : the frame size after the marker
            if (text.startsWith("<!>")) {
                const int n = text.substring(3).getIntValue();
                if (n >= 32 && n <= 65536) return n;
            }
            return 0;
        }
        if (!in.setPosition(next)) break;
    }
    return 0;
}

std::shared_ptr<const drums::WaveTable> WaveBank::decodeAudio(const float* x, int n, double rate, int frameSize, const juce::String& name)
{
    using drums::WaveTable;
    if (n < 8) return nullptr;
    if (frameSize <= 0 && n % WaveTable::kSize == 0 && n / WaveTable::kSize <= 256) frameSize = WaveTable::kSize;   // the common layout
    if (frameSize > 0 && n >= frameSize) {
        const int frames = n / frameSize;
        if (frameSize == WaveTable::kSize) return WaveTable::fromFrames(name.toStdString(), x, frames);
        // another frame size: each frame resampled to 2048
        std::vector<float> fr(size_t(frames) * WaveTable::kSize);
        for (int f = 0; f < frames; ++f)
            for (int i = 0; i < WaveTable::kSize; ++i) {
                const double p = double(i) * frameSize / WaveTable::kSize;
                const int i0 = int(p), i1 = (i0 + 1) % frameSize;
                const float a = float(p - i0);
                const float* src = x + size_t(f) * size_t(frameSize);
                fr[size_t(f) * WaveTable::kSize + size_t(i)] = src[i0] + a * (src[i1] - src[i0]);
            }
        return WaveTable::fromFrames(name.toStdString(), fr.data(), frames);
    }
    // any other sound: cut into its cycles if it has a pitch
    const auto p = drums::detectPitch(x, n, rate, 30.f, 2000.f);
    const double period = p.found ? rate / (440.0 * std::pow(2.0, (double(p.midi) - 69.0) / 12.0)) : 0.0;
    return WaveTable::fromSound(name.toStdString(), x, n, period);
}

std::shared_ptr<const drums::WaveTable> WaveBank::decode(const juce::File& file, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r(fm.createReaderFor(file));
    if (!r) { error = "Not an audio file this can read"; return nullptr; }
    const auto len = juce::jmin<juce::int64>(r->lengthInSamples, juce::int64(r->sampleRate * 30.0));
    if (len < 8) { error = "The file is empty"; return nullptr; }
    juce::AudioBuffer<float> buf(int(r->numChannels), int(len));
    r->read(&buf, 0, int(len), 0, true, true);
    std::vector<float> mono(size_t(len), 0.f);
    for (int c = 0; c < buf.getNumChannels(); ++c)
        for (int i = 0; i < int(len); ++i) mono[size_t(i)] += buf.getSample(c, i) / float(buf.getNumChannels());
    auto t = decodeAudio(mono.data(), int(len), r->sampleRate, clmFrameSize(file), file.getFileNameWithoutExtension());
    if (!t) error = "Too short to make a table from";
    return t;
}

juce::String WaveBank::loadFile(int slot, const juce::File& file)
{
    juce::String error;
    auto t = decode(file, error);
    if (!t) return error;
    set(slot, std::move(t));
    return {};
}

void WaveBank::fromSound(int slot, const float* x, int n, double rate, const juce::String& name)
{
    if (auto t = decodeAudio(x, n, rate, 0, name)) set(slot, std::move(t));
}

// ---------------------------------------------------------------------------
// State: the frames as 16-bit, base64

std::unique_ptr<juce::XmlElement> WaveBank::tableXml(int slot) const
{
    const auto t = table(slot);
    if (!t) return nullptr;
    auto e = std::make_unique<juce::XmlElement>("WaveTable");
    e->setAttribute("slot", slot);
    e->setAttribute("name", juce::String(t->name));
    e->setAttribute("frames", t->frames);
    juce::MemoryBlock b(t->raw.size() * 2);
    auto* d = static_cast<juce::int16*>(b.getData());
    for (size_t i = 0; i < t->raw.size(); ++i)
        d[i] = juce::ByteOrder::swapIfBigEndian(juce::int16(juce::jlimit(-32767, 32767, juce::roundToInt(t->raw[i] * 32767.f))));
    e->setAttribute("data", b.toBase64Encoding());
    return e;
}

void WaveBank::loadTableXml(int slot, const juce::XmlElement& e)
{
    const int frames = e.getIntAttribute("frames", 0);
    juce::MemoryBlock b;
    if (frames < 1 || frames > drums::WaveTable::kMaxFrames || !b.fromBase64Encoding(e.getStringAttribute("data"))
        || b.getSize() != size_t(frames) * drums::WaveTable::kSize * 2) { clear(slot); return; }
    std::vector<float> x(size_t(frames) * drums::WaveTable::kSize);
    const auto* d = static_cast<const juce::int16*>(b.getData());
    for (size_t i = 0; i < x.size(); ++i) x[i] = float(juce::ByteOrder::swapIfBigEndian(d[i])) / 32767.f;
    set(slot, drums::WaveTable::fromFrames(e.getStringAttribute("name").toStdString(), x.data(), frames));
}

void WaveBank::writeState(juce::XmlElement& parent) const
{
    auto* tables = parent.createNewChildElement("WaveTables");
    for (int s = 0; s < MaxSlots; ++s)
        if (auto e = tableXml(s)) tables->addChildElement(e.release());
}

void WaveBank::readState(const juce::XmlElement* tables)
{
    std::array<bool, MaxSlots> seen {};
    if (tables != nullptr)
        for (auto* e : tables->getChildWithTagNameIterator("WaveTable")) {
            const int s = e->getIntAttribute("slot", -1);
            if (s < 0 || s >= MaxSlots) continue;
            seen[size_t(s)] = true;
            loadTableXml(s, *e);
        }
    for (int s = 0; s < MaxSlots; ++s)
        if (!seen[size_t(s)] && current[size_t(s)]) clear(s);
}

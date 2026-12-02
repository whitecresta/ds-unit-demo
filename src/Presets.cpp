#include "Presets.h"
#include "AppInfo.h"
#include "PluginProcessor.h"

namespace presets {

namespace {
const char* fxPrefixes[] = { "dly_", "rev_", "cho_", "cmp_", "duck_", "gate_", "tape_" };

bool isKitFx(const juce::String& id)
{
    for (auto* p : fxPrefixes) if (id.startsWith(p)) return true;
    return false;
}

void setParam(juce::RangedAudioParameter* prm, float norm)
{
    if (prm == nullptr) return;
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(juce::jlimit(0.f, 1.f, norm));
    prm->endChangeGesture();
}

std::vector<Entry> scan(const juce::File& dir, const juce::String& pattern, bool sample)
{
    std::vector<Entry> out;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, pattern))
        out.push_back({ f.getFileNameWithoutExtension(), f, -1, sample });
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.name.compareNatural(b.name) < 0; });
    return out;
}

// A sound with every knob at its default, on the given machine.
std::unique_ptr<juce::XmlElement> defaultSound(DrumSynthProcessor& p, int slot, int machine)
{
    const auto& d = drums::kitSlots()[size_t(slot)];
    auto e = std::make_unique<juce::XmlElement>("DrumSynthSound");
    e->setAttribute("version", 1);
    e->setAttribute("track", juce::String(d.id));
    e->setAttribute("machine", machine);
    for (size_t i = 0; i < d.params.size(); ++i) {
        float v = p.apvts.getParameter(DrumSynthProcessor::paramId(d, d.params[i]))->getDefaultValue();
        if (int(i) < drums::NumMachineParams)
            if (const auto* sp = drums::machineSpec(d, machine, int(i))) v = drums::machineToNorm(*sp, sp->def);
        auto* q = e->createNewChildElement("Param");
        q->setAttribute("id", juce::String(d.params[i].id));
        q->setAttribute("value", double(v));
    }
    return e;
}
} // namespace

juce::String safeName(const juce::String& name)
{
    auto s = juce::File::createLegalFileName(name.trim());
    return s.isEmpty() ? juce::String("Untitled") : s;
}

juce::File rootFolder() { return app::folder(); }
juce::File soundsFolder(int slot) { return rootFolder().getChildFile("Sounds").getChildFile(juce::String(drums::kitSlots()[size_t(slot)].name)); }
juce::File sampleSoundsFolder() { return rootFolder().getChildFile("Sounds").getChildFile("Samples"); }
juce::File kitsFolder() { return rootFolder().getChildFile("Kits"); }

std::vector<Entry> listSounds(int slot)
{
    auto own = scan(soundsFolder(slot), "*.dssound", false);
    const auto samples = scan(sampleSoundsFolder(), "*.dssound", true);
    own.insert(own.end(), samples.begin(), samples.end());
    return own;
}

juce::StringArray factoryKitNames() { return { "Analog", "FM", "Hybrid", "Gated", "Peak Time", "Deep Room", "Warehouse", "Minimal", "Industrial" }; }

// The v0.19 kits: per track, a machine and knob settings (machine knobs by
// index, in real units; other knobs by id), and the kit's effects.
namespace {
struct KitTrack { const char* id; int machine; std::vector<std::pair<int, float>> knobs; std::vector<std::pair<const char*, float>> common; };
struct KitDef { std::vector<KitTrack> tracks; std::vector<std::pair<const char*, float>> fx; };
const std::vector<KitDef>& newKits()
{
    using drums::MachineAnalog; using drums::MachineTri; using drums::MachineBridge;
    static const std::vector<KitDef> k {
        // Peak Time: the Tri kick and snare, the sawtooth-burst clap, gritty hats, glued on the bus
        { { { "bd", MachineTri, { { 0, 50.f }, { 1, 28.f }, { 2, 24.f }, { 4, 420.f }, { 5, 0.6f }, { 7, 0.35f } }, { { "drive", 0.4f } } },
            { "sd", MachineTri, { { 0, 185.f }, { 3, 0.7f }, { 4, 0.6f }, { 5, 240.f } }, { { "reverb", 0.12f } } },
            { "cp", MachineAnalog, { { 7, 1.f } }, { { "reverb", 0.2f } } },
            { "ch", MachineAnalog, { { 6, 0.45f } }, {} }, { "oh", MachineAnalog, { { 1, 380.f }, { 6, 0.45f } }, {} },
            { "rs", MachineAnalog, { { 5, 1.f } }, { { "delay", 0.2f } } }, { "cy", MachineAnalog, { { 6, 0.35f } }, {} } },
          { { "cmp_threshold", -14.f }, { "cmp_ratio", 4.f }, { "tape_mix", 0.3f } } },
        // Deep Room: a long Bridge kick with plenty of sigh, the Bridge snare, roomy clap
        { { { "bd", MachineBridge, { { 0, 47.f }, { 1, 12.f }, { 3, 0.85f }, { 4, 1800.f }, { 5, 0.4f }, { 6, 0.55f } }, {} },
            { "sd", MachineBridge, { { 1, 0.5f }, { 3, 0.55f }, { 5, 180.f } }, { { "reverb", 0.18f } } },
            { "cp", MachineAnalog, { { 7, 1.f }, { 3, 520.f } }, { { "reverb", 0.3f } } },
            { "ch", MachineAnalog, { { 6, 0.35f } }, {} }, { "oh", MachineAnalog, { { 6, 0.35f } }, {} },
            { "cb", MachineAnalog, { { 4, 0.4f } }, {} }, { "rs", MachineAnalog, { { 5, 1.f } }, {} },
            { "lt", MachineAnalog, { { 4, 900.f } }, {} }, { "mt", MachineAnalog, { { 4, 750.f } }, {} }, { "ht", MachineAnalog, { { 4, 600.f } }, {} } },
          { { "rev_decay", 2.8f } } },
        // Warehouse: an overloaded Tri kick into tape, Close hats pushed hard
        { { { "bd", MachineTri, { { 0, 48.f }, { 1, 30.f }, { 4, 600.f }, { 5, 0.7f }, { 7, 0.6f } }, { { "drive", 0.55f } } },
            { "sd", MachineTri, { { 3, 0.8f }, { 7, 0.5f } }, { { "reverb", 0.2f } } },
            { "cp", MachineAnalog, { { 7, 1.f } }, { { "reverb", 0.35f } } },
            { "ch", MachineAnalog, { { 6, 0.6f }, { 7, 1.f } }, {} }, { "oh", MachineAnalog, { { 6, 0.6f }, { 7, 1.f } }, {} },
            { "cy", MachineAnalog, { { 6, 0.5f }, { 7, 1.f } }, {} }, { "rs", MachineAnalog, { { 5, 1.f } }, { { "delay", 0.3f } } } },
          { { "tape_mix", 0.55f }, { "tape_drive", 12.f }, { "cmp_threshold", -18.f }, { "cmp_ratio", 6.f }, { "cmp_character", 0.7f }, { "rev_decay", 3.5f } } },
        // Minimal: short and dry, the 606's hats following the tempo, a woody rim with delay
        { { { "bd", MachineTri, { { 0, 56.f }, { 1, 22.f }, { 4, 240.f }, { 5, 0.45f }, { 7, 0.15f } }, {} },
            { "sd", MachineBridge, { { 2, 110.f }, { 6, 0.45f }, { 3, 0.45f } }, {} },
            { "rs", MachineAnalog, { { 5, 1.f }, { 1, 25.f } }, { { "delay", 0.35f } } },
            { "ch", MachineAnalog, { { 6, 0.25f }, { 7, 2.f } }, {} }, { "oh", MachineAnalog, { { 6, 0.25f }, { 7, 2.f } }, {} },
            { "cp", MachineAnalog, { { 7, 1.f }, { 3, 160.f } }, {} }, { "cb", MachineAnalog, { { 4, 0.25f } }, { { "delay", 0.15f } } } },
          { { "dly_feedback", 0.5f } } },
        // Industrial: everything clipping
        { { { "bd", MachineBridge, { { 0, 52.f }, { 4, 900.f }, { 6, 1.f }, { 7, 0.8f } }, { { "drive", 0.6f } } },
            { "sd", MachineTri, { { 3, 1.f }, { 7, 1.f } }, { { "drive", 0.4f } } },
            { "cp", MachineAnalog, { { 7, 1.f } }, { { "drive", 0.5f } } },
            { "ch", MachineAnalog, { { 6, 1.f } }, { { "bits", 8.f } } }, { "oh", MachineAnalog, { { 6, 1.f } }, { { "bits", 8.f } } },
            { "cy", MachineAnalog, { { 6, 1.f } }, {} }, { "cb", MachineAnalog, { { 4, 1.f } }, {} }, { "rs", MachineAnalog, { { 5, 1.f }, { 4, 1.f } }, {} } },
          { { "tape_mix", 0.6f }, { "tape_drive", 18.f }, { "cmp_threshold", -20.f }, { "cmp_ratio", 8.f }, { "cmp_character", 1.f } } },
    };
    return k;
}
} // namespace

std::vector<Entry> listKits()
{
    std::vector<Entry> out;
    const auto names = factoryKitNames();
    for (int i = 0; i < names.size(); ++i) out.push_back({ names[i], {}, i, false });
    const auto user = scan(kitsFolder(), "*.dskit", false);
    out.insert(out.end(), user.begin(), user.end());
    return out;
}

std::unique_ptr<juce::XmlElement> soundXml(DrumSynthProcessor& p, int slot)
{
    const auto& d = drums::kitSlots()[size_t(slot)];
    auto* mp = p.apvts.getParameter(DrumSynthProcessor::machineId(d));
    const int machine = juce::roundToInt(mp->convertFrom0to1(mp->getValue()));
    auto e = std::make_unique<juce::XmlElement>("DrumSynthSound");
    e->setAttribute("version", 1);
    e->setAttribute("track", juce::String(d.id));
    e->setAttribute("machine", machine);
    for (const auto& spec : d.params) {
        auto* q = e->createNewChildElement("Param");
        q->setAttribute("id", juce::String(spec.id));
        q->setAttribute("value", double(p.apvts.getParameter(DrumSynthProcessor::paramId(d, spec))->getValue()));
    }
    if (drums::isSampleMachine(d, machine))
        if (auto s = p.samples().sampleXml(slot)) e->addChildElement(s.release());
    // a keyboard machine's track settings (v0.37: before, a saved Poly sound lost its layers), and Wave's own table
    if (machine >= 0 && machine < int(d.machines.size()) && drums::isKeysType(d.machines[size_t(machine)].type)) {
        for (const auto& spec : drums::bassParams())
            if (auto* prm = p.apvts.getParameter(juce::String(d.id) + "_" + spec.id)) {
                auto* q = e->createNewChildElement("Setting");
                q->setAttribute("id", juce::String(spec.id));
                q->setAttribute("value", double(prm->getValue()));
            }
        if (d.machines[size_t(machine)].type == drums::CoreType::Wave)
            if (auto t = p.waveTables().tableXml(slot)) e->addChildElement(t.release());
    }
    return e;
}

bool loadSound(DrumSynthProcessor& p, int slot, const juce::XmlElement& e)
{
    if (!e.hasTagName("DrumSynthSound") || slot < 0 || slot >= int(drums::kitSlots().size())) return false;
    const auto& d = drums::kitSlots()[size_t(slot)];
    int machine = e.getIntAttribute("machine", 0);
    const bool sameTrack = e.getStringAttribute("track") == juce::String(d.id);
    // a sample sound loads onto any track (on its Sample machine); other sounds only onto their own track
    bool sample = false;
    for (const auto& o : drums::kitSlots())
        if (juce::String(o.id) == e.getStringAttribute("track")) sample = drums::isSampleMachine(o, machine);
    if (sample) machine = drums::sampleMachineIndex(d);
    if (!sameTrack && !sample) return false;   // analog and FM knobs differ per drum
    if (machine < 0 || machine >= int(d.machines.size())) return false;

    UndoHistory::Group group(p.history(), "Load sound");
    auto* mp = p.apvts.getParameter(DrumSynthProcessor::machineId(d));
    setParam(mp, mp->convertTo0to1(float(machine)));
    p.syncMachines();
    // every knob: the preset's value, or its default if the preset predates it
    for (const auto& spec : d.params) {
        auto* prm = p.apvts.getParameter(DrumSynthProcessor::paramId(d, spec));
        float v = prm->getDefaultValue();
        for (auto* q : e.getChildWithTagNameIterator("Param"))
            if (q->getStringAttribute("id") == juce::String(spec.id)) { v = float(q->getDoubleAttribute("value")); break; }
        setParam(prm, v);
    }
    if (sample) {
        if (auto* s = e.getChildByName("Sample")) p.samples().loadSampleXml(slot, *s);
        else p.samples().clear(slot);
    }
    for (auto* q : e.getChildWithTagNameIterator("Setting"))   // (older presets have none: the track's settings stay)
        if (auto* prm = p.apvts.getParameter(juce::String(d.id) + "_" + q->getStringAttribute("id")))
            setParam(prm, float(q->getDoubleAttribute("value")));
    if (d.machines[size_t(machine)].type == drums::CoreType::Wave)
        if (auto* t = e.getChildByName("WaveTable")) p.waveTables().loadTableXml(slot, *t);
    return true;
}

std::unique_ptr<juce::XmlElement> kitXml(DrumSynthProcessor& p)
{
    auto k = std::make_unique<juce::XmlElement>("DrumSynthKit");
    k->setAttribute("version", 1);
    for (int s = 0; s < int(drums::kitSlots().size()); ++s) k->addChildElement(soundXml(p, s).release());
    auto* fx = k->createNewChildElement("Effects");
    for (const auto& spec : drums::fxParams()) {
        if (!isKitFx(juce::String(spec.id))) continue;
        auto* q = fx->createNewChildElement("Param");
        q->setAttribute("id", juce::String(spec.id));
        q->setAttribute("value", double(p.apvts.getParameter(juce::String(spec.id))->getValue()));
    }
    return k;
}

std::unique_ptr<juce::XmlElement> factoryKit(DrumSynthProcessor& p, int index)
{
    auto k = std::make_unique<juce::XmlElement>("DrumSynthKit");
    k->setAttribute("version", 1);
    for (int s = 0; s < int(drums::kitSlots().size()); ++s) {
        const auto& id = drums::kitSlots()[size_t(s)].id;
        if (drums::kitSlots()[size_t(s)].utility) continue;   // factory kits are the drums; utility tracks keep what they have
        int machine = drums::MachineAnalog;
        const KitDef* def = index >= 4 && index - 4 < int(newKits().size()) ? &newKits()[size_t(index - 4)] : nullptr;
        const KitTrack* kt = nullptr;
        if (def) for (const auto& t : def->tracks) if (id == t.id) { kt = &t; machine = t.machine; }
        if (index == 1) machine = drums::MachineFm;
        if (index == 2 && (id == "lt" || id == "mt" || id == "ht" || id == "rs" || id == "cb" || id == "cy")) machine = drums::MachineFm;
        auto snd = defaultSound(p, s, machine);
        if (index == 3) {   // Gated: the 1980s big snare and toms
            const auto& d = drums::kitSlots()[size_t(s)];
            auto set = [&](const char* param, float real) {
                for (auto* q : snd->getChildWithTagNameIterator("Param"))
                    if (q->getStringAttribute("id") == param)
                        for (const auto& spec : d.params)
                            if (spec.id == param)
                                q->setAttribute("value", double(p.apvts.getParameter(DrumSynthProcessor::paramId(d, spec))->convertTo0to1(real)));
            };
            const float g = id == "sd" ? 0.5f : (id == "lt" || id == "mt" || id == "ht") ? 0.4f : id == "cp" ? 0.35f : 0.f;
            if (g > 0.f) { set("gate", g); set("reverb", 0.f); }
        }
        if (kt) {
            const auto& d = drums::kitSlots()[size_t(s)];
            auto setNorm = [&](const juce::String& param, float norm) {
                for (auto* q : snd->getChildWithTagNameIterator("Param"))
                    if (q->getStringAttribute("id") == param) q->setAttribute("value", double(norm));
            };
            for (auto [i, real] : kt->knobs)
                if (const auto* sp = drums::machineSpec(d, machine, i)) setNorm("m" + juce::String(i + 1), drums::machineToNorm(*sp, real));
            for (auto [param, real] : kt->common)
                for (const auto& spec : d.params)
                    if (spec.id == param) setNorm(param, p.apvts.getParameter(DrumSynthProcessor::paramId(d, spec))->convertTo0to1(real));
        }
        k->addChildElement(snd.release());
    }
    auto* fx = k->createNewChildElement("Effects");
    for (const auto& spec : drums::fxParams()) {
        if (!isKitFx(juce::String(spec.id))) continue;
        auto* q = fx->createNewChildElement("Param");
        q->setAttribute("id", juce::String(spec.id));
        auto* prm = p.apvts.getParameter(juce::String(spec.id));
        float v = prm->getDefaultValue();
        if (index >= 4 && index - 4 < int(newKits().size()))
            for (auto [fid, real] : newKits()[size_t(index - 4)].fx) if (spec.id == fid) v = prm->convertTo0to1(real);
        q->setAttribute("value", double(v));
    }
    return k;
}

void loadKit(DrumSynthProcessor& p, const juce::XmlElement& k)
{
    if (!k.hasTagName("DrumSynthKit")) return;
    UndoHistory::Group group(p.history(), "Load kit");
    for (auto* e : k.getChildWithTagNameIterator("DrumSynthSound")) {
        const auto id = e->getStringAttribute("track");
        for (int s = 0; s < int(drums::kitSlots().size()); ++s)
            if (juce::String(drums::kitSlots()[size_t(s)].id) == id) { loadSound(p, s, *e); break; }
    }
    if (auto* fx = k.getChildByName("Effects"))
        for (const auto& spec : drums::fxParams()) {
            const juce::String id(spec.id);
            if (!isKitFx(id)) continue;
            auto* prm = p.apvts.getParameter(id);
            float v = prm->getDefaultValue();   // kits saved before an effect existed get its default...
            for (const auto& [lid, real] : drums::legacyFx())   // ...or, for v0.23's, what they had before it
                if (id == juce::String(lid)) v = prm->convertTo0to1(real);
            for (auto* q : fx->getChildWithTagNameIterator("Param"))
                if (q->getStringAttribute("id") == id) { v = float(q->getDoubleAttribute("value")); break; }
            setParam(prm, v);
        }
}

juce::File saveSound(DrumSynthProcessor& p, int slot, const juce::String& name)
{
    auto x = soundXml(p, slot);
    x->setAttribute("name", name);
    const bool sample = drums::isSampleMachine(drums::kitSlots()[size_t(slot)], x->getIntAttribute("machine"));
    const auto dir = sample ? sampleSoundsFolder() : soundsFolder(slot);
    dir.createDirectory();
    const auto f = dir.getChildFile(safeName(name) + ".dssound");
    x->writeTo(f);
    return f;
}

juce::File saveKit(DrumSynthProcessor& p, const juce::String& name)
{
    auto x = kitXml(p);
    x->setAttribute("name", name);
    kitsFolder().createDirectory();
    const auto f = kitsFolder().getChildFile(safeName(name) + ".dskit");
    x->writeTo(f);
    return f;
}

} // namespace presets

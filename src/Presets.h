#pragma once
// Sounds and kits saved as files, so you can build a library and start new
// projects from it.
//
//   Sound: one track's machine and every one of its knobs (machine, filter,
//   effects sends, LFO, level, pan), plus its sample if it uses one.
//   Analog and FM sounds load onto the same kind of track they came from;
//   Sample sounds load onto any track.
//   Kit: all eleven sounds plus the shared delay, reverb, chorus,
//   compressor and ducking. (The Circuit page is the machine itself, so a kit
//   leaves it alone.)
//
// Files live in Documents/DrumSynth: Sounds/<Track>/*.dssound,
// Sounds/Samples/*.dssound and Kits/*.dskit. They're plain XML.

#include <juce_core/juce_core.h>

#include <memory>
#include <vector>

class DrumSynthProcessor;

namespace presets {

juce::File rootFolder();
juce::File soundsFolder(int slot);          // where this track's own sounds go
juce::File sampleSoundsFolder();            // sample sounds, shared by every track
juce::File kitsFolder();

struct Entry {
    juce::String name;
    juce::File file;            // empty for a factory kit
    int factory = -1;           // factory kit index
    bool sample = false;        // a sample sound (loads on any track)
};
std::vector<Entry> listSounds(int slot);
std::vector<Entry> listKits();   // factory kits first

std::unique_ptr<juce::XmlElement> soundXml(DrumSynthProcessor& p, int slot);
std::unique_ptr<juce::XmlElement> kitXml(DrumSynthProcessor& p);
std::unique_ptr<juce::XmlElement> factoryKit(DrumSynthProcessor& p, int index);
juce::StringArray factoryKitNames();

// Loading is one undo step. Returns false if the sound doesn't fit this track.
bool loadSound(DrumSynthProcessor& p, int slot, const juce::XmlElement& sound);
void loadKit(DrumSynthProcessor& p, const juce::XmlElement& kit);

// Save under a name (an existing preset of that name is replaced). Returns the file.
juce::File saveSound(DrumSynthProcessor& p, int slot, const juce::String& name);
juce::File saveKit(DrumSynthProcessor& p, const juce::String& name);

juce::String safeName(const juce::String& name);   // usable as a file name

} // namespace presets

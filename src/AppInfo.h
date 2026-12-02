#pragma once
// The product's name and where its files go, in one place.
// (CMakeLists.txt sets PRODUCT_NAME for the plugin and app files; keep the two the same.
// The plugin and manufacturer codes and the bundle ID stay as they are, so DAW projects
// made with earlier versions still find the plugin.)

#include <juce_core/juce_core.h>

namespace app {

inline const juce::String name { "DS-Unit" };
#if defined(DSUNIT_DEMO) && DSUNIT_DEMO
inline const juce::String title { "DS-Unit Demo" };          // what the window, the menu and a DAW call it
#else
inline const juce::String title { "DS-Unit" };
#endif
#ifdef DRUMSYNTH_VERSION
inline const juce::String version { DRUMSYNTH_VERSION };
#else
inline const juce::String version { "dev" };
#endif
inline const juce::String projectExtension { ".dsproj" };   // a saved project
inline const juce::String folderName { "DS-Unit" };         // in Documents
inline const juce::String oldFolderName { "DrumSynth" };    // before v0.26

// Documents/<name>: Projects, Kits, Sounds, Bounces, MIDI, Recordings. Someone
// who used it under its old name keeps their DrumSynth folder (nothing moves)
// until they rename it themselves.
inline juce::File folder()
{
    const auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    const auto now = docs.getChildFile(folderName), before = docs.getChildFile(oldFolderName);
    return (!now.isDirectory() && before.isDirectory()) ? before : now;
}
inline juce::File projectsFolder() { return folder().getChildFile("Projects"); }

} // namespace app

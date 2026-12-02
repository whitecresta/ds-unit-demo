#pragma once
// New, Open and Save for projects, with the questions they ask (the editor's Menu and
// the standalone app's window both use these). Message thread.

#include "PluginProcessor.h"

#include <functional>

namespace projects {

// If the project has changed, asks whether to save it first. Runs next() unless cancelled
// (then cancelled() runs instead).
void askToSave(DrumSynthProcessor&, std::function<void()> next, std::function<void()> cancelled = {});

void newProject(DrumSynthProcessor&, std::function<void()> done = {});
void open(DrumSynthProcessor&, std::function<void()> done = {});                        // asks for a file
void openFile(DrumSynthProcessor&, const juce::File&, std::function<void()> done = {});
void save(DrumSynthProcessor&, std::function<void(bool saved)> done = {});              // Save As if it has no file yet
void saveAs(DrumSynthProcessor&, std::function<void(bool saved)> done = {});

juce::Array<juce::File> recent();   // most recent first, only files that still exist
void clearRecent();

} // namespace projects

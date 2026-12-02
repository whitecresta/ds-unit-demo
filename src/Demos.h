#pragma once
// Demo projects (v0.31), built in code: see Demos.cpp.

#include "PluginProcessor.h"

namespace demos {
juce::StringArray names();
void load(DrumSynthProcessor& p, int which);   // replaces the project (ask to save first)
}

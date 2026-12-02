#pragma once
// The free demo (v0.39). Built with -DDSUNIT_DEMO=ON it is the whole instrument with three
// things taken out: nothing is saved (projects, sounds, kits, or with a DAW's project),
// nothing is exported (Bounce, MIDI, recordings kept as files), and the output pauses for a
// few seconds every minute and a half. It installs beside the full version under its own name.
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>

#ifndef DSUNIT_DEMO
 #define DSUNIT_DEMO 0
#endif

namespace demo {

constexpr bool on = DSUNIT_DEMO != 0;

constexpr double kPeriod = 90.0;   // seconds from one pause to the next
constexpr double kPause  = 3.0;    // how long the output is silent
constexpr double kFade   = 0.04;   // in and out of it, so it doesn't click

// The pause, on the audio thread: every channel of the block fades out, stays silent and
// fades back. The first one comes kPeriod - kPause seconds after the sound starts.
struct Dropout {
    double t = 0.0;
    void reset() { t = 0.0; }
    static float gainAt(double time)
    {
        const double into = std::fmod(time, kPeriod) - (kPeriod - kPause);   // seconds into the pause
        if (into <= 0.0) return 1.f;
        if (into < kFade) return float(1.0 - into / kFade);
        if (into > kPause - kFade) return float((into - (kPause - kFade)) / kFade);
        return 0.f;
    }
    void process(juce::AudioBuffer<float>& buffer, double sampleRate)
    {
        const int n = buffer.getNumSamples();
        if (n <= 0 || sampleRate <= 0.0) return;
        const double dt = 1.0 / sampleRate, end = t + double(n) * dt;
        const bool touches = gainAt(t) < 1.f || gainAt(end) < 1.f
                             || std::floor((t + kPause) / kPeriod) != std::floor((end + kPause) / kPeriod);
        if (touches)
            for (int i = 0; i < n; ++i) {
                const float g = gainAt(t + double(i) * dt);
                if (g < 1.f) for (int ch = 0; ch < buffer.getNumChannels(); ++ch) buffer.getWritePointer(ch)[i] *= g;
            }
        t = end;
        if (t > kPeriod * 1000.0) t = std::fmod(t, kPeriod);
    }
};

// Message thread: say why something didn't happen ("Saving", "Bounce", ...).
inline void tell(const juce::String& what)
{
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "DS-Unit Demo",
        what + " is switched off in the demo.\n\nThe full version saves projects, sounds and kits, bounces to audio, "
               "exports MIDI and plays without the pauses.");
}

} // namespace demo

#pragma once
// The standalone app runs at the sample rate the sound card is really at (v0.39).
// DirectSound and Windows Audio (shared) let an app ask for any rate and have Windows
// convert it to the card's own on the way out. An app left at 44.1 kHz with the card
// at 48 kHz then plays through that conversion, which can click and drop out, worse at
// small buffers. So the app looks up the rate Windows runs the card at and uses it:
// when it starts, when you pick another device, and when the card's rate changes
// (in its own control panel or in Windows' sound settings). A rate you then pick
// yourself in Options stays until one of those things happens again.
// Kept apart from the app's window so the tests can drive it with a fake sound card.
#include <juce_audio_devices/juce_audio_devices.h>
#include <functional>

struct RateFollower
{
    double lastSystemRate = 0.0;
    juce::String lastOutput, lastType;

    // systemRate: the rate the system runs this output at, or 0 when it can't say (then nothing
    // happens). Returns true when it changed the app's rate.
    bool sync(juce::AudioDeviceManager& dm, const std::function<double(juce::AudioDeviceManager&)>& systemRate)
    {
        auto* dev = dm.getCurrentAudioDevice();
        auto* type = dm.getCurrentDeviceTypeObject();
        if (dev == nullptr || type == nullptr) return false;
        const double rate = systemRate(dm);
        if (rate <= 0.0) return false;
        auto setup = dm.getAudioDeviceSetup();
        if (std::abs(rate - lastSystemRate) < 0.5 && setup.outputDeviceName == lastOutput && type->getTypeName() == lastType)
            return false;   // nothing new: a rate chosen by hand stands
        lastSystemRate = rate; lastOutput = setup.outputDeviceName; lastType = type->getTypeName();
        if (std::abs(dev->getCurrentSampleRate() - rate) < 0.5) return false;
        bool offered = false;
        for (double r : dev->getAvailableSampleRates()) offered |= std::abs(r - rate) < 0.5;
        if (!offered) return false;
        setup.sampleRate = rate;
        return dm.setAudioDeviceSetup(setup, true).isEmpty();
    }

    // The rate Windows runs the current output at, for the driver types that convert
    // (DirectSound and shared Windows Audio); 0 for the others and on other systems.
    // It asks the low-latency Windows Audio driver, which only ever offers the card's own rate.
    static double windowsMixRate(juce::AudioDeviceManager& dm)
    {
       #if JUCE_WINDOWS
        auto* type = dm.getCurrentDeviceTypeObject();
        if (type == nullptr) return 0.0;
        const auto typeName = type->getTypeName();
        if (typeName != "DirectSound" && typeName != "Windows Audio") return 0.0;
        juce::AudioIODeviceType* probe = nullptr;
        for (auto* t : dm.getAvailableDeviceTypes())
            if (t->getTypeName() == "Windows Audio (Low Latency Mode)") probe = t;
        if (probe == nullptr) return 0.0;
        const auto names = probe->getDeviceNames(false);
        if (names.isEmpty()) return 0.0;
        const auto want = dm.getAudioDeviceSetup().outputDeviceName;
        juce::String name;
        if (names.contains(want)) name = want;
        else if (want.isEmpty() || want.startsWithIgnoreCase("Primary Sound")) name = names[juce::jmax(0, probe->getDefaultDeviceIndex(false))];
        else for (const auto& n : names)   // (DirectSound can cut a long name short)
            if (n.startsWithIgnoreCase(want) || want.startsWithIgnoreCase(n)) { name = n; break; }
        if (name.isEmpty()) return 0.0;
        std::unique_ptr<juce::AudioIODevice> d(probe->createDevice(name, {}));
        if (d == nullptr) return 0.0;
        const auto rates = d->getAvailableSampleRates();
        return rates.size() == 1 ? rates[0] : 0.0;   // (more than one: not telling us the card's own)
       #else
        juce::ignoreUnused(dm);
        return 0.0;
       #endif
    }
};

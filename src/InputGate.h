#pragma once
// The standalone app keeps the audio input closed unless something needs it (v0.35).
// Opened all the time (as in v0.32 to v0.34), DirectSound and other drivers that run
// the input as a separate stream glitched at any buffer size, worst with USB headphones.
// Drivers that run input and output on one clock (ASIO) are left alone.
//
// v0.36: it only closes an input it opened itself (for the recording page), or the one a
// saved setup opens at startup. An input you choose in Options stays open. If a choice
// arrives with no channels switched on, it gets the first two (or the ones used last).
// The input you use is remembered for next time. Kept apart from the app's window so
// the tests can drive it with a fake sound card.
#include <juce_audio_devices/juce_audio_devices.h>

struct InputGate
{
    juce::uint32 idleSince = 0;
    bool firstCheck = true;
    bool openedByUs = false;

    static bool isOpen(juce::AudioDeviceManager& dm)
    {
        auto* type = dm.getCurrentDeviceTypeObject();
        if (type == nullptr) return false;
        const auto setup = dm.getAudioDeviceSetup();
        return !setup.inputChannels.isZero() && (!type->hasSeparateInputsAndOutputs() || setup.inputDeviceName.isNotEmpty());
    }

    // Call often (the app does, four times a second). want: the recording page is set to
    // the input, or a take from it is running. settings: where the chosen input is kept
    // (may be null). now: milliseconds.
    void sync(juce::AudioDeviceManager& dm, juce::PropertySet* settings, bool want, juce::uint32 now)
    {
        auto* type = dm.getCurrentDeviceTypeObject();
        if (type == nullptr || dm.getCurrentAudioDevice() == nullptr) return;
        if (!type->hasSeparateInputsAndOutputs()) { firstCheck = false; return; }   // one clock: nothing to gain
        auto setup = dm.getAudioDeviceSetup();
        const bool named = setup.inputDeviceName.isNotEmpty();

        if (named && setup.inputChannels.isZero()) {   // an input chosen with no channels on: give it some
            setup.useDefaultInputChannels = false;
            setup.inputChannels = rememberedChannels(settings);
            dm.setAudioDeviceSetup(setup, true);
            setup = dm.getAudioDeviceSetup();
        }
        const bool open = isOpen(dm);
        if (open) remember(dm, settings);

        if (want && !open) {
            juce::String name = settings != nullptr ? settings->getValue("recordInputDevice") : juce::String();
            const auto names = type->getDeviceNames(true);
            if (!names.contains(name)) name = names[juce::jmax(0, type->getDefaultDeviceIndex(true))];
            setup.inputDeviceName = name;
            setup.useDefaultInputChannels = false;
            setup.inputChannels = rememberedChannels(settings);
            dm.setAudioDeviceSetup(setup, true);
            openedByUs = isOpen(dm);
            idleSince = 0;
        } else if (!want && open && (firstCheck || openedByUs)) {
            // closed straight away at startup; otherwise a little after you leave the recording page
            if (!firstCheck) {
                if (idleSince == 0) { idleSince = now; return; }
                if (now - idleSince < 3000u) return;
            }
            setup.inputDeviceName = {};
            dm.setAudioDeviceSetup(setup, true);
            openedByUs = false;
            idleSince = 0;
        } else {
            idleSince = 0;
        }
        firstCheck = false;
    }

    static juce::BigInteger rememberedChannels(juce::PropertySet* settings)
    {
        juce::BigInteger bits;
        const juce::String s = settings != nullptr ? settings->getValue("recordInputChannels") : juce::String();
        if (s.isNotEmpty()) bits.parseString(s, 2);
        if (bits.isZero()) bits.setRange(0, 2, true);
        return bits;
    }

    // the input in use, so it comes back when the input reopens
    static void remember(juce::AudioDeviceManager& dm, juce::PropertySet* settings)
    {
        if (settings == nullptr) return;
        const auto setup = dm.getAudioDeviceSetup();
        if (setup.inputDeviceName.isNotEmpty() && settings->getValue("recordInputDevice") != setup.inputDeviceName)
            settings->setValue("recordInputDevice", setup.inputDeviceName);
        if (!setup.inputChannels.isZero() && settings->getValue("recordInputChannels") != setup.inputChannels.toString(2))
            settings->setValue("recordInputChannels", setup.inputChannels.toString(2));
    }
};

// The standalone app. JUCE's own app reopens whatever was there when it last closed, and its
// Options menu has its own Save and Load. This one starts with a new project every time, so
// projects are only ever opened and saved from the Menu (or Ctrl+O and Ctrl+S). Options keeps
// the audio and MIDI settings. Closing asks to save a changed project.

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

#include "AppInfo.h"
#include "PluginProcessor.h"
#include "InputGate.h"
#include "DeviceRate.h"
#include "Projects.h"

namespace {

class Window final : public juce::StandaloneFilterWindow, private juce::Timer {
public:
    // Spelled out rather than inherited (using StandaloneFilterWindow::StandaloneFilterWindow):
    // MSVC 14.52 (Visual Studio 2026) builds an inherited constructor in a way that compiles
    // the inside of juce::Timer here, where it can't be, and stops with C2027 (v0.36).
    Window(const juce::String& title, juce::Colour background, std::unique_ptr<juce::StandalonePluginHolder> holder)
        : StandaloneFilterWindow(title, background, std::move(holder)) {}

    void start() { startTimer(250); timerCallback(); }

    DrumSynthProcessor* proc() const { return dynamic_cast<DrumSynthProcessor*>(getAudioProcessor()); }

    // Close: save first if asked, then quit
    void closeButtonPressed() override { quitAfterAsking(); }

    void quitAfterAsking()
    {
        if (asking) return;
        auto* p = proc();
        if (p == nullptr) { juce::JUCEApplicationBase::quit(); return; }
        asking = true;
        juce::Component::SafePointer<Window> safe(this);
        projects::askToSave(*p, [] { juce::JUCEApplicationBase::quit(); },
                            [safe] { if (safe != nullptr) safe->asking = false; });   // Cancel: stay open
    }

private:
    bool asking = false;

    // the title: the project's name, * when it has changed
    void timerCallback() override
    {
        if (auto* p = proc()) {
            const auto title = p->projectName() + (p->projectChanged() ? "*" : "") + " - " + app::title;
            if (getName() != title) setName(title);
            syncInput(*p);
            p->setMidiOmni(omni());
            // v0.39: run at the sound card's own rate (see DeviceRate.h). Looked up every few seconds:
            // straight away at startup, and soon after you change the card's rate or the device
            if (++rateTick >= 12 || rateTick < 0) { rateTick = 0; rate.sync(pluginHolder->deviceManager, RateFollower::windowsMixRate); }
        }
    }
    RateFollower rate;
    int rateTick = -1;

    // v0.39: a keyboard on any MIDI channel plays the selected track (on unless switched off here)
    bool omni() const { auto* s = pluginHolder->settings.get(); return s == nullptr || s->getBoolValue("midiPlaysSelected", true); }

    // v0.35: the audio input is open only while you record from it (see InputGate.h)
    InputGate gate;
    void syncInput(DrumSynthProcessor& p)
    {
        gate.sync(pluginHolder->deviceManager, pluginHolder->settings.get(), p.inputWanted(), juce::Time::getMillisecondCounter());
    }

    // Options: only the audio and MIDI settings (projects are in the plugin's own Menu)
    void buttonClicked(juce::Button* b) override
    {
        juce::PopupMenu m;
        m.addItem("Audio/MIDI settings...", [this] { pluginHolder->showAudioSettingsDialog(); });
        m.addItem("MIDI keyboard plays the selected track", true, omni(), [this] {
            if (auto* s = pluginHolder->settings.get()) s->setValue("midiPlaysSelected", !omni());
            if (auto* p = proc()) p->setMidiOmni(omni());
        });
        if (auto* d = pluginHolder->deviceManager.getCurrentAudioDevice()) {   // what it's running at
            m.addSeparator();
            m.addItem(d->getTypeName() + ": " + juce::String(d->getCurrentSampleRate() / 1000.0, 1) + " kHz, "
                      + juce::String(d->getCurrentBufferSizeSamples()) + " samples", false, false, [] {});
        }
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(b));
    }
};

class App final : public juce::JUCEApplication {
public:
    App()
    {
        juce::PropertiesFile::Options options;
        options.applicationName = app::title;
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        options.folderName = "~/.config";
       #else
        options.folderName = "";
       #endif
        appProperties.setStorageParameters(options);
    }

    const juce::String getApplicationName() override { return app::title; }
    const juce::String getApplicationVersion() override { return app::version; }
    bool moreThanOneInstanceAllowed() override { return true; }
    void anotherInstanceStarted(const juce::String&) override {}

    void initialise(const juce::String&) override
    {
        // start clean: JUCE keeps the last session's state here and would reload it
        appProperties.getUserSettings()->removeValue("filterState");

        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty()) { quit(); return; }
        // v0.32 records from the audio input. JUCE mutes the input to avoid feedback (and earlier
        // versions saved that); DS-Unit's own Monitor, off by default, takes care of it, so unmute once.
        if (auto* s = appProperties.getUserSettings(); s != nullptr && !s->containsKey("inputUnmutedV032")) {
            s->setValue("shouldMuteInput", false);
            s->setValue("inputUnmutedV032", true);
        }
        auto holder = std::make_unique<juce::StandalonePluginHolder>(appProperties.getUserSettings(), false, juce::String {}, nullptr,
                                                                     juce::Array<juce::StandalonePluginHolder::PluginInOuts> {}, true);   // true (v0.39): every MIDI keyboard is switched on, also ones plugged in later
        window = std::make_unique<Window>(app::title, juce::LookAndFeel::getDefaultLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId),
                                          std::move(holder));
        window->setVisible(true);
        window->start();
    }

    void shutdown() override
    {
        window = nullptr;
        if (auto* s = appProperties.getUserSettings()) s->removeValue("filterState");   // (nothing carries over)
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (window != nullptr) window->quitAfterAsking();
        else quit();
    }

private:
    juce::ApplicationProperties appProperties;
    std::unique_ptr<Window> window;
};

} // namespace

juce::JUCEApplicationBase* juce_CreateApplication() { return new App(); }

// The editor: layout, the step and trig editing, pages and panels.
// (Components.cpp, MachineViews.cpp, Browser.cpp, Panels.cpp and Workflow.cpp hold the parts.)

#include "PluginEditor.h"
#include "BinaryData.h"
#include "AppInfo.h"
#include "Projects.h"
#include "Scales.h"
#include "Demos.h"

using namespace ui;

// ===========================================================================
namespace {
constexpr int kWidth = 1180, kHeight = 608, kMargin = 16;   // wider in v0.17 for the utility tracks
}

juce::PropertiesFile& DrumSynthEditor::settings()
{
    static juce::PropertiesFile file([] {
        juce::PropertiesFile::Options o;
        o.applicationName = app::folderName;
        o.filenameSuffix = ".settings";
        o.folderName = app::folderName;
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }());
    return file;
}

void DrumSynthEditor::showMenu()
{
    juce::PopupMenu skins;
    skins.addItem("Dark", true, Colours::skin == 0, [this] { setSkin(0); });
    skins.addItem("Light", true, Colours::skin == 1, [this] { setSkin(1); });
    juce::PopupMenu sizes;
    for (int pct : { 75, 100, 115, 125, 150, 175, 200 })
        sizes.addItem(juce::String(pct) + "%", true, std::abs(uiScale * 100.f - float(pct)) < 1.f,
                      [this, pct] { setSize(juce::roundToInt(kWidth * pct / 100.f), juce::roundToInt(kHeight * pct / 100.f)); });
    juce::PopupMenu recentMenu;
    for (const auto& f : projects::recent())
        recentMenu.addItem(f.getFileNameWithoutExtension(), [this, f] { projects::openFile(proc, f, [this] { afterProjectChange(); }); });
    if (recentMenu.getNumItems() > 0) { recentMenu.addSeparator(); recentMenu.addItem("Clear the list", [] { projects::clearRecent(); }); }
    const auto cmd = juce::String(juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? "Cmd" : "Ctrl");
    juce::PopupMenu m;
    m.addItem("New project", [this] { projects::newProject(proc, [this] { afterProjectChange(); }); });
    m.addItem("Open project...  (" + cmd + "+O)", [this] { projects::open(proc, [this] { afterProjectChange(); }); });
    m.addSubMenu("Open recent", recentMenu, recentMenu.getNumItems() > 0);
    juce::PopupMenu demoMenu;   // v0.31
    for (int i = 0; i < demos::names().size(); ++i)
        demoMenu.addItem(demos::names()[i], [this, i] { projects::askToSave(proc, [this, i] { demos::load(proc, i); afterProjectChange(); }); });
    m.addSubMenu("Open a demo", demoMenu);
    m.addItem("Save project  (" + cmd + "+S)", [this] { projects::save(proc, [this](bool) { refreshProjectName(); }); });
    m.addItem("Save project as...", [this] { projects::saveAs(proc, [this](bool) { refreshProjectName(); }); });
    m.addSeparator();
    m.addItem("MIDI channel 16 plays the selected track", !proc.midiOmniOn(), proc.midiAutoOn() || proc.midiOmniOn(), [this] { proc.setMidiAuto(!proc.midiAutoOn()); repaint(); });
    m.addSeparator();
    m.addSubMenu("Skin", skins);
    m.addSubMenu("Window size", sizes);
    m.addSeparator();
    if (demo::on) m.addItem("About the demo...", [] { demo::tell("Saving and exporting"); });
    m.addItem(app::title + " " + app::version + ", unit " + DrumSynthProcessor::unitName(proc.unitSeed()), false, false, [] {});
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(menuButton).withParentComponent(this));
}

// Recolour controls that took their colours when they were made.
void DrumSynthEditor::restyle(juce::Component& c)
{
    for (auto* child : c.getChildren()) {
        if (auto* k = dynamic_cast<ui::Knob*>(child)) {
            k->label.setColour(juce::Label::textColourId, Colours::text);
            k->slider.setColour(juce::Slider::textBoxTextColourId, Colours::text.withAlpha(0.85f));
        } else if (auto* sl = dynamic_cast<juce::Slider*>(child)) {
            sl->setColour(juce::Slider::textBoxTextColourId, Colours::text);
        }
        restyle(*child);
    }
}

void DrumSynthEditor::setSkin(int skin)
{
    Colours::setSkin(skin);
    settings().setValue("skin", skin);
    settings().saveIfNeeded();
    lnf.applyPalette();
    rebuildMachineView();
    rebuildKnobs();
    refreshPatternControls();
    refreshTrackControls();
    refreshStepEditor();
    refreshTrackStates();
    restyle(*this);
    if (browser) browser->refresh();
    if (generator) generator->restyle();
    if (songPanel) songPanel->restyle();
    if (gridPanel) gridPanel->restyle();
    styleToggle(gridButton, gridPanel && gridPanel->isVisible());
    styleToggle(performButton, performPanel && performPanel->isVisible());
    styleToggle(keysButton, keysOpen());
    if (keysPanel) keysPanel->restyle();
    styleToggle(generateButton, generator && generator->isVisible());
    styleToggle(songButton, (songPanel && songPanel->isVisible()) || proc.sequencer().song().enabled);
    sendLookAndFeelChange();
    resized();
    repaint();
}

void DrumSynthEditor::setupBar(juce::Slider& s, double lo, double hi, double step, std::function<juce::String(double)> text)
{
    s.setSliderStyle(juce::Slider::LinearBar);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 0, 0);
    s.setSliderSnapsToMousePosition(false);
    s.setRange(lo, hi, step);
    s.setColour(juce::Slider::textBoxTextColourId, Colours::text);
    s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    s.setMouseDragSensitivity(300);
    if (text) s.textFromValueFunction = std::move(text);
    s.updateText();
    addAndMakeVisible(s);
}

DrumSynthEditor::DrumSynthEditor(DrumSynthProcessor& p)
    : AudioProcessorEditor(&p), proc(p)
{
    Colours::setSkin(juce::jlimit(0, 1, settings().getIntValue("skin", 0)));
    lnf.applyPalette();
    setLookAndFeel(&lnf);
    setWantsKeyboardFocus(true);
    addMouseListener(this, true);
    undoButton.setTooltip("Undo (Ctrl+Z)");
    redoButton.setTooltip("Redo (Ctrl+Shift+Z)");
    undoButton.onClick = [this] { doUndo(false); };
    redoButton.onClick = [this] { doUndo(true); };
    addAndMakeVisible(undoButton);
    addAndMakeVisible(redoButton);
    browser = std::make_unique<ui::PresetBrowser>(proc);
    browser->onClose = [this] { showBrowser(false); };
    browser->onLoaded = [this] { refreshAfterUndo(); };
    addChildComponent(*browser);
    browserButton.setTooltip("Save and load sounds and kits");
    browserButton.onClick = [this] { showBrowser(!browser->isVisible()); };
    addAndMakeVisible(browserButton);

    generator = std::make_unique<ui::GeneratePanel>(proc);
    generator->onClose = [this] { showGenerator(false); };
    generator->onEdited = [this] { refreshAfterUndo(); };
    addChildComponent(*generator);
    generateButton.setTooltip("Pattern generator. Styles, Euclidean rhythms, Mutate and Humanise.");
    generateButton.onClick = [this] { showGenerator(!generator->isVisible()); };
    addAndMakeVisible(generateButton);

    songPanel = std::make_unique<ui::SongPanel>(proc);
    songPanel->onClose = [this] { showSong(false); };
    gridPanel = std::make_unique<ui::GridPanel>(proc);
    gridPanel->onClose = [this] { showGrid(false); };
    gridPanel->onEdited = [this] { refreshAfterUndo(); };
    gridPanel->onSelectTrack = [this](int t) { selectTrack(t); };
    addChildComponent(*gridPanel);
    mixerPanel = std::make_unique<ui::MixerPanel>(proc);
    mixerPanel->onClose = [this] { showMixer(false); };
    mixerPanel->onMute = [this](int i) { proc.history().editPattern(currentPattern(), "Mute", [i](seq::State& s) { s.setMuted(i, !s.muted(i)); }); refreshTrackStates(); };
    mixerPanel->onSolo = [this](int i) { proc.history().editPattern(currentPattern(), "Solo", [i](seq::State& s) { s.setSoloed(i, !s.soloed(i)); }); refreshTrackStates(); };
    mixerPanel->onOpenEq = [this](int i) { showMixer(false); selectTrack(i); setKnobPage(PageEq); };
    addChildComponent(*mixerPanel);
    mixerButton.setTooltip("The mixer: a fader for each track, and the kit's effects");
    mixerButton.onClick = [this] { showMixer(!mixerOpen()); };
    addAndMakeVisible(mixerButton);
    gridButton.setTooltip("Every track's steps in one grid");
    gridButton.onClick = [this] { showGrid(!gridPanel->isVisible()); };
    addAndMakeVisible(gridButton);
    performPanel = std::make_unique<ui::PerformPanel>(proc);
    performPanel->onClose = [this] { showPerform(false); };
    addChildComponent(*performPanel);
    performButton.setTooltip("Macro knobs for the whole kit");
    performButton.onClick = [this] { showPerform(!performPanel->isVisible()); };
    addAndMakeVisible(performButton);
    keysPanel = std::make_unique<ui::KeysPanel>(proc);
    keysPanel->view = [this] { return keysView(); };
    keysPanel->onClose = [this] { showKeys(false); };
    keysPanel->onKey = [this](int note, bool down) { uiKey(note, down); };
    keysPanel->onSettings = [this] { for (auto& b : stepButtons) b->repaint(); };
    keysPanel->onLane = [this](int column, int note, bool add) {
        const int idx = page * 16 + column;
        if (idx >= track().length) return;
        laneTarget = idx;
        if (ui::Melody::get(proc).mode == ui::Melody::Step) { moveCursor(idx); return; }   // step record: the lane moves the cursor
        if (noteTarget() == 0) return;
        const auto have = stepNotes(track().steps[size_t(idx)]);
        if (std::find(have.begin(), have.end(), note) != have.end()) removeNote(idx, note);   // clicking a note takes it away
        else {
            if (add && chordTrack() && !have.empty()) addNote(idx, note, 0.f, "Add note");   // Shift-click: into the chord
            else writeNote(idx, note, 0.f, false, "Draw note");
            proc.uiKey(selectedTrack, note, 0.8f, true);   // hear it
            if (previewNote >= 0) proc.uiKey(selectedTrack, previewNote, 0.f, false);
            previewNote = note; previewTicks = 8;
        }
        for (auto& b : stepButtons) b->repaint();
    };
    keysPanel->onKeyChord = [this](int note, bool down, bool add) {
        const auto m = ui::Melody::get(proc);
        if (m.inKey) note = drums::snapToScale(note, m.root, m.scale);
        proc.uiKey(selectedTrack, note, 0.8f, down);
        if (down) enterNote(note, 0.f, -1000.f, add); else enterNoteUp(note);
    };
    keysPanel->onRest = [this] {
        const int idx = recCursor;
        if (idx < track().length) editTrack([idx](seq::Track& T) { T.steps[size_t(idx)].resetTrig(); }, "Rest");
        moveCursor(recCursor + 1);
    };
    keysPanel->onTie = [this] {
        if (noteTarget() == 0) return;
        auto notes = lastChord;   // the last note or chord entered, else the trig before the cursor
        for (int k = recCursor - 1; notes.empty() && k >= 0; --k) if (track().steps[size_t(k)].isOn()) notes = stepNotes(track().steps[size_t(k)]);
        if (notes.empty()) return;
        writeChord(recCursor, notes, 0.f, true, "Tie");
        moveCursor(recCursor + 1);
    };
    addChildComponent(*keysPanel);
    keysButton.setTooltip("Put melodies into the steps: a key and scale, a lane of notes, and a keyboard");
    keysButton.onClick = [this] { showKeys(!keysOpen()); };
    addAndMakeVisible(keysButton);
    qwertyNote.fill(-1);
    midiButton = std::make_unique<ui::MidiDragButton>(proc);
    midiButton->onSaved = [](const juce::File& f) { if (f.existsAsFile()) f.revealToUser(); };
    addAndMakeVisible(*midiButton);
    histIn.fill(-120.f); histSt.fill(-200.f);
    loudResetButton.setTooltip("Clear the readings and the graph");
    loudResetButton.onClick = [this] {
        proc.resetLoudness();
        proc.takeLimiterReductionDb(); proc.takeLimiterInputPeakDb();
        histIn.fill(-120.f); histGr.fill(0.f); histSt.fill(-200.f);
        shownLimGr = 0.f;
        showValue("LIMITER", "METER", "Reset");
        repaint();
    };
    addChildComponent(loudResetButton);
    {
        const char* names[] = { "-14", "-9", "-6" };
        const char* tips[] = { "-14 LUFS. Streaming level.",
                               "-9 LUFS. Loud.",
                               "-6 LUFS. Very loud." };
        for (int i = 0; i < 3; ++i) {
            auto& b = targetButtons[size_t(i)];
            b.setButtonText(names[i]); b.setTooltip(tips[i]);
            b.onClick = [this, i] { if (auto* prm = proc.apvts.getParameter("lim_target")) prm->setValueNotifyingHost(prm->convertTo0to1(float(i))); repaintLayout(meterArea); };
            addChildComponent(b);
        }
    }
    bounceButton = std::make_unique<ui::BounceButton>(proc);
    bounceButton->onDone = [this](const juce::File& f, const juce::String& msg) {
        showValue("BOUNCE", f.existsAsFile() ? "SAVED" : "STOPPED", msg);
        if (f.existsAsFile()) f.revealToUser();
    };
    addAndMakeVisible(*bounceButton);
    songPanel->onChanged = [this] { refreshPatternControls(); };
    addChildComponent(*songPanel);
    songButton.setTooltip("Arrange patterns into a song");
    songButton.onClick = [this] { showSong(!songPanel->isVisible()); };
    addAndMakeVisible(songButton);
    menuButton.setTooltip("New, Open and Save project. Skin and window size.");
    projectLabel.setFont(uiFont(12.f));
    projectLabel.setMinimumHorizontalScale(0.7f);
    projectLabel.setInterceptsMouseClicks(true, false);
    addAndMakeVisible(projectLabel);
    refreshProjectName();
    menuButton.onClick = [this] { showMenu(); };
    addAndMakeVisible(menuButton);
    const auto& slots = drums::kitSlots();

    // ---- transport ---------------------------------------------------------
    playButton.onClick = [this] {
        if (proc.transportState() == DrumSynthProcessor::Host) return;
        proc.setInternalPlay(proc.transportState() == DrumSynthProcessor::Stopped);
    };
    playButton.setTooltip("Start or stop the internal clock. Follows the DAW when the DAW is playing.");
    addAndMakeVisible(playButton);

    fillButton.onStateChange = [this] {
        const bool down = fillButton.isDown();
        if (down == fillDown) return;
        fillDown = down;
        if (auto* prm = proc.apvts.getParameter(DrumSynthProcessor::fillId)) {
            prm->beginChangeGesture();
            prm->setValueNotifyingHost(down ? 1.f : 0.f);
            prm->endChangeGesture();
        }
    };
    fillButton.setTooltip("Hold to play Fill trigs instead of Not Fill trigs");
    addAndMakeVisible(fillButton);

    setupBar(tempoBar, 40.0, 300.0, 0.1, nullptr);
    tempoAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        proc.apvts, DrumSynthProcessor::tempoId, tempoBar);
    tempoBar.setTooltip("Tempo of the internal clock. In a DAW, the DAW's tempo is used.");

    setupBar(swingBar, 50.0, 80.0, 1.0, [](double v) { return "Swing " + juce::String(int(v)) + "%"; });
    swingBar.onValueChange = [this] { editPattern([v = int(swingBar.getValue())](seq::Pattern& P) { P.swing = uint8_t(v); }, "Swing", true); };
    swingBar.setDoubleClickReturnValue(true, 50.0);

    // ---- patterns ----------------------------------------------------------
    for (int i = 0; i < seq::NumPatterns; ++i) {
        auto b = std::make_unique<juce::TextButton>(juce::String(i + 1));
        b->setTooltip("A new pattern starts when the current one ends");
        b->onClick = [this, i] {
            if (proc.sequencer().songActive() && proc.transportState() != DrumSynthProcessor::Stopped) {
                showValue("SONG MODE", "THE SONG PICKS", "PATTERNS");   // the rows decide while it plays
                return;
            }
            proc.selectPattern(i);
        };
        addAndMakeVisible(*b);
        patternButtons[size_t(i)] = std::move(b);
    }
    setupBar(patternLengthBar, 1.0, 64.0, 1.0, [](double v) { return "Pattern length " + juce::String(int(v)); });
    patternLengthBar.onValueChange = [this] { editPattern([v = int(patternLengthBar.getValue())](seq::Pattern& P) { P.length = uint8_t(v); }, "Pattern length", true); };
    patternLengthBar.setTooltip("How long the pattern lasts. Song rows and queued pattern changes wait this many steps.");
    patternLengthBar.setDoubleClickReturnValue(true, 16.0);

    copyButton.onClick = [this] { proc.clipboard = std::make_unique<seq::Pattern>(pattern()); };
    pasteButton.onClick = [this] {
        if (!proc.clipboard) return;
        editPattern([this](seq::Pattern& P) { P = *proc.clipboard; }, "Paste pattern");
        setSelection({});
        refreshPatternControls(); refreshTrackControls();
    };
    clearPatternButton.onClick = [this] {
        editPattern([](seq::Pattern& P) { P = seq::Pattern {}; }, "Clear pattern");
        setSelection({});
        refreshPatternControls(); refreshTrackControls();
    };
    clearPatternButton.setTooltip("Clear every track in this pattern");
    for (auto* b : { &copyButton, &pasteButton, &clearPatternButton }) addAndMakeVisible(*b);

    // ---- pads --------------------------------------------------------------
    for (int i = 0; i < int(slots.size()); ++i) {
        auto pad = std::make_unique<Pad>(proc.trackName(i), "ch " + juce::String(DrumSynthProcessor::channelForSlot(i)));
        pad->onDoubleClick = [this, i] { renameTrack(i); };
        pad->onPress = [this, i] {
            selectTrack(i);
            if (knobPage != PageSound) setKnobPage(PageSound);   // a pad always opens its sound
            proc.audition(i, 0.9f);
        };
        pad->onRelease = [this, i] { proc.auditionRelease(i); };
        pad->onRightClick = [this, i] {
            proc.history().editPattern(currentPattern(), "Mute", [i](seq::State& s) { s.setMuted(i, !s.muted(i)); });
            refreshTrackStates();
        };
        addAndMakeVisible(*pad);
        pads.push_back(std::move(pad));

        auto m = std::make_unique<juce::TextButton>("M");
        m->setTooltip("Mute. Right-clicking the pad also mutes.");
        m->onClick = [this, i] { proc.history().editPattern(currentPattern(), "Mute", [i](seq::State& s) { s.setMuted(i, !s.muted(i)); }); refreshTrackStates(); };
        addAndMakeVisible(*m);
        muteButtons.push_back(std::move(m));
        auto so = std::make_unique<juce::TextButton>("S");
        so->setTooltip("Solo. Only soloed tracks play.");
        so->onClick = [this, i] { proc.history().editPattern(currentPattern(), "Solo", [i](seq::State& s) { s.setSoloed(i, !s.soloed(i)); }); refreshTrackStates(); };
        addAndMakeVisible(*so);
        soloButtons.push_back(std::move(so));
        lastHits.push_back(proc.hitCount(i));
    }
    master.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        proc.apvts, DrumSynthProcessor::masterId, master.slider);
    master.slider.setDoubleClickReturnValue(true, -3.0);
    addAndMakeVisible(master);

    // ---- track row ---------------------------------------------------------
    setupBar(trackLengthBar, 1.0, 64.0, 1.0, [](double v) { return "Track length " + juce::String(int(v)); });
    trackLengthBar.onValueChange = [this] {
        const int t = selectedTrack;
        editPattern([v = int(trackLengthBar.getValue()), t](seq::Pattern& P) { P.tracks[t].length = uint8_t(v); seq::fitPatternLength(P, t); }, "Track length", true);
        refreshPatternControls(); refreshTrackControls();
    };
    trackLengthBar.setDoubleClickReturnValue(true, 16.0);

    for (size_t i = 0; i < seq::scales().size(); ++i) scaleBox.addItem(seq::scales()[i].label, int(i) + 1);
    scaleBox.onChange = [this] {
        const int id = scaleBox.getSelectedId();
        const int t = selectedTrack;
        if (id > 0) { editPattern([id, t](seq::Pattern& P) { P.tracks[t].scale = uint8_t(id - 1); seq::fitPatternLength(P, t); }, "Track speed"); refreshPatternControls(); }
    };
    scaleBox.setTooltip("Track speed relative to the tempo");
    addAndMakeVisible(scaleBox);

    for (int i = 0; i < 4; ++i) {
        auto b = std::make_unique<juce::TextButton>(juce::String(i * 16 + 1) + "-" + juce::String(i * 16 + 16));
        b->onClick = [this, i] { page = i; followButton.setToggleState(false, juce::dontSendNotification); refreshTrackControls(); };
        addAndMakeVisible(*b);
        pageButtons[size_t(i)] = std::move(b);
    }
    followButton.setClickingTogglesState(true);
    followButton.setToggleState(true, juce::dontSendNotification);
    followButton.setTooltip("Turn the page with the playhead");
    addAndMakeVisible(followButton);
    clearTrackButton.onClick = [this] {
        editTrack([](seq::Track& T) { for (auto& s : T.steps) s.resetTrig(); }, "Clear track");
        setSelection({});
    };
    addAndMakeVisible(clearTrackButton);
    copyStepsButton.onClick = [this] { copySteps(); };
    pasteStepsButton.onClick = [this] { pasteSteps(page, "Paste steps"); };
    nextStepsButton.onClick = [this] { copyStepsToNext(); };
    copyStepsButton.setTooltip("Copy the 16 steps shown, with their notes and locks");
    pasteStepsButton.setTooltip("Put the copied steps here, over the 16 shown. The track grows to take them if it has to.");
    nextStepsButton.setTooltip("Copy the 16 steps shown onto the next 16, and go there. The track grows to take them if it has to.");
    for (auto* b : { &copyStepsButton, &pasteStepsButton, &nextStepsButton }) addChildComponent(*b);

    // ---- steps -------------------------------------------------------------
    for (int c = 0; c < 16; ++c) {
        auto b = std::make_unique<StepButton>();
        b->view = [this, c] { return stepView(c); };
        b->onRelease = [this] { heldStep = -1; if (keysPanel) keysPanel->repaint(); };
        b->onToggle = [this, c] {
            const int idx = page * 16 + c;
            if (idx >= track().length) return;
            heldStep = idx;   // Notes: a key played while this step is held puts its note here
            editTrack([idx](seq::Track& T) {
                auto& s = T.steps[idx];
                const bool wasOn = s.isOn();
                s.resetTrig();               // removing a trig clears its settings and locks
                s.on = wasOn ? 0 : 1;
            });
            if (std::find(selection.begin(), selection.end(), idx) != selection.end()) {
                auto sel = selection; sel.erase(std::remove(sel.begin(), sel.end(), idx), sel.end());
                setSelection(sel);
            }
            repaint();
        };
        b->onAccent = [this, c] {   // Shift+click: toggle accent (adds a trig if the step is empty)
            const int idx = page * 16 + c;
            if (idx >= track().length) return;
            editTrack([idx](seq::Track& T) {
                auto& s = T.steps[idx];
                if (!s.isOn()) { s.resetTrig(); s.on = 1; s.setAccent(true); }
                else s.setAccent(!s.accent());
            });
            refreshStepEditor();
        };
        b->onEdit = [this, c](bool add) {
            const int idx = page * 16 + c;
            if (idx >= track().length) return;
            if (!track().steps[idx].isOn()) editTrack([idx](seq::Track& T) { T.steps[idx].resetTrig(); T.steps[idx].on = 1; });
            auto sel = selection;
            const bool already = std::find(sel.begin(), sel.end(), idx) != sel.end();
            if (add) { if (already) sel.erase(std::remove(sel.begin(), sel.end(), idx), sel.end()); else sel.push_back(idx); }
            else sel = (already && sel.size() == 1) ? std::vector<int> {} : std::vector<int> { idx };
            setSelection(sel);
        };
        addAndMakeVisible(*b);
        stepButtons[size_t(c)] = std::move(b);
    }

    // ---- trig editor -------------------------------------------------------
    setupBar(velBar, 1.0, 127.0, 1.0, [](double v) { return "Velocity " + juce::String(int(v)); });
    velBar.onValueChange = [this] { editSelected([v = int(velBar.getValue())](seq::Step& s) { s.vel = uint8_t(v); }); };
    velBar.setDoubleClickReturnValue(true, 100.0);

    setupBar(microBar, -23.0, 23.0, 1.0, [](double v) {
        const int m = int(std::lround(v)); return "Micro " + (m == 0 ? juce::String("0") : (m > 0 ? "+" : "") + juce::String(m) + "/384"); });
    microBar.onValueChange = [this] { editSelected([v = int(microBar.getValue())](seq::Step& s) { s.micro = int8_t(v); }); };
    microBar.setDoubleClickReturnValue(true, 0.0);
    microBar.setTooltip("Nudge the trig early or late. 24/384 is one step.");

    for (size_t i = 0; i < seq::conditions().size(); ++i) {
        if (i == 1 || i == 9 || i == 30) condBox.addSeparator();
        condBox.addItem(i == 0 ? juce::String("Condition: none") : juce::String(seq::conditions()[i].label), int(i) + 1);
    }
    condBox.onChange = [this] {
        const int id = condBox.getSelectedId();
        if (id > 0) editSelected([id](seq::Step& s) { s.cond = uint8_t(id - 1); });
    };
    condBox.setTooltip("Condition. Fill, Pre (previous condition on this track), Nei (track to the left), 1st loop, probability, or A:B (loop A of every B).");
    addAndMakeVisible(condBox);

    retrigButton.setClickingTogglesState(true);
    retrigButton.onClick = [this] { editSelected([on = retrigButton.getToggleState()](seq::Step& s) { s.retrig = on ? 1 : 0; }); refreshStepEditor(); };
    addAndMakeVisible(retrigButton);

    for (size_t i = 0; i < seq::retrigRates().size(); ++i) rateBox.addItem(seq::retrigRates()[i].label, int(i) + 1);
    rateBox.onChange = [this] {
        const int id = rateBox.getSelectedId();
        if (id > 0) editSelected([id](seq::Step& s) { s.retrigRate = uint8_t(id - 1); });
    };
    rateBox.setTooltip("Retrig rate");
    addAndMakeVisible(rateBox);

    setupBar(retrigLenBar, 1.0, 64.0, 1.0, [](double v) {
        const double steps = v / 4.0;
        return "Length " + juce::String(steps, steps == std::floor(steps) ? 0 : 2) + (steps == 1.0 ? " step" : " steps"); });
    retrigLenBar.onValueChange = [this] { editSelected([v = int(retrigLenBar.getValue())](seq::Step& s) { s.retrigLen = uint8_t(v); }); };
    retrigLenBar.setDoubleClickReturnValue(true, 4.0);

    setupBar(fadeBar, -100.0, 100.0, 1.0, [](double v) {
        const int f = int(std::lround(v)); return "Fade " + juce::String(f > 0 ? "+" : "") + juce::String(f) + "%"; });
    fadeBar.onValueChange = [this] { editSelected([v = int(fadeBar.getValue())](seq::Step& s) { s.retrigFade = int8_t(v); }); };
    fadeBar.setDoubleClickReturnValue(true, 0.0);
    fadeBar.setTooltip("Velocity change over the retrig. Negative fades out, positive builds up.");

    clearLocksButton.onClick = [this] { editSelected([](seq::Step& s) { s.clearLocks(); }); rebuildKnobs(); resized(); repaint(); };
    doneButton.onClick = [this] { setSelection({}); };
    addAndMakeVisible(clearLocksButton);
    addAndMakeVisible(doneButton);

    setupBar(accentBar, 0.0, 1.0, 0.0, nullptr);
    accentAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        proc.apvts, DrumSynthProcessor::accentId, accentBar);
    accentBar.setTooltip("Accent strength. Shift+click a step to accent it.");

    accentButton.setClickingTogglesState(true);
    accentButton.onClick = [this] { editSelected([on = accentButton.getToggleState()](seq::Step& s) { s.setAccent(on); }); };
    accentButton.setTooltip("Accent this trig. Louder, brighter, more drive.");
    addAndMakeVisible(accentButton);

    newUnitButton.onClick = [this] { proc.newUnit(); repaint(); };
    newUnitButton.setTooltip("New unit. Different component tolerances, like another copy of the hardware.");
    addChildComponent(newUnitButton);

    for (int i = 0; i < 5; ++i) {
        const char* names[] = { "Analog", "FM", "Sample", "Tri", "Bridge" };
        const char* tips[] = { "This track's own synth voice", "Two-operator FM. Kicks, bells, metal, wood.",
                               "Play a sample. Drop an audio file on a pad to load it.",
                               "A triangle oscillator reset on each hit and shaped near a sine. Hard and punchy.",
                               "A bridged-T resonator struck by the trigger. New hits add to the ringing. Deep and round." };
        auto b = std::make_unique<juce::TextButton>(names[i]);
        b->onClick = [this, i] { setMachine(i); rebuildMachineView(); rebuildKnobs(); resized(); repaint(); };
        b->setTooltip(tips[i]);
        addAndMakeVisible(*b);
        machineButtons[size_t(i)] = std::move(b);
    }
    machineBox.setTooltip("Pick what this track plays: its own drum voices, a sample, the Bass or FM Synth, or any other drum's voice");
    machineBox.onChange = [this] {
        const int m = machineBox.getSelectedId() - 1;
        if (m < 0 || m == currentMachine()) return;
        setMachine(m); rebuildMachineView(); rebuildKnobs(); resized(); repaint();
    };
    addChildComponent(machineBox);

    const char* tabNames[NumPages] = { "Sound", "Filter & FX", "LFO", "Delay", "Reverb", "Gated", "Chorus", "Comp / Duck", "Tape", "Circuit", "Arp", "Limiter", "EQ", "EQ" };
    for (int i = 0; i < NumPages; ++i) {
        std::unique_ptr<juce::TextButton> b;
        if (i == PageLfo) {   // drag it onto a knob to send the LFO there
            auto d = std::make_unique<ui::DragTab>(tabNames[i]);
            d->onDragMove = [this](juce::Point<int> pt) { lfoDragMove(pt); };
            d->onDragEnd = [this](juce::Point<int> pt) { lfoDragEnd(pt); };
            b = std::move(d);
        } else b = std::make_unique<juce::TextButton>(tabNames[i]);
        b->setClickingTogglesState(false);
        b->onClick = [this, i] { setKnobPage(i); };
        b->setTooltip(i == PageArp ? "Arpeggiator" : i == PageLfo ? "This track's two LFOs. Drag this tab onto a knob to send the LFO the page shows there."
                      : i == PageEq ? "This track's EQ" : i == PageMasterEq ? "Master EQ, on the whole mix before the compressor"
                      : i < PageDelay ? "Track page" : "Kit page, shared by every track");
        addAndMakeVisible(*b);
        pageTabs[size_t(i)] = std::move(b);
    }
    knobPage = juce::jlimit(0, NumPages - 1, int(proc.apvts.state.getProperty("uiKnobPage", 0)));
    dragChip.setText("LFO", juce::dontSendNotification);
    dragChip.setJustificationType(juce::Justification::centred);
    dragChip.setFont(uiFont(12.f, true));
    dragChip.setInterceptsMouseClicks(false, false);
    addChildComponent(dragChip);

    addAndMakeVisible(display);
    addAndMakeVisible(meters);
    // every parameter, with a short name for the display
    for (auto* prm : proc.getParameters()) {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*>(prm);
        if (!rp) continue;
        const auto id = rp->getParameterID();
        juce::String group = "MASTER", name = rp->getName(64).toUpperCase();
        bool found = false;
        int wslot = -1, windex = -1;
        for (size_t si = 0; si < drums::kitSlots().size(); ++si) {
            const auto& slot = drums::kitSlots()[si];
            for (size_t pi = 0; pi < slot.params.size(); ++pi)
                if (!found && DrumSynthProcessor::paramId(slot, slot.params[pi]) == id) {
                    group = DrumSynthProcessor::paramLabel(int(si)).toUpperCase();
                    name = (id.contains("_lfo2_") ? "LFO 2 " : id.contains("_lfo_") ? "LFO 1 " : "") + juce::String(slot.params[pi].name).toUpperCase();
                    found = true; wslot = int(si); windex = int(pi);
                }
            if (!found && DrumSynthProcessor::machineId(slot) == id) { group = DrumSynthProcessor::paramLabel(int(si)).toUpperCase(); name = "MACHINE"; found = true; }
            if (!found)   // the track's EQ (v0.26)
                for (const auto& spec : drums::eqParams())
                    if (!found && DrumSynthProcessor::arpId(slot, spec) == id) {
                        group = DrumSynthProcessor::paramLabel(int(si)).toUpperCase(); name = "EQ " + juce::String(spec.name).toUpperCase(); found = true;
                    }
            if (!found)   // the arp's and the keyboard machines' settings
                for (const auto* list : { &drums::arpParams(), &drums::bassParams() })
                    for (const auto& spec : *list)
                        if (!found && DrumSynthProcessor::arpId(slot, spec) == id) {
                            group = DrumSynthProcessor::paramLabel(int(si)).toUpperCase();
                            const juce::String sid(spec.id);
                            name = (sid.startsWith("arp_") ? "ARP " : sid.startsWith("fm_") ? "FM " : sid.startsWith("poly_") ? "POLY " : sid.startsWith("wave_") ? "WAVE " : "BASS ")
                                   + juce::String(spec.name).toUpperCase();
                            found = true;
                        }
        }
        if (!found)
            for (const auto& spec : drums::fxParams())
                if (spec.id == id.toStdString()) {
                    group = id.startsWith("meq") ? "MASTER EQ" : id.startsWith("dly") ? "DELAY" : id.startsWith("rev") ? "REVERB" : id.startsWith("cho") ? "CHORUS"
                          : id.startsWith("cmp") ? "COMPRESSOR" : id.startsWith("duck") ? "DUCK" : id.startsWith("lim") ? "LIMITER"
                          : id.startsWith("gate") ? "GATED" : id.startsWith("tape") ? "TAPE" : "CIRCUIT";
                    name = juce::String(spec.name).toUpperCase();
                }
        watched.push_back({ rp, group, name, rp->getValue(), wslot, windex });
    }

    shownPattern = currentPattern();
    const int saved = proc.apvts.state.getProperty("uiSelected", 0);
    selectTrack(juce::jlimit(0, int(slots.size()) - 1, saved));
    refreshTrackStates();

    // resizable, keeping its shape; the size is remembered with the project
    setResizable(true, true);
    if (auto* c = getConstrainer()) {
        c->setFixedAspectRatio(double(kWidth) / double(kHeight));
        c->setSizeLimits(int(kWidth * 0.75), int(kHeight * 0.75), kWidth * 2, kHeight * 2);
    }
    const float scale = juce::jlimit(0.75f, 2.f, float(double(proc.apvts.state.getProperty("uiScale", 1.0))));
    setSize(juce::roundToInt(kWidth * scale), juce::roundToInt(kHeight * scale));

    // what each button does, by colour (v0.34): see Role in PluginEditor.h
    for (auto* b : { &songButton, &keysButton, &gridButton, &performButton, &generateButton, &browserButton, &mixerButton })
        setRole(*b, Role::Open);
    for (auto* b : { &playButton, &fillButton }) setRole(*b, Role::Go);
    for (auto* b : { &clearPatternButton, &clearTrackButton, &clearLocksButton }) setRole(*b, Role::Danger);
    startTimerHz(30);
}

DrumSynthEditor::~DrumSynthEditor()
{
    stopTimer();
    knobs.clear();
    setLookAndFeel(nullptr);
}

// ---- data helpers -----------------------------------------------------------
void DrumSynthEditor::editTrack(const std::function<void(seq::Track&)>& fn, const juce::String& name, bool merge)
{
    const int pat = currentPattern(), t = selectedTrack;
    proc.history().editPattern(pat, name, [&](seq::State& s) { fn(s.patterns[pat].tracks[t]); }, merge);
    for (auto& b : stepButtons) b->repaint();
}

void DrumSynthEditor::editPattern(const std::function<void(seq::Pattern&)>& fn, const juce::String& name, bool merge)
{
    const int pat = currentPattern();
    proc.history().editPattern(pat, name, [&](seq::State& s) { fn(s.patterns[pat]); }, merge);
    for (auto& b : stepButtons) b->repaint();
}

void DrumSynthEditor::editSelected(const std::function<void(seq::Step&)>& fn, const juce::String& name)
{
    if (selection.empty()) return;
    editTrack([&](seq::Track& T) { for (int i : selection) fn(T.steps[i]); }, name, true);
}

void DrumSynthEditor::closePanels(juce::Component* except)
{
    if (browser && browser.get() != except && browser->isVisible()) showBrowser(false);
    if (generator && generator.get() != except && generator->isVisible()) showGenerator(false);
    if (songPanel && songPanel.get() != except && songPanel->isVisible()) showSong(false);
    if (gridPanel && gridPanel.get() != except && gridPanel->isVisible()) showGrid(false);
    if (performPanel && performPanel.get() != except && performPanel->isVisible()) showPerform(false);
    if (keysPanel && keysPanel.get() != except && keysPanel->isVisible()) showKeys(false);
}

void DrumSynthEditor::showKeys(bool show)
{
    if (show) { closePanels(keysPanel.get()); keysPanel->refresh(); keysPanel->toFront(true); recCursor = juce::jmin(recCursor, track().length - 1); }
    keysPanel->setVisible(show);
    proc.setKeyEntry(show);
    entryHeld.clear(); chordStep = -1;
    styleToggle(keysButton, show);
    for (auto& b : stepButtons) b->repaint();
    grabKeyboardFocus();   // the computer's keys play the keyboard while it's open
}

int DrumSynthEditor::noteTarget() const
{
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int m = currentMachine();
    if (m < 0 || m >= int(def.machines.size())) return 0;
    const auto type = def.machines[size_t(m)].type;
    if (drums::isKeysType(type)) return 1;
    if (type == drums::CoreType::Sample) return 2;
    return 0;
}

int DrumSynthEditor::stepNote(const seq::Step& s) const
{
    const int target = noteTarget();
    if (target == 0 || !s.isOn()) return -1;
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int idx = target == 1 ? 0 : drums::SampleCore::Tune;
    const auto* sp = drums::machineSpec(def, currentMachine(), idx);
    if (sp == nullptr) return -1;
    const float norm = drums::isLocked(s.locks[size_t(idx)]) ? s.locks[size_t(idx)]
                     : proc.apvts.getRawParameterValue(DrumSynthProcessor::paramId(def, def.params[size_t(idx)]))->load();
    const float real = drums::machineToReal(*sp, norm);
    return target == 1 ? juce::roundToInt(real) : proc.samples().root(selectedTrack) + juce::roundToInt(real);   // a sample: from its root (v0.32)
}

bool DrumSynthEditor::chordTrack() const
{
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int m = currentMachine();
    return m >= 0 && m < int(def.machines.size()) && drums::isPolyType(def.machines[size_t(m)].type);
}

std::vector<int> DrumSynthEditor::stepNotes(const seq::Step& s) const
{
    const int root = stepNote(s);
    if (root < 0) return {};
    std::vector<int> notes { root };
    if (chordTrack())   // a chord's notes only play on the FM Synth
        for (int c = 0; c < seq::MaxChordNotes; ++c) if (s.chord[c] != 0) notes.push_back(root + s.chord[c]);
    std::sort(notes.begin(), notes.end());
    return notes;
}

void DrumSynthEditor::writeNote(int step, int note, float vel, bool tie, const juce::String& name, bool merge)
{
    writeChord(step, { note }, vel, tie, name, merge);
}

// Put notes on a step: the lowest becomes the step's own note (its Note lock,
// or Tune on a Sample machine) and the rest its chord, on the FM Synth (up to six).
void DrumSynthEditor::writeChord(int step, std::vector<int> notes, float vel, bool tie, const juce::String& name, bool merge)
{
    const int target = noteTarget();
    if (target == 0 || step < 0 || step >= track().length || notes.empty()) return;
    std::sort(notes.begin(), notes.end());
    notes.erase(std::unique(notes.begin(), notes.end()), notes.end());
    if (!chordTrack()) notes.resize(1);
    notes.resize(std::min<size_t>(notes.size(), size_t(1 + seq::MaxChordNotes)));
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int idx = target == 1 ? 0 : drums::SampleCore::Tune;
    const auto* sp = drums::machineSpec(def, currentMachine(), idx);
    if (sp == nullptr) return;
    const int base = target == 1 ? 0 : proc.samples().root(selectedTrack);   // a sample's notes are Tune from its root (v0.32)
    const int root = juce::jlimit(int(sp->min) + base, int(sp->max) + base, notes[0]);
    const float norm = drums::machineToNorm(*sp, float(root - base));
    std::array<int8_t, seq::MaxChordNotes> chord {};
    for (size_t i = 1; i < notes.size(); ++i) chord[i - 1] = int8_t(juce::jlimit(1, 96, notes[i] - root));
    editTrack([=](seq::Track& T) {
        auto& s = T.steps[size_t(step)];
        if (!s.isOn()) { s.resetTrig(); s.on = 1; }
        if (vel > 0.f) s.vel = uint8_t(juce::jlimit(1, 127, juce::roundToInt(vel * 127.f)));
        s.setTie(tie);
        s.locks[size_t(idx)] = norm;
        for (int c = 0; c < seq::MaxChordNotes; ++c) s.chord[c] = chord[size_t(c)];
    }, name, merge);
    lastEntered = notes[0];
    lastChord = notes;
    if (keysPanel) keysPanel->repaint();
}

void DrumSynthEditor::addNote(int step, int note, float vel, const juce::String& name, bool merge)
{
    const auto& st = track().steps[size_t(step)];
    auto notes = stepNotes(st);
    notes.push_back(note);
    writeChord(step, notes, vel, st.isOn() && st.tie(), name, merge);
}

void DrumSynthEditor::removeNote(int step, int note)
{
    const auto& st = track().steps[size_t(step)];
    auto notes = stepNotes(st);
    notes.erase(std::remove(notes.begin(), notes.end(), note), notes.end());
    if (notes.empty()) editTrack([step](seq::Track& T) { T.steps[size_t(step)].resetTrig(); }, "Remove note");
    else writeChord(step, notes, 0.f, st.tie(), "Remove note");
}

void DrumSynthEditor::moveCursor(int step)
{
    const int len = juce::jmax(1, int(track().length));
    recCursor = ((step % len) + len) % len;
    if (recCursor / 16 != page) { page = recCursor / 16; followButton.setToggleState(false, juce::dontSendNotification); refreshTrackControls(); }
    for (auto& b : stepButtons) b->repaint();
    if (keysPanel) keysPanel->repaint();
}

// A key to put into the steps, by the Notes panel's mode. livePos: where the
// track's playhead was when the key came, in steps (below -100: stopped, or
// not known, so read it now). On the FM Synth, keys played together (or
// with add, a Shift-click) go on one step as a chord.
void DrumSynthEditor::enterNote(int note, float vel, float livePos, bool add)
{
    const bool together = (!entryHeld.empty() || add) && chordTrack() && chordStep >= 0;
    entryHeld.push_back(note);
    if (!keysOpen() || noteTarget() == 0) return;
    const auto m = ui::Melody::get(proc);
    if (m.inKey) note = drums::snapToScale(note, m.root, m.scale);
    const int len = juce::jmax(1, int(track().length));
    if (m.mode == ui::Melody::Hold) {
        std::vector<int> targets;
        if (heldStep >= 0) targets = { heldStep };
        else if (!selection.empty()) targets = selection;
        else if (laneTarget >= 0 && laneTarget < len) targets = { laneTarget };
        for (int st : targets) {
            if (together) addNote(st, note, vel, "Chord");
            else writeNote(st, note, vel, false, "Note");
        }
        chordStep = targets.empty() ? -1 : targets.front();
    } else if (m.mode == ui::Melody::Step) {
        if (together) addNote(chordStep, note, vel, "Step record");
        else { chordStep = recCursor; writeNote(recCursor, note, vel, false, "Step record"); moveCursor(recCursor + 1); }
    } else {
        if (together) { addNote(chordStep, note, vel, "Live record", true); return; }
        if (livePos < -100.f) livePos = proc.sequencer().playPos[size_t(selectedTrack)].load();
        if (livePos < 0.f && livePos > -100.f) livePos += float(len);   // just before the loop's start
        if (livePos < 0.f || proc.transportState() == DrumSynthProcessor::Stopped) { chordStep = -1; return; }   // stopped: just play
        const int st = juce::roundToInt(livePos) % len;
        writeNote(st, note, vel, false, "Live record", true);
        chordStep = st;
        liveStep = st; liveTrack = selectedTrack; liveStartPos = livePos;
    }
    for (auto& b : stepButtons) b->repaint();
}

void DrumSynthEditor::enterNoteUp(int note, float livePos)
{
    const auto it = std::find(entryHeld.begin(), entryHeld.end(), note);
    if (it != entryHeld.end()) entryHeld.erase(it);
    if (!entryHeld.empty() || liveStep < 0) return;
    // the last key of a live-recorded note or chord let go: its length goes on the step
    const int st = liveStep;
    const bool same = liveTrack == selectedTrack;
    liveStep = -1;
    if (!same || !keysOpen() || ui::Melody::get(proc).mode != ui::Melody::Live || proc.transportState() == DrumSynthProcessor::Stopped) return;
    const int len = juce::jmax(1, int(track().length));
    if (livePos < -100.f) livePos = proc.sequencer().playPos[size_t(selectedTrack)].load();
    if (livePos < 0.f && livePos > -100.f) livePos += float(len);
    if (livePos < 0.f || st >= len) return;
    float held = livePos - liveStartPos;            // how long it was really held
    while (held <= 0.f) held += float(len);
    float dur = livePos - float(st);                // from its step to where it was let go
    while (dur <= 0.f) dur += float(len);
    writeHeldLength(st, held < 0.75f ? held : dur);   // (a short tap ahead of its step is still a short note)
}

void DrumSynthEditor::writeHeldLength(int st, float steps)
{
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int m = currentMachine();
    const int hk = drums::holdKnob(def.machines[size_t(m)].type);
    const auto* sp = hk >= 0 ? drums::machineSpec(def, m, hk) : nullptr;
    if (sp == nullptr) return;
    const int len = juce::jmax(1, int(track().length));
    steps = juce::jlimit(0.25f, float(len), std::round(steps * 4.f) / 4.f);
    const float most = sp->max;   // one trig holds for up to this many steps (16)
    const auto spec = *sp;
    editTrack([=](seq::Track& T) {
        auto& first = T.steps[size_t(st)];
        if (!first.isOn()) return;
        first.locks[size_t(hk)] = drums::machineToNorm(spec, juce::jmin(steps, most));
        float left = steps - most;
        for (int k = 1; left > 0.01f && k * int(most) < len; ++k, left -= most) {   // longer: tied trigs carry it on
            auto& s = T.steps[size_t((st + k * int(most)) % len)];
            s = first;
            s.setTie(true);
            s.micro = 0; s.cond = 0;
            s.locks[size_t(hk)] = drums::machineToNorm(spec, juce::jmin(left, most));
        }
    }, "Live record", true);
    if (keysPanel) keysPanel->repaint();
}

void DrumSynthEditor::uiKey(int note, bool down)
{
    const auto m = ui::Melody::get(proc);
    if (m.inKey) note = drums::snapToScale(note, m.root, m.scale);
    proc.uiKey(selectedTrack, note, 0.8f, down);
    if (down) enterNote(note, 0.f, -1000.f); else enterNoteUp(note);
}

ui::KeysView DrumSynthEditor::keysView() const
{
    ui::KeysView v;
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int m = currentMachine();
    v.notes = noteTarget() != 0;
    v.chords = chordTrack();
    v.track = proc.trackName(selectedTrack);
    v.machine = m >= 0 && m < int(def.machines.size()) ? juce::String(def.machines[size_t(m)].name) : juce::String();
    v.length = track().length;
    v.page = page;
    const int idx = noteTarget() == 2 ? drums::SampleCore::Tune : 0;
    const int hk = m >= 0 && m < int(def.machines.size()) ? drums::holdKnob(def.machines[size_t(m)].type) : -1;
    const auto* holdSpec = hk >= 0 ? drums::machineSpec(def, m, hk) : nullptr;
    for (int c = 0; c < 16; ++c) {
        const auto& s = track().steps[size_t(page * 16 + c)];
        v.note[size_t(c)] = page * 16 + c < v.length ? stepNote(s) : -1;
        if (v.note[size_t(c)] >= 0) v.chord[size_t(c)] = stepNotes(s);
        v.tie[size_t(c)] = s.isOn() && s.tie();
        v.locked[size_t(c)] = s.isOn() && drums::isLocked(s.locks[size_t(idx)]);
        if (holdSpec != nullptr && s.isOn() && drums::isLocked(s.locks[size_t(hk)])) v.hold[size_t(c)] = drums::machineToReal(*holdSpec, s.locks[size_t(hk)]);
    }
    auto col = [&](int step) { return step >= 0 && step / 16 == page ? step % 16 : -1; };
    v.cursor = col(recCursor);
    v.target = col(heldStep >= 0 ? heldStep : (selection.empty() ? laneTarget : selection.front()));
    v.playing = proc.transportState() != DrumSynthProcessor::Stopped ? col(proc.sequencer().playhead[size_t(selectedTrack)].load()) : -1;
    return v;
}

void DrumSynthEditor::showGrid(bool show)
{
    if (show) { closePanels(gridPanel.get()); gridPanel->setPage(page); gridPanel->setSelected(selectedTrack); gridPanel->toFront(true); }
    gridPanel->setVisible(show);
    styleToggle(gridButton, show);
    if (!show) grabKeyboardFocus();
}

void DrumSynthEditor::showPerform(bool show)
{
    if (show) { closePanels(performPanel.get()); performPanel->toFront(true); }
    performPanel->setVisible(show);
    styleToggle(performButton, show);
    if (!show) grabKeyboardFocus();
}

void DrumSynthEditor::showGenerator(bool show)
{
    if (show) { closePanels(generator.get()); generator->setTrack(selectedTrack); generator->toFront(true); }
    generator->setVisible(show);
    styleToggle(generateButton, show);
    if (!show) grabKeyboardFocus();
}

void DrumSynthEditor::showSong(bool show)
{
    if (show) { closePanels(songPanel.get()); songPanel->refresh(); songPanel->toFront(true); }
    songPanel->setVisible(show);
    styleToggle(songButton, show || proc.sequencer().song().enabled);
    if (!show) grabKeyboardFocus();
}

void DrumSynthEditor::showBrowser(bool show)
{
    if (show) { closePanels(browser.get()); browser->setSlot(selectedTrack); browser->toFront(true); }
    browser->setVisible(show);
    styleToggle(browserButton, show);
    if (!show) grabKeyboardFocus();
}

void DrumSynthEditor::doUndo(bool redo)
{
    auto& h = proc.history();
    const auto what = redo ? h.redoName() : h.undoName();
    if (redo ? !h.canRedo() : !h.canUndo()) return;
    if (redo) h.redo(); else h.undo();
    showValue(redo ? "REDO" : "UNDO", what.toUpperCase(), "");
    refreshAfterUndo();
}

void DrumSynthEditor::afterProjectChange()
{
    selection.clear();
    refreshAfterUndo();
    if (browser && browser->isVisible()) showBrowser(false);
    refreshProjectName();
    showValue("PROJECT", proc.projectName().toUpperCase(), proc.projectFile() == juce::File() ? "New" : "Opened");
    repaint();
}

void DrumSynthEditor::refreshProjectName()
{
    shownChanged = proc.projectChanged();
    const auto text = proc.projectName() + (shownChanged ? "*" : "");
    if (projectLabel.getText() != text) projectLabel.setText(text, juce::dontSendNotification);
    projectLabel.setColour(juce::Label::textColourId, Colours::dim);
    projectLabel.setTooltip(proc.projectFile() == juce::File() ? juce::String("Not saved yet")
                            : proc.projectFile().getFullPathName() + (shownChanged ? "\nChanged since it was saved" : ""));
}

void DrumSynthEditor::refreshAfterUndo()
{
    if (songPanel && songPanel->isVisible()) songPanel->refresh();
    if (generator && generator->isVisible()) generator->syncEuclid();
    if (keysPanel) keysPanel->refresh();
    selection.erase(std::remove_if(selection.begin(), selection.end(), [this](int i) { return !track().steps[size_t(i)].isOn(); }), selection.end());
    rebuildMachineView();
    rebuildKnobs();
    refreshPatternControls();
    refreshTrackControls();
    refreshStepEditor();
    refreshTrackStates();
    resized();
    repaint();
}

bool DrumSynthEditor::keyPressed(const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (key == juce::KeyPress::spaceKey && !mods.isAnyModifierKeyDown()) { if (playButton.onClick) playButton.onClick(); return true; }
    if (key == juce::KeyPress::escapeKey && mixerOpen()) { showMixer(false); return true; }
    if (key == juce::KeyPress::escapeKey && ((browser && browser->isVisible()) || (generator && generator->isVisible())
                                             || (songPanel && songPanel->isVisible()) || keysOpen())) { closePanels(); return true; }
    if (mods.isCommandDown() && (key.getKeyCode() == 'Z' || key.getKeyCode() == 'z')) { doUndo(mods.isShiftDown()); return true; }
    if (mods.isCommandDown() && (key.getKeyCode() == 'Y' || key.getKeyCode() == 'y')) { doUndo(true); return true; }
    if (mods.isCommandDown() && (key.getKeyCode() == 'S' || key.getKeyCode() == 's')) {
        if (mods.isShiftDown()) projects::saveAs(proc, [this](bool) { refreshProjectName(); });
        else projects::save(proc, [this](bool) { refreshProjectName(); });
        return true;
    }
    if (mods.isCommandDown() && (key.getKeyCode() == 'O' || key.getKeyCode() == 'o')) { projects::open(proc, [this] { afterProjectChange(); }); return true; }
    if (keysOpen() && !mods.isCommandDown() && !mods.isAltDown() && !mods.isCtrlDown()) {   // the Notes panel's keyboard
        const auto c = juce::CharacterFunctions::toUpperCase(key.getTextCharacter());
        if (c == 'Z' || c == 'X') {
            auto m = ui::Melody::get(proc);
            m.octave = juce::jlimit(0, 6, m.octave + (c == 'X' ? 1 : -1));
            m.put(proc); keysPanel->refresh();
            return true;
        }
        if (c != 0 && juce::String("AWSEDFTGYHUJKOLP;'").containsChar(c)) return true;   // played in keyStateChanged
    }
    return false;
}

// The computer's keys play the Notes panel's keyboard: A is C, W is C#, and
// so on up to ' (F an octave up), as on most software keyboards.
bool DrumSynthEditor::keyStateChanged(bool)
{
    if (!keysOpen()) {
        for (auto& n : qwertyNote) if (n >= 0) { uiKey(n, false); n = -1; }
        return false;
    }
    if (dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr) return false;
    static const char* keys = "AWSEDFTGYHUJKOLP;'";
    const int base = ui::Melody::get(proc).keyboardBase();
    bool used = false;
    for (int k = 0; keys[k] != 0; ++k) {
        const int code = keys[k];
        const bool down = juce::KeyPress::isKeyCurrentlyDown(code)
                       || (code >= 'A' && code <= 'Z' && juce::KeyPress::isKeyCurrentlyDown(code + 32));
        auto& held = qwertyNote[size_t(k)];
        if (down && held < 0) {
            held = base + k;
            keysPanel->setKeyLit(held, true);
            uiKey(held, true);
            used = true;
        } else if (!down && held >= 0) {
            keysPanel->setKeyLit(held, false);
            uiKey(held, false);
            held = -1;
            used = true;
        }
    }
    return used;
}

// Any click in the window gives it the keyboard (for the space bar and undo),
// unless you're typing into a text box.
void DrumSynthEditor::mouseDown(const juce::MouseEvent& e)
{
    if (dynamic_cast<juce::TextEditor*>(e.eventComponent) == nullptr
        && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) == nullptr)
        grabKeyboardFocus();
}

ui::StepView DrumSynthEditor::stepView(int column) const
{
    StepView v;
    const int idx = page * 16 + column;
    const auto& T = track();
    const auto& s = T.steps[idx];
    v.number = idx + 1;
    v.inRange = idx < T.length;
    v.on = v.inRange && s.isOn();
    v.vel = s.vel / 127.f;
    v.locks = v.on && s.hasLocks();
    v.retrig = v.on && s.retrig;
    v.accent = v.on && s.accent();
    if (v.on && s.cond > 0 && s.cond < seq::conditions().size()) v.cond = seq::conditions()[s.cond].label;
    v.selected = std::find(selection.begin(), selection.end(), idx) != selection.end();
    v.glow = stepGlow[size_t(column)];
    v.bright = ledBright;
    v.playing = proc.transportState() != DrumSynthProcessor::Stopped
             && proc.sequencer().playhead[size_t(selectedTrack)].load() == idx;
    if (v.on) {   // the note, on a track that plays notes
        const int n = stepNote(s);
        if (n >= 0 && (keysOpen() || drums::isLocked(s.locks[noteTarget() == 2 ? drums::SampleCore::Tune : 0]))) {
            v.note = drums::chordName(stepNotes(s));
            v.tie = s.tie();
        }
    }
    return v;
}

// ---- selection --------------------------------------------------------------
void DrumSynthEditor::selectTrack(int t)
{
    selectedTrack = t;
    if (browser && browser->isVisible()) browser->setSlot(t);
    if (generator && generator->isVisible()) generator->setTrack(t);
    if (gridPanel) gridPanel->setSelected(t);
    shownGroup = shownName = shownValue = {};
    shownGraph = -1.f;
    lastPlayhead = -1;
    proc.apvts.state.setProperty("uiSelected", t, nullptr);
    proc.setMidiSelected(t);
    heldStep = laneTarget = -1; lastEntered = -1; lastChord.clear(); chordStep = -1; entryHeld.clear();
    recCursor = juce::jmin(recCursor, track().length - 1);
    for (int i = 0; i < int(pads.size()); ++i) pads[size_t(i)]->setSelected(i == t);
    selection.clear();
    if (page * 16 >= track().length) page = 0;
    rebuildMachineView();
    rebuildKnobs();
    refreshPatternControls();
    refreshTrackControls();
    refreshStepEditor();
    resized();
    repaint();
}

void DrumSynthEditor::setSelection(std::vector<int> steps)
{
    std::sort(steps.begin(), steps.end());
    selection = std::move(steps);
    if (!selection.empty() && (sharedPage() || knobPage == PageArp || knobPage == PageEq)) { setKnobPage(PageSound); }   // shared effects, the arp and the EQ can't be locked
    if (machineView) machineView->setLocked(!selection.empty());
    rebuildKnobs();
    refreshStepEditor();
    resized();
    repaint();
}

bool DrumSynthEditor::arpAvailable() const
{
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int m = currentMachine();
    return m >= 0 && m < int(def.machines.size()) && drums::isKeysType(def.machines[size_t(m)].type);
}

void DrumSynthEditor::showMixer(bool show)
{
    if (!mixerPanel || show == mixerOpen()) return;
    if (show) { closePanels(); mixerPanel->tick(); }
    mixerPanel->setVisible(show);
    if (show) mixerPanel->toFront(false);
    styleToggle(mixerButton, show);
    master.setVisible(!show);   // (the mixer has its own master fader)
    // the kit's pages live in the mixer, the track's pages outside it
    setKnobPage(show ? (isKitPage(knobPage) ? knobPage : lastKitPage) : (isKitPage(knobPage) ? lastTrackPage : knobPage));
}

void DrumSynthEditor::setKnobPage(int p)
{
    p = juce::jlimit(0, NumPages - 1, p);
    if (mixerPanel && isKitPage(p) != mixerOpen()) { showMixer(isKitPage(p)); if (knobPage == p) return; }   // a kit page opens the mixer, a track page closes it
    knobPage = p;
    if (knobPage == PageArp && !arpAvailable()) knobPage = PageSound;
    if (isKitPage(knobPage)) lastKitPage = knobPage; else lastTrackPage = knobPage;
    proc.apvts.state.setProperty("uiKnobPage", knobPage, nullptr);
    if (machineView) machineView->setVisible(knobPage == PageSound);
    rebuildKnobs();
    resized();
    repaint();
}

void DrumSynthEditor::rebuildKnobs()
{
    lfoPanel.reset();   // (they point at the knobs' sliders)
    arpPanel.reset();
    eqCurve.reset();
    dropTarget = nullptr;
    knobs.clear();
    knobBreaks.clear();
    for (int i = 0; i < NumPages; ++i) {
        // the track's pages in amber, the kit's shared pages in blue
        auto& t = *pageTabs[size_t(i)];
        const bool kitTab = isKitPage(i);
        const auto c = kitTab ? Colours::kit : i == PageLfo ? Colours::mod : Colours::accent;
        const bool on = i == knobPage;
        t.setColour(juce::TextButton::buttonColourId, on ? c : Colours::padBg.interpolatedWith(c, Colours::skin == 1 ? 0.16f : 0.13f));
        t.setColour(juce::TextButton::textColourOffId, on ? (kitTab ? Colours::onKit : Colours::onAccent)
                                                          : c.interpolatedWith(Colours::text, Colours::skin == 1 ? 0.25f : 0.35f));
    }

    newUnitButton.setVisible(knobPage == PageCircuit);
    pageTabs[size_t(PageArp)]->setVisible(arpAvailable() && !mixerOpen());
    if (knobPage == PageArp && !arpAvailable()) knobPage = PageSound;   // the track left the Bass
    if (knobPage == PageArp) {
        // the arpeggiator: the track's settings (not lockable)
        // (v0.22: drawn by the arp panel; the knobs, hidden, carry the values)
        const auto& def = drums::kitSlots()[size_t(selectedTrack)];
        std::array<ui::Ctl, ui::ArpPanel::NumWhich> ctls;
        for (const auto& spec : drums::arpParams()) {
            auto k = std::make_unique<ui::Knob>(spec.name);
            const auto id = DrumSynthProcessor::arpId(def, spec);
            k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, id, k->slider);
            k->slider.setDoubleClickReturnValue(true, spec.def);
            k->prm = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(id));
            addChildComponent(*k);
            if (knobs.size() < ctls.size()) ctls[knobs.size()] = k->ctl();
            knobBreaks.push_back(false);
            knobs.push_back(std::move(k));
        }
        arpPanel = std::make_unique<ui::ArpPanel>(proc, selectedTrack, ctls);
        arpPanel->poly = drums::isPolyType(def.machines[size_t(currentMachine())].type);
        arpPanel->onShow = [this, name = proc.trackName(selectedTrack).toUpperCase()](const juce::String& n, const juce::String& v) { showValue(name + " ARP", n.toUpperCase(), v); };
        addAndMakeVisible(*arpPanel);
        arpPanel->setTransform(juce::AffineTransform::scale(uiScale));
        arpPanel->setBounds(knobArea.reduced(14, 0).withTrimmedTop(58).withTrimmedBottom(8));
        return;
    }
    if (knobPage == PageEq) {
        // the track's EQ (v0.26): plain knobs, not lockable, with the curve underneath
        const auto& def = drums::kitSlots()[size_t(selectedTrack)];
        std::vector<juce::RangedAudioParameter*> prms;
        for (const auto& spec : drums::eqParams()) {
            auto k = std::make_unique<ui::Knob>(spec.name);
            const auto id = DrumSynthProcessor::arpId(def, spec);
            k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, id, k->slider);
            k->slider.setDoubleClickReturnValue(true, spec.def);
            k->prm = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(id));
            prms.push_back(k->prm);
            addAndMakeVisible(*k);
            knobBreaks.push_back(spec.id == "eq_mid_gain" || spec.id == "eq_hi_gain");
            knobs.push_back(std::move(k));
        }
        eqCurve = std::make_unique<ui::EqCurve>(prms, false, proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0);
        addAndMakeVisible(*eqCurve);
        return;
    }
    if (sharedPage()) {
        // shared effects: plain knobs attached to the effect parameters
        const char* prefix[] = { "dly_", "rev_", "gate_", "cho_", "cmp_", "tape_", "hw_", "-", "lim_", "-", "meq_" };   // ("-": Arp and EQ, track pages)
        const auto& fx = drums::fxParams();
        std::vector<const drums::ParamSpec*> page;
        for (const auto& spec : fx) {
            const bool mine = spec.id.rfind(prefix[knobPage - PageDelay], 0) == 0
                           || (knobPage == PageDynamics && spec.id.rfind("duck_", 0) == 0);
            if (mine) page.push_back(&spec);
        }
        // a choice with a few options (the reverb's Type, the chorus's Mode) comes first, as buttons
        auto isChips = [](const drums::ParamSpec* sp) { return sp->unit == drums::Unit::Choice && sp->choices.size() >= 2 && sp->choices.size() <= 6; };
        std::stable_partition(page.begin(), page.end(), isChips);
        // and Level last (v0.23's new knobs were added after it)
        std::stable_partition(page.begin(), page.end(), [](const drums::ParamSpec* sp) { return sp->id.size() < 6 || sp->id.compare(sp->id.size() - 6, 6, "_level") != 0; });
        page.erase(std::remove_if(page.begin(), page.end(), [](const drums::ParamSpec* sp) { return sp->id == "lim_target"; }), page.end());   // (in the meter)
        for (const auto* sp : page) {
            const auto& spec = *sp;
            auto k = std::make_unique<ui::Knob>(spec.name);
            k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, spec.id, k->slider);
            k->slider.setDoubleClickReturnValue(true, spec.def);
            k->slider.getProperties().set("mode", 3);
            k->prm = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(spec.id));
            if (isChips(sp)) {
                juce::StringArray names;
                for (const auto& n : spec.choices) names.add(n);
                const float lo = spec.min;
                k->chips = std::make_unique<ui::ChoiceChips>(k->slider, k->prm, names,
                    [lo](double v) { return int(std::lround(v - double(lo))); }, [lo](int i) { return double(lo) + double(i); });
                k->slider.setVisible(false);
                k->addAndMakeVisible(*k->chips);
            }
            addAndMakeVisible(*k);
            knobBreaks.push_back(spec.id == "meq_lo_gain" || spec.id == "meq_m1_gain" || spec.id == "meq_m2_gain" || spec.id == "meq_hi_gain"
                                 || spec.id == "duck_amount" || spec.id == "lim_gain" || spec.id == "cmp_threshold" || spec.id == "tape_bump" || spec.id == "tape_mix"
                                 || spec.id == "rev_decay" || spec.id == "rev_char" || spec.id == "rev_level"
                                 || spec.id == "dly_time" || spec.id == "dly_char" || spec.id == "dly_level"
                                 || spec.id == "cho_rate" || spec.id == "cho_level");
            knobs.push_back(std::move(k));
        }
        if (knobPage == PageMasterEq) {
            std::vector<juce::RangedAudioParameter*> prms;
            for (const auto& kn : knobs) prms.push_back(kn->prm);
            eqCurve = std::make_unique<ui::EqCurve>(prms, true, proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0);
            addAndMakeVisible(*eqCurve);
        }
        updateFxLabels();
        return;
    }

    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int np = int(def.params.size());
    const int firstCommon = np - drums::NumCommon;
    const int splitAt = firstCommon + drums::NumSoundPageCommon;   // Sound page | Filter & FX page
    const int lfoAt = firstCommon + drums::FirstLfoCommon;          // Filter & FX page | LFO page
    const int machine = currentMachine();
    std::vector<int> indices;
    if (knobPage == PageSound) {
        const int n = int(def.machines[size_t(machine)].params.size());   // this machine's knobs
        for (int i = 0; i < n; ++i) indices.push_back(i);
        for (int i = firstCommon; i < splitAt; ++i) indices.push_back(i);
    } else {
        const int gateAt = firstCommon + drums::SendGate;
        if (knobPage == PageFx) {
            const int tapeAt = firstCommon + drums::Tape;
            for (int i = splitAt; i < lfoAt; ++i) {
                indices.push_back(i);
                if (i == firstCommon + drums::SampleRate) indices.push_back(tapeAt);   // with the other colour knobs
                if (i == firstCommon + drums::SendChorus) indices.push_back(gateAt);
            }
        } else {   // the LFO page: the shown LFO's knobs, in drums::LfoKnob's order
            for (int k : drums::lfoKnobParams()[size_t(lfoShown)]) indices.push_back(firstCommon + k);
        }
    }
    const bool lockMode = !selection.empty();
    const seq::Step* first = lockMode ? &track().steps[selection.front()] : nullptr;

    for (int ii : indices) {
        const size_t i = size_t(ii);
        const auto& spec = def.params[i];
        const auto id = DrumSynthProcessor::paramId(def, spec);
        const juce::String label = drums::knobName(def, machine, ii);
        auto k = std::make_unique<ui::Knob>(label);
        k->paramIndex = ii;
        k->prm = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(id));
        if (!lockMode) {
            k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, id, k->slider);
            k->slider.setDoubleClickReturnValue(true, spec.def);
        } else {
            // Parameter-lock mode: the knob edits a lock on the selected steps,
            // not the sound itself.
            auto* prm = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(id));
            const auto& r = prm->getNormalisableRange();
            k->slider.setNormalisableRange({ double(r.start), double(r.end), double(r.interval), double(r.skew) });
            k->slider.textFromValueFunction = [prm](double v) { return prm->getText(prm->convertTo0to1(float(v)), 32); };
            k->slider.valueFromTextFunction = [](const juce::String& t) { return t.getDoubleValue(); };
            const float base = proc.apvts.getRawParameterValue(id)->load();
            const bool locked = drums::isLocked(first->locks[i]);
            k->slider.setValue(locked ? first->locks[i] : base, juce::dontSendNotification);
            k->slider.getProperties().set("mode", locked ? 2 : 1);
            auto* kp = k.get();
            k->slider.onValueChange = [this, kp, i, label, &def, prm] {
                const float v = float(kp->slider.getValue());
                editSelected([i, v](seq::Step& st) { st.locks[i] = v; });
                showValue(proc.trackName(selectedTrack).toUpperCase() + " LOCK", label.toUpperCase(), prm->getText(prm->convertTo0to1(v), 32));
                kp->slider.getProperties().set("mode", 2);
                kp->slider.repaint();
            };
            k->slider.onDoubleClickReset = [this, kp, i, base] {
                editSelected([i](seq::Step& st) { st.locks[i] = drums::kUnlocked; });
                kp->slider.setValue(base, juce::dontSendNotification);
                kp->slider.getProperties().set("mode", 1);
                kp->slider.repaint();
            };
            k->slider.updateText();
        }
        // slice mode: Start, End and Loop pick slices, so say which
        if (knobPage == PageSound && drums::isSampleMachine(def, machine) && ii >= drums::SampleCore::Start && ii <= drums::SampleCore::Loop) {
            const auto info = proc.samples().info(selectedTrack);
            const auto smp = proc.samples().sample(selectedTrack);
            if (SampleBank::snaps(info.slicing) && smp && !info.slicing.points.empty()) {
                const auto pts = info.slicing.points;
                const double n = smp->frames;
                k->slider.textFromValueFunction = [pts, n, ii](double v) {
                    if (ii == drums::SampleCore::Loop && v <= 0.0025) return juce::String("Off");
                    const double f = v * n - (ii == drums::SampleCore::End ? 1.0 : 0.0);
                    int s = 0; while (s + 1 < int(pts.size()) && pts[size_t(s + 1)] <= f + 0.5) ++s;
                    return "Slice " + juce::String(s + 1);
                };
                k->slider.updateText();
            }
        }
        // a choice with a few options: chips instead of a knob (Filter type, a machine's Model)
        if (knobPage != PageLfo) {
            const drums::ParamSpec* cs = ii < drums::NumMachineParams ? drums::machineSpec(def, machine, ii) : &spec;
            if (cs != nullptr && cs->unit == drums::Unit::Choice && cs->choices.size() >= 2 && cs->choices.size() <= 6) {
                juce::StringArray names;
                for (const auto& n : cs->choices) names.add(n);
                const drums::ParamSpec csCopy = *cs;
                std::function<int(double)> toIndex;
                std::function<double(int)> toValue;
                if (ii < drums::NumMachineParams) {
                    toIndex = [csCopy](double v) { return int(std::lround(drums::machineToReal(csCopy, float(v)) - csCopy.min)); };
                    toValue = [csCopy](int i) { return double(drums::machineToNorm(csCopy, csCopy.min + float(i))); };
                } else {
                    toIndex = [csCopy](double v) { return int(std::lround(v - double(csCopy.min))); };
                    toValue = [csCopy](int i) { return double(csCopy.min) + double(i); };
                }
                k->chips = std::make_unique<ui::ChoiceChips>(k->slider, k->prm, names, toIndex, toValue);
                k->slider.setVisible(false);
                k->addAndMakeVisible(*k->chips);
            }
        }
        if (knobPage == PageLfo) addChildComponent(*k);   // drawn by the LFO panel
        else addAndMakeVisible(*k);
        knobBreaks.push_back(knobPage != PageLfo && (ii == firstCommon || ii == firstCommon + drums::Bits || ii == firstCommon + drums::SendDelay));
        knobs.push_back(std::move(k));
    }
    if (knobPage == PageLfo && knobs.size() == size_t(ui::LfoPanel::NumWhich)) {
        std::array<ui::Ctl, ui::LfoPanel::NumWhich> ctls;
        for (size_t i = 0; i < ctls.size(); ++i) ctls[i] = knobs[i]->ctl();
        // what it can move, by the names the knobs have on this machine
        const auto& kp = drums::lfoKnobParams();
        juce::StringArray dests;
        const auto& destSpec = def.params[size_t(firstCommon + kp[size_t(lfoShown)][drums::LkDest1])];
        for (int i = 0; i < int(destSpec.choices.size()); ++i) {
            const int t = drums::lfoTarget(lfoShown, float(i));
            dests.add(t == drums::LfoTargetNone ? juce::String("Nothing") : t == drums::LfoTargetSpeed ? juce::String("LFO 1 Speed")
                      : t == drums::LfoTargetDepth ? juce::String("LFO 1 Depth") : juce::String(drums::knobName(def, machine, t)));
        }
        std::array<bool, 2> active {};
        for (int l = 0; l < 2; ++l)
            for (int r = 0; r < drums::kLfoRoutes; ++r)
                if (lfoParam(kp[size_t(l)][size_t(drums::LkDest1 + 2 * r)]) > 0.5f && std::abs(lfoParam(kp[size_t(l)][size_t(drums::LkDepth1 + 2 * r)])) > 1e-3f) active[size_t(l)] = true;
        juce::String note;
        if (lfoShown == 0) {   // LFO 2 pushing this one
            bool speed = false, depth = false;
            for (int r = 0; r < drums::kLfoRoutes; ++r) {
                const int t = drums::lfoTarget(1, lfoParam(kp[1][size_t(drums::LkDest1 + 2 * r)]));
                if (std::abs(lfoParam(kp[1][size_t(drums::LkDepth1 + 2 * r)])) <= 1e-3f) continue;
                speed |= t == drums::LfoTargetSpeed; depth |= t == drums::LfoTargetDepth;
            }
            if (speed || depth) note = juce::String("LFO 2 moves its ") + (speed && depth ? "speed and depth" : speed ? "speed" : "depth");
        }
        lfoPanel = std::make_unique<ui::LfoPanel>(proc, selectedTrack, lfoShown, ctls, dests, active, note);
        lfoPanel->onShow = [this, name = proc.trackName(selectedTrack).toUpperCase(), lockMode, l = lfoShown](const juce::String& n, const juce::String& v) {
            showValue(name + (lockMode ? " LFO " + juce::String(l + 1) + " LOCK" : " LFO " + juce::String(l + 1)), n.toUpperCase(), v); };
        lfoPanel->onPickLfo = [this](int l) { lfoShown = l; rebuildKnobs(); };
        addAndMakeVisible(*lfoPanel);
        lfoPanel->setTransform(juce::AffineTransform::scale(uiScale));
        lfoPanel->setBounds(knobArea.reduced(14, 0).withTrimmedTop(58).withTrimmedBottom(8));
    }
}

// The delay's Character knob is named for its type; the chorus's knobs that
// its mode doesn't use are dimmed.
void DrumSynthEditor::updateFxLabels()
{
    const int type = juce::jlimit(0, 2, int(std::lround(proc.apvts.getRawParameterValue("dly_type")->load())));
    const int mode = int(std::lround(proc.apvts.getRawParameterValue("cho_mode")->load()));
    static const char* charNames[] = { "Age", "Wear", "Grit" };
    for (auto& k : knobs) {
        if (k->prm == nullptr) continue;
        const auto id = k->prm->paramID;
        if (id == "dly_char" && k->label.getText() != charNames[type]) { k->label.setText(charNames[type], juce::dontSendNotification); repaint(); }
        float alpha = 1.f;
        if ((id == "cho_rate" || id == "cho_depth") && mode >= 1 && mode <= 3) alpha = 0.35f;   // I, II and I+II have their own
        if (id == "cho_hiss" && mode == 0) alpha = 0.35f;                                      // Clean has no hiss
        if (k->getAlpha() != alpha) k->setAlpha(alpha);
    }
}

// ---- the LFO: drag its tab onto a knob, and rings on the knobs it moves --------
bool DrumSynthEditor::lfoAssignable(int ii) const
{
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int firstCommon = int(def.params.size()) - drums::NumCommon;
    if (ii < 0 || ii >= firstCommon + drums::FirstLfoCommon || ii == firstCommon + drums::Drift) return false;
    return ii >= firstCommon || !drums::knobName(def, currentMachine(), ii).empty();
}

float DrumSynthEditor::lfoParam(int which) const
{
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const size_t i = def.params.size() - drums::NumCommon + size_t(which);
    if (!selection.empty()) {
        const auto& st = track().steps[size_t(selection.front())];
        if (drums::isLocked(st.locks[i])) return st.locks[i];
    }
    return proc.apvts.getRawParameterValue(DrumSynthProcessor::paramId(def, def.params[i]))->load();
}

void DrumSynthEditor::setLfoParam(int which, float real)
{
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const size_t i = def.params.size() - drums::NumCommon + size_t(which);
    if (!selection.empty()) { editSelected([i, real](seq::Step& st) { st.locks[i] = real; }, "LFO lock"); return; }
    auto* prm = dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(DrumSynthProcessor::paramId(def, def.params[i])));
    prm->beginChangeGesture();
    prm->setValueNotifyingHost(prm->convertTo0to1(real));
    prm->endChangeGesture();
}

ui::Knob* DrumSynthEditor::lfoTargetAt(juce::Point<int> screen) const
{
    for (const auto& k : knobs)
        if (k->isVisible() && lfoAssignable(k->paramIndex)
            && k->getLocalBounds().toFloat().contains(k->getLocalPoint(nullptr, screen.toFloat())))
            return k.get();
    return nullptr;
}

void DrumSynthEditor::lfoDragMove(juce::Point<int> screen)
{
    const auto p = getLocalPoint(nullptr, screen.toFloat()) / uiScale;
    dragChip.setColour(juce::Label::backgroundColourId, Colours::mod);
    dragChip.setColour(juce::Label::textColourId, Colours::onAccent);
    dragChip.setTransform(juce::AffineTransform::scale(uiScale));
    dragChip.setBounds(juce::roundToInt(p.x) + 10, juce::roundToInt(p.y) + 8, 42, 20);
    dragChip.setVisible(true);
    dragChip.toFront(false);
    auto* t = (knobPage == PageSound || knobPage == PageFx) ? lfoTargetAt(screen) : nullptr;
    if (t != dropTarget) {
        if (dropTarget) { dropTarget->slider.getProperties().remove("dropHover"); dropTarget->repaint(); dropTarget->slider.repaint(); }
        dropTarget = t;
        if (t) { t->slider.getProperties().set("dropHover", true); t->repaint(); t->slider.repaint(); }
    }
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    showValue(proc.trackName(selectedTrack).toUpperCase() + " LFO " + juce::String(lfoShown + 1), "DROP ON A KNOB",
              t ? juce::String(drums::knobName(def, currentMachine(), t->paramIndex)) : juce::String("Sound or Filter & FX page"));
}

void DrumSynthEditor::lfoDragEnd(juce::Point<int> screen)
{
    lfoDragMove(screen);
    dragChip.setVisible(false);
    auto* t = dropTarget;
    if (dropTarget) { dropTarget->slider.getProperties().remove("dropHover"); dropTarget->repaint(); dropTarget->slider.repaint(); dropTarget = nullptr; }
    if (t == nullptr) return;
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    // the shown LFO: a knob it already moves stays as it is; otherwise the first free row, or the last
    const auto kp = drums::lfoKnobParams()[size_t(lfoShown)];
    const float choice = float(t->paramIndex + 1 + (lfoShown == 1 ? drums::kLfo2Extra : 0));
    int row = -1;
    for (int r = 0; r < drums::kLfoRoutes && row < 0; ++r)
        if (std::abs(lfoParam(kp[size_t(drums::LkDest1 + 2 * r)]) - choice) < 0.5f) row = r;
    const bool already = row >= 0;
    for (int r = 0; r < drums::kLfoRoutes && row < 0; ++r)
        if (lfoParam(kp[size_t(drums::LkDest1 + 2 * r)]) < 0.5f) row = r;
    if (row < 0) row = drums::kLfoRoutes - 1;
    if (!already) {
        UndoHistory::Group group(proc.history(), "LFO destination");
        setLfoParam(kp[size_t(drums::LkDest1 + 2 * row)], choice);
        if (std::abs(lfoParam(kp[size_t(drums::LkDepth1 + 2 * row)])) < 0.01f) setLfoParam(kp[size_t(drums::LkDepth1 + 2 * row)], 0.5f);   // so it moves at once
    }
    showValue(proc.trackName(selectedTrack).toUpperCase() + " LFO " + juce::String(lfoShown + 1), "DESTINATION " + juce::String(row + 1),
              juce::String(drums::knobName(def, currentMachine(), t->paramIndex)));
    updateModRings();
}

void DrumSynthEditor::updateModRings()
{
    if (knobPage != PageSound && knobPage != PageFx) return;
    // every route of both LFOs: a knob two of them move shows them together
    const auto& kp = drums::lfoKnobParams();
    struct R { int target; float depth, now; };
    std::array<R, 2 * drums::kLfoRoutes> routes {};
    int nr = 0;
    for (int l = 0; l < 2; ++l)
        for (int r = 0; r < drums::kLfoRoutes; ++r) {
            const int t = drums::lfoTarget(l, lfoParam(kp[size_t(l)][size_t(drums::LkDest1 + 2 * r)]));
            if (t < 0) continue;
            const float depth = lfoParam(kp[size_t(l)][size_t(drums::LkDepth1 + 2 * r)]);
            routes[size_t(nr++)] = { t, depth, 0.5f * depth * proc.lfoOutput(selectedTrack, l) };
        }
    for (auto& k : knobs) {
        auto& props = k->slider.getProperties();
        float d = 0.f, now = 0.f;
        for (int i = 0; i < nr; ++i)
            if (k->paramIndex >= 0 && routes[size_t(i)].target == k->paramIndex) { d += routes[size_t(i)].depth; now += routes[size_t(i)].now; }
        d = juce::jlimit(-1.f, 1.f, d);
        const float shownD = float(props.getWithDefault("modDepth", 0.f)), shownNow = float(props.getWithDefault("modNow", 0.f));
        if (std::abs(d - shownD) < 1e-4f && (d == 0.f || std::abs(now - shownNow) < 0.002f)) continue;
        props.set("modDepth", d);
        props.set("modNow", now);
        k->slider.repaint();
    }
}

// ---- machines ------------------------------------------------------------------
int DrumSynthEditor::currentMachine() const
{
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int m = int(std::lround(proc.apvts.getRawParameterValue(DrumSynthProcessor::machineId(def))->load()));
    return juce::jlimit(0, int(def.machines.size()) - 1, m);
}

// The Bass's Ladder / OTA switch: the other model, carrying over the knobs both
// share (Note, Wave, Cutoff, Resonance, Contour/Env, Decay, Glide), so the line
// plays on. Knob 3 (Detune or Sub) is each model's own.
void DrumSynthEditor::switchBassModel(int t)
{
    const auto& def = drums::kitSlots()[size_t(t)];
    const int from = juce::jlimit(0, int(def.machines.size()) - 1, int(std::lround(proc.apvts.getRawParameterValue(DrumSynthProcessor::machineId(def))->load())));
    const int to = drums::otherBassModel(def, from);
    if (to < 0) return;
    UndoHistory::Group group(proc.history(), "Bass model");
    std::array<float, drums::NumMachineParams> shared {};
    for (int i = 0; i < drums::NumMachineParams; ++i)
        shared[size_t(i)] = proc.apvts.getParameter(DrumSynthProcessor::paramId(def, def.params[size_t(i)]))->getValue();
    setMachine(to, t);
    for (int i = 0; i < drums::NumMachineParams; ++i) {
        if (i == drums::BassCore::Detune) continue;
        auto* p = proc.apvts.getParameter(DrumSynthProcessor::paramId(def, def.params[size_t(i)]));
        p->beginChangeGesture(); p->setValueNotifyingHost(shared[size_t(i)]); p->endChangeGesture();
    }
    rebuildMachineView(); rebuildKnobs(); resized(); repaint();
}

void DrumSynthEditor::setMachine(int m, int t, bool fresh)
{
    if (t < 0) t = selectedTrack;
    UndoHistory::Group group(proc.history(), "Machine");
    const auto& def = drums::kitSlots()[size_t(t)];
    auto* mp = proc.apvts.getParameter(DrumSynthProcessor::machineId(def));
    const int old = juce::jlimit(0, int(def.machines.size()) - 1, int(std::lround(mp->convertFrom0to1(mp->getValue()))));
    if (m == old) return;
    proc.storeMachineKnobs(t, old);   // so coming back finds them as they were
    mp->beginChangeGesture();
    mp->setValueNotifyingHost(mp->convertTo0to1(float(m)));
    mp->endChangeGesture();
    proc.syncMachines();
    // the knobs as this machine was last left on this track, or its defaults the first time
    std::array<float, drums::NumMachineParams> saved {};
    const bool have = !fresh && proc.recallMachineKnobs(t, m, saved);
    for (int i = 0; i < drums::NumMachineParams; ++i)
        if (const auto* sp = drums::machineSpec(def, m, i)) {
            auto* p = proc.apvts.getParameter(DrumSynthProcessor::paramId(def, def.params[size_t(i)]));
            p->beginChangeGesture();
            p->setValueNotifyingHost(have ? saved[size_t(i)] : drums::machineToNorm(*sp, sp->def));
            p->endChangeGesture();
        }
}

// One trig per slice, each locked to its slice, at the slice's place in the
// loop (micro timing keeps each hit's exact feel).
void DrumSynthEditor::slicesToSteps(int t)
{
    const auto info = proc.samples().info(t);
    const auto smp = proc.samples().sample(t);
    if (!smp || info.slicing.points.empty()) return;
    const auto pts = info.slicing.points;
    const double n = smp->frames;
    const int beats = juce::jlimit(1, 16, info.slicing.beats);
    const int len = beats * 4;
    int written = 0;
    if (t == selectedTrack && !selection.empty()) setSelection({});
    proc.history().editPattern(proc.sequencer().current.load(), "Slices to steps", [&](seq::State& st) {
        auto& T = st.patterns[size_t(proc.sequencer().current.load())].tracks[size_t(t)];
        for (auto& s : T.steps) s.resetTrig();
        T.length = uint8_t(len);
        T.scale = seq::kScale1x;
        seq::fitPatternLength(st.patterns[size_t(proc.sequencer().current.load())], t);
        for (size_t k = 0; k < pts.size(); ++k) {
            const double at = double(pts[k]) / n * len;            // in steps
            const int step = int(std::lround(at));
            if (step < 0 || step >= len || T.steps[size_t(step)].isOn()) continue;
            auto& s = T.steps[size_t(step)];
            s.on = 1; s.vel = 100;
            s.micro = int8_t(juce::jlimit(-23, 23, int(std::lround((at - step) * 24.0))));
            const double end = k + 1 < pts.size() ? double(pts[k + 1]) : n;
            s.locks[drums::SampleCore::Start] = float((double(pts[k]) + 1.0) / n);
            s.locks[drums::SampleCore::End] = float(end / n);
            s.locks[drums::SampleCore::Loop] = 0.f;
            ++written;
        }
    });
    refreshAfterUndo();
    showValue(proc.trackName(t).toUpperCase(), "SLICES TO STEPS", juce::String(written) + " TRIGS");
}

// Loads a file into a track and, once it has loaded, puts the track on its
// Sample machine and selects it.
void DrumSynthEditor::loadSample(int t, const juce::File& file)
{
    juce::Component::SafePointer<DrumSynthEditor> safe(this);
    const auto name = proc.trackName(t);
    proc.samples().loadAsync(t, file, [safe, t, file, name](bool ok) {
        if (safe == nullptr) return;
        if (ok) {
            safe->setMachine(drums::sampleMachineIndex(drums::kitSlots()[size_t(t)]), t, true);   // a new file: markers start at full length
            safe->selectTrack(t);
        }
        safe->updateDisplay();   // take in the knob changes first, so the message stays on the display
        safe->showValue(name.toUpperCase(), ok ? "LOADED" : "CAN'T READ", file.getFileNameWithoutExtension());
        safe->shownGraph = -1.f;
    });
}

int DrumSynthEditor::padAt(int x, int y) const
{
    for (size_t i = 0; i < pads.size(); ++i)
        if (pads[i]->getBounds().contains(x, y)) return int(i);
    return -1;
}

bool DrumSynthEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files) if (SampleBank::isAudioFile(f)) return true;
    return false;
}

void DrumSynthEditor::fileDragMove(const juce::StringArray&, int x, int y)
{
    const int hit = padAt(juce::roundToInt(float(x) / uiScale), juce::roundToInt(float(y) / uiScale));
    for (size_t i = 0; i < pads.size(); ++i) pads[i]->setDropHover(int(i) == hit);
}

void DrumSynthEditor::fileDragExit(const juce::StringArray&)
{
    for (auto& p : pads) p->setDropHover(false);
}

void DrumSynthEditor::filesDropped(const juce::StringArray& files, int x, int y)
{
    fileDragExit(files);
    const int t = padAt(juce::roundToInt(float(x) / uiScale), juce::roundToInt(float(y) / uiScale));
    if (t < 0) return;
    for (const auto& f : files)
        if (SampleBank::isAudioFile(f)) { loadSample(t, juce::File(f)); return; }
}

void DrumSynthEditor::rebuildMachineView()
{
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    const int m = currentMachine();
    shownMachine = m;
    {   // the menu: the track's own machines, Sample, the keyboard machines, then every drum's voices
        if (machineBoxTrack != selectedTrack) {
            machineBox.clear(juce::dontSendNotification);
            if (!def.utility) {
                machineBox.addSectionHeading(juce::String(def.name));
                for (size_t i = 0; i < def.machines.size(); ++i)
                    if (def.machines[i].origin.empty() && def.machines[i].type != drums::CoreType::Sample && !drums::isKeysType(def.machines[i].type))
                        machineBox.addItem(juce::String(def.machines[i].name), int(i) + 1);
                machineBox.addSectionHeading("Sample and keys");
            }
            machineBox.addItem("Sample", drums::sampleMachineIndex(def) + 1);
            if (const int b = drums::bassMachineIndex(def); b >= 0) machineBox.addItem("Bass: Ladder", b + 1);
            if (const int b = drums::bassOtaMachineIndex(def); b >= 0) machineBox.addItem("Bass: OTA", b + 1);
            if (const int b = drums::fmSynthMachineIndex(def); b >= 0) machineBox.addItem("FM Synth", b + 1);
            if (const int b = drums::polyMachineIndex(def); b >= 0) machineBox.addItem("Poly", b + 1);
            if (const int b = drums::waveMachineIndex(def); b >= 0) machineBox.addItem("Wave", b + 1);
            for (const char* group : { "Analog ", "FM ", "Tri ", "Bridge " }) {
                machineBox.addSectionHeading(juce::String(group).trim());
                for (size_t i = 0; i < def.machines.size(); ++i)
                    if (juce::String(def.machines[i].name).startsWith(group))
                        machineBox.addItem(juce::String(def.machines[i].name).fromFirstOccurrenceOf(" ", false, false), int(i) + 1);
            }
            machineBoxTrack = selectedTrack;
        }
        machineBox.setSelectedId(m + 1, juce::dontSendNotification);
        machineBox.setText(def.machines[size_t(m)].name, juce::dontSendNotification);
    }
    for (int i = 0; i < int(machineButtons.size()); ++i) {
        auto& b = *machineButtons[size_t(i)];
        b.setColour(juce::TextButton::buttonColourId, i == m ? Colours::accent : Colours::padBg);
        b.setColour(juce::TextButton::textColourOffId, i == m ? Colours::onAccent : Colours::text);
    }
    if (drums::isSampleMachine(def, m)) {
        auto v = std::make_unique<ui::SampleView>(proc, selectedTrack);
        v->onLoad = [this, t = selectedTrack](const juce::File& f) { loadSample(t, f); };
        v->onSlicingChanged = [this] { rebuildKnobs(); resized(); repaint(); };
        v->onToSteps = [this, t = selectedTrack] { slicesToSteps(t); };
        v->onClear = [this, t = selectedTrack] {
            const auto name = proc.samples().info(t).name;
            proc.samples().clear(t);
            showValue(proc.trackName(t).toUpperCase(), "CLEARED", name);
        };
        machineView = std::move(v);
    }
    else if (drums::isBassType(def.machines[size_t(m)].type)) {
        auto v = std::make_unique<ui::FmView>(proc, selectedTrack);
        v->onModel = [this, t = selectedTrack] { switchBassModel(t); };
        machineView = std::move(v);
    }
    else if (drums::isFmMachine(def, m) || def.machines[size_t(m)].type == drums::CoreType::FmSynth || def.machines[size_t(m)].type == drums::CoreType::Poly
             || def.machines[size_t(m)].type == drums::CoreType::Wave)
        machineView = std::make_unique<ui::FmView>(proc, selectedTrack);
    else if (const auto ty = def.machines[size_t(m)].type; ty == drums::CoreType::Body || ty == drums::CoreType::Tom || ty == drums::CoreType::KickTri)
        machineView = std::make_unique<ui::EnvelopeView>(proc, selectedTrack);
    else machineView = std::make_unique<ui::ScopeView>(proc, selectedTrack);
    addChildComponent(*machineView);
    // while trigs are selected the view's drags write locks, like the knobs do
    machineView->readLock = [this](int i) {
        if (selection.empty()) return drums::kUnlocked;
        return track().steps[size_t(selection.front())].locks[size_t(i)];
    };
    machineView->writeLock = [this](int i, float v) {
        editSelected([i, v](seq::Step& st) { st.locks[size_t(i)] = v; });
        for (auto& k : knobs)
            if (k->paramIndex == i) {
                k->slider.setValue(v, juce::dontSendNotification);
                k->slider.getProperties().set("mode", 2);
                k->slider.repaint();
                if (k->prm != nullptr)
                    showValue(proc.trackName(selectedTrack).toUpperCase() + " LOCK", k->label.getText().toUpperCase(), k->prm->getText(k->prm->convertTo0to1(v), 32));
            }
        if (machineView) machineView->repaint();
    };
    machineView->setLocked(!selection.empty());
    machineView->setVisible(knobPage == PageSound);
    machineView->setBounds(machineViewArea);
    machineView->refresh();
}

void DrumSynthEditor::refreshPatternControls()
{
    swingBar.setValue(pattern().swing, juce::dontSendNotification);
    patternLengthBar.setValue(pattern().length, juce::dontSendNotification);
}

void DrumSynthEditor::refreshTrackControls()
{
    const auto& T = track();
    trackLengthBar.setValue(T.length, juce::dontSendNotification);
    scaleBox.setSelectedId(T.scale + 1, juce::dontSendNotification);
    const int pages = (T.length + 15) / 16;
    if (page >= pages) page = pages - 1;
    for (int i = 0; i < 4; ++i) {
        pageButtons[size_t(i)]->setEnabled(i < pages);
        pageButtons[size_t(i)]->setToggleState(i == page, juce::dontSendNotification);
    }
    refreshStepCopyButtons();
    for (auto& b : stepButtons) b->repaint();
}

// ---- 16 steps at a time (v0.34) ---------------------------------------------
static juce::String pageName(int p) { return juce::String(p * 16 + 1) + "-" + juce::String(p * 16 + 16); }

void DrumSynthEditor::copySteps()
{
    auto c = std::make_unique<std::array<seq::Step, 16>>();
    const auto& T = track();
    for (int i = 0; i < 16; ++i)   // (steps past the track's end are copied empty: they aren't heard)
        if (page * 16 + i < T.length) (*c)[size_t(i)] = T.steps[size_t(page * 16 + i)];
    proc.stepClipboard = std::move(c);
    showValue("COPIED", "STEPS", pageName(page));
    refreshStepCopyButtons();
}

void DrumSynthEditor::pasteSteps(int toPage, const juce::String& name)
{
    if (!proc.stepClipboard || toPage < 0 || toPage > 3) return;
    const auto steps = *proc.stepClipboard;
    const int t = selectedTrack;
    editPattern([&steps, toPage, t](seq::Pattern& P) {
        auto& T = P.tracks[t];
        // the track grows to take them; anything left past its old end is cleared, so only what you see plays
        for (int i = T.length; i < toPage * 16; ++i) T.steps[size_t(i)].resetTrig();
        for (int i = 0; i < 16; ++i) T.steps[size_t(toPage * 16 + i)] = steps[size_t(i)];
        T.length = uint8_t(std::max(int(T.length), (toPage + 1) * 16));
        seq::fitPatternLength(P, t);
    }, name);
    setSelection({});
    refreshPatternControls(); refreshTrackControls();
    if (keysPanel) keysPanel->repaint();
}

void DrumSynthEditor::copyStepsToNext()
{
    if (page >= 3) return;
    const int to = page + 1;
    auto keep = std::move(proc.stepClipboard);   // (the clipboard isn't changed by this)
    copySteps();
    pasteSteps(to, "Copy to " + pageName(to));
    proc.stepClipboard = std::move(keep);
    page = to;
    followButton.setToggleState(false, juce::dontSendNotification);   // stay on the copy, as a page button does
    refreshTrackControls();
    showValue("COPIED TO", "STEPS", pageName(to));
}

void DrumSynthEditor::refreshStepCopyButtons()
{
    const bool show = selection.empty();
    copyStepsButton.setButtonText("Copy " + pageName(page));
    pasteStepsButton.setButtonText("Paste onto " + pageName(page));
    nextStepsButton.setButtonText(page < 3 ? "Copy to " + pageName(page + 1) : juce::String("Copy to next 16"));
    copyStepsButton.setVisible(show);
    pasteStepsButton.setVisible(show);
    nextStepsButton.setVisible(show);
    pasteStepsButton.setEnabled(proc.stepClipboard != nullptr);
    nextStepsButton.setEnabled(page < 3);
}

void DrumSynthEditor::refreshStepEditor()
{
    const bool show = !selection.empty();
    refreshStepCopyButtons();
    for (juce::Component* c : std::initializer_list<juce::Component*> { &velBar, &microBar, &condBox, &retrigButton, &rateBox,
                                                                          &retrigLenBar, &fadeBar, &clearLocksButton, &doneButton, &accentButton })
        c->setVisible(show);
    if (!show) return;
    const auto& s = track().steps[selection.front()];
    velBar.setValue(s.vel, juce::dontSendNotification);
    accentButton.setToggleState(s.accent(), juce::dontSendNotification);
    microBar.setValue(s.micro, juce::dontSendNotification);
    condBox.setSelectedId(s.cond + 1, juce::dontSendNotification);
    retrigButton.setToggleState(s.retrig != 0, juce::dontSendNotification);
    rateBox.setSelectedId(s.retrigRate + 1, juce::dontSendNotification);
    retrigLenBar.setValue(s.retrigLen, juce::dontSendNotification);
    fadeBar.setValue(s.retrigFade, juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &rateBox, &retrigLenBar, &fadeBar })
        c->setEnabled(s.retrig != 0);
}

void DrumSynthEditor::showValue(const juce::String& group, const juce::String& name, const juce::String& value)
{
    shownGroup = group; shownName = name; shownValue = value;
}

void DrumSynthEditor::updateDisplay()
{
    // whichever parameter moved most recently (from a knob, the DAW or automation)
    for (auto& w : watched) {
        const float v = w.p->getValue();
        if (v == w.last) continue;
        w.last = v;
        juce::String name = w.name;
        if (w.slot >= 0 && w.index < drums::NumMachineParams) {   // machine knob: its current machine's name
            const auto& d = drums::kitSlots()[size_t(w.slot)];
            const int m = int(std::lround(proc.apvts.getRawParameterValue(DrumSynthProcessor::machineId(d))->load()));
            name = juce::String(drums::knobName(d, m, w.index)).toUpperCase();
        }
        const auto text = w.p->getCurrentValueAsText();
        showValue(w.group, name, text);
        shownGraph = (text.endsWith(" ms") || text.endsWith(" s")) && !text.containsChar('/') ? w.p->getValue() : -1.f;
    }
    const int t = proc.transportState();
    const int q = proc.sequencer().queued.load();
    juce::String tr = "PTN " + juce::String(shownPattern + 1).paddedLeft('0', 2)
                    + (q >= 0 ? ">" + juce::String(q + 1).paddedLeft('0', 2) : juce::String())
                    + (t == DrumSynthProcessor::Host ? "  DAW" : t == DrumSynthProcessor::Internal ? "  PLAY" : "  STOP");
    juce::String tl = shownGroup.isNotEmpty() ? shownGroup : proc.trackName(selectedTrack).toUpperCase();
    // a key arriving over MIDI shows for a moment, so you can see the keyboard is getting through
    if (const int keys = proc.midiKeyCount(); keys != shownMidiKeys) { shownMidiKeys = keys; midiShownAt = juce::Time::getMillisecondCounter(); }
    const bool keyNow = midiShownAt != 0 && juce::Time::getMillisecondCounter() - midiShownAt < 700u;
    juce::String bl = shownName.isNotEmpty() ? shownName + " " + shownValue
                    : keyNow ? "MIDI IN " + juce::MidiMessage::getMidiNoteName(proc.midiLastKey(), true, true, 3)
                    : proc.midiOmniOn() ? juce::String("MIDI ANY CH")
                    : "MIDI CH " + juce::String(DrumSynthProcessor::channelForSlot(selectedTrack));
    display.set(tl, tr, bl, juce::String(proc.currentTempo(), 1) + " BPM", ledBright, shownName.isNotEmpty() ? shownGraph : -1.f);
}

void DrumSynthEditor::refreshTrackStates()
{
    const auto& st = proc.sequencer().state();
    std::copy(std::begin(st.mutes), std::end(st.mutes), shownMutes.begin());
    for (int i = 0; i < int(pads.size()); ++i) {
        pads[size_t(i)]->setTrackState(st.muted(i), st.soloed(i), !st.audible(i));
        auto colour = [](juce::TextButton& b, bool on, juce::Colour c) {
            b.setColour(juce::TextButton::buttonColourId, on ? c : Colours::padBg);
            b.setColour(juce::TextButton::textColourOffId, on ? Colours::onAccent : Colours::dim);
        };
        colour(*muteButtons[size_t(i)], st.muted(i), Colours::dim.brighter(0.3f));
        colour(*soloButtons[size_t(i)], st.soloed(i), Colours::accent);
    }
}

// ---- the Limiter page's meter ----------------------------------------------
// Left: the last 5 s. The level going into the limiter (grey, from below), the
// ceiling across it, the gain reduction hanging from the top (amber), and the
// output's short-term loudness (a line) against the target. Right: the
// readings, big short-term first, then integrated, momentary, the highest
// true peak and the reduction now; the target and Reset along the bottom.
void DrumSynthEditor::paintLimiterMeter(juce::Graphics& g)
{
    auto area = meterArea.toFloat();
    auto readout = area.removeFromRight(170.f);
    area.removeFromRight(14.f);
    const auto graph = area;
    auto raw = [this](const char* id) { return proc.apvts.getRawParameterValue(id)->load(); };
    const bool on = raw("lim_on") > 0.5f;
    const float ceiling = raw("lim_ceiling");
    const int targetIdx = juce::jlimit(0, 2, juce::roundToInt(raw("lim_target")));
    const float target = targetIdx == 0 ? -14.f : targetIdx == 1 ? -9.f : -6.f;
    const auto L = proc.loudness();

    // the graph: dB from +6 (top) to -36 (bottom)
    g.setColour(Colours::well);
    g.fillRoundedRectangle(graph, 5.f);
    const float top = 6.f, bottom = -36.f;
    auto yOf = [&](float dbv) { return graph.getY() + 4.f + (graph.getHeight() - 8.f) * (top - juce::jlimit(bottom, top, dbv)) / (top - bottom); };
    g.setFont(uiFont(9.5f));
    for (float d : { 0.f, -12.f, -24.f }) {
        g.setColour(Colours::gridFaint);
        g.drawHorizontalLine(int(yOf(d)), graph.getX() + 26.f, graph.getRight() - 4.f);
        g.setColour(Colours::dim.withAlpha(0.6f));
        g.drawText(juce::String(int(d)), juce::Rectangle<float>(graph.getX() + 2.f, yOf(d) - 6.f, 22.f, 12.f), juce::Justification::centredRight);
    }
    const float x0 = graph.getX() + 28.f, w = graph.getRight() - 6.f - x0;
    auto xOf = [&](int k) { return x0 + w * float(k) / float(kHist - 1); };   // k = 0 oldest .. kHist-1 newest
    auto at = [&](const std::array<float, kHist>& a, int k) { return a[size_t((histPos + k) % kHist)]; };
    // the level going in
    juce::Path in;
    in.startNewSubPath(xOf(0), yOf(bottom));
    for (int k = 0; k < kHist; ++k) in.lineTo(xOf(k), yOf(at(histIn, k)));
    in.lineTo(xOf(kHist - 1), yOf(bottom));
    in.closeSubPath();
    g.setColour(Colours::text.withAlpha(on ? 0.16f : 0.07f));
    g.fillPath(in);
    // the gain reduction, hanging from the top (1 dB = the same height as on the level scale)
    if (on) {
        juce::Path gr;
        const float y0 = graph.getY() + 4.f, perDb = (graph.getHeight() - 8.f) / (top - bottom);
        gr.startNewSubPath(xOf(0), y0);
        for (int k = 0; k < kHist; ++k) gr.lineTo(xOf(k), y0 + perDb * juce::jlimit(0.f, 24.f, -at(histGr, k)));
        gr.lineTo(xOf(kHist - 1), y0);
        gr.closeSubPath();
        g.setColour(Colours::accent.withAlpha(0.75f));
        g.fillPath(gr);
    }
    // the ceiling and the target
    g.setColour(Colours::accent.withAlpha(on ? 0.9f : 0.35f));
    g.drawHorizontalLine(int(yOf(ceiling)), x0, graph.getRight() - 4.f);
    g.setColour(Colours::lock.withAlpha(0.55f));
    g.drawHorizontalLine(int(yOf(target)), x0, graph.getRight() - 4.f);
    g.setFont(uiFont(9.5f));
    g.setColour(Colours::accent.withAlpha(on ? 0.9f : 0.5f));
    g.drawText(on ? "Ceiling " + juce::String(ceiling, 1) : juce::String("Limiter off"), juce::Rectangle<float>(graph.getRight() - 110.f, yOf(ceiling) - 13.f, 104.f, 12.f), juce::Justification::centredRight);
    g.setColour(Colours::lock.withAlpha(0.8f));
    g.drawText("Target " + juce::String(int(target)) + " LUFS", juce::Rectangle<float>(graph.getRight() - 110.f, yOf(target) + 1.f, 104.f, 12.f), juce::Justification::centredRight);
    // the short-term loudness
    juce::Path st; bool started = false;
    for (int k = 0; k < kHist; ++k) {
        const float v = at(histSt, k);
        if (v < -100.f) { started = false; continue; }
        if (!started) { st.startNewSubPath(xOf(k), yOf(v)); started = true; } else st.lineTo(xOf(k), yOf(v));
    }
    g.setColour(Colours::lock);
    g.strokePath(st, juce::PathStrokeType(1.6f));

    // the readings
    auto text = [&](float v, int dp) { return v < -100.f ? juce::String("-") : juce::String(v, dp); };
    auto overTarget = [&](float v) { return v > -100.f && v > target + 0.05f; };
    auto r = readout;
    g.setColour(Colours::dim); g.setFont(uiFont(10.5f));
    g.drawText("Short-term", r.removeFromTop(14.f), juce::Justification::centredLeft);
    {
        auto big = r.removeFromTop(34.f);
        g.setColour(overTarget(L.shortTerm) ? Colours::accent : Colours::text);
        const auto bigFont = uiFont(28.f, true);
        g.setFont(bigFont);
        const auto num = text(L.shortTerm, 1);
        const float nw = juce::GlyphArrangement::getStringWidth(bigFont, num);
        g.drawText(num, big.removeFromLeft(nw + 6.f), juce::Justification::centredLeft);
        g.setColour(Colours::dim); g.setFont(uiFont(11.f));
        g.drawText("LUFS", big.withTrimmedBottom(6.f), juce::Justification::bottomLeft);
    }
    r.removeFromTop(4.f);
    auto line = [&](const juce::String& label, const juce::String& value, juce::Colour c) {
        auto row = r.removeFromTop(17.f);
        g.setColour(Colours::dim); g.setFont(uiFont(11.f));
        g.drawText(label, row, juce::Justification::centredLeft);
        g.setColour(c); g.setFont(uiFont(12.f, true));
        g.drawText(value, row, juce::Justification::centredRight);
    };
    line("Integrated", text(L.integrated, 1) + " LUFS", overTarget(L.integrated) ? Colours::accent : Colours::text);
    {   // momentary as a bar along the loudness scale
        auto row = r.removeFromTop(17.f);
        g.setColour(Colours::dim); g.setFont(uiFont(11.f));
        g.drawText("Momentary", row.removeFromLeft(70.f), juce::Justification::centredLeft);
        auto bar = row.reduced(0.f, 5.f);
        g.setColour(Colours::padBg); g.fillRoundedRectangle(bar, 2.f);
        const float f = juce::jlimit(0.f, 1.f, (L.momentary + 30.f) / 30.f);   // -30 .. 0 LUFS
        g.setColour(overTarget(L.momentary) ? Colours::accent : Colours::lock);
        g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * f), 2.f);
        const float tx = bar.getX() + bar.getWidth() * juce::jlimit(0.f, 1.f, (target + 30.f) / 30.f);
        g.setColour(Colours::text.withAlpha(0.7f)); g.drawVerticalLine(int(tx), bar.getY() - 2.f, bar.getBottom() + 2.f);
    }
    line("True peak max", text(L.truePeakMax, 1) + " dBTP", L.truePeakMax > ceiling + 0.05f && on ? Colours::accent : Colours::text);
    line("Reduction (1 s)", on ? juce::String(shownLimGr, 1) + " dB" : juce::String("off"), Colours::text);
    g.setColour(Colours::dim); g.setFont(uiFont(10.5f));
    g.drawText("Target (LUFS)", r.removeFromBottom(42.f).removeFromTop(14.f), juce::Justification::centredLeft);
    for (int i = 0; i < 3; ++i) {
        auto& b = targetButtons[size_t(i)];
        const bool sel = i == targetIdx;
        b.setColour(juce::TextButton::buttonColourId, sel ? Colours::lock : Colours::padBg);
        b.setColour(juce::TextButton::textColourOffId, sel ? Colours::onKit : Colours::text);
    }
}

// Double-clicking a pad names its track; an empty name goes back to the sound's.
void DrumSynthEditor::renameTrack(int t)
{
    auto* w = new juce::AlertWindow("Name track " + juce::String(t + 1),
                                    "Leave it empty to name the track after its sound.", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor("name", proc.customName(t));
    w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<DrumSynthEditor> safe(this);
    w->enterModalState(true, juce::ModalCallbackFunction::create([safe, w, t](int r) {
        if (r == 1 && safe != nullptr) {
            safe->proc.setCustomName(t, w->getTextEditorContents("name"));
            safe->pads[size_t(t)]->setLabel(safe->proc.trackName(t));
            safe->repaint();
        }
    }), true);
}

// ---- timer: playhead, pads, pattern buttons --------------------------------
void DrumSynthEditor::timerCallback()
{
    ++blink;
    if (blink % 30 == 0) refreshProjectName();   // the * after the name when something changed
    if (previewNote >= 0 && --previewTicks <= 0) { proc.uiKey(selectedTrack, previewNote, 0.f, false); previewNote = -1; }
    {   // MIDI keys on the selected track, for the Notes panel
        DrumSynthProcessor::KeyEntry e;
        while (proc.takeKeyEntry(e))
            if (e.slot == selectedTrack) { if (e.vel > 0.f) enterNote(e.note, e.vel, e.pos); else enterNoteUp(e.note, e.pos); }
    }
    if (keysOpen()) keysPanel->repaint();
    if (blink % 6 == 0) {   // track names follow their sounds (v0.27)
        for (int i = 0; i < int(pads.size()); ++i) pads[size_t(i)]->setLabel(proc.trackName(i));
        const auto n = proc.trackName(selectedTrack);
        if (n != shownTrackName) { shownTrackName = n; resized(); repaint(); }
    }
    const int transport = proc.transportState();
    const bool running = transport != DrumSynthProcessor::Stopped;

    // LEDs dim very slightly when the power supply sags (Circuit)
    const float sag = juce::jlimit(0.f, 1.f, (1.f - proc.supplyGain()) / 0.23f);
    ledBright = 1.f - 0.18f * sag;
    {   // the limiter: its meter falls back slowly, so short peaks stay readable; and the Limiter page's history
        const float now = proc.takeLimiterReductionDb();
        histIn[size_t(histPos)] = proc.takeLimiterInputPeakDb();
        histGr[size_t(histPos)] = now;
        histSt[size_t(histPos)] = proc.loudness().shortTerm;
        histPos = (histPos + 1) % kHist;
        float most = 0.f;   // the most over the last second, so a kick's reduction stays readable
        for (int k = 1; k <= 30; ++k) most = std::min(most, histGr[size_t((histPos - k + kHist) % kHist)]);
        shownLimGr = most;
    }
    // the top meter's GR row: the compressor and the limiter together
    {
        const float pl = proc.takePeak(0), pr = proc.takePeak(1);
        meters.update(pl, pr, proc.compressorReductionDb() + shownLimGr, ledBright);
        if (mixerOpen()) { mixerPanel->setMasterLevels(pl, pr); mixerPanel->tick(); }
    }

    // afterglow: a trig flares as the playhead passes it
    for (auto& gl : stepGlow) gl = gl * 0.78f < 0.03f ? 0.f : gl * 0.78f;   // (to nothing, so a faded step stops redrawing)
    const int ph = running ? proc.sequencer().playhead[size_t(selectedTrack)].load() : -1;
    if (ph != lastPlayhead) {
        lastPlayhead = ph;
        if (ph >= 0 && ph / 16 == page && track().steps[ph].isOn()) stepGlow[size_t(ph % 16)] = 1.f;
    }
    proc.syncMachines();   // so machine knobs show the right units even while audio is paused
    if (currentMachine() != shownMachine) { rebuildMachineView(); rebuildKnobs(); resized(); repaint(); }
    if (machineView && knobPage == PageSound) machineView->refresh();
    updateDisplay();

    for (size_t i = 0; i < pads.size(); ++i) {
        const auto h = proc.hitCount(int(i));
        if (h != lastHits[i]) { lastHits[i] = h; pads[i]->flash(); }
        else pads[i]->decay();
    }

    // the pattern changed underneath us (queued change, program change, state load)
    if (currentPattern() != shownPattern) {
        shownPattern = currentPattern();
        if (!selection.empty()) setSelection({});
        refreshPatternControls();
        refreshTrackControls();
        refreshTrackStates();
    }

    if (songPanel && songPanel->isVisible()) songPanel->tick();
    if (gridPanel && gridPanel->isVisible()) gridPanel->tick();
    if (proc.sequencer().song().enabled != shownSongMode) {
        shownSongMode = proc.sequencer().song().enabled;
        styleToggle(songButton, shownSongMode || (songPanel && songPanel->isVisible()));
    }

    // mute/solo changed elsewhere (project load, automation of another copy...)
    if (!std::equal(shownMutes.begin(), shownMutes.end(), std::begin(proc.sequencer().state().mutes))) refreshTrackStates();

    const int queued = proc.sequencer().queued.load();
    for (int i = 0; i < seq::NumPatterns; ++i) {
        auto& b = *patternButtons[size_t(i)];
        const bool cur = i == shownPattern;
        b.setToggleState(cur, juce::dontSendNotification);
        b.setColour(juce::TextButton::buttonColourId, cur ? Colours::accent : Colours::padBg);
        b.setColour(juce::TextButton::textColourOffId, cur ? Colours::onAccent : Colours::text);
        const bool flashQueued = i == queued && (blink / 8) % 2 == 0;
        if (bool(b.getProperties().getWithDefault("outline", false)) != flashQueued) {
            b.getProperties().set("outline", flashQueued);
            b.repaint();
        }
    }

    playButton.setButtonText(transport == DrumSynthProcessor::Host ? "DAW" : (running ? "Stop" : "Play"));
    playButton.setToggleState(running, juce::dontSendNotification);
    const bool fillOn = proc.apvts.getRawParameterValue(DrumSynthProcessor::fillId)->load() > 0.5f;
    styleToggle(fillButton, fillOn);

    if (running && followButton.getToggleState() && selection.empty()) {
        const int ph = proc.sequencer().playhead[size_t(selectedTrack)].load();
        if (ph >= 0 && ph / 16 != page) { page = ph / 16; refreshTrackControls(); }
    }
    for (auto& b : stepButtons) b->refresh();
    if (knobPage == PageDynamics || knobPage == PageLimiter) repaintLayout(meterArea);   // v0.26.1: scaled, so it updates at every window size
    if (lfoPanel) lfoPanel->tick();
    if (knobPage == PageDelay || knobPage == PageChorus) updateFxLabels();
    if (arpPanel) arpPanel->tick();
    updateModRings();
}

// ---- drawing and layout -----------------------------------------------------
void DrumSynthEditor::paint(juce::Graphics& g)
{
    g.fillAll(Colours::bg);
    g.addTransform(juce::AffineTransform::scale(uiScale));

    g.setColour(Colours::text);
    g.setFont(uiFont(20.f, true));
    g.drawText(app::name, kMargin, 14, 120, 28, juce::Justification::centredLeft);
    if (demo::on) {   // a small tag beside the name
        g.setColour(Colours::accent);
        g.setFont(uiFont(10.f, true));
        g.drawText("DEMO", kMargin, 17, 118, 28, juce::Justification::centredRight);
    }

    // track row label
    const auto& def = drums::kitSlots()[size_t(selectedTrack)];
    g.setColour(Colours::text);
    g.setFont(uiFont(15.f, true));
    g.drawFittedText(proc.trackName(selectedTrack), trackRow.withWidth(124), juce::Justification::centredLeft, 1, 0.75f);

    // trig editor hint when nothing is selected
    if (selection.empty()) {
        g.setColour(Colours::dim);
        g.setFont(uiFont(12.f));
        g.drawFittedText("Click a step to add or remove a trig. Shift+click to accent it. Right-click a trig (Shift+right-click for several) to edit it and lock knobs to it.",
                         stepHintRow, juce::Justification::centredLeft, 2, 0.9f);
    }

    // knob panel
    const bool lockMode = !selection.empty() && !sharedPage();
    g.setColour(Colours::shade(0.35f));
    g.fillRoundedRectangle(knobArea.toFloat().translated(0.f, 2.f), 10.f);
    g.setColour(Colours::panel);
    g.fillRoundedRectangle(knobArea.toFloat(), 10.f);
    g.setColour(Colours::shine(0.05f));
    g.drawHorizontalLine(knobArea.getY() + 1, float(knobArea.getX()) + 8.f, float(knobArea.getRight()) - 8.f);
    if (!lockMode && sharedPage()) {   // a kit page: outlined in the kit's blue
        g.setColour(Colours::kit.withAlpha(0.6f));
        g.drawRoundedRectangle(knobArea.toFloat().reduced(1.f), 10.f, 1.5f);
    }
    if (lockMode) {
        g.setColour(Colours::lock.withAlpha(0.7f));
        g.drawRoundedRectangle(knobArea.toFloat().reduced(1.f), 10.f, 1.5f);
    }
    const char* sharedTitles[] = { "Delay", "Reverb", "Gated Reverb", "Chorus", "Compressor and kick ducking", "Tape machine", "Circuit", "Arp", "Master limiter", "EQ", "Master EQ" };
    static_assert(std::size(sharedTitles) == NumPages - PageDelay, "one title per page from Delay on (Arp's and EQ's are not used: they are track pages)");
    g.setColour(sharedPage() ? Colours::kit : Colours::text);
    g.setFont(uiFont(16.f, true));
    g.drawText(sharedPage() ? juce::String(sharedTitles[knobPage - PageDelay]) : proc.trackName(selectedTrack),
               knobArea.getX() + 14, knobArea.getY() + 10, 300, 22, juce::Justification::centredLeft);
    // the track's pages and the kit's pages, told apart
    if (tabSplit > 0) {   // in the mixer: the sends, then the master chain
        g.setColour(Colours::dim.withAlpha(0.35f));
        g.fillRect(float(tabSplit), float(knobArea.getY() + 15), 1.f, 14.f);
        g.setColour(Colours::dim);
        g.setFont(uiFont(10.5f, true));
        g.drawText("SENDS", sendsLabel, juce::Justification::centredRight);
        g.drawText("MASTER CHAIN", chainLabel, juce::Justification::centredRight);
    }
    g.setFont(uiFont(12.f));
    juce::String info;
    if (lockMode) {
        juce::StringArray nums;
        for (int i : selection) nums.add(juce::String(i + 1));
        info = "Parameter locks for step" + juce::String(selection.size() > 1 ? "s " : " ") + nums.joinIntoString(", ")
             + (knobPage == PageLfo ? ".  Change anything to lock it to the step. Double-click to remove the lock."
                                    : ".  Turn a knob or drag the picture to lock. Double-click a knob to remove its lock.");
        g.setColour(Colours::lock);
    } else if (sharedPage()) {
        info = knobPage == PageCircuit
             ? "The machine's hardware: tolerances, drift, supply sag, transformer. Snare Buzz: the snare's wires rattle when the kick and toms hit."
             : knobPage == PageMasterEq
             ? "First in the master chain, before the compressor. Low Cut clears rumble. Width narrows or widens each mid band."
             : knobPage == PageLimiter
             ? "Last in the chain: nothing leaves above Ceiling. Push Gain until the grey reaches the ceiling, and watch short-term loudness against the target."
             : knobPage == PageDynamics
             ? "Character morphs from Glue (clean, punchy) to Smash (grabby, breathing, gritty). Duck pushes everything but the kick down on each kick."
             : knobPage == PageTape
             ? "The mixdown to tape, after the compressor. Mix brings it in. Each track's Tape knob (Filter & FX) records that drum onto its own tape track first."
             : knobPage == PageGated
             ? "The 1980s snare: a big room cut off by a gate. Each hit sent here opens the gate for the Gate time. Send with the Gated knob on Filter & FX."
             : knobPage == PageReverb
             ? juce::String(std::array<const char*, 2> {
                   "Hall: a big, smooth room. Motion keeps long tails from ringing. Age goes back to the first digital reverbs (grainy, then dark).",
                   "Plate: dense and bright from the first moment, the classic on snares and vocals. Motion moves its tank. Age as on Hall."
               }[size_t(juce::jlimit(0, 1, int(std::lround(proc.apvts.getRawParameterValue("rev_type")->load()))))])
             : knobPage == PageDelay
             ? juce::String(std::array<const char*, 3> {
                   "Digital: clean repeats. Motion moves them a little. Age goes back to the first digital delays (grainy, then dark).",
                   "Tape: Motion is wow and flutter, Wear dulls and saturates each repeat and adds hiss. Change the Time and the repeats bend.",
                   "Bucket: a bucket-brigade chip. Longer delays run its clock slower, so they're darker. Grit adds its compander's breathing, noise and overload."
               }[size_t(juce::jlimit(0, 2, int(std::lround(proc.apvts.getRawParameterValue("dly_type")->load()))))])
             : knobPage == PageChorus && proc.apvts.getRawParameterValue("cho_mode")->load() > 0.5f
             ? juce::String("Two bucket-brigade lines, one moving against the other. The Chorus knob on Filter & FX blends a track through it: at 100% you hear only the chorused track.")
             : "Shared by all sounds. Send a sound here with its " + juce::String(sharedTitles[knobPage - PageDelay])
               + " knob on the Filter & FX page (lockable per step).";
        g.setColour(Colours::dim);
    } else if (knobPage == PageArp) {
        const juce::String ch = midiWhere();
        const auto& adef = drums::kitSlots()[size_t(selectedTrack)];
        const bool polyOff = drums::isPolyType(adef.machines[size_t(currentMachine())].type)
                          && juce::roundToInt(proc.apvts.getRawParameterValue(DrumSynthProcessor::arpId(adef, drums::arpParams()[drums::ArpMode]))->load()) == drums::ArpOff;
        if (polyOff) info = "Mode Off: a trig, or a key on " + ch + ", plays its note with the Chord at once. Pick a Mode to arpeggiate instead.";
        else info = "A trig starts the arp on its Note and Chord, until the next trig. Keys on " + ch
             + " take over while held. At Trig rate, each trig plays the next step.";
        g.setColour(Colours::dim);
    } else if (knobPage == PageEq) {
        info = "After the filter and before the sends, so the delay and reverb hear it too. Not lockable per step. Double-click a knob to reset it.";
        g.setColour(Colours::dim);
    } else if (knobPage == PageLfo) {
        info = "Two LFOs, three destinations each. Filter & FX knobs, pitch and the keyboard machines' tone follow them during a note. Drum knobs change from hit to hit.";
        g.setColour(Colours::dim);
    } else {
        info = proc.midiOmniOn() ? juce::String("A MIDI keyboard plays this track")
             : "MIDI channel " + juce::String(DrumSynthProcessor::channelForSlot(selectedTrack))
               + (selectedTrack == 15 && proc.midiAutoOn() ? juce::String(" (Auto: plays the selected track)") : juce::String());
        if (def.chokeGroup != 0) info << "   (cuts off the other hat)";
        if (knobPage == PageSound) info << "   |   " << def.machines[size_t(currentMachine())].name << " machine";
        if (knobPage == PageSound && drums::isBassType(def.machines[size_t(currentMachine())].type)) {
            const juce::String ch = midiWhere();
            info << ": play it from a keyboard on " << ch << ", or lock Note on steps. Drive is its mixer level.";
        } else if (knobPage == PageSound && def.machines[size_t(currentMachine())].type == drums::CoreType::Poly) {
            const juce::String ch = midiWhere();
            info << ": eight notes. Keys on " << ch << ", with aftertouch and pitch bend. A trig holds its notes for Hold.";
        } else if (knobPage == PageSound && def.machines[size_t(currentMachine())].type == drums::CoreType::Wave) {
            const juce::String ch = midiWhere();
            info << ": eight notes, or drum hits with Play set to Hits. Keys on " << ch << ", or lock Note on steps.";
        } else if (knobPage == PageSound && drums::isPolyType(def.machines[size_t(currentMachine())].type)) {
            const juce::String ch = midiWhere();
            info << ": six notes. Keys on " << ch << ", or lock Note on steps. The Arp page's Chord plays at once.";
        }
        g.setColour(Colours::dim);
    }
    g.drawText(info, knobArea.getX() + 14, knobArea.getY() + 34, knobArea.getWidth() - 28, 16, juce::Justification::centredLeft);

    g.setColour(Colours::track);
    for (int x : dividers) g.drawVerticalLine(x, float(knobArea.getY() + 64), float(knobArea.getBottom() - 16));

    if (knobPage == PageCircuit) {   // which unit this is
        g.setColour(Colours::text);
        g.setFont(uiFont(15.f, true));
        g.drawText("Unit " + DrumSynthProcessor::unitName(proc.unitSeed()), unitArea.withHeight(20), juce::Justification::centredLeft);
        g.setColour(Colours::dim);
        g.setFont(uiFont(12.f));
        g.drawFittedText("Every copy of " + app::name + " is a slightly different machine. This one is saved with your project.",
                         unitArea.withTrimmedTop(22).withHeight(32), juce::Justification::topLeft, 2);
    }
    if (knobPage == PageLimiter) paintLimiterMeter(g);
    if (knobPage == PageDynamics) {   // gain reduction meter
        const float gr = juce::jlimit(-24.f, 0.f, proc.compressorReductionDb());
        g.setColour(Colours::dim);
        g.setFont(uiFont(12.f));
        g.drawText("Gain reduction " + juce::String(gr, 1) + " dB", meterArea.withHeight(16), juce::Justification::centredLeft);
        auto bar = meterArea.withTrimmedTop(20).withHeight(10).toFloat();
        g.setColour(Colours::padBg);
        g.fillRoundedRectangle(bar, 3.f);
        g.setColour(Colours::accent);
        g.fillRoundedRectangle(bar.withLeft(bar.getRight() - bar.getWidth() * (-gr / 24.f)), 3.f);
    }


}

void DrumSynthEditor::applyScale()
{
    uiScale = float(getWidth()) / float(kWidth);
    const auto t = juce::AffineTransform::scale(uiScale);
    for (auto* c : getChildren())
        if (dynamic_cast<juce::ResizableCornerComponent*>(c) == nullptr && c != &tooltips) c->setTransform(t);
}

void DrumSynthEditor::resized()
{
    applyScale();
    if (getWidth() > 0) proc.apvts.state.setProperty("uiScale", uiScale, nullptr);
    auto area = juce::Rectangle<int>(0, 0, kWidth, kHeight).reduced(kMargin, 0);
    menuButton.setBounds(kMargin, 40, 50, 20);
    projectLabel.setBounds(kMargin + 52, 39, 72, 22);

    // row 1: title (painted), display, meters, transport in two rows
    {
        auto row = area.removeFromTop(76).withTrimmedTop(8).withHeight(60);
        row.removeFromLeft(124);
        display.setBounds(row.removeFromLeft(340)); row.removeFromLeft(10);
        meters.setBounds(row.removeFromLeft(280));
        undoButton.setBounds(row.getX() + 5, row.getY(), 44, 26);
        redoButton.setBounds(row.getX() + 5, row.getY() + 32, 44, 26);
        auto top = row.withHeight(26), bottom = row.withTrimmedTop(32).withHeight(26);
        tempoBar.setBounds(top.removeFromRight(126)); top.removeFromRight(6);
        fillButton.setBounds(top.removeFromRight(80)); top.removeFromRight(6);
        playButton.setBounds(top.removeFromRight(96));
        accentBar.setBounds(bottom.removeFromRight(126)); bottom.removeFromRight(6);
        swingBar.setBounds(bottom.removeFromRight(182));
    }
    // row 2: patterns
    {
        auto row = area.removeFromTop(30).withHeight(26);
        songButton.setBounds(row.removeFromLeft(56));
        row.removeFromLeft(6);
        for (auto& b : patternButtons) { b->setBounds(row.removeFromLeft(38)); row.removeFromLeft(3); }
        row.removeFromLeft(10);
        patternLengthBar.setBounds(row.removeFromLeft(126)); row.removeFromLeft(8);
        clearPatternButton.setBounds(row.removeFromRight(52)); row.removeFromRight(5);
        pasteButton.setBounds(row.removeFromRight(52)); row.removeFromRight(5);
        copyButton.setBounds(row.removeFromRight(52)); row.removeFromRight(5);
        if (midiButton) { midiButton->setBounds(row.removeFromRight(50)); row.removeFromRight(5); }
        if (bounceButton) bounceButton->setBounds(row.removeFromRight(70));
    }
    area.removeFromTop(10);
    // row 3: pads and master
    mixerArea = area.withHeight(0);
    {
        auto row = area.removeFromTop(80);
        master.setBounds(row.removeFromRight(84).withTrimmedTop(-6));
        row.removeFromRight(8);
        // the drum pads, then the utility pads after a gap
        // sixteen pads in four groups of four, numbered 1 to 16
        const int groupGap = 8;
        const int padW = (row.getWidth() - 3 * groupGap) / juce::jmax(1, int(pads.size()));
        for (size_t i = 0; i < pads.size(); ++i) {
            if (i > 0 && i % 4 == 0) row.removeFromLeft(groupGap);
            auto cell = row.removeFromLeft(padW).reduced(2, 0);
            auto ms = cell.removeFromBottom(18);
            cell.removeFromBottom(3);
            pads[i]->setBounds(cell);
            muteButtons[i]->setBounds(ms.removeFromLeft(ms.getWidth() / 2).reduced(2, 0));
            soloButtons[i]->setBounds(ms.reduced(2, 0));
        }
    }
    area.removeFromTop(12);
    // row 4: track settings
    {
        trackRow = area.removeFromTop(26);
        auto row = trackRow;
        row.removeFromLeft(128);
        trackLengthBar.setBounds(row.removeFromLeft(124)); row.removeFromLeft(6);
        scaleBox.setBounds(row.removeFromLeft(66)); row.removeFromLeft(10);
        for (auto& b : pageButtons) { b->setBounds(row.removeFromLeft(46)); row.removeFromLeft(3); }
        row.removeFromLeft(5);
        followButton.setBounds(row.removeFromLeft(60));
        clearTrackButton.setBounds(row.removeFromRight(88));
        row.removeFromRight(6);
        mixerButton.setBounds(row.removeFromRight(60));
        row.removeFromRight(6);
        browserButton.setBounds(row.removeFromRight(112));
        row.removeFromRight(6);
        generateButton.setBounds(row.removeFromRight(82));
        row.removeFromRight(6);
        performButton.setBounds(row.removeFromRight(76));
        row.removeFromRight(6);
        gridButton.setBounds(row.removeFromRight(52));
        row.removeFromRight(6);
        keysButton.setBounds(row.removeFromRight(58));
    }
    area.removeFromTop(8);
    // row 5: steps, in groups of four
    {
        auto row = area.removeFromTop(56);
        const int gap = 10;
        const int stepW = (row.getWidth() - 3 * gap) / 16;
        for (int c = 0; c < 16; ++c) {
            if (c > 0 && c % 4 == 0) row.removeFromLeft(gap);
            stepButtons[size_t(c)]->setBounds(row.removeFromLeft(stepW));
        }
    }
    area.removeFromTop(10);
    // row 6: trig editor
    {
        trigRow = area.removeFromTop(26);
        mixerArea = mixerArea.withBottom(trigRow.getBottom());   // the mixer: from the pads down to here
        auto row = trigRow;
        accentButton.setBounds(row.removeFromLeft(64)); row.removeFromLeft(6);
        velBar.setBounds(row.removeFromLeft(104)); row.removeFromLeft(6);
        microBar.setBounds(row.removeFromLeft(104)); row.removeFromLeft(6);
        condBox.setBounds(row.removeFromLeft(130)); row.removeFromLeft(12);
        retrigButton.setBounds(row.removeFromLeft(64)); row.removeFromLeft(6);
        rateBox.setBounds(row.removeFromLeft(72)); row.removeFromLeft(6);
        retrigLenBar.setBounds(row.removeFromLeft(118)); row.removeFromLeft(6);
        fadeBar.setBounds(row.removeFromLeft(100));
        doneButton.setBounds(row.removeFromRight(56)); row.removeFromRight(6);
        clearLocksButton.setBounds(row.removeFromRight(92));
        // with no trig selected, the hint and copying 16 steps share the row
        auto copyRow = trigRow;
        nextStepsButton.setBounds(copyRow.removeFromRight(112)); copyRow.removeFromRight(6);
        pasteStepsButton.setBounds(copyRow.removeFromRight(124)); copyRow.removeFromRight(6);
        copyStepsButton.setBounds(copyRow.removeFromRight(92));
        stepHintRow = copyRow.withTrimmedRight(12);
    }
    area.removeFromTop(10);
    // row 7: knob panel with page tabs: the track's pages, then the kit's
    area.removeFromBottom(12);
    knobArea = area;
    {
        auto tabs = knobArea.reduced(12, 0).withTrimmedTop(10).withHeight(24);
        const int widths[NumPages] = { 56, 84, 42, 52, 58, 54, 58, 90, 48, 58, 40, 58, 36, 36 };
        // right to left: the kit's pages, then the track's (Arp after LFO, when the track is on the Bass)
        const int order[NumPages] = { PageLimiter, PageCircuit, PageTape, PageDynamics, PageMasterEq, PageChorus, PageGated, PageReverb, PageDelay,
                                      PageArp, PageLfo, PageEq, PageFx, PageSound };
        const bool arp = arpAvailable(), mix = mixerOpen();
        // the mixer shows the kit's pages (sends, then the master chain, with their names); otherwise the track's
        sendsLabel = chainLabel = {};
        for (int i : order) {
            const bool show = isKitPage(i) == mix && !(i == PageArp && !arp);
            pageTabs[size_t(i)]->setVisible(show);
            if (!show) continue;
            pageTabs[size_t(i)]->setBounds(tabs.removeFromRight(widths[i]));
            tabs.removeFromRight(4);
            if (mix && i == PageMasterEq) { tabs.removeFromRight(6); chainLabel = tabs.removeFromRight(92); tabSplit = tabs.getRight() - 8; tabs.removeFromRight(16); }
            if (mix && i == PageDelay) { tabs.removeFromRight(2); sendsLabel = tabs.removeFromRight(46); }
        }
        if (!mix) tabSplit = 0;
    }
    {   // machine selector beside the track's name, on the Sound page only
        const int nameW = juce::roundToInt(juce::GlyphArrangement::getStringWidth(uiFont(16.f, true), proc.trackName(selectedTrack)));
        auto mrow = knobArea.withTrimmedLeft(14 + nameW + 16).withTrimmedTop(10).withHeight(24);
        for (auto& b : machineButtons) { b->setBounds(mrow.removeFromLeft(64)); mrow.removeFromLeft(2); }
        for (size_t i = 0; i < machineButtons.size(); ++i)
            machineButtons[i]->setVisible(false);   // since v0.27 every track picks from the menu
        machineBox.setBounds(machineButtons[0]->getBounds().withWidth(150));
        machineBox.setVisible(knobPage == PageSound);
    }
    auto kb = area.reduced(10, 0).withTrimmedTop(60).withTrimmedBottom(8);
    const int knobW = 76, gap = 22;
    dividers.clear();
    if (knobPage == PageSound) {
        // machine view on the left, the machine's knobs in a 4 x 2 grid, then the four shared knobs 2 x 2
        machineViewArea = juce::Rectangle<int>(knobArea.getX() + 12, knobArea.getY() + 54, 560, knobArea.getHeight() - 62);
        if (machineView) machineView->setBounds(machineViewArea);
        auto grid = juce::Rectangle<int>(machineViewArea.getRight() + 14, machineViewArea.getY() - 2, 4 * 74, machineViewArea.getHeight() + 4);
        const int rowH = juce::jmin(104, grid.getHeight() / 2);
        const int nMachine = int(knobs.size()) - drums::NumSoundPageCommon;
        for (int i = 0; i < int(knobs.size()); ++i) {
            if (i < nMachine) {
                knobs[size_t(i)]->setBounds(grid.getX() + (i % 4) * 74, grid.getY() + (i / 4) * rowH, 72, rowH - 4);
            } else {
                const int c = i - nMachine;
                const int x0 = grid.getRight() + 16;
                if (c == 0) dividers.push_back(grid.getRight() + 7);
                knobs[size_t(i)]->setBounds(x0 + (c % 2) * 74, grid.getY() + (c / 2) * rowH, 72, rowH - 4);
            }
        }
    } else if (lfoPanel || arpPanel) {
        const auto r = knobArea.reduced(14, 0).withTrimmedTop(58).withTrimmedBottom(8);
        if (lfoPanel) lfoPanel->setBounds(r);
        if (arpPanel) arpPanel->setBounds(r);
    } else if (knobPage == PageMasterEq && knobs.size() == size_t(drums::MasterEq::NumParams)) {
        // the master EQ: smaller knobs in two rows (low cut and the shelves, then the two mid bands), the curve beside them
        using M = drums::MasterEq;
        const int w = 70, rowH = juce::jmin(94, kb.getHeight() / 2);
        const int rows[2][6] = { { M::LowCut, M::LoGain, M::LoFreq, M::HiGain, M::HiFreq, -1 }, { M::M1Gain, M::M1Freq, M::M1Width, M::M2Gain, M::M2Freq, M::M2Width } };
        for (int r = 0; r < 2; ++r) {
            int x = kb.getX();
            for (int c = 0; c < 6; ++c) {
                if (c == 3) { if (r == 0) dividers.push_back(x + 8); x += 16; }
                if (rows[r][c] >= 0) knobs[size_t(rows[r][c])]->setBounds(x, kb.getY() + r * rowH, w, rowH - 4);
                x += w;
            }
        }
    } else {
        for (size_t i = 0; i < knobs.size(); ++i) {
            if (i > 0 && i < knobBreaks.size() && knobBreaks[i]) { kb.removeFromLeft(gap / 2); dividers.push_back(kb.getX()); kb.removeFromLeft(gap / 2); }
            const int tall = knobs[i]->chips ? 18 + 19 * juce::jmax(1, juce::roundToInt(knobs[i]->slider.getMaximum() - knobs[i]->slider.getMinimum()) + 1) : 104;
            knobs[i]->setBounds(kb.removeFromLeft(knobW).withHeight(juce::jmin(kb.getHeight(), juce::jmax(104, tall))));
        }
    }
    if (eqCurve && !knobs.empty()) {   // the EQ pages: the curve fills the panel beside the knobs
        int right = 0;
        for (const auto& k : knobs) right = juce::jmax(right, k->getRight());
        eqCurve->setBounds(juce::Rectangle<int>(right + 24, kb.getY() + 4, knobArea.getRight() - 14 - (right + 24), knobArea.getBottom() - 12 - (kb.getY() + 4)));
    }
    if (browser) { browser->setBounds(knobArea); browser->toFront(false); }
    if (generator) { generator->setBounds(knobArea); generator->toFront(false); }
    if (songPanel) { songPanel->setBounds(knobArea); songPanel->toFront(false); }
    if (gridPanel) { gridPanel->setBounds(knobArea); gridPanel->toFront(false); }
    if (mixerPanel) { mixerPanel->setBounds(mixerArea); if (mixerOpen()) mixerPanel->toFront(false); }
    if (performPanel) { performPanel->setBounds(knobArea); performPanel->toFront(false); }
    if (keysPanel) { keysPanel->setBounds(knobArea); keysPanel->toFront(false); }
    meterArea = juce::Rectangle<int>(kb.getX() + 30, knobArea.getY() + 92, 200, 34);
    {   // the Limiter page: the meter fills the rest of the page
        auto open = [](const juce::Component* c) { return c != nullptr && c->isVisible(); };
        const bool lim = knobPage == PageLimiter && !open(browser.get()) && !open(generator.get()) && !open(songPanel.get())
                      && !open(gridPanel.get()) && !open(performPanel.get());
        if (lim) meterArea = juce::Rectangle<int>(kb.getX() + 24, knobArea.getY() + 54, knobArea.getRight() - 16 - (kb.getX() + 24), knobArea.getHeight() - 66);
        loudResetButton.setVisible(lim);
        for (auto& b : targetButtons) b.setVisible(lim);
        if (lim) {
            auto right = meterArea.withLeft(meterArea.getRight() - 170);
            auto row = right.removeFromBottom(24);
            loudResetButton.setBounds(row.removeFromRight(58));
            row.removeFromRight(8);
            for (int i = 2; i >= 0; --i) { targetButtons[size_t(i)].setBounds(row.removeFromRight(32)); row.removeFromRight(2); }
        }
    }
    unitArea = juce::Rectangle<int>(kb.getX() + 30, knobArea.getY() + 76, 380, 56);
    newUnitButton.setBounds(unitArea.getX(), unitArea.getBottom() + 8, 110, 26);
}

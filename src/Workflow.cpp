// v0.19 workflow: the Grid (every track's steps at once), Perform (macro
// knobs for the whole kit), and patterns out to the DAW as MIDI.

#include "PluginEditor.h"
#include "AppInfo.h"

namespace ui {

// ===========================================================================
// MIDI export: run the sequencer offline, so the file has exactly what plays
// (conditions, micro timing, retrigs, swing, accents).
juce::File writePatternMidi(DrumSynthProcessor& p, int pattern, const juce::File& file)
{
    constexpr int ppqn = 960;
    pattern = juce::jlimit(0, seq::NumPatterns - 1, pattern);
    const int tracks = int(drums::kitSlots().size());
    seq::Engine e;
    e.state() = p.sequencer().state();
    e.setNumTracks(tracks);
    e.current.store(pattern);
    const auto& P = e.state().patterns[pattern];
    const int len = std::max<int>(1, P.length);
    // one loop, or four when it changes from loop to loop (conditions, polymeters, speeds)
    bool varies = false;
    for (int t = 0; t < tracks; ++t) {
        const auto& T = P.tracks[t];
        if (T.length != len || T.scale != seq::kScale1x) varies = true;
        for (int k = 0; k < T.length && !varies; ++k) if (T.steps[k].isOn() && T.steps[k].cond != 0) varies = true;
    }
    const int loops = varies ? 4 : 1;
    const int ticks = loops * len * ppqn / 4;
    // a step at a time, as the audio thread does: the engine never grows its
    // lists (they are sized for one block), so a busy pattern in one go could drop notes
    std::vector<seq::Event> events, chunk;
    chunk.reserve(4096);
    e.start(0.0);
    constexpr int stepTicks = ppqn / 4;
    for (int t0 = 0; t0 < ticks; t0 += stepTicks) {
        chunk.clear();
        e.process(double(t0) / ppqn, 1.0 / ppqn, std::min(stepTicks, ticks - t0), chunk);
        for (auto ev : chunk) { ev.offset += t0; events.push_back(ev); }
    }

    juce::MidiMessageSequence seqOut;
    seqOut.addEvent(juce::MidiMessage::tempoMetaEvent(int(60000000.0 / juce::jmax(20.0, double(p.currentTempo())))), 0);
    seqOut.addEvent(juce::MidiMessage::timeSignatureMetaEvent(4, 4), 0);
    p.syncMachines();
    for (size_t i = 0; i < events.size(); ++i) {
        const auto& ev = events[i];
        if (ev.track < 0 || ev.track >= tracks) continue;
        const auto& def = drums::kitSlots()[size_t(ev.track)];
        const float v = ev.accent ? juce::jmin(1.f, ev.vel + 0.3f) : ev.vel;
        const auto vel = juce::uint8(juce::jlimit(1, 127, juce::roundToInt(v * 127.f)));
        const int m = (*p.machineState)[size_t(ev.track)].load();
        if (m >= 0 && m < int(def.machines.size()) && drums::isKeysType(def.machines[size_t(m)].type)) {
            // the Bass: its notes (from Note locks or the knob) on its own channel, held
            // until just before the track's next note (at most a 16th), so the file
            // plays the line back through each track's own MIDI channel
            const auto* spec = drums::machineSpec(def, m, drums::BassCore::Note);
            const float norm = ev.step && drums::isLocked(ev.step->locks[0]) ? ev.step->locks[0]
                                                                              : p.apvts.getRawParameterValue(juce::String(def.id) + "_m1")->load();
            const int note = juce::jlimit(0, 127, int(std::lround(drums::machineToReal(*spec, norm))));
            const int ch = DrumSynthProcessor::channelForSlot(ev.track);
            int end = ev.offset + stepTicks - 12;
            for (size_t j = i + 1; j < events.size(); ++j) if (events[j].track == ev.track) { end = std::min(end, events[j].offset - 1); break; }
            // the FM Synth with the arp off plays the step's own chord, or the track's Chord, at once
            int iv[drums::ArpCustomKeys]; int nIv = 1; iv[0] = 0;
            if (drums::isPolyType(def.machines[size_t(m)].type)) {
                auto setting = [&](const char* id) { return p.apvts.getRawParameterValue(juce::String(def.id) + "_" + id)->load(); };
                int own = 0;
                if (ev.step) for (int c = 0; c < seq::MaxChordNotes; ++c) if (ev.step->chord[c] != 0) iv[1 + own++] = ev.step->chord[c];
                if (own > 0) nIv = 1 + own;
                else if (juce::roundToInt(setting("arp_mode")) == drums::ArpOff)
                    nIv = drums::chordIntervals(juce::roundToInt(setting("arp_chord")), uint32_t(juce::roundToInt(setting("arp_custom"))), iv,
                                                note, int(p.apvts.state.getProperty("keyRoot", 0)), int(p.apvts.state.getProperty("keyScale", 0)));
            }
            for (int c = 0; c < nIv; ++c) {
                const int nn = juce::jlimit(0, 127, note + iv[c]);
                seqOut.addEvent(juce::MidiMessage::noteOn(ch, nn, vel), ev.offset);
                seqOut.addEvent(juce::MidiMessage::noteOff(ch, nn), std::max(ev.offset + 1, end));
            }
            continue;
        }
        // a hit: C3 on the track's own channel, as DS-Unit's MIDI in plays it back. A sample plays its
        // root note, moved by any Tune lock on the step (v0.32), so the file plays the same notes back.
        const int ch = DrumSynthProcessor::channelForSlot(ev.track);
        int key = 60;
        if (drums::isSampleMachine(def, m)) {
            key = p.samples().root(ev.track);
            if (const auto* sp = drums::machineSpec(def, m, drums::SampleCore::Tune); sp != nullptr && ev.step && drums::isLocked(ev.step->locks[drums::SampleCore::Tune])) {
                const float knob = drums::machineToReal(*sp, p.apvts.getRawParameterValue(DrumSynthProcessor::paramId(def, def.params[size_t(drums::SampleCore::Tune)]))->load());
                key += juce::roundToInt(drums::machineToReal(*sp, ev.step->locks[drums::SampleCore::Tune]) - knob);
            }
            key = juce::jlimit(0, 127, key);
        }
        seqOut.addEvent(juce::MidiMessage::noteOn(ch, key, vel), ev.offset);
        seqOut.addEvent(juce::MidiMessage::noteOff(ch, key), ev.offset + ppqn / 8);   // a 1/32: drums don't need lengths
    }
    seqOut.updateMatchedPairs();
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote(ppqn);
    mf.addTrack(seqOut);
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    if (auto out = file.createOutputStream()) { mf.writeTo(*out); return file; }
    return {};
}

// ===========================================================================
// Bounce to WAV
BounceButton::BounceButton(DrumSynthProcessor& p) : juce::TextButton("Bounce"), proc(p)
{
    setTooltip("Render the pattern as a seamless loop, or the song, to a WAV file. "
               "Files go in Documents/" + app::folderName + "/Bounces. Drag this button into a DAW to use the last one.");
    if (proc.bouncing()) startTimerHz(15);   // the window was reopened while one runs
}

juce::File BounceButton::fileFor(DrumSynthProcessor& p, const DrumSynthProcessor::BounceSpec& spec)
{
    const auto dir = app::folder().getChildFile("Bounces");
    const auto bpm = juce::String(juce::roundToInt(p.currentTempo()));
    juce::String name;
    if (spec.song) name = app::name + " Song " + bpm + " BPM";
    else {
        const int steps = juce::jmax(1, int(p.sequencer().state().patterns[size_t(juce::jlimit(0, seq::NumPatterns - 1, spec.pattern))].length)) * spec.passes;
        const double bars = steps / 16.0;
        name = app::name + " Pattern " + juce::String(spec.pattern + 1) + " "
             + (std::abs(bars - std::round(bars)) < 1e-9 ? juce::String(juce::roundToInt(bars)) + (bars == 1.0 ? " bar" : " bars")
                                                         : juce::String(steps) + " steps")
             + " " + bpm + " BPM";
    }
    return dir.getChildFile(name + ".wav").getNonexistentSibling(false);
}

void BounceButton::start(const DrumSynthProcessor::BounceSpec& spec)
{
    if (!proc.startBounce(spec, fileFor(proc, spec))) return;
    setButtonText("0%");
    startTimerHz(15);
}

void BounceButton::clicked()
{
    if (demo::on) { demo::tell("Bounce"); return; }
    if (proc.bouncing()) {   // a second click cancels
        proc.cancelBounce();
        stopTimer();
        setButtonText("Bounce");
        if (onDone) onDone({}, "Bounce cancelled");
        return;
    }
    const int pat = proc.sequencer().current.load();
    const int len = juce::jmax(1, int(proc.sequencer().state().patterns[size_t(pat)].length));
    const auto& song = proc.sequencer().song();
    juce::PopupMenu m;
    m.addSectionHeader("Pattern " + juce::String(pat + 1) + " as a loop");
    for (int passes : { 1, 2, 4, 8 }) {
        const int steps = len * passes;
        const juce::String what = steps % 16 == 0 ? juce::String(steps / 16) + (steps == 16 ? " bar" : " bars") : juce::String(steps) + " steps";
        m.addItem(passes, (passes == 1 ? juce::String("Once") : juce::String(passes) + " times") + "  (" + what + ")");
    }
    m.addSeparator();
    m.addSectionHeader("Song");
    m.addItem(100, song.numRows > 0 ? "Start to end, with its tails" : "Start to end (the song has no rows yet)", song.numRows > 0);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [this, pat](int r) {
        if (r <= 0) return;
        DrumSynthProcessor::BounceSpec spec;
        if (r == 100) spec.song = true;
        else { spec.pattern = pat; spec.passes = r; }
        start(spec);
    });
}

void BounceButton::timerCallback()
{
    juce::File f; juce::String msg;
    if (proc.takeBounceResult(f, msg)) {
        stopTimer();
        setButtonText("Bounce");
        if (f.existsAsFile()) last = f;
        if (onDone) onDone(f, msg);
        return;
    }
    if (proc.bouncing()) setButtonText(juce::String(juce::roundToInt(proc.bounceProgress() * 100.f)) + "%");
}

void BounceButton::mouseDrag(const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6 || !last.existsAsFile() || proc.bouncing()) return;
    dragging = true;
    juce::DragAndDropContainer::performExternalDragDropOfFiles({ last.getFullPathName() }, false, this);
}

void BounceButton::mouseUp(const juce::MouseEvent& e)
{
    const bool wasDrag = dragging;
    dragging = false;
    if (wasDrag) { setState(juce::Button::buttonNormal); return; }
    juce::TextButton::mouseUp(e);
}

MidiDragButton::MidiDragButton(DrumSynthProcessor& p) : juce::TextButton("MIDI"), proc(p)
{
    setTooltip("Drag into a DAW to get this pattern as MIDI. Click to save it in Documents/" + app::folderName + "/MIDI.");
}

juce::File MidiDragButton::write(bool keep) const
{
    const int pat = proc.sequencer().current.load();
    const juce::String name = app::name + " Pattern " + juce::String(pat + 1) + ".mid";
    const auto dir = keep ? app::folder().getChildFile("MIDI")
                          : juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(app::folderName);
    return writePatternMidi(proc, pat, dir.getChildFile(name));
}

void MidiDragButton::mouseDrag(const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 6 || demo::on) return;
    dragging = true;
    const auto f = write(false);
    if (f.existsAsFile()) juce::DragAndDropContainer::performExternalDragDropOfFiles({ f.getFullPathName() }, false, this);
}

void MidiDragButton::mouseUp(const juce::MouseEvent& e)
{
    const bool wasDrag = dragging;
    dragging = false;
    if (wasDrag) { setState(juce::Button::buttonNormal); return; }
    juce::TextButton::mouseUp(e);
}

void MidiDragButton::clicked()
{
    if (demo::on) { demo::tell("MIDI export"); return; }
    const auto f = write(true);
    if (onSaved) onSaved(f);
}

// ===========================================================================
// Grid: every track's steps for one page, clickable.
GridPanel::GridPanel(DrumSynthProcessor& p) : proc(p)
{
    addAndMakeVisible(closeButton);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    setRole(closeButton, Role::Close);
    const char* labels[] = { "1-16", "17-32", "33-48", "49-64" };
    for (int i = 0; i < 4; ++i) {
        pageButtons[size_t(i)].setButtonText(labels[i]);
        pageButtons[size_t(i)].onClick = [this, i] { setPage(i); };
        addAndMakeVisible(pageButtons[size_t(i)]);
    }
    setPage(0);
}

void GridPanel::setPage(int p)
{
    page = juce::jlimit(0, 3, p);
    for (int i = 0; i < 4; ++i) styleToggle(pageButtons[size_t(i)], i == page);
    repaint();
}

void GridPanel::resized()
{
    closeButton.setBounds(getWidth() - 74, 8, 62, 24);
    for (int i = 3; i >= 0; --i) pageButtons[size_t(i)].setBounds(getWidth() - 86 - 64 * (4 - i), 8, 60, 24);
    cells = getLocalBounds().reduced(14, 0).withTrimmedTop(54).withTrimmedBottom(10).withTrimmedLeft(96);
}

juce::Rectangle<float> GridPanel::cell(int t, int c) const
{
    const int tracks = int(drums::kitSlots().size());
    const float rowH = float(cells.getHeight()) / float(tracks);
    const float gap = 6.f, colW = (float(cells.getWidth()) - 3.f * gap) / 16.f;
    const float x = float(cells.getX()) + float(c) * colW + float(c / 4) * gap;
    return { x + 1.f, float(cells.getY()) + float(t) * rowH + 1.f, colW - 2.f, rowH - 2.f };
}

void GridPanel::paint(juce::Graphics& g)
{
    drawPanelFrame(g, getLocalBounds().toFloat(), "Grid",
                   "Every track at once. Click a step to add or remove a trig. Click a name to select the track.");
    const auto& P = proc.sequencer().state().patterns[proc.sequencer().current.load()];
    const int tracks = int(drums::kitSlots().size());
    for (int t = 0; t < tracks; ++t) {
        const auto& T = P.tracks[t];
        const auto r0 = cell(t, 0);
        g.setColour(t == selected ? Colours::accent : Colours::text);
        g.setFont(uiFont(juce::jlimit(9.f, 12.f, r0.getHeight() * 0.8f), t == selected));
        g.drawFittedText(proc.trackName(t), juce::Rectangle<float>(14.f, r0.getY(), 92.f, r0.getHeight()).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        const int play = proc.sequencer().playhead[size_t(t)].load();
        for (int c = 0; c < 16; ++c) {
            const int k = page * 16 + c;
            const auto r = cell(t, c);
            const bool inTrack = k < T.length;
            const auto& s = T.steps[k];
            juce::Colour fill = inTrack ? Colours::padBg : Colours::padBg.withAlpha(0.35f);
            if (inTrack && s.isOn()) {
                const auto base = Colours::accent;
                fill = base.withAlpha(0.45f + 0.55f * float(s.vel) / 127.f);
                if (s.accent()) fill = fill.brighter(0.25f);
            }
            g.setColour(fill); g.fillRoundedRectangle(r, 2.f);
            if (k == play) { g.setColour(Colours::text.withAlpha(0.8f)); g.drawRoundedRectangle(r, 2.f, 1.2f); }
        }
    }
}

void GridPanel::mouseDown(const juce::MouseEvent& e)
{
    const int tracks = int(drums::kitSlots().size());
    const auto pt = e.position;
    for (int t = 0; t < tracks; ++t) {
        if (pt.y < cell(t, 0).getY() - 1.f || pt.y >= cell(t, 0).getBottom() + 1.f) continue;
        if (pt.x < float(cells.getX())) { selected = t; if (onSelectTrack) onSelectTrack(t); repaint(); return; }
        for (int c = 0; c < 16; ++c)
            if (cell(t, c).expanded(1.f).contains(pt)) {
                const int k = page * 16 + c;
                const int pat = proc.sequencer().current.load();
                if (k >= proc.sequencer().state().patterns[pat].tracks[t].length) return;
                proc.history().editPattern(pat, "Grid", [t, k, pat](seq::State& st) {
                    auto& s = st.patterns[pat].tracks[t].steps[k];
                    if (s.isOn()) s.on = 0; else { s.resetTrig(); s.on = 1; }
                });
                if (onEdited) onEdited();
                repaint();
                return;
            }
    }
}

void GridPanel::tick()
{
    int sig = proc.sequencer().current.load();
    for (int t = 0; t < int(drums::kitSlots().size()); ++t) sig = sig * 31 + proc.sequencer().playhead[size_t(t)].load();
    if (sig != shown) { shown = sig; repaint(); }
}

void GridPanel::restyle() { for (int i = 0; i < 4; ++i) styleToggle(pageButtons[size_t(i)], i == page); repaint(); }

// ===========================================================================
// Perform: eight macro knobs for the whole kit, live and non-destructive.
PerformPanel::PerformPanel(DrumSynthProcessor& p) : proc(p)
{
    addAndMakeVisible(closeButton);
    addAndMakeVisible(resetButton);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    setRole(closeButton, Role::Close);
    resetButton.setTooltip("Reset all eight to off");
    resetButton.onClick = [this] {
        for (const auto& spec : drums::performParams())
            if (auto* prm = proc.apvts.getParameter(spec.id)) { prm->beginChangeGesture(); prm->setValueNotifyingHost(prm->getDefaultValue()); prm->endChangeGesture(); }
    };
    const char* tips[] = {
        "Mix filter. Low-pass to the left, high-pass to the right",
        "Every decay, from a quarter to four times. Applies from the next hit.",
        "Every track's pitch, up to an octave either way",
        "Drive on every track",
        "Bit and sample-rate crushing on every track",
        "Every track into the delay",
        "Every track into the reverb",
        "More of the master tape machine, driven harder",
    };
    for (size_t i = 0; i < drums::performParams().size(); ++i) {
        const auto& spec = drums::performParams()[i];
        auto k = std::make_unique<Knob>(spec.name);
        k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, spec.id, k->slider);
        k->slider.setDoubleClickReturnValue(true, double(spec.def));
        k->slider.setTooltip(juce::String(tips[i]) + ". Double-click to switch it off.");
        addAndMakeVisible(*k);
        knobs.push_back(std::move(k));
    }
}

void PerformPanel::paint(juce::Graphics& g)
{
    drawPanelFrame(g, getLocalBounds().toFloat(), "Perform",
                   "Move the whole kit at once, live. Nothing is changed for good: put a knob back to off and the kit is as it was.");
}

void PerformPanel::resized()
{
    closeButton.setBounds(getWidth() - 74, 8, 62, 24);
    resetButton.setBounds(getWidth() - 154, 8, 74, 24);
    auto row = getLocalBounds().reduced(14, 0).withTrimmedTop(70).withHeight(110);
    const int w = row.getWidth() / int(juce::jmax<size_t>(1, knobs.size()));
    for (auto& k : knobs) k->setBounds(row.removeFromLeft(w).withSizeKeepingCentre(juce::jmin(w, 96), 104));
}

} // namespace ui

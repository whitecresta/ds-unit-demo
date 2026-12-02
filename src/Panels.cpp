// The Generate and Song panels, which open over the knob panel.

#include "PluginEditor.h"
#include "Generate.h"

namespace ui {

void styleToggle(juce::TextButton& b, bool on)
{
    if (roleOf(b) != Role::None) {   // its role decides the colours
        if (bool(b.getProperties().getWithDefault("lit", false)) != on) { b.getProperties().set("lit", on); b.repaint(); }
        return;
    }
    b.setColour(juce::TextButton::buttonColourId, on ? Colours::accent : Colours::padBg);
    b.setColour(juce::TextButton::textColourOffId, on ? Colours::onAccent : Colours::text);
}

void styleBar(juce::Slider& s, double lo, double hi, double step, std::function<juce::String(double)> text)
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
}

void drawPanelFrame(juce::Graphics& g, juce::Rectangle<float> b, const juce::String& title, const juce::String& help)
{
    g.setColour(Colours::panel); g.fillRoundedRectangle(b, 10.f);
    g.setColour(Colours::accent.withAlpha(0.6f)); g.drawRoundedRectangle(b.reduced(0.5f), 10.f, 1.2f);
    g.setColour(Colours::text); g.setFont(uiFont(16.f, true));
    g.drawText(title, 14, 10, 300, 22, juce::Justification::centredLeft);
    g.setColour(Colours::dim); g.setFont(uiFont(12.f));
    g.drawText(help, 14, 34, int(b.getWidth()) - 28, 16, juce::Justification::centredLeft);
}


// ===========================================================================
// Generate
GeneratePanel::GeneratePanel(DrumSynthProcessor& p) : proc(p)
{
    for (auto* b : { &trackScope, &patternScope, &closeButton, &generateButton, &mutateButton, &humaniseButton })
        addAndMakeVisible(*b);
    trackScope.onClick = [this] { whole = false; styleScope(); };
    patternScope.onClick = [this] { whole = true; styleScope(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    setRole(closeButton, Role::Close);
    trackScope.setTooltip("Style, Mutate and Humanise change only the selected track");
    patternScope.setTooltip("Style, Mutate and Humanise change every track of the pattern");

    for (size_t i = 0; i < gen::styles().size(); ++i) styleBox.addItem(gen::styles()[i].name, int(i) + 1);
    styleBox.setSelectedId(1, juce::dontSendNotification);
    addAndMakeVisible(styleBox);

    auto pct = [](const char* label) { return [label](double v) { return juce::String(label) + " " + juce::String(juce::roundToInt(v * 100.0)) + "%"; }; };
    styleBar(density, 0.0, 1.0, 0.01, pct("Density"));     density.setValue(0.5, juce::dontSendNotification);
    styleBar(variation, 0.0, 1.0, 0.01, pct("Variation")); variation.setValue(0.3, juce::dontSendNotification);
    styleBar(amount, 0.0, 1.0, 0.01, pct("Amount"));       amount.setValue(0.4, juce::dontSendNotification);
    styleBar(velAmt, 0.0, 1.0, 0.01, pct("Velocity"));     velAmt.setValue(0.4, juce::dontSendNotification);
    styleBar(timeAmt, 0.0, 1.0, 0.01, pct("Timing"));      timeAmt.setValue(0.3, juce::dontSendNotification);
    styleBar(hits, 0.0, 64.0, 1.0, [](double v) { return "Hits " + juce::String(int(v)); });
    styleBar(steps, 1.0, 64.0, 1.0, [](double v) { return "Steps " + juce::String(int(v)); });
    styleBar(rotate, 0.0, 63.0, 1.0, [](double v) { return "Rotate " + juce::String(int(v)); });
    for (auto* s : { &density, &variation, &amount, &velAmt, &timeAmt, &hits, &steps, &rotate }) addAndMakeVisible(*s);
    density.setTooltip("Fewer or more optional hits");
    variation.setTooltip("Conditional hits, ghost notes, and fills on longer patterns");
    amount.setTooltip("How far the variation moves from the original");
    velAmt.setTooltip("Random velocity changes");
    timeAmt.setTooltip("Random timing changes. The kick moves half as much.");
    for (auto* s : { &hits, &steps, &rotate }) s->onValueChange = [this] { if (!syncing) applyEuclid(); };
    hits.setTooltip("Number of hits, spread evenly");
    steps.setTooltip("Track length in steps");
    rotate.setTooltip("Rotate the rhythm by steps");

    const char* barLabels[] = { "1 bar", "2 bars", "4 bars" };
    for (int i = 0; i < 3; ++i) {
        barButtons[size_t(i)].setButtonText(barLabels[i]);
        barButtons[size_t(i)].onClick = [this, i] { bars = i == 0 ? 1 : i == 1 ? 2 : 4; styleScope(); };
        addAndMakeVisible(barButtons[size_t(i)]);
    }
    generateButton.onClick = [this] { generate(); };
    mutateButton.onClick = [this] { doMutate(); };
    humaniseButton.onClick = [this] { doHumanise(); };
    generateButton.setTooltip("Write new trigs in this style. Each click is different.");
    mutateButton.setTooltip("Make a variation of the current trigs");
    humaniseButton.setTooltip("Small random changes to velocity and timing. Click again for more.");
    styleScope();
}

void GeneratePanel::restyle() { styleScope(); repaint(); }

void GeneratePanel::styleScope()
{
    styleToggle(trackScope, !whole); styleToggle(patternScope, whole);
    for (int i = 0; i < 3; ++i) styleToggle(barButtons[size_t(i)], (i == 0 ? 1 : i == 1 ? 2 : 4) == bars);
    styleToggle(generateButton, true); styleToggle(mutateButton, true); styleToggle(humaniseButton, true);
    for (auto* s : { &density, &variation, &amount, &velAmt, &timeAmt, &hits, &steps, &rotate })
        s->setColour(juce::Slider::textBoxTextColourId, Colours::text);
    repaint();
}

void GeneratePanel::setTrack(int t)
{
    track = juce::jlimit(0, int(drums::kitSlots().size()) - 1, t);
    syncEuclid();
    repaint();
}

void GeneratePanel::syncEuclid()
{
    const auto& T = proc.sequencer().state().patterns[size_t(proc.sequencer().current.load())].tracks[size_t(track)];
    int n = 0;
    for (int k = 0; k < T.length; ++k) n += T.steps[k].isOn();
    const juce::ScopedValueSetter<bool> s(syncing, true);
    steps.setValue(T.length, juce::dontSendNotification);
    hits.setRange(0.0, double(T.length), 1.0);
    hits.setValue(n, juce::dontSendNotification);
    rotate.setRange(0.0, double(juce::jmax(1, T.length - 1)), 1.0);
    for (auto* s2 : { &hits, &steps, &rotate }) s2->updateText();
    repaint(ring);
}

void GeneratePanel::edit(const juce::String& name, const std::function<void(seq::Pattern&)>& fn, bool merge)
{
    const int pat = proc.sequencer().current.load();
    proc.history().editPattern(pat, name, [&](seq::State& st) { fn(st.patterns[size_t(pat)]); }, merge);
    syncEuclid();
    if (onEdited) onEdited();
    repaint();
}

void GeneratePanel::testGenerate(int style, bool wholePattern, uint32_t seed)
{
    styleBox.setSelectedId(style + 1, juce::dontSendNotification);
    whole = wholePattern;
    gen::StyleOptions o; o.style = style; o.density = float(density.getValue()); o.variation = float(variation.getValue());
    o.bars = bars; o.seed = seed;
    edit(whole ? "Generate pattern" : "Generate track", [&](seq::Pattern& P) {
        if (whole) gen::stylePattern(P, o); else { gen::styleTrack(P, track, o); seq::fitPatternLength(P, track); } });
    styleScope();
}

void GeneratePanel::generate()
{
    const int style = juce::jmax(0, styleBox.getSelectedId() - 1);
    if (!whole && track >= gen::NumTracks) {
        status = "Styles write drum parts for tracks 1 to 11. On tracks 12 to 16, use Euclidean, Mutate or Humanise.";
        repaint(); return;
    }
    testGenerate(style, whole, uint32_t(juce::Random::getSystemRandom().nextInt()) | 1u);
    const juce::String name(gen::styles()[size_t(style)].name);
    status = whole ? "New " + name + " pattern. Click again for another, or Undo to go back."
                   : "New " + name + " part for the " + proc.trackName(track) + ". Click again for another, or Undo to go back.";
}

void GeneratePanel::applyEuclid()
{
    const int h = int(hits.getValue()), n = int(steps.getValue()), r = int(rotate.getValue());
    edit("Euclidean", [&](seq::Pattern& P) { gen::applyEuclid(P.tracks[size_t(track)], h, n, r); seq::fitPatternLength(P, track); }, true);
    status = proc.trackName(track) + ": " + juce::String(juce::jmin(h, n)) + " hits in " + juce::String(n) + " steps.";
}

void GeneratePanel::doMutate()
{
    const auto seed = uint32_t(juce::Random::getSystemRandom().nextInt()) | 1u;
    const float a = float(amount.getValue());
    edit("Mutate", [&](seq::Pattern& P) {
        for (int t = 0; t < int(drums::kitSlots().size()); ++t)
            if (whole || t == track) gen::mutate(P.tracks[size_t(t)], a, seed + uint32_t(t) * 7919u);
    });
    status = "A variation. Click again for another, or Undo to go back.";
}

void GeneratePanel::doHumanise()
{
    const auto seed = uint32_t(juce::Random::getSystemRandom().nextInt()) | 1u;
    const float v = float(velAmt.getValue()), tm = float(timeAmt.getValue());
    edit("Humanise", [&](seq::Pattern& P) {
        for (int t = 0; t < int(drums::kitSlots().size()); ++t)
            if (whole || t == track) gen::humanise(P.tracks[size_t(t)], v, tm, seed + uint32_t(t) * 104729u, t == gen::BD);
    });
    status = "Levels and timing nudged.";
}

void GeneratePanel::paint(juce::Graphics& g)
{
    drawPanelFrame(g, getLocalBounds().toFloat(), "Generate",
                   status.isNotEmpty() ? status : juce::String("Each button writes into the current pattern. Undo goes back. Euclidean works on the selected track."));
    const juce::String titles[] = { whole ? juce::String("Style") : "Style: " + proc.trackName(track) + " only",
                                    "Euclidean: " + proc.trackName(track),
                                    whole ? juce::String("Mutate") : "Mutate: " + proc.trackName(track),
                                    whole ? juce::String("Humanise") : "Humanise: " + proc.trackName(track) };
    for (size_t i = 0; i < columns.size(); ++i) {
        const auto c = columns[i];
        g.setColour(Colours::text); g.setFont(uiFont(12.5f, true));
        g.drawText(titles[i], c.getX(), c.getY(), c.getWidth(), 16, juce::Justification::centredLeft, true);
        if (i > 0) { g.setColour(Colours::grid); g.drawVerticalLine(c.getX() - 9, float(c.getY()), float(c.getBottom())); }
    }
    // the track's rhythm on a ring
    const auto& T = proc.sequencer().state().patterns[size_t(proc.sequencer().current.load())].tracks[size_t(track)];
    const int n = juce::jmax(1, int(T.length));
    const auto r = ring.toFloat();
    const float rad = juce::jmin(r.getWidth(), r.getHeight()) * 0.5f - 6.f;
    const float dot = juce::jlimit(2.5f, 6.f, rad * 3.1f / float(n));
    g.setColour(Colours::grid); g.drawEllipse(r.withSizeKeepingCentre(rad * 2.f, rad * 2.f), 1.f);
    for (int k = 0; k < n; ++k) {
        const float a = juce::MathConstants<float>::twoPi * float(k) / float(n) - juce::MathConstants<float>::halfPi;
        const float x = r.getCentreX() + rad * std::cos(a), y = r.getCentreY() + rad * std::sin(a);
        const bool on = T.steps[k].isOn();
        g.setColour(on ? Colours::accent : Colours::track);
        g.fillEllipse(x - dot, y - dot, dot * 2.f, dot * 2.f);
    }
}

void GeneratePanel::resized()
{
    auto r = getLocalBounds().reduced(14);
    auto top = r.removeFromTop(24);
    closeButton.setBounds(top.removeFromRight(64)); top.removeFromRight(12);
    patternScope.setBounds(top.removeFromRight(118)); top.removeFromRight(4);
    trackScope.setBounds(top.removeFromRight(92));
    r.removeFromTop(30);
    const int gap = 18, w = (r.getWidth() - 3 * gap) / 4;
    for (size_t i = 0; i < columns.size(); ++i) { columns[i] = r.removeFromLeft(w); r.removeFromLeft(gap); }
    const int rowH = 24, rowGap = 6;
    auto rows = [&](juce::Rectangle<int> c) { c.removeFromTop(20); return c; };

    auto c0 = rows(columns[0]);
    styleBox.setBounds(c0.removeFromTop(rowH)); c0.removeFromTop(rowGap);
    density.setBounds(c0.removeFromTop(rowH)); c0.removeFromTop(rowGap);
    variation.setBounds(c0.removeFromTop(rowH)); c0.removeFromTop(rowGap);
    {
        auto br = c0.removeFromTop(rowH); const int bw = (br.getWidth() - 8) / 3;
        for (auto& b : barButtons) { b.setBounds(br.removeFromLeft(bw)); br.removeFromLeft(4); }
    }
    generateButton.setBounds(columns[0].withTop(columns[0].getBottom() - 28));

    auto c1 = rows(columns[1]);
    auto bars1 = c1.removeFromLeft(juce::jmin(130, c1.getWidth() - 80));
    hits.setBounds(bars1.removeFromTop(rowH)); bars1.removeFromTop(rowGap);
    steps.setBounds(bars1.removeFromTop(rowH)); bars1.removeFromTop(rowGap);
    rotate.setBounds(bars1.removeFromTop(rowH));
    ring = c1.withTrimmedLeft(8).withHeight(juce::jmin(c1.getHeight(), c1.getWidth() + 10));

    auto c2 = rows(columns[2]);
    amount.setBounds(c2.removeFromTop(rowH));
    mutateButton.setBounds(columns[2].withTop(columns[2].getBottom() - 28));

    auto c3 = rows(columns[3]);
    velAmt.setBounds(c3.removeFromTop(rowH)); c3.removeFromTop(rowGap);
    timeAmt.setBounds(c3.removeFromTop(rowH));
    humaniseButton.setBounds(columns[3].withTop(columns[3].getBottom() - 28));
}

// ===========================================================================
// Song
// A small track button for a row's mutes: lit when the track is muted.
class MuteChip : public juce::Button {
public:
    MuteChip() : juce::Button({}) {}
    bool muted = false;
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        auto b = getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(muted ? Colours::accent : (over ? Colours::track : Colours::padBg));
        g.fillRoundedRectangle(b, 3.f);
        if (down) { g.setColour(Colours::shade(0.2f)); g.fillRoundedRectangle(b, 3.f); }
        g.setColour(muted ? Colours::onAccent : Colours::dim);
        g.setFont(uiFont(10.5f, true));
        g.drawText(getButtonText(), getLocalBounds(), juce::Justification::centred, false);
    }
};

class SongPanel::RowView : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit RowView(SongPanel& o) : owner(o) {
        styleBar(pattern, 1.0, 16.0, 1.0, [](double v) { return "Pattern " + juce::String(int(v)); });
        styleBar(repeats, 1.0, 64.0, 1.0, [](double v) { const int n = int(v); return n == 1 ? juce::String("Once") : juce::String(n) + " times"; });
        pattern.setMouseDragSensitivity(120); repeats.setMouseDragSensitivity(240);
        addAndMakeVisible(pattern); addAndMakeVisible(repeats);
        pattern.onValueChange = [this] {
            const int v = int(pattern.getValue()) - 1;
            owner.edit("Song row pattern", [r = row, v](seq::Song& s) { if (r < s.numRows) s.rows[r].pattern = uint8_t(v); }, true);
        };
        repeats.onValueChange = [this] {
            const int v = int(repeats.getValue());
            owner.edit("Song row repeats", [r = row, v](seq::Song& s) { if (r < s.numRows) s.rows[r].repeats = uint8_t(v); }, true);
        };
        pattern.setTooltip("Pattern for this row. Drag to change.");
        repeats.setTooltip("Repeats. Drag to change.");
        for (int t = 0; t < numTracks(); ++t) {
            auto& b = mutes[size_t(t)];
            b.setButtonText(juce::String(t + 1));
            b.setTooltip("Track " + juce::String(t + 1) + ". Click to mute it in this row.");
            b.onClick = [this, t] {
                owner.edit("Song row mutes", [r = row, t](seq::Song& s) { if (r < s.numRows) s.rows[r].mutes ^= uint16_t(1u << t); });
            };
            addAndMakeVisible(b);
        }
    }
    void set(int r, const seq::SongRow& data, int64_t startStep, bool sel, bool playing) {
        row = r; selected = sel; this->playing = playing; start = startStep;
        len = owner.proc.sequencer().rowSteps(data);
        {
            const auto& P = owner.proc.sequencer().state().patterns[size_t(std::min<int>(data.pattern, seq::NumPatterns - 1))];
            const int longest = seq::longestSpan(P);
            cut = longest > P.length;
            setTooltip(cut ? "Pattern " + juce::String(data.pattern + 1) + " has tracks " + juce::String(longest) + " steps long, but its Pattern length is "
                             + juce::String(int(P.length)) + ", so this row stops them after step " + juce::String(int(P.length)) + ". Fit lengths fixes it."
                           : juce::String());
        }
        pattern.setValue(data.pattern + 1, juce::dontSendNotification);
        repeats.setValue(data.repeats, juce::dontSendNotification);
        for (int t = 0; t < numTracks(); ++t) {
            mutes[size_t(t)].muted = (data.mutes >> t) & 1;
            mutes[size_t(t)].repaint();
        }
        for (auto* s : { &pattern, &repeats }) { s->setColour(juce::Slider::textBoxTextColourId, Colours::text); s->updateText(); }
        repaint();
    }
    void paint(juce::Graphics& g) override {
        const auto b = getLocalBounds().toFloat().reduced(0.f, 1.f);
        if (playing) { g.setColour(Colours::accent.withAlpha(0.22f)); g.fillRoundedRectangle(b, 4.f); }
        else if (selected) { g.setColour(Colours::text.withAlpha(0.08f)); g.fillRoundedRectangle(b, 4.f); }
        if (selected) { g.setColour(Colours::accent.withAlpha(0.7f)); g.drawRoundedRectangle(b.reduced(0.5f), 4.f, 1.f); }
        g.setColour(playing ? Colours::accent : Colours::text); g.setFont(uiFont(13.f, true));
        g.drawText(juce::String(row + 1), 6, 0, 26, getHeight(), juce::Justification::centredRight);
        g.setColour(Colours::dim); g.setFont(uiFont(11.5f));
        const auto bar = [](int64_t s) { return juce::String(s / 16 + 1) + (s % 16 ? "." + juce::String(s % 16 / 4 + 1) : juce::String()); };
        const juce::String where = "bar " + bar(start) + (len >= 16 ? ",  " + juce::String(double(len) / 16.0, len % 16 ? 2 : 0) + (len == 16 ? " bar" : " bars")
                                                                 : ",  " + juce::String(len) + " steps");
        if (cut) { g.setColour(Colours::accent); g.setFont(uiFont(11.5f, true)); }
        g.drawText(where, getWidth() - 130, 0, 124, getHeight(), juce::Justification::centredRight);
    }
    void resized() override {
        auto r = getLocalBounds().reduced(0, 2);
        r.removeFromLeft(40);
        pattern.setBounds(r.removeFromLeft(104)); r.removeFromLeft(6);
        repeats.setBounds(r.removeFromLeft(88)); r.removeFromLeft(14);
        for (int t = 0; t < numTracks(); ++t) {
            mutes[size_t(t)].setBounds(r.removeFromLeft(26).reduced(0, 2)); r.removeFromLeft(2);
        }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        owner.list.selectRow(row);
        if (e.getNumberOfClicks() == 2) owner.playFrom(row);
    }
    int row = 0;
private:
    SongPanel& owner;
    juce::Slider pattern, repeats;
    std::array<MuteChip, 16> mutes;
    static int numTracks() { return std::min(16, int(drums::kitSlots().size())); }
    bool selected = false, playing = false, cut = false;
    int64_t start = 0; int len = 16;
};

SongPanel::SongPanel(DrumSynthProcessor& p) : proc(p)
{
    for (auto* b : { &modeButton, &loopButton, &closeButton, &addButton, &dupButton, &deleteButton, &upButton, &downButton, &playButton, &fitButton })
        addAndMakeVisible(*b);
    fitButton.onClick = [this] { fitLengths(); };
    fitButton.setTooltip("Sets each pattern in the song to the length of its longest track, so its rows play every step");
    modeButton.onClick = [this] {
        const bool on = !proc.sequencer().song().enabled;
        const int pat = proc.sequencer().current.load();
        edit(on ? "Song mode on" : "Song mode off", [on, pat](seq::Song& s) {
            s.enabled = on;
            if (on && s.numRows == 0) { s.numRows = 1; s.rows[0] = { uint8_t(pat), 1, 0 }; }
        });
        status = on ? "Song mode: the patterns follow the rows below." : "Song mode off: patterns play as you pick them.";
    };
    loopButton.onClick = [this] { edit("Song loop", [](seq::Song& s) { s.loop = !s.loop; }); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    setRole(closeButton, Role::Close);
    addButton.onClick = [this] { addRow(false); };
    dupButton.onClick = [this] { addRow(true); };
    deleteButton.onClick = [this] { deleteRow(); };
    setRole(deleteButton, Role::Danger);
    upButton.onClick = [this] { moveRow(-1); };
    downButton.onClick = [this] { moveRow(1); };
    playButton.onClick = [this] { playFrom(list.getSelectedRow()); };
    setRole(playButton, Role::Go);
    modeButton.setTooltip("On: the rows choose the pattern. Off: choose patterns by hand.");
    loopButton.setTooltip("Go back to the first row after the last");
    addButton.setTooltip("Add a row with the current pattern below the selected row");
    dupButton.setTooltip("Copy the selected row");
    playButton.setTooltip("Play from the selected row. Double-clicking a row does the same. In a DAW, move the DAW playhead.");
    list.setRowHeight(30);
    list.setColour(juce::ListBox::backgroundColourId, Colours::well);
    list.setOutlineThickness(0);
    list.setMultipleSelectionEnabled(false);
    addAndMakeVisible(list);
    refresh();
}

void SongPanel::restyle() { list.setColour(juce::ListBox::backgroundColourId, Colours::well); refresh(); }

int SongPanel::getNumRows() { return proc.sequencer().song().numRows; }

void SongPanel::edit(const juce::String& name, const std::function<void(seq::Song&)>& fn, bool merge)
{
    proc.history().editSong(name, fn, merge);
    refresh();
    if (onChanged) onChanged();
}

void SongPanel::refresh()
{
    const auto& s = proc.sequencer().song();
    styleToggle(modeButton, s.enabled);
    styleToggle(loopButton, s.loop);
    modeButton.setButtonText(s.enabled ? "Song mode on" : "Song mode off");
    for (auto* b : { &addButton, &dupButton, &deleteButton, &upButton, &downButton, &playButton, &closeButton, &fitButton }) styleToggle(*b, false);
    fitButton.setVisible(!shortPatterns().isEmpty());
    styleToggle(fitButton, fitButton.isVisible());
    const int sel = list.getSelectedRow();
    list.updateContent();
    if (sel >= s.numRows) list.selectRow(s.numRows - 1);
    for (int r = 0; r < s.numRows; ++r)
        if (auto* c = dynamic_cast<RowView*>(list.getComponentForRowNumber(r)))
            c->set(r, s.rows[r], proc.sequencer().rowStart(r), r == list.getSelectedRow(), r == proc.sequencer().songRow.load());
    shownRow = proc.sequencer().songRow.load();
    repaint();
}

void SongPanel::tick()
{
    const int r = proc.sequencer().songRow.load();
    if (r != shownRow || fitButton.isVisible() == shortPatterns().isEmpty()) {   // the row moved, or a length changed elsewhere
        refresh();
        if (r >= 0) list.scrollToEnsureRowIsOnscreen(r);
    }
}

juce::Component* SongPanel::refreshComponentForRow(int row, bool selected, juce::Component* existing)
{
    const auto& s = proc.sequencer().song();
    if (row < 0 || row >= s.numRows) { delete existing; return nullptr; }
    auto* v = dynamic_cast<RowView*>(existing);
    if (v == nullptr) { delete existing; v = new RowView(*this); }
    v->set(row, s.rows[row], proc.sequencer().rowStart(row), selected, row == proc.sequencer().songRow.load());
    return v;
}

void SongPanel::listBoxItemDoubleClicked(int row, const juce::MouseEvent&) { playFrom(row); }

void SongPanel::playFrom(int row)
{
    if (row < 0) { status = "Select a row first."; repaint(); return; }
    if (!proc.sequencer().song().enabled) edit("Song mode on", [](seq::Song& s) { s.enabled = true; });
    status = proc.playFromRow(row) ? "Playing from row " + juce::String(row + 1) + "."
                                   : juce::String("Your DAW is playing: move its playhead to bar ") + juce::String(proc.sequencer().rowStart(row) / 16 + 1) + " instead.";
    repaint();
}

void SongPanel::addRow(bool duplicate)
{
    const int sel = list.getSelectedRow();
    const int pat = proc.sequencer().current.load();
    if (proc.sequencer().song().numRows >= seq::Song::MaxRows) { status = "The song is full (128 rows)."; repaint(); return; }
    if (duplicate && sel < 0) { status = "Select a row to copy."; repaint(); return; }
    const int at = sel < 0 ? proc.sequencer().song().numRows : sel + 1;
    edit(duplicate ? "Duplicate row" : "Add row", [=](seq::Song& s) {
        const seq::SongRow r = duplicate ? s.rows[sel] : seq::SongRow { uint8_t(pat), 1, 0 };
        for (int i = s.numRows; i > at; --i) s.rows[i] = s.rows[i - 1];
        s.rows[at] = r; ++s.numRows;
    });
    list.selectRow(at);
    refresh();
}

void SongPanel::deleteRow()
{
    const int sel = list.getSelectedRow();
    if (sel < 0) { status = "Select a row to delete."; repaint(); return; }
    edit("Delete row", [sel](seq::Song& s) {
        if (sel >= s.numRows) return;
        for (int i = sel; i < s.numRows - 1; ++i) s.rows[i] = s.rows[i + 1];
        --s.numRows;
    });
    list.selectRow(juce::jmin(sel, proc.sequencer().song().numRows - 1));
    refresh();
}

void SongPanel::moveRow(int dir)
{
    const int sel = list.getSelectedRow(), to = sel + dir;
    if (sel < 0 || to < 0 || to >= proc.sequencer().song().numRows) return;
    edit("Move row", [sel, to](seq::Song& s) { std::swap(s.rows[sel], s.rows[to]); });
    list.selectRow(to);
    refresh();
}

juce::Array<int> SongPanel::shortPatterns() const
{
    juce::Array<int> out;
    const auto& s = proc.sequencer().song();
    for (int r = 0; r < s.numRows; ++r) {
        const int pat = std::min<int>(s.rows[r].pattern, seq::NumPatterns - 1);
        if (seq::cutShort(proc.sequencer().state().patterns[size_t(pat)])) out.addIfNotAlreadyThere(pat);
    }
    return out;
}

void SongPanel::fitLengths()
{
    const auto pats = shortPatterns();
    if (pats.isEmpty()) return;
    {
        UndoHistory::Group g(proc.history(), "Fit lengths");
        for (int pat : pats)
            proc.history().editPattern(pat, "Fit lengths", [pat](seq::State& st) {
                auto& P = st.patterns[size_t(pat)];
                P.length = uint8_t(std::max<int>(P.length, seq::longestSpan(P)));
            });
    }
    juce::StringArray names; for (int p : pats) names.add(juce::String(p + 1));
    status = (pats.size() == 1 ? "Pattern " : "Patterns ") + names.joinIntoString(", ") + " now last as long as their longest track.";
    refresh();
    if (onChanged) onChanged();
}

void SongPanel::paint(juce::Graphics& g)
{
    const auto& s = proc.sequencer().song();
    const bool anyShort = fitButton.isVisible();
    drawPanelFrame(g, getLocalBounds().toFloat(), "Song",
                   status.isNotEmpty() ? status
                   : anyShort ? juce::String("Some rows stop tracks before their last step, because the track is longer than the Pattern length. Fit lengths fixes them.")
                   : juce::String("Rows play in order from bar 1 of your DAW (or when you press Play). Double-click a row to play from it."));
    const int64_t steps = proc.sequencer().songSteps();
    const double bpm = juce::jmax(20.f, proc.currentTempo());
    const double secs = double(steps) / 4.0 * 60.0 / bpm;
    g.setColour(Colours::dim); g.setFont(uiFont(11.5f));
    const juce::String len = s.numRows == 0 ? juce::String("No rows yet")
        : juce::String(s.numRows) + (s.numRows == 1 ? " row, " : " rows, ") + juce::String(double(steps) / 16.0, steps % 16 ? 2 : 0) + " bars\n"
          + juce::String(int(secs) / 60) + ":" + juce::String(int(secs) % 60).paddedLeft('0', 2) + " at " + juce::String(bpm, 0) + " BPM";
    g.drawText(len.replace("\n", ",  "), 70, 10, (fitButton.isVisible() ? fitButton.getX() : modeButton.getX()) - 84, 22, juce::Justification::centredLeft, true);
    if (s.numRows == 0) {
        g.setColour(Colours::dim); g.setFont(uiFont(13.f));
        g.drawFittedText("Add a row to start a song. Each row plays a pattern a number of times. The small buttons mute tracks in that row.",
                         list.getBounds().reduced(30, 20), juce::Justification::centred, 3);
    }
}

void SongPanel::resized()
{
    auto r = getLocalBounds().reduced(14);
    auto top = r.removeFromTop(24);
    closeButton.setBounds(top.removeFromRight(64)); top.removeFromRight(12);
    loopButton.setBounds(top.removeFromRight(56)); top.removeFromRight(4);
    modeButton.setBounds(top.removeFromRight(118)); top.removeFromRight(12);
    fitButton.setBounds(top.removeFromRight(96));
    r.removeFromTop(28);
    auto side = r.removeFromRight(150);
    r.removeFromRight(14);
    list.setBounds(r);
    for (auto* b : { &addButton, &dupButton, &deleteButton, &upButton, &downButton, &playButton }) {
        b->setBounds(side.removeFromTop(23)); side.removeFromTop(4);
        if (b == &deleteButton || b == &downButton) side.removeFromTop(6);
    }
}

// ---------------------------------------------------------------------------
std::vector<float> EqCurve::values() const
{
    std::vector<float> v;
    for (auto* p : prms) v.push_back(p ? p->convertFrom0to1(p->getValue()) : 0.f);
    return v;
}

void EqCurve::timerCallback()
{
    auto v = values();
    if (v != shown) { shown = std::move(v); repaint(); }
}

void EqCurve::paint(juce::Graphics& g)
{
    if (shown.empty()) shown = values();
    const auto b = getLocalBounds().toFloat();
    g.setColour(Colours::well);
    g.fillRoundedRectangle(b, 6.f);
    const auto plot = b.reduced(34.f, 8.f).withTrimmedBottom(10.f);
    const double lo = std::log(20.0), hi = std::log(20000.0), range = 13.0;
    auto xOf = [&](double f) { return plot.getX() + float((std::log(f) - lo) / (hi - lo)) * plot.getWidth(); };
    auto yOf = [&](double db) { return plot.getCentreY() - float(std::clamp(db, -range, range) / range) * plot.getHeight() * 0.5f; };
    g.setFont(uiFont(10.5f));
    for (double f : { 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0 }) {
        const float x = xOf(f);
        g.setColour(Colours::gridFaint); g.drawVerticalLine(int(x), plot.getY(), plot.getBottom());
        g.setColour(Colours::dim);
        g.drawText(f >= 1000.0 ? juce::String(int(f / 1000.0)) + "k" : juce::String(int(f)), int(x) - 20, int(plot.getBottom()) + 1, 40, 12, juce::Justification::centred);
    }
    for (int db : { -12, 0, 12 }) {
        const float y = yOf(db);
        g.setColour(db == 0 ? Colours::grid.brighter(0.2f) : Colours::gridFaint); g.drawHorizontalLine(int(y), plot.getX(), plot.getRight());
        if (db == 0) { for (int d : { -6, 6 }) { g.setColour(Colours::gridFaint.withMultipliedAlpha(0.6f)); g.drawHorizontalLine(int(yOf(d)), plot.getX(), plot.getRight()); } }
        g.setColour(Colours::dim);
        g.drawText((db > 0 ? "+" : "") + juce::String(db), int(b.getX()) + 2, int(y) - 6, 28, 12, juce::Justification::centredRight);
    }
    juce::Path curve;
    const int n = juce::jmax(2, int(plot.getWidth() / 2.f));
    for (int i = 0; i <= n; ++i) {
        const double f = std::exp(lo + (hi - lo) * double(i) / double(n));
        const double db = master ? drums::MasterEq::responseDb(fs, shown.data(), f) : drums::TrackEq::responseDb(fs, shown.data(), f);
        const float x = plot.getX() + plot.getWidth() * float(i) / float(n), y = yOf(db);
        if (i == 0) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
    }
    const auto c = master ? Colours::kit : Colours::accent;
    juce::Path fill(curve);
    fill.lineTo(plot.getRight(), yOf(0.0)); fill.lineTo(plot.getX(), yOf(0.0)); fill.closeSubPath();
    g.setColour(c.withAlpha(0.12f)); g.fillPath(fill);
    g.setColour(c); g.strokePath(curve, juce::PathStrokeType(2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

} // namespace ui

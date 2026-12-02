// The Notes panel (v0.28): a key and scale, a pitch lane over the steps and a
// keyboard, for putting melodies into a track. It opens over the knob panel.

#include "PluginEditor.h"
#include "Scales.h"

namespace ui {

Melody Melody::get(const DrumSynthProcessor& p)
{
    const auto& st = p.apvts.state;
    Melody m;
    m.root = juce::jlimit(0, 11, int(st.getProperty("keyRoot", 0)));
    m.scale = juce::jlimit(0, int(drums::scaleList().size()) - 1, int(st.getProperty("keyScale", 0)));
    m.octave = juce::jlimit(0, 6, int(st.getProperty("keyOctave", 2)));
    m.mode = juce::jlimit(0, 2, int(st.getProperty("keyMode", 0)));
    m.inKey = bool(st.getProperty("keyInKey", false));
    return m;
}

void Melody::put(DrumSynthProcessor& p) const
{
    auto& st = p.apvts.state;
    st.setProperty("keyRoot", root, nullptr);
    st.setProperty("keyScale", scale, nullptr);
    st.setProperty("keyOctave", octave, nullptr);
    st.setProperty("keyMode", mode, nullptr);
    st.setProperty("keyInKey", inKey, nullptr);
    p.setMusicalKey(root, scale);   // the chords built from the key follow it
}

static const char* qwertyKeys = "AWSEDFTGYHUJKOLP;'";   // C up to F an octave higher, as on most software keyboards

KeysPanel::KeysPanel(DrumSynthProcessor& p) : proc(p)
{
    addAndMakeVisible(closeButton);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    setRole(closeButton, Role::Close);

    keyLabel.setText("Key", juce::dontSendNotification);
    scaleLabel.setText("Scale", juce::dontSendNotification);
    for (auto* l : { &keyLabel, &scaleLabel }) { l->setFont(uiFont(12.f)); l->setJustificationType(juce::Justification::centredRight); addAndMakeVisible(*l); }

    for (int i = 0; i < 12; ++i) rootBox.addItem(drums::pitchClassName(i), i + 1);
    rootBox.setTooltip("The key note. The lane starts on it, and In key and the scale are built from it.");
    rootBox.onChange = [this] {
        auto m = Melody::get(proc); m.root = rootBox.getSelectedId() - 1; m.put(proc);
        layoutRows(); repaint(); if (onSettings) onSettings();
    };
    addAndMakeVisible(rootBox);

    const char* group = nullptr;
    for (size_t i = 0; i < drums::scaleList().size(); ++i) {
        const auto& sc = drums::scaleList()[i];
        if (group == nullptr || std::string(group) != sc.group) { scaleBox.addSectionHeading(sc.group); group = sc.group; }
        scaleBox.addItem(sc.name, int(i) + 1);
    }
    scaleBox.setTooltip("The scale. Notes outside it are marked in the lane and on the keyboard.");
    scaleBox.onChange = [this] {
        auto m = Melody::get(proc); m.scale = scaleBox.getSelectedId() - 1; m.put(proc);
        layoutRows(); repaint(); if (onSettings) onSettings();
    };
    addAndMakeVisible(scaleBox);

    inKeyButton.setTooltip("Show only the scale's notes in the lane, and move keys outside it to the nearest note in it");
    inKeyButton.onClick = [this] {
        auto m = Melody::get(proc); m.inKey = !m.inKey; m.put(proc);
        styleToggle(inKeyButton, m.inKey); layoutRows(); repaint(); if (onSettings) onSettings();
    };
    addAndMakeVisible(inKeyButton);

    const char* modeNames[] = { "Hold step + key", "Step record", "Live record" };
    const char* modeTips[] = {
        "Hold a step down, or pick a column in the lane, and play a key. The note goes on that step.",
        "Each key goes on the step under the cursor, and the cursor moves on",
        "Press Play and play. Each key goes on the nearest step as the pattern goes round.",
    };
    for (int i = 0; i < 3; ++i) {
        auto& b = modeButtons[size_t(i)];
        b.setButtonText(modeNames[i]);
        b.setTooltip(modeTips[i]);
        b.onClick = [this, i] {
            auto m = Melody::get(proc); m.mode = i; m.put(proc);
            restyle(); if (onSettings) onSettings();
        };
        addAndMakeVisible(b);
    }

    octDown.setTooltip("The keyboard an octave down (Z on the computer's keyboard)");
    octUp.setTooltip("The keyboard an octave up (X on the computer's keyboard)");
    octDown.onClick = [this] { auto m = Melody::get(proc); m.octave = juce::jmax(0, m.octave - 1); m.put(proc); layoutRows(); repaint(); if (onSettings) onSettings(); };
    octUp.onClick = [this] { auto m = Melody::get(proc); m.octave = juce::jmin(6, m.octave + 1); m.put(proc); layoutRows(); repaint(); if (onSettings) onSettings(); };
    restButton.setTooltip("Step record: leave the step under the cursor empty and move on");
    tieButton.setTooltip("Step record: carry the last note on through the step under the cursor, without playing it again");
    restButton.onClick = [this] { if (onRest) onRest(); };
    tieButton.onClick = [this] { if (onTie) onTie(); };
    for (auto* b : { &octDown, &octUp, &restButton, &tieButton }) addAndMakeVisible(*b);
    refresh();
}

void KeysPanel::refresh()
{
    const auto m = Melody::get(proc);
    rootBox.setSelectedId(m.root + 1, juce::dontSendNotification);
    scaleBox.setSelectedId(m.scale + 1, juce::dontSendNotification);
    restyle();
    layoutRows();
    repaint();
}

void KeysPanel::restyle()
{
    const auto m = Melody::get(proc);
    styleToggle(inKeyButton, m.inKey);
    for (int i = 0; i < 3; ++i) styleToggle(modeButtons[size_t(i)], m.mode == i);
    restButton.setEnabled(m.mode == Melody::Step);
    tieButton.setEnabled(m.mode == Melody::Step);
    repaint();
}

void KeysPanel::setKeyLit(int note, bool on)
{
    if (note >= 0 && note < 128 && lit[size_t(note)] != on) { lit[size_t(note)] = on; repaint(keys.expanded(2)); }
}

void KeysPanel::layoutRows()
{
    const auto m = Melody::get(proc);
    rows.clear();
    const int lo = m.laneBase(), hi = lo + 24;
    for (int n = hi; n >= lo; --n)
        if (!m.inKey || drums::inScale(n, m.root, m.scale)) rows.push_back(n);
}

int KeysPanel::rowFor(int note) const
{
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i] == note) return int(i);
    return -1;
}

juce::Rectangle<float> KeysPanel::laneCell(int column, int note) const
{
    const int r = rowFor(note);
    if (r < 0 || rows.empty()) return {};
    const float cw = float(lane.getWidth()) / 16.f, rh = float(lane.getHeight()) / float(rows.size());
    return { float(lane.getX()) + cw * float(column), float(lane.getY()) + rh * float(r), cw, rh };
}

// The keyboard: two octaves from C(octave), and the C above.
juce::Rectangle<float> KeysPanel::keyRect(int note) const
{
    const int base = Melody::get(proc).keyboardBase();
    if (note < base || note > base + 24) return {};
    const float ww = float(keys.getWidth()) / 15.f;
    int whites = 0;
    for (int n = base; n < note; ++n) if (!isBlack(n)) ++whites;
    if (!isBlack(note)) return { float(keys.getX()) + ww * float(whites), float(keys.getY()), ww, float(keys.getHeight()) };
    const float bw = ww * 0.62f;
    return { float(keys.getX()) + ww * float(whites) - bw * 0.5f, float(keys.getY()), bw, float(keys.getHeight()) * 0.6f };
}

int KeysPanel::keyAt(juce::Point<int> p) const
{
    if (!keys.contains(p)) return -1;
    const int base = Melody::get(proc).keyboardBase();
    for (int n = base; n <= base + 24; ++n) if (isBlack(n) && keyRect(n).contains(p.toFloat())) return n;
    for (int n = base; n <= base + 24; ++n) if (!isBlack(n) && keyRect(n).contains(p.toFloat())) return n;
    return -1;
}

void KeysPanel::resized()
{
    closeButton.setBounds(getWidth() - 74, 8, 62, 24);
    auto area = getLocalBounds().reduced(14, 0).withTrimmedTop(58).withTrimmedBottom(12);
    auto top = area.removeFromTop(26);
    keyLabel.setBounds(top.removeFromLeft(34)); top.removeFromLeft(4);
    rootBox.setBounds(top.removeFromLeft(64)); top.removeFromLeft(14);
    scaleLabel.setBounds(top.removeFromLeft(42)); top.removeFromLeft(4);
    scaleBox.setBounds(top.removeFromLeft(220)); top.removeFromLeft(8);
    inKeyButton.setBounds(top.removeFromLeft(66));
    for (int i = 2; i >= 0; --i) { modeButtons[size_t(i)].setBounds(top.removeFromRight(i == 0 ? 124 : 104)); top.removeFromRight(4); }
    area.removeFromTop(12);

    // the lane on the left, the keyboard on the right
    auto right = area.removeFromRight(juce::jmin(470, area.getWidth() / 2 - 20));
    area.removeFromRight(18);
    laneLabels = area.removeFromLeft(40);
    lane = area;
    auto buttons = right.removeFromBottom(26);
    right.removeFromBottom(8);
    keys = right;
    octDown.setBounds(buttons.removeFromLeft(56)); buttons.removeFromLeft(4);
    octUp.setBounds(buttons.removeFromLeft(56));
    tieButton.setBounds(buttons.removeFromRight(60)); buttons.removeFromRight(4);
    restButton.setBounds(buttons.removeFromRight(60));
    layoutRows();
}

void KeysPanel::paint(juce::Graphics& g)
{
    const auto v = view ? view() : KeysView {};
    const auto m = Melody::get(proc);
    juce::String help;
    if (!v.notes)
        help = "Track " + v.track + " is on " + v.machine + ". Notes go on the Bass, FM Synth and Sample machines (pick one in the Sound page's menu).";
    else if (m.mode == Melody::Hold) help = "Hold a step down, or click a column in the lane, then play a key: the note goes on that step. Click the lane to draw a tune.";
    else if (m.mode == Melody::Step) help = "Each key goes on the step under the cursor and moves it on. Click a column to move the cursor. Rest leaves a step empty, Tie carries the last note on.";
    else help = "Press Play and play the keyboard, a MIDI keyboard or the computer's keys. Each note lands on the nearest step.";
    if (v.chords) help << " Keys played together make a chord, and so does Shift-clicking the lane or the keys.";
    drawPanelFrame(g, getLocalBounds().toFloat(), "Notes for " + v.track, help);

    // the scale's notes, beside the In key button
    {
        juce::String names;
        for (int st : drums::scaleAt(m.scale).steps) names << drums::pitchClassName(m.root + st) << " ";
        g.setColour(Colours::dim); g.setFont(uiFont(12.f));
        const int x = inKeyButton.getRight() + 12;
        g.drawText(names.trim(), x, inKeyButton.getY(), juce::jmax(0, modeButtons[0].getX() - x - 8), inKeyButton.getHeight(), juce::Justification::centredLeft, true);
    }

    // ---- the lane -------------------------------------------------------
    g.setColour(Colours::well);
    g.fillRoundedRectangle(lane.toFloat().expanded(2.f), 4.f);
    const float cw = float(lane.getWidth()) / 16.f;
    const float rh = rows.empty() ? 1.f : float(lane.getHeight()) / float(rows.size());
    for (size_t r = 0; r < rows.size(); ++r) {
        const int n = rows[r];
        const bool isRoot = ((n - m.root) % 12 + 12) % 12 == 0;
        const bool out = !drums::inScale(n, m.root, m.scale);
        const float y = float(lane.getY()) + rh * float(r);
        if (isRoot) { g.setColour(Colours::grid); g.fillRect(float(lane.getX()), y, float(lane.getWidth()), rh); }
        else if (out) { g.setColour(Colours::gridFaint.withAlpha(0.6f)); g.fillRect(float(lane.getX()), y, float(lane.getWidth()), rh); }
        if (m.inKey || isRoot || n % 12 == 0 || rh >= 11.f) {
            g.setColour(isRoot ? Colours::accent.withAlpha(0.85f) : (out ? Colours::dim.withAlpha(0.5f) : Colours::dim));
            g.setFont(uiFont(juce::jlimit(8.f, 11.f, rh), isRoot));
            g.drawText(drums::noteName(n), laneLabels.getX(), int(y), laneLabels.getWidth() - 6, int(std::ceil(rh)), juce::Justification::centredRight);
        }
    }
    for (int c = 0; c <= 16; ++c) {   // column lines, stronger every four
        g.setColour(c % 4 == 0 ? Colours::track : Colours::grid);
        g.fillRect(float(lane.getX()) + cw * float(c) - 0.5f, float(lane.getY()), 1.f, float(lane.getHeight()));
    }
    for (int c = 0; c < 16; ++c) {
        const auto col = juce::Rectangle<float>(float(lane.getX()) + cw * float(c), float(lane.getY()), cw, float(lane.getHeight()));
        if (v.page * 16 + c >= v.length) { g.setColour(Colours::bg.withAlpha(0.6f)); g.fillRect(col); continue; }
        if (c == v.playing) { g.setColour(Colours::shine(0.06f)); g.fillRect(col); }
        if (c == v.target && m.mode == Melody::Hold) { g.setColour(Colours::accent.withAlpha(0.10f)); g.fillRect(col); }
        if (c == v.cursor && m.mode == Melody::Step) { g.setColour(Colours::outline.withAlpha(0.7f)); g.drawRect(col.reduced(1.f), 1.5f); }
        const int n = v.note[size_t(c)];
        if (n < 0 || !v.notes) continue;
        const auto& notesHere = v.chord[size_t(c)].empty() ? std::vector<int> { n } : v.chord[size_t(c)];
        bool above = false, below = false;
        for (int nn : notesHere) {
            const auto cell = laneCell(c, nn);
            if (cell.isEmpty()) { (!rows.empty() && nn > rows.front() ? above : below) = true; continue; }
            const bool out = !drums::inScale(nn, m.root, m.scale);
            auto c2 = cell.reduced(1.5f, rh > 8.f ? 1.f : 0.f);
            if (v.tie[size_t(c)]) c2 = c2.withX(c2.getX() - 3.f).withWidth(c2.getWidth() + 3.f);   // joined to the note before
            juce::Colour fill = out ? juce::Colour(0xffc46a5a) : Colours::accent;
            if (v.hold[size_t(c)] > 1.f) {   // held for longer than its step: a tail as far as it lasts
                const float right = juce::jmin(float(lane.getRight()), cell.getX() + cw * v.hold[size_t(c)]);
                g.setColour(fill.withAlpha(0.35f));
                g.fillRect(juce::Rectangle<float>(cell.getRight() - 1.5f, cell.getCentreY() - juce::jmin(2.f, cell.getHeight() * 0.3f), juce::jmax(0.f, right - cell.getRight()), juce::jmin(4.f, cell.getHeight() * 0.6f)));
            }
            if (v.tie[size_t(c)]) fill = fill.withMultipliedBrightness(0.7f);
            if (!v.locked[size_t(c)]) fill = fill.withAlpha(0.55f);   // a trig playing the knob's note
            g.setColour(fill);
            g.fillRoundedRectangle(c2, 2.5f);
        }
        for (int edge = 0; edge < 2; ++edge) {   // notes outside the lane: a mark at the top or bottom edge
            if (!(edge == 0 ? above : below)) continue;
            g.setColour(Colours::accent.withAlpha(0.8f));
            juce::Path tri;
            const float cx = col.getCentreX(), ey = edge == 0 ? col.getY() + 2.f : col.getBottom() - 2.f, d = edge == 0 ? 5.f : -5.f;
            tri.addTriangle(cx - 4.f, ey + d, cx + 4.f, ey + d, cx, ey);
            g.fillPath(tri);
        }
    }

    // ---- the keyboard ---------------------------------------------------
    const int base = m.keyboardBase();
    auto keyFill = [&](int n) {
        const bool ok = !m.inKey || drums::inScale(n, m.root, m.scale);
        if (lit[size_t(n)] || n == mouseKey) return Colours::accent;
        if (isBlack(n)) return ok ? juce::Colour(0xff0f1012) : juce::Colour(0xff34363b);
        return ok ? juce::Colour(0xffe7e3da) : juce::Colour(0xff8a877f);
    };
    for (int n = base; n <= base + 24; ++n) {
        if (isBlack(n)) continue;
        const auto r = keyRect(n).reduced(1.f, 0.f);
        g.setColour(keyFill(n)); g.fillRoundedRectangle(r, 3.f);
        g.setColour(juce::Colour(0xff2a2c30)); g.setFont(uiFont(10.f));
        const int k = n - base;
        if (k < 18) g.drawText(juce::String::charToString(juce::juce_wchar(qwertyKeys[k])), r.withTrimmedBottom(4.f).toNearestInt(), juce::Justification::centredBottom);
        if (n % 12 == 0) {
            g.setFont(uiFont(10.f, true));
            g.drawText(drums::noteName(n), r.withTrimmedBottom(18.f).toNearestInt(), juce::Justification::centredBottom);
        }
    }
    for (int n = base; n <= base + 24; ++n) {
        if (!isBlack(n)) continue;
        const auto r = keyRect(n);
        g.setColour(keyFill(n)); g.fillRoundedRectangle(r, 2.f);
        const int k = n - base;
        if (k < 18) {
            g.setColour(juce::Colour(0xff9a9fa8)); g.setFont(uiFont(9.f));
            g.drawText(juce::String::charToString(juce::juce_wchar(qwertyKeys[k])), r.withTrimmedBottom(3.f).toNearestInt(), juce::Justification::centredBottom);
        }
    }
    g.setColour(Colours::dim); g.setFont(uiFont(11.f));
    g.drawText("Keyboard from " + juce::String(drums::noteName(base)), octUp.getRight() + 8, octUp.getY(), 130, octUp.getHeight(), juce::Justification::centredLeft);
}

void KeysPanel::mouseDown(const juce::MouseEvent& e)
{
    const auto p = e.getPosition();
    if (lane.contains(p) && !rows.empty()) {
        const int c = juce::jlimit(0, 15, int(float(p.x - lane.getX()) / (float(lane.getWidth()) / 16.f)));
        const int r = juce::jlimit(0, int(rows.size()) - 1, int(float(p.y - lane.getY()) / (float(lane.getHeight()) / float(rows.size()))));
        if (onLane) onLane(c, rows[size_t(r)], e.mods.isShiftDown());
        repaint();
        return;
    }
    const int k = keyAt(p);
    if (k >= 0) {
        mouseKey = k;
        mouseAdd = e.mods.isShiftDown() && onKeyChord;   // Shift-click: into the chord on the step
        if (mouseAdd) onKeyChord(k, true, true);
        else if (onKey) onKey(k, true);
        repaint(keys.expanded(2));
    }
}

void KeysPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (mouseKey < 0) return;
    const int k = keyAt(e.getPosition());
    if (k >= 0 && k != mouseKey && !mouseAdd) {   // sliding along the keys plays each one
        if (onKey) onKey(mouseKey, false);
        mouseKey = k;
        if (onKey) onKey(k, true);
        repaint(keys.expanded(2));
    }
}

void KeysPanel::mouseUp(const juce::MouseEvent&)
{
    if (mouseKey < 0) return;
    if (mouseAdd) onKeyChord(mouseKey, false, false);
    else if (onKey) onKey(mouseKey, false);
    mouseKey = -1; mouseAdd = false;
    repaint(keys.expanded(2));
}

} // namespace ui

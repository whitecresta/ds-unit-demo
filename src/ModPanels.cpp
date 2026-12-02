// v0.22: the LFO and arp pages as pictures you play with, and choice
// parameters as chips. Every control still goes through a (hidden) knob's
// slider, so parameter locks, undo and automation behave as they do for knobs.

#include "PluginEditor.h"

namespace ui {

// ---- Ctl ---------------------------------------------------------------------
void Ctl::reset() const
{
    if (s == nullptr) return;
    if (auto* ls = dynamic_cast<LockableSlider*>(s); ls != nullptr && ls->onDoubleClickReset) { ls->onDoubleClickReset(); return; }
    if (s->isDoubleClickReturnEnabled()) tap(s->getDoubleClickReturnValue());
}

juce::Colour Ctl::colour() const
{
    switch (mode()) {
        case 1:  return Colours::text.withAlpha(0.55f);   // lock mode, not locked: the sound's own value
        case 2:  return Colours::lock;
        case 3:  return Colours::kit;
        default: return Colours::accent;
    }
}

namespace {
void drawChip(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text, bool on, juce::Colour lit, float font = 11.f)
{
    g.setColour(on ? lit : Colours::padBg);
    g.fillRoundedRectangle(r, 4.f);
    if (!on) {
        g.setColour(Colours::shine(0.06f));
        g.drawHorizontalLine(int(r.getY()) + 1, r.getX() + 3.f, r.getRight() - 3.f);
    }
    g.setColour(on ? (lit.getPerceivedBrightness() > 0.5f ? Colours::onAccent : juce::Colours::white) : Colours::text.withAlpha(0.8f));
    g.setFont(uiFont(font, on));
    g.drawFittedText(text, r.toNearestInt().reduced(2, 0), juce::Justification::centred, 1, 0.8f);
}

void drawRowLabel(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& text)
{
    g.setColour(Colours::dim);
    g.setFont(uiFont(11.f, true));
    g.drawText(text, r, juce::Justification::centredLeft);
}

bool isBlackKey(int k) { const int n = k % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }
}

// ---- ChoiceChips -------------------------------------------------------------
ChoiceChips::ChoiceChips(juce::Slider& s, juce::RangedAudioParameter* p, juce::StringArray n,
                         std::function<int(double)> ti, std::function<double(int)> tv)
    : ctl { &s, p }, names(std::move(n)), toIndex(std::move(ti)), toValue(std::move(tv))
{
    s.addListener(this);
    setRepaintsOnMouseActivity(false);
    setTooltip("Click to pick. Double-click to reset" + juce::String(ctl.lockMode() ? " (removes the lock)." : "."));
}

ChoiceChips::~ChoiceChips() { if (ctl.s) ctl.s->removeListener(this); }

juce::Rectangle<float> ChoiceChips::chip(int i) const
{
    const int n = juce::jmax(1, names.size());
    const float h = juce::jmin(19.f, float(getHeight() - 2) / float(n));
    const float top = 2.f;
    return { 4.f, top + float(i) * h, float(getWidth()) - 8.f, h - 2.f };
}

void ChoiceChips::paint(juce::Graphics& g)
{
    const int on = toIndex(ctl.get());
    for (int i = 0; i < names.size(); ++i) drawChip(g, chip(i), names[i], i == on, ctl.colour(), 10.5f);
}

void ChoiceChips::mouseDown(const juce::MouseEvent& e)
{
    for (int i = 0; i < names.size(); ++i)
        if (chip(i).expanded(0.f, 1.f).contains(e.position)) { ctl.tap(toValue(i)); repaint(); return; }
}

void ChoiceChips::mouseDoubleClick(const juce::MouseEvent&) { ctl.reset(); repaint(); }

// ---- LfoPanel ----------------------------------------------------------------
LfoPanel::LfoPanel(DrumSynthProcessor& p, int s, int which, std::array<Ctl, NumWhich> controls, juce::StringArray destNames,
                   std::array<bool, 2> on, juce::String n)
    : proc(p), slot(s), lfo(which), c(controls), dests(std::move(destNames)), active(on), note(std::move(n))
{
    setRepaintsOnMouseActivity(false);
}

namespace { constexpr float kLfoRight = 476.f, kLfoLabel = 62.f, kSyncW = 64.f; }

void LfoPanel::resized()
{
    const float h = float(getHeight());
    wave = { 0.f, 28.f, 440.f, h - 28.f - 34.f };
    fadeBar = { 0.f, wave.getBottom() + 8.f, 440.f, h - wave.getBottom() - 10.f };
    rows = { kLfoRight, 0.f, float(getWidth()) - kLfoRight, h };
    hzBar = { rows.getX() + kLfoLabel, 40.f, rows.getWidth() - kLfoLabel - kSyncW - 4.f, 41.f };
}

juce::Rectangle<float> LfoPanel::lfoChip(int i) const { return { float(i) * 76.f, 0.f, 70.f, 22.f }; }

juce::Rectangle<float> LfoPanel::waveTile(int i) const
{
    const float w = (rows.getWidth() - kLfoLabel - 6.f * 4.f) / 7.f;
    return { rows.getX() + kLfoLabel + float(i) * (w + 4.f), 0.f, w, 34.f };
}

juce::Rectangle<float> LfoPanel::rateChip(int i) const
{
    const float w = (hzBar.getWidth() - 6.f * 3.f) / 7.f;
    return { hzBar.getX() + float(i % 7) * (w + 3.f), 40.f + float(i / 7) * 22.f, w, 19.f };
}

juce::Rectangle<float> LfoPanel::syncChip(int i) const { return { hzBar.getRight() + 4.f, 40.f + float(i) * 22.f, kSyncW, 19.f }; }

juce::Rectangle<float> LfoPanel::modeChip(int i) const
{
    const float w = (rows.getWidth() - kLfoLabel - 4.f * 4.f) / 5.f;
    return { rows.getX() + kLfoLabel + float(i) * (w + 4.f), 87.f, w, 20.f };
}

juce::Rectangle<float> LfoPanel::destBox(int r) const { return { rows.getX() + kLfoLabel, 113.f + float(r) * 23.f, 190.f, 20.f }; }

juce::Rectangle<float> LfoPanel::depthBar(int r) const
{
    const auto d = destBox(r);
    return { d.getRight() + 8.f, d.getY(), rows.getRight() - d.getRight() - 8.f, d.getHeight() };
}

float LfoPanel::shapeAt(int w, double t) const
{
    const double cyc = std::floor(t);
    const float p = float(t - cyc);
    switch (w) {
        case 0: return p < 0.25f ? 4.f * p : (p < 0.75f ? 2.f - 4.f * p : 4.f * p - 4.f);
        case 1: return std::sin(juce::MathConstants<float>::twoPi * p);
        case 2: return p < 0.5f ? 1.f : -1.f;
        case 3: return 2.f * p - 1.f;
        case 4: return (std::exp(-5.f * p) - 0.006738f) / 0.993262f;
        case 5: return 1.f - p;
        default: {   // Random: a made-up but steady value per cycle, for the picture
            uint32_t x = uint32_t(int64_t(cyc) + 7) * 2654435761u;
            x ^= x >> 15; x *= 2246822519u; x ^= x >> 13;
            return float(x & 0xffff) / 32767.5f - 1.f;
        }
    }
}

void LfoPanel::tick()
{
    const float pos = proc.lfoPosition(slot, lfo), out = proc.lfoOutput(slot, lfo);
    if (std::abs(pos - shownPos) > 0.002f || std::abs(out - shownOut) > 0.002f) {
        shownPos = pos; shownOut = out;
        repaint(wave.toNearestInt().expanded(6));
    }
}

void LfoPanel::showOne(Which w)
{
    static const char* names[] = { "Rate", "Speed Mode", "Speed", "Wave", "Fade", "Phase", "Mode",
                                   "Destination 1", "Depth 1", "Destination 2", "Depth 2", "Destination 3", "Depth 3" };
    juce::String v = c[size_t(w)].text(c[size_t(w)].get());
    if (w == Dest1 || w == Dest2 || w == Dest3) { const int i = c[size_t(w)].index(); v = i > 0 && i < dests.size() ? dests[i] : juce::String("Nothing"); }
    if (onShow) onShow(names[w], v);
}

void LfoPanel::paint(juce::Graphics& g)
{
    const int waveIdx = c[Wave].index(), modeIdx = c[Mode].index(), rateIdx = c[Rate].index();
    const bool free = c[Sync].index() == 1;
    const double depth = c[Depth1].get(), phase = c[Phase].get(), fade = c[Fade].get();
    const bool unipolar = waveIdx == 4 || waveIdx == 5;

    // LFO 1 / LFO 2: which one the page shows (a dot: it moves something)
    {
        bool on = false;   // the shown one, as it is now
        for (int r = 0; r < drums::kLfoRoutes; ++r)
            on |= c[size_t(Dest1 + 2 * r)].index() > 0 && std::abs(c[size_t(Depth1 + 2 * r)].get()) > 1e-3;
        active[size_t(lfo)] = on;
    }
    for (int i = 0; i < 2; ++i) {
        const auto r = lfoChip(i);
        drawChip(g, r, "LFO " + juce::String(i + 1), i == lfo, Colours::mod, 12.f);
        if (active[size_t(i)]) {
            g.setColour(i == lfo ? Colours::onAccent : Colours::mod);
            g.fillEllipse(r.getRight() - 12.f, r.getCentreY() - 3.f, 6.f, 6.f);
        }
    }
    if (note.isNotEmpty()) {
        g.setColour(Colours::dim);
        g.setFont(uiFont(11.f));
        g.drawText(note, juce::Rectangle<float>(lfoChip(1).getRight() + 12.f, 0.f, wave.getRight() - lfoChip(1).getRight() - 12.f, 22.f),
                   juce::Justification::centredRight);
    }

    // the wave: two cycles from a hit, as it moves its first destination
    g.setColour(Colours::well);
    g.fillRoundedRectangle(wave, 6.f);
    g.setColour(Colours::shade(0.3f));
    g.drawRoundedRectangle(wave.reduced(0.5f), 6.f, 1.f);
    const auto in = wave.reduced(10.f, 12.f);
    const float mid = in.getCentreY(), amp = in.getHeight() * 0.5f;
    g.setColour(Colours::grid);
    g.drawHorizontalLine(int(mid), in.getX(), in.getRight());
    {
        const float x = in.getCentreX();
        const float dash[] = { 3.f, 3.f };
        g.drawDashedLine({ x, in.getY(), x, in.getBottom() }, dash, 2, 1.f);
    }
    const double fadeCycles = std::abs(fade) * 4.0;
    auto env = [&](double t) {
        if (fadeCycles < 1e-3) return 1.0;
        return fade < 0.0 ? juce::jlimit(0.0, 1.0, t / fadeCycles) : juce::jlimit(0.0, 1.0, 1.0 - t / fadeCycles);
    };
    auto stopAt = [&](double t) {   // One-shot and Half stop and hold their last value
        if (modeIdx == 3) return juce::jmin(t, 0.9999);
        if (modeIdx == 4) return juce::jmin(t, 0.4999);
        return t;
    };
    juce::Path full, real;
    const int steps = int(in.getWidth());
    for (int i = 0; i <= steps; ++i) {
        const double t = 2.0 * double(i) / double(steps);
        const float shape = shapeAt(waveIdx, stopAt(t) + phase);
        const float x = in.getX() + float(i);
        const float yf = mid - shape * amp;
        const float yr = mid - float(shape * depth * env(t)) * amp;
        if (i == 0) { full.startNewSubPath(x, yf); real.startNewSubPath(x, yr); }
        else { full.lineTo(x, yf); real.lineTo(x, yr); }
    }
    g.setColour(Colours::dim.withAlpha(0.28f));
    g.strokePath(full, juce::PathStrokeType(1.f));
    const auto line = c[Depth1].colour();
    g.setColour(line.withAlpha(0.18f));
    g.strokePath(real, juce::PathStrokeType(5.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(line);
    g.strokePath(real, juce::PathStrokeType(2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (shownPos >= 0.f) {   // where it is now
        double t = std::fmod(double(shownPos) - phase + 2.0, 1.0);
        if (modeIdx == 4 && t > 0.5) t = 0.4999;
        const float x = in.getX() + float(t / 2.0) * in.getWidth();
        g.setColour(Colours::text.withAlpha(0.25f));
        g.drawVerticalLine(int(x), in.getY() - 6.f, in.getBottom() + 6.f);
        const float y = mid - juce::jlimit(-1.f, 1.f, shownOut * float(depth)) * amp;
        g.setColour(Colours::mod);
        g.fillEllipse(x - 4.5f, y - 4.5f, 9.f, 9.f);
        g.setColour(Colours::well);
        g.fillEllipse(x - 1.5f, y - 1.5f, 3.f, 3.f);
    }
    g.setFont(uiFont(11.f));
    g.setColour(c[Depth1].colour().withAlpha(0.9f));
    g.drawText("Depth 1 " + c[Depth1].text(depth), wave.reduced(10.f, 4.f).withHeight(14.f), juce::Justification::centredLeft);
    g.setColour(c[Phase].colour().withAlpha(0.9f));
    g.drawText("Phase " + c[Phase].text(phase), wave.reduced(10.f, 4.f).withTrimmedTop(wave.getHeight() - 22.f), juce::Justification::centredLeft);
    g.setColour(Colours::dim);
    g.drawText(unipolar ? "one way: 0 to Depth" : "both ways", wave.reduced(10.f, 4.f).withHeight(14.f), juce::Justification::centredRight);
    g.drawText("Drag: up/down Depth 1, sideways Phase", wave.reduced(10.f, 4.f).withTrimmedTop(wave.getHeight() - 22.f), juce::Justification::centredRight);

    // Fade: in to the left, out to the right
    {
        const auto r = fadeBar;
        g.setColour(Colours::padBg);
        g.fillRoundedRectangle(r, 5.f);
        const float cx = r.getCentreX(), x = cx + float(fade) * r.getWidth() * 0.5f;
        const auto col = c[Fade].colour();
        if (std::abs(x - cx) > 1.f) {
            juce::Path ramp;   // a ramp the shape of the fade
            const auto f = juce::Rectangle<float>(juce::jmin(cx, x), r.getY() + 3.f, std::abs(x - cx), r.getHeight() - 6.f);
            if (fade < 0.0) { ramp.startNewSubPath(f.getX(), f.getBottom()); ramp.lineTo(f.getRight(), f.getY()); ramp.lineTo(f.getRight(), f.getBottom()); }
            else { ramp.startNewSubPath(f.getX(), f.getY()); ramp.lineTo(f.getRight(), f.getBottom()); ramp.lineTo(f.getX(), f.getBottom()); }
            ramp.closeSubPath();
            g.setColour(col.withAlpha(0.55f));
            g.fillPath(ramp);
        }
        g.setColour(Colours::text.withAlpha(0.35f));
        g.fillRect(cx - 0.5f, r.getY() + 3.f, 1.f, r.getHeight() - 6.f);
        g.setColour(col);
        g.fillRoundedRectangle(x - 3.f, r.getY() + 1.f, 6.f, r.getHeight() - 2.f, 2.f);
        g.setColour(Colours::dim);
        g.setFont(uiFont(11.f));
        g.drawText("Fade in", r.reduced(8.f, 0.f), juce::Justification::centredLeft);
        g.drawText("Fade out", r.reduced(8.f, 0.f), juce::Justification::centredRight);
        g.setColour(Colours::text.withAlpha(0.85f));
        if (fade != 0.0) g.drawText(c[Fade].text(fade), r.withSizeKeepingCentre(120.f, r.getHeight()).translated(fade < 0.0 ? 70.f : fade > 0.0 ? -70.f : 0.f, 0.f), juce::Justification::centred);
    }

    // Wave tiles, each a picture of its shape
    drawRowLabel(g, { rows.getX(), 0.f, kLfoLabel - 2.f, 34.f }, "Wave");
    static const char* waveNames[] = { "Triangle", "Sine", "Square", "Saw", "Exp", "Ramp", "Random" };
    for (int i = 0; i < 7; ++i) {
        const auto r = waveTile(i);
        const bool on = i == waveIdx;
        const auto col = c[Wave].colour();
        g.setColour(on ? col.withAlpha(0.22f) : Colours::padBg);
        g.fillRoundedRectangle(r, 5.f);
        if (on) { g.setColour(col); g.drawRoundedRectangle(r.reduced(0.75f), 5.f, 1.5f); }
        const auto pic = r.reduced(8.f, 4.f).withTrimmedBottom(12.f);
        juce::Path p;
        for (int k = 0; k <= 40; ++k) {
            const double t = double(k) / 40.0 * (i == 6 ? 3.0 : 1.0);
            const float v = shapeAt(i, t);
            const float x = pic.getX() + pic.getWidth() * float(k) / 40.f;
            const float y = pic.getCentreY() - v * pic.getHeight() * 0.5f;
            if (k == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
        }
        g.setColour(on ? col : Colours::text.withAlpha(0.6f));
        g.strokePath(p, juce::PathStrokeType(1.5f));
        g.setFont(uiFont(10.f, on));
        g.setColour(on ? Colours::text : Colours::dim);
        g.drawText(waveNames[i], r.withTrimmedTop(r.getHeight() - 13.f), juce::Justification::centred);
    }

    // Rate: bars on the first row, notes on the second; or, Free, a speed in Hz
    drawRowLabel(g, { rows.getX(), 40.f, kLfoLabel - 2.f, 41.f }, free ? "Speed" : "Rate");
    if (!free) {
        const auto& rates = drums::lfoRates();
        for (int i = 0; i < int(rates.size()); ++i) {
            juce::String t(rates[size_t(i)].label);
            t = t.replace(" bars", " bar");
            drawChip(g, rateChip(i), t, i == rateIdx, c[Rate].colour(), 11.f);
        }
    } else {
        const auto r = hzBar;
        g.setColour(Colours::padBg);
        g.fillRoundedRectangle(r, 5.f);
        const double prop = c[Hz].s ? c[Hz].s->valueToProportionOfLength(c[Hz].get()) : 0.0;
        g.setColour(c[Hz].colour().withAlpha(0.45f));
        g.fillRoundedRectangle(r.withWidth(juce::jmax(6.f, float(prop) * r.getWidth())), 5.f);
        g.setColour(Colours::text);
        g.setFont(uiFont(13.f, true));
        g.drawText(c[Hz].text(c[Hz].get()), r.reduced(12.f, 0.f), juce::Justification::centredLeft);
        g.setColour(Colours::dim);
        g.setFont(uiFont(11.f));
        g.drawText("Drag for the speed, free of the tempo", r.reduced(12.f, 0.f), juce::Justification::centredRight);
    }
    drawChip(g, syncChip(0), "Tempo", !free, c[Sync].colour(), 11.f);
    drawChip(g, syncChip(1), "Free", free, c[Sync].colour(), 11.f);

    drawRowLabel(g, { rows.getX(), 87.f, kLfoLabel - 2.f, 20.f }, "Mode");
    static const char* modes[] = { "Free", "Trig", "Hold", "One-shot", "Half" };
    for (int i = 0; i < 5; ++i) drawChip(g, modeChip(i), modes[i], i == modeIdx, c[Mode].colour(), 11.f);

    // what it moves: three rows, a menu (or drag the LFO tab onto a knob) and a depth each
    drawRowLabel(g, { rows.getX(), destBox(0).getY(), kLfoLabel - 2.f, destBox(0).getHeight() }, "Moves");
    for (int r = 0; r < drums::kLfoRoutes; ++r) {
        const auto& dc = c[size_t(Dest1 + 2 * r)];
        const auto& kc = c[size_t(Depth1 + 2 * r)];
        const auto box = destBox(r);
        const int dest = dc.index();
        g.setColour(Colours::padBg);
        g.fillRoundedRectangle(box, 5.f);
        g.setColour(dest > 0 ? dc.colour() : Colours::track);
        g.drawRoundedRectangle(box.reduced(0.75f), 5.f, 1.5f);
        g.setColour(dest > 0 ? Colours::text : Colours::dim);
        g.setFont(uiFont(11.5f, dest > 0));
        g.drawText(juce::String(r + 1) + "  " + (dest > 0 && dest < dests.size() ? dests[dest] : juce::String("Nothing")),
                   box.reduced(8.f, 0.f), juce::Justification::centredLeft);
        juce::Path arrow;
        const auto a = box.withTrimmedLeft(box.getWidth() - 20.f).withSizeKeepingCentre(8.f, 5.f);
        arrow.addTriangle(a.getX(), a.getY(), a.getRight(), a.getY(), a.getCentreX(), a.getBottom());
        g.setColour(Colours::dim);
        g.fillPath(arrow);

        const auto bar = depthBar(r);
        const float d = float(kc.get());
        g.setColour(Colours::padBg);
        g.fillRoundedRectangle(bar, 5.f);
        const float cx = bar.getCentreX(), x = cx + d * bar.getWidth() * 0.5f;
        if (std::abs(x - cx) > 0.5f) {
            g.setColour(kc.colour().withAlpha(dest > 0 ? 0.55f : 0.25f));
            g.fillRect(juce::Rectangle<float>(juce::jmin(cx, x), bar.getY() + 3.f, std::abs(x - cx), bar.getHeight() - 6.f));
        }
        g.setColour(Colours::text.withAlpha(0.35f));
        g.fillRect(cx - 0.5f, bar.getY() + 3.f, 1.f, bar.getHeight() - 6.f);
        g.setFont(uiFont(11.f));
        g.setColour(dest > 0 ? Colours::text : Colours::dim);
        g.drawText("Depth " + (std::abs(d) < 0.005f ? juce::String("0%") : kc.text(d)), bar.reduced(8.f, 0.f),
                   d >= 0.f ? juce::Justification::centredLeft : juce::Justification::centredRight);
    }
}

void LfoPanel::destMenu(int r)
{
    const auto w = Which(Dest1 + 2 * r);
    juce::PopupMenu m;
    const int now = c[size_t(w)].index();
    m.addItem(1, "Nothing", true, now == 0);
    m.addSeparator();
    for (int i = 1; i < dests.size(); ++i) {
        if (dests[i] == "Drift" || dests[i].isEmpty()) continue;
        m.addItem(i + 1, dests[i], true, now == i);
        if (lfo == 1 && i == drums::kLfo2Extra) m.addSeparator();   // LFO 1's speed and depth, then the knobs
    }
    juce::Component::SafePointer<LfoPanel> safe(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(localAreaToGlobal(destBox(r).toNearestInt())),
                    [safe, w](int res) {
                        if (res <= 0 || safe == nullptr) return;
                        auto& d = safe->c[size_t(w)];
                        auto& depth = safe->c[size_t(w + 1)];
                        if (res - 1 > 0 && std::abs(depth.get()) < 0.01) {   // a new destination moves at once
                            depth.begin(); d.set(res - 1); depth.set(0.5); depth.end();
                        } else d.tap(res - 1);
                        safe->showOne(w);
                        safe->repaint();
                    });
}

void LfoPanel::mouseDown(const juce::MouseEvent& e)
{
    const auto p = e.position;
    drag = None;
    for (int i = 0; i < 2; ++i)
        if (lfoChip(i).contains(p)) {
            if (i != lfo && onPickLfo) {   // the editor rebuilds the page: not from inside this click
                juce::Component::SafePointer<LfoPanel> safe(this);
                juce::MessageManager::callAsync([safe, i] { if (safe != nullptr && safe->onPickLfo) safe->onPickLfo(i); });
            }
            return;
        }
    if (wave.contains(p)) {
        drag = WaveDrag; axis = 0;
        startDepth = c[Depth1].get(); startPhase = c[Phase].get();
        return;
    }
    if (fadeBar.expanded(0.f, 3.f).contains(p)) {
        drag = FadeDrag;
        c[Fade].begin();
        mouseDrag(e);
        return;
    }
    for (int i = 0; i < 7; ++i) if (waveTile(i).contains(p)) { c[Wave].tap(i); showOne(Wave); repaint(); return; }
    for (int i = 0; i < 2; ++i) if (syncChip(i).contains(p)) { c[Sync].tap(i); showOne(Sync); repaint(); return; }
    if (c[Sync].index() == 1) {
        if (hzBar.contains(p)) { drag = HzDrag; c[Hz].begin(); mouseDrag(e); return; }
    } else
        for (int i = 0; i < int(drums::lfoRates().size()); ++i) if (rateChip(i).contains(p)) { c[Rate].tap(i); showOne(Rate); repaint(); return; }
    for (int i = 0; i < 5; ++i) if (modeChip(i).contains(p)) { c[Mode].tap(i); showOne(Mode); repaint(); return; }
    for (int r = 0; r < drums::kLfoRoutes; ++r) {
        if (destBox(r).contains(p)) { destMenu(r); return; }
        if (depthBar(r).contains(p)) { drag = DepthDrag; dragRow = r; c[size_t(Depth1 + 2 * r)].begin(); mouseDrag(e); return; }
    }
}

void LfoPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (drag == FadeDrag) {
        double f = juce::jlimit(-1.0, 1.0, double(e.position.x - fadeBar.getCentreX()) / double(fadeBar.getWidth() * 0.5f));
        if (std::abs(f) < 0.03) f = 0.0;
        c[Fade].set(f);
        showOne(Fade);
        repaint();
        return;
    }
    if (drag == HzDrag) {
        const double prop = juce::jlimit(0.0, 1.0, double(e.position.x - hzBar.getX()) / double(hzBar.getWidth()));
        if (c[Hz].s) c[Hz].set(c[Hz].s->proportionOfLengthToValue(prop));
        showOne(Hz);
        repaint();
        return;
    }
    if (drag == DepthDrag) {
        const auto bar = depthBar(dragRow);
        double d = juce::jlimit(-1.0, 1.0, double(e.position.x - bar.getCentreX()) / double(bar.getWidth() * 0.5f));
        if (std::abs(d) < 0.03) d = 0.0;
        const auto w = Which(Depth1 + 2 * dragRow);
        c[size_t(w)].set(d);
        showOne(w);
        repaint();
        return;
    }
    if (drag != WaveDrag) return;
    const float dx = float(e.getDistanceFromDragStartX()), dy = float(e.getDistanceFromDragStartY());
    if (axis == 0) {
        if (std::max(std::abs(dx), std::abs(dy)) < 4.f) return;
        axis = std::abs(dy) >= std::abs(dx) ? 1 : 2;
        c[axis == 1 ? Depth1 : Phase].begin();
    }
    const double fine = e.mods.isShiftDown() ? 0.25 : 1.0;
    if (axis == 1) {
        double d = juce::jlimit(-1.0, 1.0, startDepth - fine * double(dy) / double(wave.getHeight() * 0.5f - 12.f));
        if (std::abs(d) < 0.015) d = 0.0;
        c[Depth1].set(d);
        showOne(Depth1);
    } else {
        double ph = startPhase - fine * double(dx) / double(wave.getWidth() * 0.5f - 10.f);
        ph -= std::floor(ph);
        c[Phase].set(ph >= 0.999 ? 0.0 : ph);
        showOne(Phase);
    }
    repaint();
}

void LfoPanel::mouseUp(const juce::MouseEvent&)
{
    if (drag == FadeDrag) c[Fade].end();
    if (drag == HzDrag) c[Hz].end();
    if (drag == DepthDrag) c[size_t(Depth1 + 2 * dragRow)].end();
    if (drag == WaveDrag && axis != 0) c[axis == 1 ? Depth1 : Phase].end();
    drag = None; axis = 0;
}

void LfoPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (wave.contains(e.position)) { c[Depth1].reset(); c[Phase].reset(); showOne(Depth1); }
    else if (fadeBar.contains(e.position)) { c[Fade].reset(); showOne(Fade); }
    else if (c[Sync].index() == 1 && hzBar.contains(e.position)) { c[Hz].reset(); showOne(Hz); }
    else for (int r = 0; r < drums::kLfoRoutes; ++r)
        if (depthBar(r).contains(e.position)) { c[size_t(Depth1 + 2 * r)].reset(); showOne(Which(Depth1 + 2 * r)); }
    repaint();
}

void LfoPanel::testDragWave(float dx, float dy)
{
    startDepth = c[Depth1].get(); startPhase = c[Phase].get();
    axis = std::abs(dy) >= std::abs(dx) ? 1 : 2;
    c[axis == 1 ? Depth1 : Phase].begin();
    if (axis == 1) c[Depth1].set(juce::jlimit(-1.0, 1.0, startDepth - double(dy) / double(wave.getHeight() * 0.5f - 12.f)));
    else { double ph = startPhase - double(dx) / double(wave.getWidth() * 0.5f - 10.f); ph -= std::floor(ph); c[Phase].set(ph); }
    c[axis == 1 ? Depth1 : Phase].end();
    axis = 0;
    repaint();
}

void LfoPanel::testFade(float x01)
{
    c[Fade].tap(juce::jlimit(-1.0, 1.0, double(x01) * 2.0 - 1.0));
    repaint();
}

// ---- ArpPanel ----------------------------------------------------------------
namespace { constexpr float kRightX = 668.f, kLabelW = 62.f, kStripW = 640.f, kStepY = 122.f, kStepH = 32.f; }

ArpPanel::ArpPanel(DrumSynthProcessor& p, int s, std::array<Ctl, NumWhich> controls)
    : proc(p), slot(s), c(controls)
{
    setRepaintsOnMouseActivity(false);
    layoutNotes();
}

ArpPanel::~ArpPanel() { stopTimer(); }

int ArpPanel::intervals(int* out) const
{
    drums::Arp a;
    int root = 60;   // the chords in key depend on the note: the one the arp is on
    { int pool[16]; const int n = notePool(pool); if (n > 0) root = pool[0]; }
    a.setPool(&root, 1);
    a.configure(drums::ArpUp, 1, c[Chord].index(), uint32_t(c[Custom].index()),
                int(proc.apvts.state.getProperty("keyRoot", 0)), int(proc.apvts.state.getProperty("keyScale", 0)));
    return a.intervals(out);
}

// the notes it's working from: held keys or the trig's note, else the Note knob
int ArpPanel::notePool(int* pool) const
{
    const auto v = proc.arpView(slot);
    int n = 0;
    for (int i = 0; i < v.nKeys && i < 16; ++i) pool[n++] = v.keys[size_t(i)];
    if (n == 0) {
        const auto& def = drums::kitSlots()[size_t(slot)];
        const int m = juce::jlimit(0, int(def.machines.size()) - 1,
                                   int(std::lround(proc.apvts.getRawParameterValue(DrumSynthProcessor::machineId(def))->load())));
        const auto* sp = drums::machineSpec(def, m, drums::BassCore::Note);
        const float norm = proc.apvts.getRawParameterValue(DrumSynthProcessor::paramId(def, def.params[0]))->load();
        pool[n++] = sp ? int(std::lround(drums::machineToReal(*sp, norm))) : 36;
    }
    return n;
}

void ArpPanel::layoutNotes()
{
    int pool[16]; const int n = notePool(pool);
    drums::Arp a;
    a.setPool(pool, n);
    const int mode = c[Mode].index();
    a.configure(mode == drums::ArpOff ? drums::ArpUp : mode, c[Octaves].index(), c[Chord].index(), uint32_t(c[Custom].index()),
                int(proc.apvts.state.getProperty("keyRoot", 0)), int(proc.apvts.state.getProperty("keyScale", 0)));
    nCells = a.pass(cells.data(), 32);
    juce::String key;
    for (int i = 0; i < nCells; ++i) key << cells[size_t(i)] << ",";
    if (key != shownKey) { shownKey = key; lit = -1; }
}

juce::Rectangle<float> ArpPanel::noteStrip() const { return { 0.f, 20.f, kStripW, 78.f }; }

juce::Rectangle<float> ArpPanel::stepCell(int i) const
{
    const float pitch = kStripW / 16.f;
    return { float(i) * pitch, kStepY, pitch - 3.f, kStepH };
}

juce::Rectangle<float> ArpPanel::lengthHandle() const
{
    const int len = juce::jlimit(1, 16, c[Length].index());
    const float x = stepCell(len - 1).getRight() + 1.5f;
    return { x - 4.f, kStepY - 5.f, 8.f, kStepH + 10.f };
}

juce::Rectangle<float> ArpPanel::chipRect(int row, int i) const
{
    const float x0 = kRightX + kLabelW, avail = float(getWidth()) - x0;
    switch (row) {
        case 0: { const float w = (avail - 5.f * 3.f) / 6.f; return { x0 + float(i) * (w + 3.f), 0.f, w, 23.f }; }
        case 1: { const float w = (avail - 6.f * 3.f) / 7.f; return { x0 + float(i) * (w + 3.f), 29.f, w, 23.f }; }
        case 2: {
            if (i == 4) return { float(getWidth()) - 78.f, 58.f, 78.f, 23.f };   // Latch
            return { x0 + float(i) * 43.f, 58.f, 40.f, 23.f };
        }
        default: {   // chords: seven on the first row, six on the second
            const float w = (avail - 6.f * 3.f) / 7.f;
            return { x0 + float(i % 7) * (w + 3.f), 87.f + float(i / 7) * 26.f, w, 23.f };
        }
    }
}

juce::Rectangle<float> ArpPanel::keyRect(int k) const
{
    const float x0 = kRightX + kLabelW, y0 = 142.f, ww = 30.f, h = float(getHeight()) - y0 - 2.f;
    static const int whiteIndex[] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6, 7 };
    if (!isBlackKey(k)) return { x0 + float(whiteIndex[k]) * ww, y0, ww - 2.f, h };
    return { x0 + float(whiteIndex[k] + 1) * ww - 10.f, y0, 18.f, h * 0.58f };
}

void ArpPanel::tick()
{
    const auto v = proc.arpView(slot);
    bool dirty = false;
    const auto before = shownKey;
    layoutNotes();
    if (shownKey != before) dirty = true;
    if (v.played != lastPlayed) {
        lastPlayed = v.played;
        if (v.lastNote >= 0 && nCells > 0) {
            int found = -1;
            for (int k = 1; k <= nCells && found < 0; ++k) {
                const int i = (lit + k + nCells) % nCells;
                if (cells[size_t(i)] == v.lastNote) found = i;
            }
            if (found != lit) { lit = found; dirty = true; }
        }
    }
    const bool running = v.step >= 0;
    if (!running && lit != -1) { lit = -1; dirty = true; }
    if (v.step != shownStep) { shownStep = v.step; dirty = true; }
    if (dirty) repaint();
}

void ArpPanel::paint(juce::Graphics& g)
{
    const int mode = c[Mode].index();
    const bool off = mode == drums::ArpOff;
    const double gate = c[Gate].get();
    const bool legato = gate >= drums::kArpLegato;

    // ---- the notes
    drawRowLabel(g, { 0.f, 0.f, 360.f, 16.f }, off ? (poly ? "Off: trigs and keys play the Chord at once" : "Notes (off: pick a Mode)") : "Notes, one pass");
    g.setColour(Colours::dim);
    g.setFont(uiFont(11.f));
    g.drawText("Gate " + c[Gate].text(gate) + "   drag a note's end", juce::Rectangle<float>(0.f, 0.f, kStripW, 16.f), juce::Justification::centredRight);
    const auto strip = noteStrip();
    g.setColour(Colours::well);
    g.fillRoundedRectangle(strip, 6.f);
    if (nCells > 0) {
        int lo = 999, hi = -999;
        for (int i = 0; i < nCells; ++i) { lo = std::min(lo, cells[size_t(i)]); hi = std::max(hi, cells[size_t(i)]); }
        const auto in = strip.reduced(6.f, 6.f);
        const float cw = in.getWidth() / float(std::max(nCells, 4));
        const bool names = cw >= 30.f;
        const float blockH = 12.f, top = in.getY() + (names ? 15.f : 2.f), span = in.getBottom() - blockH - top;
        const auto col = c[Gate].colour();
        for (int i = 0; i < nCells; ++i) {
            const float x = in.getX() + float(i) * cw;
            if (i % 2 == 1) { g.setColour(Colours::shine(0.025f)); g.fillRect(x, in.getY(), cw, in.getHeight()); }
            const int note = cells[size_t(i)];
            const float y = top + (hi > lo ? float(hi - note) / float(hi - lo) : 0.5f) * span;
            const float w = legato ? cw + (i + 1 < nCells ? 1.f : -2.f) : std::max(3.f, cw * float(gate) - 2.f);
            const bool now = i == lit;
            g.setColour(off ? Colours::dim.withAlpha(0.4f) : (now ? col : col.withAlpha(0.5f)));
            g.fillRoundedRectangle(x + 1.f, y, w, blockH, 3.f);
            if (now) { g.setColour(col.withAlpha(0.25f)); g.fillRoundedRectangle(x - 1.f, y - 2.f, w + 4.f, blockH + 4.f, 4.f); }
            if (names) {
                g.setColour(now ? Colours::text : Colours::dim);
                g.setFont(uiFont(10.f, now));
                g.drawText(juce::MidiMessage::getMidiNoteName(note, true, true, 3), juce::Rectangle<float>(x, in.getY(), cw, 13.f), juce::Justification::centred);
            }
        }
        if (mode == drums::ArpRandom) {
            g.setColour(Colours::dim);
            g.setFont(uiFont(10.f));
            g.drawText("in any order", strip.reduced(8.f, 4.f), juce::Justification::bottomRight);
        }
    }

    // ---- the rhythm row
    drawRowLabel(g, { 0.f, kStepY - 18.f, 300.f, 14.f }, "Rhythm: click to rest, Shift-click or hold to accent");
    const int len = juce::jlimit(1, 16, c[Length].index());
    const auto rests = uint32_t(c[Rests].index()), accents = uint32_t(c[Accents].index());
    for (int i = 0; i < 16; ++i) {
        const auto r = stepCell(i);
        const bool in = i < len, rest = (rests >> i) & 1u, acc = (accents >> i) & 1u;
        const bool now = in && i == shownStep;
        const auto col = c[Rests].colour();
        if (!in) {
            g.setColour(Colours::stepOff.withAlpha(0.5f));
            g.fillRoundedRectangle(r, 4.f);
            continue;
        }
        if (rest) {
            g.setColour(Colours::stepOff);
            g.fillRoundedRectangle(r, 4.f);
            g.setColour(Colours::track);
            g.drawRoundedRectangle(r.reduced(0.75f), 4.f, 1.f);
        } else {
            g.setColour(acc ? col : col.withAlpha(0.42f));
            g.fillRoundedRectangle(r, 4.f);
            if (acc) {
                g.setColour(Colours::onAccent);
                g.setFont(uiFont(10.f, true));
                g.drawText(">", r, juce::Justification::centred);
            }
        }
        if (now) { g.setColour(Colours::outline.withAlpha(0.85f)); g.drawRoundedRectangle(r.reduced(0.5f), 4.f, 1.5f); }
        if (i % 4 == 0) {
            g.setColour(Colours::dim);
            g.setFont(uiFont(9.f));
            g.drawText(juce::String(i + 1), r.translated(0.f, kStepH + 1.f).withHeight(11.f), juce::Justification::centredLeft);
        }
    }
    const auto hnd = lengthHandle();
    g.setColour(c[Length].colour());
    g.fillRoundedRectangle(hnd.withSizeKeepingCentre(3.f, hnd.getHeight()), 1.5f);
    g.setColour(Colours::dim);
    g.setFont(uiFont(10.f));
    g.drawText(juce::String(len) + " steps", juce::Rectangle<float>(0.f, kStepY + kStepH + 1.f, kStripW, 12.f), juce::Justification::centredRight);

    // ---- chips
    drawRowLabel(g, { kRightX, 0.f, kLabelW, 23.f }, "Mode");
    static const char* modes[] = { "Off", "Up", "Down", "Up/Down", "Order", "Random" };
    for (int i = 0; i < 6; ++i) drawChip(g, chipRect(0, i), modes[i], i == mode, c[Mode].colour());
    drawRowLabel(g, { kRightX, 29.f, kLabelW, 23.f }, "Rate");
    static const char* rates[] = { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32", "Trig" };
    for (int i = 0; i < 7; ++i) drawChip(g, chipRect(1, i), rates[i], i == c[Rate].index(), c[Rate].colour());
    drawRowLabel(g, { kRightX, 58.f, kLabelW, 23.f }, "Octaves");
    for (int i = 0; i < 4; ++i) drawChip(g, chipRect(2, i), juce::String(i + 1), i + 1 == c[Octaves].index(), c[Octaves].colour());
    drawChip(g, chipRect(2, 4), "Latch", c[Latch].index() == 1, c[Latch].colour());
    drawRowLabel(g, { kRightX, 87.f, kLabelW, 23.f }, "Chord");
    const int chord = c[Chord].index();
    for (int i = 0; i < drums::NumChordChoices; ++i) {
        const juce::String name = i < drums::NumArpChords ? juce::String(drums::arpChords()[i].name)
                                : i == drums::ArpChordCustom ? juce::String("Custom")
                                : i == drums::ArpChordTriadInKey ? juce::String("Key triad") : juce::String("Key 7th");
        drawChip(g, chipRect(3, i), name, i == chord, c[Chord].colour());
    }

    // ---- the chord's keys: click one to make the chord your own
    drawRowLabel(g, { kRightX, 142.f, kLabelW, 20.f }, "Keys");
    int iv[drums::ArpCustomKeys + 4]; const int niv = intervals(iv);
    uint32_t mask = 0;
    for (int i = 0; i < niv; ++i) mask |= 1u << (iv[i] > 12 ? iv[i] - 12 : iv[i]);
    const auto kc = c[chord == drums::ArpChordCustom ? Custom : Chord].colour();
    for (int pass = 0; pass < 2; ++pass)
        for (int k = 0; k < drums::ArpCustomKeys; ++k) {
            if (isBlackKey(k) != (pass == 1)) continue;
            const auto r = keyRect(k);
            const bool on = (mask >> k) & 1u;
            const bool black = pass == 1;
            g.setColour(black ? (Colours::skin == 1 ? juce::Colour(0xff2a2b2e) : Colours::bg)
                              : (Colours::skin == 1 ? juce::Colours::white : Colours::text.withAlpha(0.82f)));
            g.fillRoundedRectangle(r, 3.f);
            if (black) { g.setColour(Colours::track); g.drawRoundedRectangle(r.reduced(0.5f), 3.f, 1.f); }
            if (on) {
                g.setColour(kc);
                const float d = black ? 10.f : 12.f;
                g.fillEllipse(r.getCentreX() - d * 0.5f, r.getBottom() - d - 4.f, d, d);
            }
        }
    g.setColour(Colours::dim);
    g.setFont(uiFont(10.f));
    const auto kr = keyRect(12);
    g.drawFittedText("from the root note up to its octave. Clicking one makes the chord Custom.",
                     juce::Rectangle<float>(kr.getRight() + 10.f, kr.getY(), float(getWidth()) - kr.getRight() - 10.f, kr.getHeight()).toNearestInt(),
                     juce::Justification::centredLeft, 3);
}

void ArpPanel::toggleStep(int i, bool accent)
{
    const uint32_t bit = 1u << i;
    uint32_t rests = uint32_t(c[Rests].index()), accents = uint32_t(c[Accents].index());
    UndoHistory::Group group(proc.history(), "Arp rhythm");
    if (accent) {
        accents ^= bit;
        if ((accents & bit) && (rests & bit)) c[Rests].tap(double(rests & ~bit));
        c[Accents].tap(double(accents));
        if (onShow) onShow("Step " + juce::String(i + 1), (accents & bit) ? "Accent" : "Note");
    } else {
        rests ^= bit;
        c[Rests].tap(double(rests));
        if (onShow) onShow("Step " + juce::String(i + 1), (rests & bit) ? "Rest" : ((accents & bit) ? "Accent" : "Note"));
    }
    repaint();
}

void ArpPanel::toggleKey(int k)
{
    int iv[drums::ArpCustomKeys + 4]; const int niv = intervals(iv);
    uint32_t mask = 0;
    for (int i = 0; i < niv; ++i) mask |= 1u << (iv[i] > 12 ? iv[i] - 12 : iv[i]);
    mask ^= 1u << k;
    if (mask == 0) mask = 1u;
    UndoHistory::Group group(proc.history(), "Arp chord");
    c[Custom].tap(double(mask));
    c[Chord].tap(double(drums::ArpChordCustom));
    if (onShow) {
        juce::StringArray parts;
        for (int j = 0; j < drums::ArpCustomKeys; ++j) if ((mask >> j) & 1u) parts.add(juce::String(j));
        onShow("Custom chord", parts.joinIntoString(" "));
    }
    layoutNotes();
    repaint();
}

void ArpPanel::setGateFromX(float x)
{
    const auto in = noteStrip().reduced(6.f, 6.f);
    const float cw = in.getWidth() / float(std::max(nCells, 4));
    const float rel = (x - (in.getX() + float(dragCell) * cw)) / cw;
    const double gate = rel > 1.04f ? 1.05 : juce::jlimit(0.05, 1.0, double(rel));
    c[Gate].set(gate);
    if (onShow) onShow("Gate", c[Gate].text(gate));
    repaint();
}

void ArpPanel::mouseDown(const juce::MouseEvent& e)
{
    const auto p = e.position;
    drag = None;
    if (noteStrip().contains(p)) {
        const auto in = noteStrip().reduced(6.f, 6.f);
        const float cw = in.getWidth() / float(std::max(nCells, 4));
        dragCell = juce::jlimit(0, std::max(0, nCells - 1), int((p.x - in.getX()) / cw));
        drag = GateDrag;
        c[Gate].begin();
        setGateFromX(p.x);
        return;
    }
    if (lengthHandle().expanded(3.f, 0.f).contains(p)) { drag = LengthDrag; c[Length].begin(); return; }
    for (int i = 0; i < 16; ++i)
        if (stepCell(i).expanded(1.5f, 0.f).contains(p)) {
            if (i >= c[Length].index()) { c[Length].tap(i + 1); if (onShow) onShow("Rhythm", juce::String(i + 1) + " steps"); repaint(); return; }
            if (e.mods.isPopupMenu() || e.mods.isShiftDown()) { toggleStep(i, true); return; }
            drag = StepPress; pressStep = i; pressAccented = false;
            startTimer(450);
            return;
        }
    for (int i = 0; i < 6; ++i) if (chipRect(0, i).contains(p)) { c[Mode].tap(i); if (onShow) onShow("Mode", c[Mode].text(i)); layoutNotes(); repaint(); return; }
    for (int i = 0; i < 7; ++i) if (chipRect(1, i).contains(p)) { c[Rate].tap(i); if (onShow) onShow("Rate", c[Rate].text(i)); repaint(); return; }
    for (int i = 0; i < 4; ++i) if (chipRect(2, i).contains(p)) { c[Octaves].tap(i + 1); if (onShow) onShow("Octaves", juce::String(i + 1)); layoutNotes(); repaint(); return; }
    if (chipRect(2, 4).contains(p)) { const int l = c[Latch].index(); c[Latch].tap(1 - l); if (onShow) onShow("Latch", l ? "Off" : "On"); repaint(); return; }
    for (int i = 0; i < drums::NumChordChoices; ++i)
        if (chipRect(3, i).contains(p)) { c[Chord].tap(i); if (onShow) onShow("Chord", c[Chord].text(i)); layoutNotes(); repaint(); return; }
    for (int pass = 1; pass >= 0; --pass)   // black keys sit on top
        for (int k = 0; k < drums::ArpCustomKeys; ++k)
            if (isBlackKey(k) == (pass == 1) && keyRect(k).contains(p)) { toggleKey(k); return; }
}

void ArpPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (drag == GateDrag) setGateFromX(e.position.x);
    else if (drag == LengthDrag) {
        const int len = juce::jlimit(1, 16, int(std::lround(e.position.x / (kStripW / 16.f))));
        if (len != c[Length].index()) { c[Length].set(len); if (onShow) onShow("Rhythm", juce::String(len) + " steps"); repaint(); }
    } else if (drag == StepPress && e.getDistanceFromDragStart() > 6) {
        stopTimer();
        drag = None;
    }
}

void ArpPanel::mouseUp(const juce::MouseEvent&)
{
    stopTimer();
    if (drag == GateDrag) c[Gate].end();
    if (drag == LengthDrag) c[Length].end();
    if (drag == StepPress && !pressAccented && pressStep >= 0) toggleStep(pressStep, false);
    drag = None; pressStep = -1;
}

void ArpPanel::timerCallback()
{
    stopTimer();
    if (drag == StepPress && pressStep >= 0) { pressAccented = true; toggleStep(pressStep, true); }
}

void ArpPanel::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (noteStrip().contains(e.position)) { c[Gate].reset(); repaint(); }
}

void ArpPanel::testStep(int step, bool accent) { toggleStep(step, accent); }
void ArpPanel::testKey(int key) { toggleKey(key); }
void ArpPanel::testGate(float cellsAcross) { dragCell = 0; const auto in = noteStrip().reduced(6.f, 6.f); c[Gate].begin(); setGateFromX(in.getX() + cellsAcross * in.getWidth() / float(std::max(nCells, 4))); c[Gate].end(); }
void ArpPanel::testLength(int len) { c[Length].tap(len); repaint(); }

} // namespace ui

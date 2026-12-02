// The mixer (v0.26): a strip per track and the master fader. It covers the
// pads and steps while it is open; the kit's effects show underneath it, in
// the knob panel, as tabs in signal order.

#include "PluginEditor.h"

namespace ui {

namespace {

// A vertical fader: a slot, a cap, and 0 dB marked.
class FaderSlider : public juce::Slider {
public:
    FaderSlider() : juce::Slider(juce::Slider::LinearVertical, juce::Slider::NoTextBox) {
        setSliderSnapsToMousePosition(false);
        setVelocityBasedMode(false);
        setMouseDragSensitivity(220);
    }
    void paint(juce::Graphics& g) override {
        const auto b = getLocalBounds().toFloat();
        const float top = 7.f, bottom = b.getHeight() - 7.f;
        const float cx = b.getCentreX();
        g.setColour(Colours::well);
        g.fillRoundedRectangle(cx - 2.f, top, 4.f, bottom - top, 2.f);
        const float zero = top + (bottom - top) * float(1.0 - valueToProportionOfLength(0.0));
        g.setColour(Colours::dim.withAlpha(0.6f));
        g.drawHorizontalLine(int(zero), cx - 9.f, cx - 4.f);
        g.drawHorizontalLine(int(zero), cx + 4.f, cx + 9.f);
        const float y = top + (bottom - top) * float(1.0 - valueToProportionOfLength(getValue()));
        const auto cap = juce::Rectangle<float>(cx - 11.f, y - 6.f, 22.f, 12.f);
        g.setColour(Colours::shade(0.45f));
        g.fillRoundedRectangle(cap.translated(0.f, 1.5f), 3.f);
        g.setColour(Colours::text.withAlpha(0.88f));
        g.fillRoundedRectangle(cap, 3.f);
        g.setColour(Colours::bg.withAlpha(0.7f));
        g.drawHorizontalLine(int(cap.getCentreY()), cap.getX() + 3.f, cap.getRight() - 3.f);
    }
};

// A small pan knob: an arc from the centre.
class PanKnob : public juce::Slider {
public:
    PanKnob() : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox) {
        setRotaryParameters(juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        setMouseDragSensitivity(160);
    }
    void paint(juce::Graphics& g) override {
        const auto b = getLocalBounds().toFloat().withSizeKeepingCentre(24.f, 24.f);
        const float r = b.getWidth() * 0.5f, a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
        const float p = float(valueToProportionOfLength(getValue())), mid = (a0 + a1) * 0.5f, a = a0 + (a1 - a0) * p;
        juce::Path track; track.addCentredArc(b.getCentreX(), b.getCentreY(), r - 2.f, r - 2.f, 0.f, a0, a1, true);
        g.setColour(Colours::track); g.strokePath(track, juce::PathStrokeType(2.5f));
        if (std::abs(p - 0.5f) > 0.004f) {
            juce::Path arc; arc.addCentredArc(b.getCentreX(), b.getCentreY(), r - 2.f, r - 2.f, 0.f, std::min(mid, a), std::max(mid, a), true);
            g.setColour(Colours::accent); g.strokePath(arc, juce::PathStrokeType(2.5f));
        }
        g.setColour(Colours::padBg); g.fillEllipse(b.reduced(5.f));
        g.setColour(Colours::text);
        const juce::Point<float> c = b.getCentre();
        g.drawLine(c.x, c.y, c.x + std::sin(a) * (r - 6.f), c.y - std::cos(a) * (r - 6.f), 1.6f);
    }
};

// The track's EQ at a glance; click it to open the EQ page.
class EqMini : public juce::Component, public juce::SettableTooltipClient {
public:
    std::vector<juce::RangedAudioParameter*> prms;
    std::function<void()> onClick;
    double fs = 48000.0;
    void mouseUp(const juce::MouseEvent& e) override { if (onClick && getLocalBounds().contains(e.getPosition())) onClick(); }
    void paint(juce::Graphics& g) override {
        const auto b = getLocalBounds().toFloat();
        g.setColour(Colours::well); g.fillRoundedRectangle(b, 3.f);
        std::vector<float> v; bool flat = true;
        for (auto* p : prms) v.push_back(p->convertFrom0to1(p->getValue()));
        for (int i : { drums::TrackEq::LoGain, drums::TrackEq::MidGain, drums::TrackEq::HiGain }) flat = flat && std::abs(v[size_t(i)]) < 0.05f;
        juce::Path path;
        const int n = 30;
        for (int i = 0; i <= n; ++i) {
            const double f = 20.0 * std::pow(1000.0, double(i) / n);
            const double db = flat ? 0.0 : drums::TrackEq::responseDb(fs, v.data(), f);
            const float x = b.getX() + 3.f + (b.getWidth() - 6.f) * float(i) / n;
            const float y = b.getCentreY() - float(juce::jlimit(-12.0, 12.0, db) / 12.0) * (b.getHeight() * 0.5f - 2.f);
            if (i == 0) path.startNewSubPath(x, y); else path.lineTo(x, y);
        }
        g.setColour(flat ? Colours::track : Colours::accent);
        g.strokePath(path, juce::PathStrokeType(1.4f));
        shown = v;
    }
    bool changed() const {
        if (shown.size() != prms.size()) return true;
        for (size_t i = 0; i < prms.size(); ++i) if (prms[i]->convertFrom0to1(prms[i]->getValue()) != shown[i]) return true;
        return false;
    }
private:
    std::vector<float> shown;
};

float toMeter(float peak) {   // 0..1 over -48..+6 dB
    if (peak <= 0.f) return 0.f;
    return juce::jlimit(0.f, 1.f, (juce::Decibels::gainToDecibels(peak) + 48.f) / 54.f);
}

void paintMeter(juce::Graphics& g, juce::Rectangle<float> r, float level) {
    g.setColour(Colours::well); g.fillRoundedRectangle(r, 2.f);
    if (level <= 0.f) return;
    auto fill = r.withTop(r.getBottom() - r.getHeight() * level);
    const float zero = r.getBottom() - r.getHeight() * (48.f / 54.f);
    g.setColour(juce::Colour(0xff7ccf6b)); g.fillRoundedRectangle(fill.withTop(std::max(fill.getY(), zero)), 2.f);
    if (fill.getY() < zero) { g.setColour(juce::Colour(0xffe5534b)); g.fillRect(fill.withBottom(zero)); }
}

} // namespace

// ---------------------------------------------------------------------------
struct MixerPanel::Strip : public juce::Component {
    int slot = 0;
    juce::String name;
    bool utility = false, muted = false, soloed = false, silent = false;
    float level = 0.f;   // the meter, 0..1, falling back
    EqMini eq;
    PanKnob pan;
    FaderSlider fader;
    juce::TextButton m { "M" }, s { "S" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> panAttach, faderAttach;

    void paint(juce::Graphics& g) override {
        const auto b = getLocalBounds().toFloat();
        g.setColour(utility ? Colours::util.withAlpha(0.10f).overlaidWith(Colours::padBg.withAlpha(0.85f)) : Colours::padBg);
        g.fillRoundedRectangle(b, 6.f);
        g.setColour(silent ? Colours::dim : Colours::text);
        g.setFont(uiFont(11.f, true));
        g.drawFittedText(name, getLocalBounds().removeFromTop(18).reduced(2, 0), juce::Justification::centred, 1, 0.75f);
        g.setColour(Colours::dim);
        g.setFont(uiFont(10.f));
        g.drawText(pan.getTextFromValue(pan.getValue()), pan.getBounds().translated(0, pan.getHeight() - 2).withHeight(12), juce::Justification::centred);
        const auto f = fader.getBounds();
        paintMeter(g, juce::Rectangle<float>(float(f.getX()) - 6.f, float(f.getY()) + 7.f, 5.f, float(f.getHeight()) - 14.f), level);
        g.setColour(Colours::text.withAlpha(0.85f));
        g.drawText(fader.getTextFromValue(fader.getValue()), f.getX() - 10, f.getBottom() + 1, f.getWidth() + 20, 12, juce::Justification::centred);
    }
    void resized() override {
        auto r = getLocalBounds().reduced(4, 0);
        r.removeFromTop(19);
        eq.setBounds(r.removeFromTop(20).withSizeKeepingCentre(juce::jmin(52, r.getWidth()), 20));
        r.removeFromTop(4);
        pan.setBounds(r.removeFromTop(26).withSizeKeepingCentre(28, 26));
        r.removeFromTop(13);
        auto ms = r.removeFromBottom(18);
        r.removeFromBottom(4);
        m.setBounds(ms.removeFromLeft(ms.getWidth() / 2).reduced(1, 0));
        s.setBounds(ms.reduced(1, 0));
        r.removeFromBottom(13);
        fader.setBounds(r.withSizeKeepingCentre(26, r.getHeight()).translated(4, 0));
    }
};

MixerPanel::MixerPanel(DrumSynthProcessor& p) : proc(p)
{
    setOpaque(true);
    const double fs = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;
    const auto& slots = drums::kitSlots();
    for (int i = 0; i < int(slots.size()); ++i) {
        const auto& d = slots[size_t(i)];
        auto st = std::make_unique<Strip>();
        st->slot = i; st->name = proc.trackName(i);
        for (const auto& spec : drums::eqParams())
            st->eq.prms.push_back(dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(DrumSynthProcessor::arpId(d, spec))));
        st->eq.fs = fs;
        st->eq.setTooltip("This track's EQ. Click to open it.");
        st->eq.onClick = [this, i] { if (onOpenEq) onOpenEq(i); };
        for (const auto& spec : d.params)
            if (spec.id == "pan") {
                st->panAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, DrumSynthProcessor::paramId(d, spec), st->pan);
                st->pan.setDoubleClickReturnValue(true, 0.0);
            }
        st->pan.setTooltip("Pan. The same knob as on the Sound page.");
        st->faderAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            proc.apvts, DrumSynthProcessor::arpId(d, drums::mixerParams()[0]), st->fader);
        st->fader.setDoubleClickReturnValue(true, 0.0);
        st->fader.setTooltip("Fader: this track's level in the mix, after its EQ and before its pan and sends. Double-click for 0 dB.");
        st->m.setTooltip("Mute"); st->s.setTooltip("Solo");
        st->m.onClick = [this, i] { if (onMute) onMute(i); };
        st->s.onClick = [this, i] { if (onSolo) onSolo(i); };
        for (juce::Component* c : { (juce::Component*) &st->eq, (juce::Component*) &st->pan, (juce::Component*) &st->fader, (juce::Component*) &st->m, (juce::Component*) &st->s })
            st->addAndMakeVisible(c);
        addAndMakeVisible(*st);
        strips.push_back(std::move(st));
    }
    masterFader = std::make_unique<FaderSlider>();
    masterAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, DrumSynthProcessor::masterId, *masterFader);
    masterFader->setDoubleClickReturnValue(true, -3.0);
    masterFader->setTooltip("Master: the whole kit's level, before the master EQ and the rest of the master chain.");
    addAndMakeVisible(*masterFader);
    closeButton.setTooltip("Back to the pads and steps");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    setRole(closeButton, Role::Close);
    addAndMakeVisible(closeButton);
    tick();
}

MixerPanel::~MixerPanel() = default;

int MixerPanel::testStripCount() const { return int(strips.size()); }

void MixerPanel::setMasterLevels(float l, float r)
{
    masterL = std::max(toMeter(l), masterL * 0.86f);
    masterR = std::max(toMeter(r), masterR * 0.86f);
    repaint(masterArea);
}

void MixerPanel::tick()
{
    const auto& st = proc.sequencer().state();
    for (auto& s : strips) {
        const float now = toMeter(proc.trackMeter(s->slot));
        const float lv = std::max(now, s->level * 0.86f);
        const bool m = st.muted(s->slot), so = st.soloed(s->slot), silent = !st.audible(s->slot);
        const auto name = proc.trackName(s->slot);
        const bool redraw = std::abs(lv - s->level) > 0.002f || m != s->muted || so != s->soloed || silent != s->silent || name != s->name;
        s->name = name;
        s->level = lv < 0.004f ? 0.f : lv;
        if (m != s->muted || so != s->soloed) {
            s->muted = m; s->soloed = so;
            styleToggle(s->m, m); styleToggle(s->s, so);
        }
        s->silent = silent;
        if (redraw) s->repaint();
        if (s->eq.changed()) s->eq.repaint();
    }
}

void MixerPanel::paint(juce::Graphics& g)
{
    g.fillAll(Colours::bg);
    g.setColour(Colours::panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 8.f);
    g.setColour(Colours::kit.withAlpha(0.55f));
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.f), 8.f, 1.5f);
    // the master strip
    g.setColour(Colours::kit.withAlpha(0.12f));
    g.fillRoundedRectangle(masterArea.toFloat(), 6.f);
    g.setColour(Colours::kit);
    g.setFont(uiFont(11.f, true));
    g.drawText("Master", masterArea.withTrimmedTop(30).withHeight(16), juce::Justification::centred);
    const auto f = masterFader->getBounds();
    paintMeter(g, juce::Rectangle<float>(float(f.getX()) - 15.f, float(f.getY()) + 7.f, 5.f, float(f.getHeight()) - 14.f), masterL);
    paintMeter(g, juce::Rectangle<float>(float(f.getX()) - 8.f, float(f.getY()) + 7.f, 5.f, float(f.getHeight()) - 14.f), masterR);
    g.setColour(Colours::text.withAlpha(0.85f));
    g.setFont(uiFont(10.f));
    g.drawText(masterFader->getTextFromValue(masterFader->getValue()), masterArea.getX(), f.getBottom() + 1, masterArea.getWidth(), 12, juce::Justification::centred);
}

void MixerPanel::resized()
{
    auto r = getLocalBounds().reduced(8, 6);
    masterArea = r.removeFromRight(92);
    r.removeFromRight(10);
    const int n = juce::jmax(1, int(strips.size())), gap = 4;
    const int w = (r.getWidth() - gap * (n - 1)) / n;
    for (auto& s : strips) { s->setBounds(r.removeFromLeft(w)); r.removeFromLeft(gap); }
    auto m = masterArea.reduced(6, 0);
    m.removeFromTop(4);
    closeButton.setBounds(m.removeFromTop(24));   // top right, where every panel keeps its Close (v0.34)
    m.removeFromTop(20);   // "Master"
    m.removeFromBottom(17);
    masterFader->setBounds(m.withSizeKeepingCentre(26, m.getHeight()).translated(10, 0));
}

} // namespace ui

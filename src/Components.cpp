// The small components: look and feel, pads, step buttons, the display and meters.

#include "PluginEditor.h"
#include "BinaryData.h"

using namespace ui;

// ===========================================================================
LookAndFeel::LookAndFeel() { applyPalette(); }

void LookAndFeel::applyPalette()
{
    setColour(juce::Slider::textBoxTextColourId, Colours::text);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxHighlightColourId, Colours::accent.withAlpha(0.4f));
    setColour(juce::Label::textColourId, Colours::text);
    setColour(juce::TextEditor::textColourId, Colours::text);
    setColour(juce::TextEditor::backgroundColourId, Colours::padBg);
    setColour(juce::TextEditor::focusedOutlineColourId, Colours::accent);
    setColour(juce::CaretComponent::caretColourId, Colours::accent);
    setColour(juce::TextButton::buttonColourId, Colours::padBg);
    setColour(juce::TextButton::buttonOnColourId, Colours::accent);
    setColour(juce::TextButton::textColourOffId, Colours::text);
    setColour(juce::TextButton::textColourOnId, Colours::onAccent);
    setColour(juce::ComboBox::backgroundColourId, Colours::padBg);
    setColour(juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour(juce::ComboBox::textColourId, Colours::text);
    setColour(juce::ComboBox::arrowColourId, Colours::dim);
    setColour(juce::PopupMenu::backgroundColourId, Colours::panel);
    setColour(juce::PopupMenu::textColourId, Colours::text);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, Colours::accent);
    setColour(juce::PopupMenu::highlightedTextColourId, Colours::onAccent);
}

void LookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos,
                                   float startAngle, float endAngle, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<float>(float(x), float(y), float(w), float(h)).reduced(5.f);
    const float r = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float lineW = 3.5f;
    const float arcR = r - lineW * 0.5f;
    const float angle = startAngle + pos * (endAngle - startAngle);

    // mode 0: normal knob; 1: lock mode, not locked (dim); 2: lock mode, locked; 3: a kit page's knob (blue)
    const int mode = int(s.getProperties().getWithDefault("mode", 0));
    const auto valueColour = mode == 2 ? Colours::lock : (mode == 1 ? Colours::dim : mode == 3 ? Colours::kit : Colours::accent);

    juce::Path track;
    track.addCentredArc(c.x, c.y, arcR, arcR, 0.f, startAngle, endAngle, true);
    g.setColour(Colours::track);
    g.strokePath(track, juce::PathStrokeType(lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Knobs whose range straddles zero (pan, tuning in semitones) fill from the middle.
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0 && s.getMinimum() > -50.0;
    const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs(angle - from) > 0.001f) {
        juce::Path value;
        value.addCentredArc(c.x, c.y, arcR, arcR, 0.f, juce::jmin(from, angle), juce::jmax(from, angle), true);
        g.setColour(valueColour);
        g.strokePath(value, juce::PathStrokeType(lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // the LFO on this knob (v0.22): the range it sweeps, and where it is now
    const float modDepth = float(s.getProperties().getWithDefault("modDepth", 0.f));
    if (std::abs(modDepth) > 1e-4f) {
        const float modNow = float(s.getProperties().getWithDefault("modNow", 0.f));
        const float ringR = arcR + 4.2f;
        auto ang = [&](float p) { return startAngle + juce::jlimit(0.f, 1.f, p) * (endAngle - startAngle); };
        const float a0 = ang(pos - 0.5f * std::abs(modDepth)), a1 = ang(pos + 0.5f * std::abs(modDepth));
        juce::Path range;
        range.addCentredArc(c.x, c.y, ringR, ringR, 0.f, a0, std::max(a1, a0 + 0.01f), true);
        g.setColour(Colours::mod.withAlpha(0.6f));
        g.strokePath(range, juce::PathStrokeType(2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const float an = ang(pos + modNow);
        const juce::Point<float> dot(c.x + ringR * std::sin(an), c.y - ringR * std::cos(an));
        g.setColour(Colours::mod);
        g.fillEllipse(dot.x - 3.2f, dot.y - 3.2f, 6.4f, 6.4f);
    }
    if (s.getProperties().getWithDefault("dropHover", false)) {   // the LFO tab is over it
        g.setColour(Colours::mod.withAlpha(0.25f));
        g.fillEllipse(c.x - r, c.y - r, 2.f * r, 2.f * r);
        g.setColour(Colours::mod);
        g.drawEllipse(c.x - r + 1.f, c.y - r + 1.f, 2.f * r - 2.f, 2.f * r - 2.f, 2.f);
    }

    const float bodyR = arcR - 6.f;
    g.setColour(Colours::shade(0.4f));
    g.fillEllipse(c.x - bodyR, c.y - bodyR + 1.5f, bodyR * 2.f, bodyR * 2.f);
    const auto capCol = mode == 2 ? Colours::lock.withAlpha(0.18f).overlaidWith(Colours::padBg.withAlpha(0.8f)) : Colours::padBg;
    g.setGradientFill(juce::ColourGradient(capCol.brighter(0.18f), c.x, c.y - bodyR, capCol.darker(0.25f), c.x, c.y + bodyR, false));
    g.fillEllipse(c.x - bodyR, c.y - bodyR, bodyR * 2.f, bodyR * 2.f);
    g.setColour(Colours::shine(0.08f));
    g.drawEllipse(c.x - bodyR + 0.5f, c.y - bodyR + 0.5f, bodyR * 2.f - 1.f, bodyR * 2.f - 1.f, 1.f);

    const juce::Point<float> tip(c.x + (bodyR - 3.f) * std::sin(angle), c.y - (bodyR - 3.f) * std::cos(angle));
    const juce::Point<float> inner(c.x + bodyR * 0.25f * std::sin(angle), c.y - bodyR * 0.25f * std::cos(angle));
    g.setColour(mode == 1 ? Colours::dim : Colours::text);
    g.drawLine({ inner, tip }, 2.f);
}

void LookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                                   juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearBar) {
        LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, minPos, maxPos, style, s);
        return;
    }
    const auto b = juce::Rectangle<float>(float(x), float(y), float(w), float(h));
    g.setColour(Colours::padBg);
    g.fillRoundedRectangle(b, 4.f);
    const bool lockMode = int(s.getProperties().getWithDefault("mode", 0)) == 2;
    g.setColour((lockMode ? Colours::lock : Colours::accent).withAlpha(s.isEnabled() ? 0.35f : 0.12f));
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    if (bipolar) {
        const float mid = float(x) + float(w) * float(s.valueToProportionOfLength(0.0));
        g.fillRoundedRectangle(juce::Rectangle<float>(juce::jmin(mid, pos), b.getY(), std::abs(pos - mid), b.getHeight()), 4.f);
    } else {
        g.fillRoundedRectangle(b.withRight(pos), 4.f);
    }
}

juce::Label* LookAndFeel::createSliderTextBox(juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox(s);
    l->setFont(uiFont(15.f));   // the size every value box has always shown
    l->setColour(juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    return l;
}

// ---- button roles (v0.34) ----------------------------------------------------
void ui::setRole(juce::Button& b, Role r) { b.getProperties().set("role", int(r)); b.repaint(); }
Role ui::roleOf(const juce::Button& b) { return Role(int(b.getProperties().getWithDefault("role", 0))); }
juce::Colour ui::roleColour(Role r)
{
    switch (r) {
        case Role::Open: case Role::Close: return Colours::open;
        case Role::Go: return Colours::go;
        case Role::Danger: return Colours::danger;
        default: return Colours::accent;
    }
}
// lit: the panel is open, the transport runs (styleToggle sets "lit"), or it's a Close
static bool roleLit(const juce::Button& b, Role r)
{
    return r == Role::Close || b.getToggleState() || bool(b.getProperties().getWithDefault("lit", false));
}

void LookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool over, bool down)
{
    const Role r = roleOf(b);
    if (r == Role::None) { LookAndFeel_V4::drawButtonText(g, b, over, down); return; }
    const juce::Font font(getTextButtonFont(b, b.getHeight()));
    g.setFont(font);
    const auto c = roleLit(b, r) ? Colours::onAccent : r == Role::Danger ? Colours::danger : Colours::text;
    g.setColour(c.withMultipliedAlpha(b.isEnabled() ? 1.f : 0.5f));
    const int yIndent = juce::jmin(4, b.proportionOfHeight(0.3f));
    const int cornerSize = juce::jmin(b.getHeight(), b.getWidth()) / 2;
    const int fontHeight = juce::roundToInt(font.getHeight() * 0.6f);
    const int leftIndent = juce::jmin(fontHeight, 2 + cornerSize / 2);
    const int textWidth = b.getWidth() - 2 * leftIndent;
    if (textWidth > 0)
        g.drawFittedText(b.getButtonText(), leftIndent + (roleLit(b, r) ? 0 : 1), yIndent, textWidth, b.getHeight() - yIndent * 2,
                         juce::Justification::centred, 2);
}

void LookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& colourIn, bool over, bool down)
{
    const Role role = roleOf(b);
    const bool lit = role != Role::None && roleLit(b, role);
    auto colour = colourIn;
    if (role != Role::None)   // its role decides, whatever colours were set on it
        colour = lit ? roleColour(role) : Colours::padBg.interpolatedWith(roleColour(role), Colours::skin == 1 ? 0.10f : 0.13f);
    auto c = colour;
    if (down) c = c.brighter(0.15f); else if (over) c = c.brighter(0.07f);
    if (!b.isEnabled()) c = c.withMultipliedAlpha(0.4f);
    auto r = b.getLocalBounds().toFloat().reduced(0.5f).withTrimmedBottom(1.f);
    if (!down) {   // a soft shadow underneath, so keys sit on the panel
        g.setColour(Colours::shade(0.45f));
        g.fillRoundedRectangle(r.translated(0.f, 1.f), 5.f);
    } else r = r.translated(0.f, 1.f);
    g.setColour(c);
    g.fillRoundedRectangle(r, 5.f);
    const bool bright = c.getPerceivedBrightness() > 0.5f;   // a lit (accent) key has a stronger highlight
    g.setColour(Colours::shine(bright ? 0.28f : 0.07f));
    g.drawHorizontalLine(int(r.getY()) + 1, r.getX() + 4.f, r.getRight() - 4.f);
    if (b.getProperties().getWithDefault("outline", false)) {
        g.setColour(Colours::accent);
        g.drawRoundedRectangle(r.reduced(0.5f), 5.f, 1.5f);
    }
    if (role != Role::None && !lit) {   // the role's colour down the left edge
        juce::Path shape; shape.addRoundedRectangle(r, 5.f);
        juce::Graphics::ScopedSaveState keep(g);
        g.reduceClipRegion(shape);
        g.setColour(roleColour(role).withMultipliedAlpha(b.isEnabled() ? 1.f : 0.4f));
        g.fillRect(r.withWidth(4.f));
    }
}

// ===========================================================================
void Pad::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced(4.f, 4.f).withTrimmedBottom(1.f);
    if (selected)   // soft amber glow around the selected pad
        for (int i = 3; i >= 1; --i) {
            g.setColour(Colours::accent.withAlpha(0.07f * float(4 - i)));
            g.fillRoundedRectangle(b.expanded(float(i) * 1.3f), 8.f + float(i));
        }
    g.setColour(Colours::shade(0.45f));
    g.fillRoundedRectangle(b.translated(0.f, 2.f), 7.f);
    auto bg = selected ? Colours::padSel : (quiet ? Colours::stepOff : Colours::padBg);
    if (utility && !selected) bg = bg.interpolatedWith(Colours::util, Colours::skin == 1 ? 0.14f : 0.12f);
    g.setColour(bg);
    g.fillRoundedRectangle(b, 7.f);
    g.setColour(Colours::shine(0.06f));
    g.drawHorizontalLine(int(b.getY()) + 1, b.getX() + 5.f, b.getRight() - 5.f);
    if (glow > 0.f) {
        g.setColour(Colours::accent.withAlpha(0.55f * glow));
        g.fillRoundedRectangle(b, 7.f);
    }
    if (selected || dropHover) {
        g.setColour(Colours::accent);
        g.drawRoundedRectangle(b.reduced(0.5f), 7.f, 2.f);
    }
    if (dropHover) { g.setColour(Colours::accent.withAlpha(0.25f)); g.fillRoundedRectangle(b, 7.f); }
    g.setColour(quiet ? Colours::dim : Colours::text);
    g.setFont(uiFont(13.f, true));
    g.drawFittedText(name, getLocalBounds().reduced(6, 4).withTrimmedBottom(14), juce::Justification::centred, 2);
    g.setColour(soloed ? Colours::accent : (utility && !muted ? Colours::util.interpolatedWith(Colours::dim, 0.3f) : Colours::dim));
    g.setFont(uiFont(11.f, soloed));
    g.drawText(soloed ? juce::String("solo") : (muted ? juce::String("muted") : note), getLocalBounds().reduced(6, 5), juce::Justification::centredBottom);
}

// ===========================================================================
void StepButton::paint(juce::Graphics& g)
{
    if (!view) return;
    const auto v = view();
    shown = v; drawn = true;
    const auto b = getLocalBounds().toFloat().reduced(2.f).withTrimmedBottom(1.f);

    g.setColour(Colours::shade(0.45f));
    g.fillRoundedRectangle(b.translated(0.f, 2.f), 7.f);
    g.setColour(!v.inRange ? Colours::stepOff : (v.on ? Colours::stepOn : Colours::padBg));
    g.fillRoundedRectangle(b, 7.f);
    g.setColour(Colours::shine(0.06f));
    g.drawHorizontalLine(int(b.getY()) + 1, b.getX() + 5.f, b.getRight() - 5.f);

    // the LED strip along the top: lit by a trig (brighter for louder trigs), flaring when it plays
    const auto strip = juce::Rectangle<float>(b.getX() + 8.f, b.getY() + 6.f, b.getWidth() - 16.f, 4.f);
    if (v.on) {
        const float lvl = (0.55f + 0.45f * v.vel) * v.bright;
        const auto led = Colours::accent.interpolatedWith(juce::Colours::white, 0.45f * v.glow);
        for (int i = 3; i >= 1; --i) {   // glow
            g.setColour(led.withAlpha((0.09f + 0.12f * v.glow) * lvl * float(4 - i) / 3.f));
            g.fillRoundedRectangle(strip.expanded(float(i) * 1.6f), 3.f + float(i));
        }
        g.setColour(led.withMultipliedBrightness(lvl));
        g.fillRoundedRectangle(strip, 2.f);
    } else {
        g.setColour(v.inRange ? Colours::ledOff : Colours::ledOffOut);
        g.fillRoundedRectangle(strip, 2.f);
    }
    if (v.accent) {   // accent: a second, thinner line under the strip
        g.setColour(Colours::accent.withMultipliedBrightness(v.bright));
        g.fillRoundedRectangle(strip.getX(), strip.getBottom() + 3.f, strip.getWidth(), 2.f, 1.f);
    }

    if (v.playing) {
        g.setColour(Colours::shine(0.10f));
        g.fillRoundedRectangle(b, 7.f);
        g.setColour(Colours::shine(0.55f));
        g.drawRoundedRectangle(b.reduced(1.5f), 6.f, 1.5f);
    }
    if (v.selected) {
        g.setColour(Colours::outline);
        g.drawRoundedRectangle(b.reduced(1.f), 7.f, 2.f);
    }

    const auto ink = v.inRange ? (v.on ? Colours::text : Colours::dim) : Colours::dim.withAlpha(0.4f);
    auto inner = b.reduced(7.f, 5.f).toNearestInt();
    if (v.note.isNotEmpty()) {   // the trig's note, in the middle (a tie as a line from the left)
        g.setColour(ink);
        g.setFont(uiFont(11.f, true));
        const auto mid = juce::Rectangle<int>(inner.getX(), int(strip.getBottom()) + 4, inner.getWidth(), 14);
        if (v.tie) { g.fillRect(float(b.getX()), float(mid.getCentreY()), 10.f, 1.5f); }
        g.drawText(v.note, mid, juce::Justification::centred);
    }
    g.setColour(ink);
    g.setFont(uiFont(10.f));
    g.drawText(juce::String(v.number), inner, juce::Justification::bottomLeft);

    // markers, right-aligned along the bottom: retrig ticks, condition, lock dot
    float x = float(inner.getRight());
    const float base = float(inner.getBottom());
    if (v.locks) {
        g.setColour(Colours::lock);
        g.fillEllipse(x - 7.f, base - 8.f, 7.f, 7.f);
        x -= 11.f;
    }
    if (v.cond.isNotEmpty()) {
        g.setColour(ink);
        g.setFont(uiFont(10.f, true));
        const int w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(uiFont(10.f, true), v.cond)) + 2;
        g.drawText(v.cond, juce::Rectangle<int>(int(x) - w, inner.getBottom() - 12, w, 12), juce::Justification::bottomRight);
        x -= float(w) + 3.f;
    }
    if (v.retrig) {
        // beside the other markers if there's room after the step number, otherwise top right
        const float numberRight = float(inner.getX()) + juce::GlyphArrangement::getStringWidth(uiFont(10.f), juce::String(v.number)) + 4.f;
        const float y = x - 10.f >= numberRight ? base - 8.f : float(inner.getY()) + 6.f;
        if (x - 10.f < numberRight) x = float(inner.getRight());
        g.setColour(ink);
        for (int i = 0; i < 3; ++i) g.fillRect(x - 10.f + float(i) * 3.f, y, 1.5f, 7.f);
    }
}

// ===========================================================================
Display::Display()
{
    face = juce::Typeface::createSystemTypefaceFor(BinaryData::DotGothic16Regular_ttf, size_t(BinaryData::DotGothic16Regular_ttfSize));
    setOpaque(false);
}

void Display::set(const juce::String& tl, const juce::String& tr, const juce::String& bl, const juce::String& br, float brightness,
                  float g)
{
    if (tl == topL && tr == topR && bl == botL && br == botR && std::abs(brightness - bright) < 0.01f && g == graph) return;
    topL = tl; topR = tr; botL = bl; botR = br; bright = brightness; graph = g;
    repaint();
}

void Display::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff0c0b09));
    g.fillRoundedRectangle(b, 7.f);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(b.reduced(0.5f), 7.f, 1.f);
    g.setColour(juce::Colours::white.withAlpha(0.05f));
    g.drawHorizontalLine(int(b.getBottom()) - 1, b.getX() + 6.f, b.getRight() - 6.f);

    auto font = [this](float h) {
#if JUCE_MAJOR_VERSION >= 8
        return juce::Font(juce::FontOptions().withTypeface(face).withHeight(h));
#else
        return juce::Font(face).withHeight(h);
#endif
    };
    const auto amber = juce::Colour(0xffffb547);
    auto area = getLocalBounds().reduced(12, 7);
    auto top = area.removeFromTop(16), bot = area.removeFromBottom(26);
    auto text = [&](const juce::String& t, juce::Rectangle<int> r, float h, juce::Justification j) {
        g.setFont(font(h));
        g.setColour(amber.withAlpha(0.22f * bright));                  // a little glow
        g.drawText(t, r.translated(0, 1), j, false);
        g.setColour(amber.withMultipliedBrightness(0.75f + 0.25f * bright));
        g.drawText(t, r, j, false);
    };
    text(topL, top, 14.f, juce::Justification::centredLeft);
    text(topR, top, 14.f, juce::Justification::centredRight);
    text(botL, bot.withTrimmedRight(96), 22.f, juce::Justification::bottomLeft);
    if (graph < 0.f) { text(botR, bot, 14.f, juce::Justification::bottomRight); return; }
    // a time knob is moving: draw its envelope in dots, longer as the value rises
    const auto graphArea = bot.removeFromRight(92).toFloat();
    const float k = 1.f + 9.f * (1.f - graph);
    for (int i = 0; i < 22; ++i) {
        const float t = float(i) / 21.f;
        const float y = graphArea.getY() + 2.f + (graphArea.getHeight() - 5.f) * (1.f - std::exp(-k * t));
        const auto dot = juce::Rectangle<float>(graphArea.getX() + t * (graphArea.getWidth() - 3.f), y, 2.6f, 2.6f);
        g.setColour(amber.withAlpha(0.25f * bright)); g.fillRect(dot.expanded(1.f));
        g.setColour(amber.withMultipliedBrightness(0.75f + 0.25f * bright)); g.fillRect(dot);
    }
}

// ===========================================================================
void LedMeters::update(float peakL, float peakR, float grDb, float brightness)
{
    auto ballistics = [](float pk, float& lev, float& hold, int& holdTime) {
        const float db = juce::Decibels::gainToDecibels(pk, -100.f);
        lev = std::max(db, lev - 1.6f);                               // instant rise, ~48 dB/s fall
        if (db >= hold) { hold = db; holdTime = 30; }                 // peak hold for a second
        else if (--holdTime <= 0) hold = std::max(lev, hold - 1.6f);
    };
    ballistics(peakL, levL, holdL, holdTimeL);
    ballistics(peakR, levR, holdR, holdTimeR);
    gr = grDb;
    bright = brightness;
    repaint();
}

void LedMeters::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(juce::Colour(0xff15171a));
    g.fillRoundedRectangle(b, 7.f);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(b.reduced(0.5f), 7.f, 1.f);

    // dB at each segment: finer near the top
    static const float thr[N] = { -48, -42, -36, -31, -27, -24, -21, -18, -15, -12, -10, -8, -6, -5, -4, -3, -2.5f, -2, -1.5f, -1, -0.5f, 0 };
    auto colourAt = [](int i) { return i < 10 ? juce::Colour(0xff7fbf6a) : (i < 17 ? Colours::accent : juce::Colour(0xffe0533d)); };
    auto area = getLocalBounds().reduced(10, 6);
    const int rowH = area.getHeight() / 3;
    auto row = [&](const juce::String& label, std::function<bool(int)> lit, std::function<juce::Colour(int)> col, int holdSeg) {
        auto r = area.removeFromTop(rowH);
        g.setColour(Colours::dim);
        g.setFont(uiFont(10.f, true));
        g.drawText(label, r.removeFromLeft(24), juce::Justification::centredLeft);
        const float segW = (float(r.getWidth()) - float(N - 1) * 2.f) / float(N);
        for (int i = 0; i < N; ++i) {
            const auto seg = juce::Rectangle<float>(float(r.getX()) + float(i) * (segW + 2.f), float(r.getCentreY()) - 4.5f, segW, 9.f);
            const bool on = lit(i) || i == holdSeg;
            if (on) {
                const auto c = col(i).withMultipliedBrightness(bright);
                g.setColour(c.withAlpha(0.25f));
                g.fillRoundedRectangle(seg.expanded(1.5f), 2.5f);
                g.setColour(c);
            } else {
                g.setColour(juce::Colour(0xff2a2e34));
            }
            g.fillRoundedRectangle(seg, 1.5f);
        }
    };
    auto segFor = [](float db) { int s = -1; for (int i = 0; i < N; ++i) if (db >= thr[i]) s = i; return s; };
    const int hl = segFor(holdL), hr = segFor(holdR);
    row("L", [&](int i) { return levL >= thr[i]; }, colourAt, hl);
    row("R", [&](int i) { return levR >= thr[i]; }, colourAt, hr);
    // gain reduction: 0 to -22 dB, lighting from the right
    row("GR", [&](int i) { return -gr >= float(N - i); }, [](int) { return Colours::accent; }, -1);
}



// The views above the knobs on the Sound page: envelope, scope, FM and the sample page.

#include "PluginEditor.h"
#include <map>
#include "BinaryData.h"
#include "AppInfo.h"

using namespace ui;

// ===========================================================================
// Machine views
MachineViewBase::MachineViewBase(DrumSynthProcessor& p, int slotIndex)
    : proc(p), slot(slotIndex), def(drums::kitSlots()[size_t(slotIndex)])
{
    for (const auto& sp : def.params)
        params.push_back(dynamic_cast<juce::RangedAudioParameter*>(proc.apvts.getParameter(DrumSynthProcessor::paramId(def, sp))));
}
int MachineViewBase::machine() const
{
    return juce::jlimit(0, int(def.machines.size()) - 1, int(std::lround(proc.apvts.getRawParameterValue(DrumSynthProcessor::machineId(def))->load())));
}
const drums::ParamSpec* MachineViewBase::spec(int i) const { return drums::machineSpec(def, machine(), i); }
float MachineViewBase::norm(int i) const
{
    auto* prm = params[size_t(i)];
    if (locked && readLock) {
        const float lv = readLock(i);
        if (drums::isLocked(lv)) return prm->convertTo0to1(lv);
    }
    return prm->getValue();
}
void MachineViewBase::setNorm(int i, float n)
{
    auto* prm = params[size_t(i)];
    n = std::clamp(n, 0.f, 1.f);
    if (locked) { if (writeLock) writeLock(i, prm->convertFrom0to1(n)); return; }
    prm->setValueNotifyingHost(n);
}
float MachineViewBase::real(int i) const
{
    const auto* sp = spec(i);
    return sp ? drums::machineToReal(*sp, norm(i)) : 0.f;
}
void MachineViewBase::setReal(int i, float v)
{
    if (const auto* sp = spec(i)) setNorm(i, drums::machineToNorm(*sp, std::clamp(v, sp->min, sp->max)));
}
// (no host gestures while locking: the locks go on the Undo list instead)
void MachineViewBase::begin(int i) { if (!locked) params[size_t(i)]->beginChangeGesture(); }
void MachineViewBase::end(int i) { if (!locked) params[size_t(i)]->endChangeGesture(); }
std::vector<float> MachineViewBase::slotValues() const
{
    std::vector<float> v;
    for (size_t i = 0; i < def.params.size(); ++i) {
        float x = proc.apvts.getRawParameterValue(DrumSynthProcessor::paramId(def, def.params[i]))->load();
        if (locked && readLock) { const float lv = readLock(int(i)); if (drums::isLocked(lv)) x = lv; }   // (previews hear the lock)
        v.push_back(x);
    }
    return v;
}

static void drawViewBackground(juce::Graphics& g, juce::Rectangle<float> b)
{
    g.setColour(Colours::view);
    g.fillRoundedRectangle(b, 9.f);
    g.setColour(Colours::shade(0.6f));
    g.drawRoundedRectangle(b.reduced(0.5f), 9.f, 1.f);
}

// ---- envelope view (analog kick and toms) -----------------------------------
// knobs used: 0 Tune, 1 Sweep, 2 Sweep Time, 3 Hold, 4 Decay
juce::Rectangle<float> EnvelopeView::plot() const { return getLocalBounds().toFloat().reduced(14.f, 10.f).withTrimmedTop(22.f).withTrimmedBottom(14.f).withTrimmedLeft(12.f); }
float EnvelopeView::msToX(float ms) const { const auto p = plot(); return p.getX() + p.getWidth() * ms / spanMs; }
float EnvelopeView::xToMs(float x) const { const auto p = plot(); return (x - p.getX()) / p.getWidth() * spanMs; }

juce::Point<float> EnvelopeView::handlePos(int h) const
{
    const auto p = plot();
    const auto* sw = spec(1);
    const float maxSweep = sw ? sw->max : 60.f;
    auto pitchY = [&](float st) { return p.getBottom() - 6.f - (st / maxSweep) * (p.getHeight() - 16.f); };
    switch (h) {
        case SweepStart: return { msToX(0.f), pitchY(real(1)) };
        case SweepTime:  return { msToX(real(2)), pitchY(real(1) * 0.3679f) };
        case Hold:       return { msToX(real(3)), p.getY() + 4.f };
        case DecayEnd:   return { msToX(real(3) + real(4)), p.getBottom() - 1.f };
        default: return {};
    }
}

int EnvelopeView::hit(juce::Point<float> pt) const
{
    int best = None; float bestD = 12.f;
    for (int h = SweepStart; h <= DecayEnd; ++h) { const float d = pt.getDistanceFrom(handlePos(h)); if (d < bestD) { bestD = d; best = h; } }
    return best;
}

void EnvelopeView::refresh()
{
    std::array<float, 5> now { real(0), real(1), real(2), real(3), real(4) };
    if (now != shown) {
        shown = now;
        if (drag == None) {   // rescale the time axis only when not dragging
            const float need = (now[3] + now[4]) * 1.15f;
            float span = 100.f; while (span < need && span < 6400.f) span *= 2.f;
            spanMs = span;
        }
        repaint();
    }
}

void EnvelopeView::paint(juce::Graphics& g)
{
    drawViewBackground(g, getLocalBounds().toFloat());
    const auto p = plot();
    g.setFont(uiFont(11.f, true));
    g.setColour(Colours::text);
    g.drawText("Envelopes", 14, 8, 80, 14, juce::Justification::centredLeft);
    g.setFont(uiFont(11.f));
    g.setColour(Colours::accent); g.fillRect(100.f, 14.f, 14.f, 2.f);
    g.setColour(Colours::dim); g.drawText("Pitch", 118, 8, 40, 14, juce::Justification::centredLeft);
    g.setColour(Colours::text.withAlpha(0.25f)); g.fillRect(162.f, 11.f, 14.f, 8.f);
    g.setColour(Colours::dim); g.drawText("Level", 180, 8, 40, 14, juce::Justification::centredLeft);
    g.drawText(locked ? "Drag to lock the selected trigs" : "Drag the handles", getLocalBounds().reduced(14, 8).withHeight(14),
               juce::Justification::centredRight);

    // grid and time labels
    for (int i = 0; i <= 4; ++i) {
        const float ms = spanMs * float(i) / 4.f, x = msToX(ms);
        g.setColour(Colours::grid); g.drawVerticalLine(int(x), p.getY(), p.getBottom());
        g.setColour(Colours::dim); g.setFont(uiFont(9.5f));
        g.drawText(ms >= 1000.f ? juce::String(ms / 1000.f, 1) + " s" : juce::String(int(ms)) + " ms",
                   juce::Rectangle<float>(x - 30.f, p.getBottom() + 2.f, 60.f, 12.f), juce::Justification::centred);
    }
    g.setColour(Colours::track); g.drawHorizontalLine(int(p.getBottom()), p.getX(), p.getRight());

    // level: hold, then exponential decay to -60 dB (drawn on a dB scale)
    const float hold = real(3), decay = std::max(1.f, real(4));
    juce::Path level; level.startNewSubPath(msToX(0.f), p.getY() + 4.f);
    level.lineTo(msToX(hold), p.getY() + 4.f);
    for (int i = 1; i <= 48; ++i) {
        const float t = decay * float(i) / 48.f;
        level.lineTo(msToX(hold + t), p.getY() + 4.f + (p.getHeight() - 4.f) * (t / decay));
    }
    juce::Path fill(level); fill.lineTo(msToX(hold + decay), p.getBottom()); fill.lineTo(msToX(0.f), p.getBottom()); fill.closeSubPath();
    g.setColour(Colours::text.withAlpha(0.1f)); g.fillPath(fill);
    g.setColour(Colours::dim); g.strokePath(level, juce::PathStrokeType(1.6f));

    // pitch: sweep falling to the tune line
    const auto* sw = spec(1);
    const float maxSweep = sw ? sw->max : 60.f;
    auto pitchY = [&](float st) { return p.getBottom() - 6.f - (st / maxSweep) * (p.getHeight() - 16.f); };
    g.setColour(Colours::accent.withAlpha(0.35f));
    const float dash[] = { 3.f, 3.f };
    g.drawDashedLine(juce::Line<float>(p.getX(), pitchY(0.f), p.getRight(), pitchY(0.f)), dash, 2);
    g.setColour(Colours::accent); g.setFont(uiFont(9.5f));
    g.drawText(valueText(0), juce::Rectangle<float>(p.getRight() - 70.f, pitchY(0.f) - 14.f, 70.f, 12.f), juce::Justification::centredRight);
    juce::Path pitch;
    const float sweep = real(1), tau = std::max(1.f, real(2));
    for (int i = 0; i <= 100; ++i) {
        const float ms = spanMs * float(i) / 100.f;
        const auto pt = juce::Point<float>(msToX(ms), pitchY(sweep * std::exp(-ms / tau)));
        if (i == 0) pitch.startNewSubPath(pt); else pitch.lineTo(pt);
    }
    g.strokePath(pitch, juce::PathStrokeType(2.f));

    // handles
    const juce::String labels[] = { "Sweep " + valueText(1), valueText(2),
                                    "Hold " + valueText(3), "Decay " + valueText(4) };
    for (int h = SweepStart; h <= DecayEnd; ++h) {
        const auto pt = handlePos(h);
        const bool hot = h == hover || h == drag;
        g.setColour(Colours::onAccent); g.fillEllipse(pt.x - 5.5f, pt.y - 5.5f, 11.f, 11.f);
        g.setColour(locked ? Colours::lock : (hot ? Colours::accent : Colours::text));
        g.drawEllipse(pt.x - 5.5f, pt.y - 5.5f, 11.f, 11.f, 1.6f);
        g.setColour(Colours::text); g.setFont(uiFont(10.5f));
        const bool right = h == DecayEnd;
        const auto r = right ? juce::Rectangle<float>(pt.x - 128.f, pt.y - 20.f, 120.f, 14.f)
                             : juce::Rectangle<float>(pt.x + 9.f, pt.y - (h == Hold ? -2.f : 7.f), 120.f, 14.f);
        g.drawText(labels[h], r, right ? juce::Justification::centredRight : juce::Justification::centredLeft);
    }
}

void EnvelopeView::mouseMove(const juce::MouseEvent& e) { const int h = hit(e.position); if (h != hover) { hover = h; repaint(); } }
void EnvelopeView::mouseDown(const juce::MouseEvent& e) { pressAt(e.position); }
void EnvelopeView::mouseDrag(const juce::MouseEvent& e) { dragTo(e.position); }
void EnvelopeView::mouseUp(const juce::MouseEvent&) { release(); }
void EnvelopeView::pressAt(juce::Point<float> pos)
{
    drag = hit(pos);
    const int param[] = { 1, 2, 3, 4 };
    if (drag != None) begin(param[drag]);
}
void EnvelopeView::dragTo(juce::Point<float> pos)
{
    if (drag == None) return;
    const auto p = plot();
    switch (drag) {
        case SweepStart: {
            const auto* sw = spec(1); const float maxSweep = sw ? sw->max : 60.f;
            setReal(1, (p.getBottom() - 6.f - pos.y) / (p.getHeight() - 16.f) * maxSweep); break;
        }
        case SweepTime: setReal(2, xToMs(pos.x)); break;
        case Hold:      setReal(3, xToMs(pos.x)); break;
        case DecayEnd:  setReal(4, xToMs(pos.x) - real(3)); break;
        default: break;
    }
    refresh();
}
void EnvelopeView::release()
{
    const int param[] = { 1, 2, 3, 4 };
    if (drag != None) end(param[drag]);
    drag = None;
    shown = {};   // allow the axis to rescale now
    refresh();
}

// ---- scope view: one hit as a waveform ---------------------------------------
void ScopeView::renderIfChanged(double seconds)
{
    if (cooldown > 0) { --cooldown; return; }
    auto key = slotValues();
    key.push_back(float(machine()));
    if (key == lastKey) return;
    lastKey = key;
    wave = drums::DrumKit::renderPreview(slot, machine(), key.data(), 24000.0, seconds);
    cooldown = 3;   // at most about ten renders a second while a knob moves
    repaint();
}

void ScopeView::refresh()
{
    const bool longSound = def.id == "cy" || def.id == "oh";
    renderIfChanged(longSound ? 2.0 : 1.0);
}

void ScopeView::paint(juce::Graphics& g)
{
    drawViewBackground(g, getLocalBounds().toFloat());
    g.setFont(uiFont(11.f, true)); g.setColour(Colours::text);
    g.drawText("One hit", 14, 8, 80, 14, juce::Justification::centredLeft);
    g.setFont(uiFont(11.f)); g.setColour(Colours::dim);
    const bool longSound = def.id == "cy" || def.id == "oh";
    g.drawText(longSound ? "2 s" : "1 s", getLocalBounds().reduced(14, 8).withHeight(14), juce::Justification::centredRight);
    auto r = getLocalBounds().toFloat().reduced(14.f, 10.f).withTrimmedTop(20.f);
    g.setColour(Colours::well); g.fillRoundedRectangle(r, 6.f);
    if (wave.empty()) return;
    const float mid = r.getCentreY();
    float peak = 1e-6f; for (float x : wave) peak = std::max(peak, std::abs(x));
    const int cols = int(r.getWidth());
    juce::Path shape;
    std::vector<float> lo(static_cast<size_t>(cols)), hi(static_cast<size_t>(cols));
    for (int c = 0; c < cols; ++c) {
        const size_t a = wave.size() * size_t(c) / size_t(cols), b = std::max(a + 1, wave.size() * size_t(c + 1) / size_t(cols));
        float mn = 0.f, mx = 0.f; for (size_t i = a; i < b && i < wave.size(); ++i) { mn = std::min(mn, wave[i]); mx = std::max(mx, wave[i]); }
        hi[size_t(c)] = mid - mx / peak * (r.getHeight() * 0.45f); lo[size_t(c)] = mid - mn / peak * (r.getHeight() * 0.45f);
    }
    shape.startNewSubPath(r.getX(), hi[0]);
    for (int c = 1; c < cols; ++c) shape.lineTo(r.getX() + float(c), hi[size_t(c)]);
    for (int c = cols - 1; c >= 0; --c) shape.lineTo(r.getX() + float(c), lo[size_t(c)]);
    shape.closeSubPath();
    g.setColour(Colours::text.withAlpha(0.55f)); g.fillPath(shape);
}

// ---- FM view -------------------------------------------------------------------
FmView::FmView(DrumSynthProcessor& p, int slotIndex) : ScopeView(p, slotIndex)
{
    const auto ty = def.machines[size_t(machine())].type;
    bass = drums::isBassType(ty);
    ota = ty == drums::CoreType::BassOta;
    synth = ty == drums::CoreType::FmSynth;
    poly = ty == drums::CoreType::Poly;
    waveMode = ty == drums::CoreType::Wave;
    fmIndex = (drums::isFmMachine(def, machine()) || bass || synth || poly || waveMode) ? machine() : drums::MachineFm;
    if (waveMode) {
        static const std::map<std::string, const char*> tips = {
            { "wave_table", "The table. User is the track's own, from Load Table or From Sample." },
            { "wave_mode", "Smooth blends between frames. Stepped jumps from frame to frame at the start of each cycle, as early wavetable synths did. Vintage is stepped and coarse, with 8-bit grain." },
            { "wave_warp", "How Warp bends each cycle. Bend squeezes the middle. Sync reads it faster and restarts it. Pulse squeezes it into the start. Mirror plays it forwards then backwards. Phase Dist reads the first half quickly. Crush lowers the rate and the levels." },
            { "wave_hit", "Notes holds a trig for Hold and a key until it is let go. Hits makes every note a one-shot that fades over Release, for drums." },
            { "wave_scantime", "How long Scan takes to sweep back to Position" },
            { "wave_jitter", "Each note starts at a slightly different place in the table. Good for hats and glitches." },
            { "wave_pitch", "Each note starts this far above the note (below it, when negative) and falls to it over Pitch Decay. Kicks, toms and zaps." },
            { "wave_pdecay", "How long Pitch Env takes to fall" },
            { "wave_sub", "A sine under the table, an octave or two down" },
            { "wave_suboct", "How far down the sub is" },
            { "wave_noise", "White noise in with the table. Snares and hats." },
            { "wave_attack", "How long each note takes to fade in" },
            { "wave_hp", "The high-pass filter before the low-pass. Thins the bottom for hats and snaps." },
            { "wave_fenv", "How far the filter opens at the start of a note (or closes, below zero), then falls back over Filter Decay" },
            { "wave_fdecay", "How long the filter envelope takes to fall back" },
            { "wave_vib", "Vibrato depth" },
            { "wave_bend", "How far pitch bend goes, in semitones" },
        };
        for (size_t i = drums::WvTable; i < size_t(drums::NumBassParams); ++i) {
            const auto spec = drums::bassParams()[i];
            auto bar = std::make_unique<juce::Slider>(juce::Slider::LinearBar, juce::Slider::TextBoxBelow);
            bar->setColour(juce::Slider::trackColourId, Colours::accent.withAlpha(0.45f));
            bar->setColour(juce::Slider::textBoxTextColourId, Colours::text);
            bar->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            bar->setColour(juce::Slider::backgroundColourId, Colours::padBg);
            if (const auto it = tips.find(spec.id); it != tips.end()) bar->setTooltip(it->second);
            waveAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, juce::String(def.id) + "_" + spec.id, *bar));
            if (spec.unit == drums::Unit::Choice) bar->setRange(spec.min, spec.max, 1.0);   // only the choices there are (the parameter has room for more)
            const juce::String name = spec.id == "wave_warp" ? juce::String("Warp") : spec.id == "wave_hit" ? juce::String("Play") : juce::String(spec.name);
            bar->textFromValueFunction = [spec, name](double v) {
                auto shown = juce::String(drums::formatValue(spec, float(v)));
                if (spec.id == "wave_bend") shown = juce::String(juce::roundToInt(v)) + " st";
                if (spec.id == "wave_pitch") shown = juce::roundToInt(v) == 0 ? juce::String("0 st") : juce::String(juce::roundToInt(v)) + " st";
                if (spec.id == "wave_suboct") return "Sub " + shown;
                return name + " " + shown;
            };
            bar->updateText();
            addAndMakeVisible(*bar);
            waveBars.push_back(std::move(bar));
        }
        loadTableButton.setTooltip("Load a wavetable file (frames of 2048 samples), or any sound, cut into its own cycles. It becomes this track's User table.");
        fromSampleButton.setTooltip("Make the User table from this track's sample, cut into its own cycles");
        loadTableButton.onClick = [this] { loadTable(); };
        fromSampleButton.onClick = [this] { tableFromSample(); };
        addAndMakeVisible(loadTableButton); addAndMakeVisible(fromSampleButton);
    }
    if (poly) {
        static const std::map<std::string, const char*> tips = {
            { "poly_w1", "Layer 1's wave. Pulse has its own slow width wobble (PWM)." },
            { "poly_f1", "Layer 1's octave: 16' an octave down, 8' at the note, 4' an octave up" },
            { "poly_w2", "Layer 2's wave" },
            { "poly_f2", "Layer 2's octave" },
            { "poly_mix", "How much of each layer: 0% layer 1 only, 100% layer 2 only" },
            { "poly_detune", "How far apart the two layers are tuned. They beat against each other, which thickens strings." },
            { "poly_pwm", "How far the pulse width wobbles, on the Pulse and Saw + Pulse waves" },
            { "poly_noise", "A little noise in with the layers. Breath for choirs and flutes." },
            { "poly_hp", "The high-pass filter before the low-pass. Thins the bottom for strings and choirs." },
            { "poly_fenv", "How far the filter opens at the start of a note (or closes, below zero), then falls back over Filter Decay" },
            { "poly_fdecay", "How long the filter envelope takes to fall back" },
            { "poly_swtime", "How long Swell takes to lean into a note" },
            { "poly_swpitch", "How far a note rises as it swells, in cents" },
            { "poly_vib", "Vibrato depth" },
            { "poly_vibdelay", "How long after a note starts the vibrato fades in" },
            { "poly_bend", "How far pitch bend goes, in semitones" },
            { "poly_glide", "How slowly the pitch follows the bend wheel. Long settings slide like a ribbon." },
        };
        for (size_t i = drums::PolyW1; i <= size_t(drums::PolyGlide); ++i) {
            const auto spec = drums::bassParams()[i];
            auto bar = std::make_unique<juce::Slider>(juce::Slider::LinearBar, juce::Slider::TextBoxBelow);
            bar->setColour(juce::Slider::trackColourId, Colours::accent.withAlpha(0.45f));
            bar->setColour(juce::Slider::textBoxTextColourId, Colours::text);
            bar->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            bar->setColour(juce::Slider::backgroundColourId, Colours::padBg);
            if (const auto it = tips.find(spec.id); it != tips.end()) bar->setTooltip(it->second);
            polyAttachments.push_back(std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, juce::String(def.id) + "_" + spec.id, *bar));
            if (spec.unit == drums::Unit::Choice) bar->setRange(spec.min, spec.max, 1.0);   // only the waves there are (the parameter has room for more)
            const juce::String name = spec.id == "poly_vibdelay" ? juce::String("Vib Delay") : juce::String(spec.name);
            bar->textFromValueFunction = [spec, name](double v) {
                auto shown = juce::String(drums::formatValue(spec, float(v)));
                if (spec.unit == drums::Unit::Cents || spec.id == "poly_bend") shown = shown.trimCharactersAtStart("+");   // amounts, not offsets
                if (spec.id == "poly_bend") shown = juce::String(juce::roundToInt(v)) + " st";
                if (spec.id == "poly_w1" || spec.id == "poly_w2" || spec.id == "poly_f1" || spec.id == "poly_f2")
                    return (spec.id.back() == '1' ? juce::String("Layer 1 ") : juce::String("Layer 2 ")) + shown;
                return name + " " + shown;
            };
            bar->updateText();
            addAndMakeVisible(*bar);
            polyBars.push_back(std::move(bar));
        }
    }
    if (synth) {
        static const char* tips[] = {
            "Stack. Four operators in series. Basses and leads.",
            "Pairs. Two modulator and carrier pairs. One plays the body at Ratio, the other a fast-fading tine at 14. Electric piano.",
            "Three to one. Three modulators into one carrier. Brass, stabs, bright leads.",
            "One to three. One modulator into three carriers an octave apart. Organs and pads.",
            "Stack and sub. Three operators in series plus a sine an octave down. Techno basses.",
            "Additive. Four carriers and no modulation, at the note, Ratio, 2x and 3x Ratio. Brightness and the envelope set the upper three." };
        for (int i = 0; i < 6; ++i) {
            auto& a = algoPictures[size_t(i)];
            a.algo = i; a.setTooltip(tips[i]);
            a.onPick = [this, i] { setBassChoice("fm_algo", i); proc.audition(slot, 0.85f); };
            addAndMakeVisible(a);
        }
        cleanButton.setTooltip("Clean operators");
        vintageButton.setTooltip("Like early-80s FM hardware. Stepped envelopes, 12-bit output at 49 kHz with aliasing, soft output filter.");
        cleanButton.onClick = [this] { setBassChoice("fm_char", 0); };
        vintageButton.onClick = [this] { setBassChoice("fm_char", 1); };
        addAndMakeVisible(cleanButton); addAndMakeVisible(vintageButton);
        attackBar.setTooltip("Attack time of each note. The modulation follows it.");
        attackBar.setColour(juce::Slider::trackColourId, Colours::accent.withAlpha(0.55f));
        attackBar.setColour(juce::Slider::textBoxTextColourId, Colours::text);
        attackBar.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        attackBar.setColour(juce::Slider::backgroundColourId, Colours::padBg);
        attackAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, juce::String(def.id) + "_fm_attack", attackBar);
        attackBar.textFromValueFunction = [](double v) {
            return v < 1.0 ? juce::String("Attack 0 ms") : "Attack " + juce::String(drums::formatValue(drums::bassParams()[drums::FmAttackParam], float(v)));
        };
        attackBar.updateText();
        addAndMakeVisible(attackBar);
    }
    if (bass) {
        for (auto* b : { &ladderButton, &otaButton }) {
            b->setClickingTogglesState(false);
            b->setTooltip("Ladder: transistor ladder filter, two oscillators. "
                          "OTA: OTA filter, one oscillator and a sub, one envelope for filter and amp. Trigs and locks play on both.");
            addAndMakeVisible(*b);
        }
        ladderButton.onClick = [this] { if (ota && onModel) onModel(); };
        otaButton.onClick = [this] { if (!ota && onModel) onModel(); };
    }
    if (ota) {
        const char* subNames[] = { "-1", "-2", "-2P" };
        const char* subTips[] = { "Square, one octave down", "Square, two octaves down", "25% pulse, two octaves down. Still strong an octave down." };
        const char* pwmNames[] = { "Man", "LFO", "Env" };
        const char* pwmTips[] = { "Width sets the pulse width, 50% to 5%", "The track's LFO moves the pulse width. Width sets the amount.",
                                  "The envelope moves the pulse width. Width sets the amount." };
        for (int i = 0; i < 3; ++i) {
            subButtons[size_t(i)].setButtonText(subNames[i]); subButtons[size_t(i)].setTooltip(subTips[i]);
            subButtons[size_t(i)].onClick = [this, i] { setBassChoice("bass_sub", i); };
            pwmButtons[size_t(i)].setButtonText(pwmNames[i]); pwmButtons[size_t(i)].setTooltip(pwmTips[i]);
            pwmButtons[size_t(i)].onClick = [this, i] { setBassChoice("bass_pwm", i); };
            addAndMakeVisible(subButtons[size_t(i)]); addAndMakeVisible(pwmButtons[size_t(i)]);
        }
        widthBar.setTooltip("Pulse width in Man. Modulation amount in LFO and Env.");
        widthBar.setColour(juce::Slider::trackColourId, Colours::accent.withAlpha(0.55f));
        widthBar.setColour(juce::Slider::textBoxTextColourId, Colours::text);
        widthBar.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        widthBar.setColour(juce::Slider::backgroundColourId, Colours::padBg);
        widthAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, juce::String(def.id) + "_bass_width", widthBar);
        widthBar.textFromValueFunction = [](double v) { return "Width " + juce::String(juce::roundToInt(v * 100.0)) + "%"; };
        widthBar.updateText();
        addAndMakeVisible(widthBar);
    }
    for (size_t i = 0; i < fm().starts.size(); ++i) {
        auto b = std::make_unique<juce::TextButton>(fm().starts[i].name);
        b->onClick = [this, i] { applyStart(int(i)); };
        b->setTooltip("Load this starting sound");
        addAndMakeVisible(*b);
        startButtons.push_back(std::move(b));
    }
    nudgeButton.onClick = [this] { nudge(); };
    nudgeButton.setTooltip("Move every knob a little at random");
    addAndMakeVisible(nudgeButton);
}

juce::Rectangle<float> FmView::pad() const { return { 14.f, 40.f, 236.f, float(getHeight()) - 62.f - stripHeight() }; }
juce::Rectangle<float> FmView::scope() const { return { 262.f, 40.f, float(getWidth()) - 276.f, float(getHeight()) - 62.f - stripHeight() }; }
// the OTA model's (or FM Synth's) strip, across the bottom
juce::Rectangle<float> FmView::strip() const { const float h = synth ? 38.f : 22.f; return { 14.f, float(getHeight()) - 8.f - h, float(getWidth()) - 28.f, h }; }

bool FmView::testSetSynth(const char* id, float real)
{
    auto* prm = proc.apvts.getParameter(juce::String(def.id) + "_" + id);
    if (prm == nullptr || !synth) return false;
    prm->setValueNotifyingHost(prm->convertTo0to1(real));
    shownStart = -2;
    refresh();
    return true;
}
int FmView::testAlgo() const { for (const auto& a : algoPictures) if (a.on) return a.algo; return -1; }

// An algorithm as a picture: carriers filled along the bottom (on the output
// line), modulators above them, a line from each modulator to what it
// modulates, and a small loop on the operator with feedback.
void FmView::AlgoPicture::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour(on ? Colours::accent.withAlpha(0.22f) : Colours::padBg);
    g.fillRoundedRectangle(r, 4.f);
    if (on) { g.setColour(Colours::accent); g.drawRoundedRectangle(r.reduced(0.5f), 4.f, 1.2f); }
    // where each operator sits: column, row (0 = the bottom row, the carriers)
    static const int pos[6][4][2] = {
        { { 0, 0 }, { 0, 1 }, { 0, 2 }, { 0, 3 } },   // stack
        { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 } },   // pairs
        { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 2, 1 } },   // three to one
        { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 1, 1 } },   // one to three
        { { 0, 0 }, { 0, 1 }, { 0, 2 }, { 1, 0 } },   // stack and sub
        { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 0 } } }; // additive
    int cols = 1, rows = 1;
    for (const auto& p : pos[algo]) { cols = std::max(cols, p[0] + 1); rows = std::max(rows, p[1] + 1); }
    const float sq = 6.f, pitchX = 10.f, pitchY = 8.5f;
    const float w = float(cols - 1) * pitchX + sq, h = float(rows - 1) * pitchY + sq;
    const float x0 = std::round(r.getCentreX() - w * 0.5f - 1.f), yBottom = std::round(r.getCentreY() + h * 0.5f);
    auto box = [&](int op) {
        return juce::Rectangle<float>(x0 + float(pos[algo][op][0]) * pitchX, yBottom - sq - float(pos[algo][op][1]) * pitchY, sq, sq);
    };
    const auto& A = drums::fmAlgos()[size_t(algo)];
    const auto ink = enabled ? (on ? Colours::accent : Colours::text.withAlpha(0.75f)) : Colours::dim.withAlpha(0.5f);
    g.setColour(ink.withAlpha(0.7f));
    for (int to = 0; to < 4; ++to)
        for (int from = 0; from < 4; ++from)
            if (A.mod[to][from] != 0.f) {
                const auto a = box(from), b = box(to);
                g.drawLine(a.getCentreX(), a.getBottom(), b.getCentreX(), b.getY(), 1.f);
            }
    // the output line under the carriers
    float lo = 1e9f, hi = -1e9f;
    for (int op = 0; op < 4; ++op) if (A.mix[size_t(op)] > 0.f) { lo = std::min(lo, box(op).getX()); hi = std::max(hi, box(op).getRight()); }
    g.drawHorizontalLine(int(yBottom + 2.f), lo, hi);
    for (int op = 0; op < 4; ++op) {
        const auto b = box(op);
        if (A.mix[size_t(op)] > 0.f) { g.setColour(ink); g.fillRect(b); }
        else { g.setColour(ink); g.drawRect(b, 1.f); }
    }
    const auto f = box(A.fbOp);
    juce::Path loop;
    loop.addCentredArc(f.getRight() + 1.5f, f.getCentreY(), 2.5f, 3.f, 0.f, 0.3f, juce::MathConstants<float>::pi - 0.3f, true);
    g.setColour(ink.withAlpha(0.8f));
    g.strokePath(loop, juce::PathStrokeType(1.f));
}

float FmView::bassSetting(const char* id) const
{
    if (auto* prm = proc.apvts.getRawParameterValue(juce::String(def.id) + "_" + id)) return prm->load();
    return 0.f;
}

void FmView::setBassChoice(const char* id, int v)
{
    if (locked) return;
    if (auto* prm = proc.apvts.getParameter(juce::String(def.id) + "_" + id)) {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost(prm->convertTo0to1(float(v)));
        prm->endChangeGesture();
    }
    shownStart = -2;   // restyle
}

bool FmView::testSetBass(const char* id, float real)
{
    auto* prm = proc.apvts.getParameter(juce::String(def.id) + "_" + id);
    if (prm == nullptr || !ota) return false;
    prm->setValueNotifyingHost(prm->convertTo0to1(real));
    shownStart = -2;
    refresh();
    return true;
}

void FmView::resized()
{
    int x = 14;
    // as many starts as fit before Nudge (Poly has eight)
    const int bw = juce::jmin(58, (getWidth() - 14 - 14 - 58 - 8) / juce::jmax(1, int(startButtons.size())) - 2);
    for (auto& b : startButtons) { b->setBounds(x, 10, bw, 20); x += bw + 2; }
    nudgeButton.setBounds(getWidth() - 14 - 58, 10, 58, 20);
    if (bass) {
        otaButton.setBounds(getWidth() - 14 - 58 - 8 - 44, 10, 44, 20);
        ladderButton.setBounds(otaButton.getX() - 52, 10, 52, 20);
    }
    if (synth) {
        auto r = strip().toNearestInt();
        r.removeFromLeft(56);   // "Algorithm"
        for (auto& a : algoPictures) { a.setBounds(r.removeFromLeft(42)); r.removeFromLeft(3); }
        r.removeFromLeft(10);
        auto right = r.removeFromRight(2 * 56 + 2);
        vintageButton.setBounds(right.removeFromRight(56).withSizeKeepingCentre(56, 22));
        right.removeFromRight(2);
        cleanButton.setBounds(right.removeFromRight(56).withSizeKeepingCentre(56, 22));
        r.removeFromRight(8);
        attackBar.setBounds(r.withSizeKeepingCentre(r.getWidth(), 22));
    }
    if (waveMode) {   // the table on the left with its buttons under it, three columns of bars beside it
        const auto t = tableArea().toNearestInt();
        loadTableButton.setBounds(t.getX(), t.getBottom() + 6, t.getWidth() / 2 - 2, 22);
        fromSampleButton.setBounds(t.getX() + t.getWidth() / 2 + 2, t.getBottom() + 6, t.getWidth() / 2 - 2, 22);
        const auto a = waveBarArea().toNearestInt();
        const int cols = 3, rows = (int(waveBars.size()) + cols - 1) / cols;
        const int cw = (a.getWidth() - (cols - 1) * 6) / cols, rh = juce::jmin(24, (a.getHeight() - (rows - 1) * 4) / rows);
        for (size_t i = 0; i < waveBars.size(); ++i) {
            const int c = int(i) / rows, r = int(i) % rows;
            waveBars[i]->setBounds(a.getX() + c * (cw + 6), a.getY() + r * (rh + 4), cw, rh);
        }
    }
    if (poly) {   // four columns of bars
        const auto a = polyArea().toNearestInt();
        const int cols = 4, rows = (int(polyBars.size()) + cols - 1) / cols;
        const int cw = (a.getWidth() - (cols - 1) * 6) / cols, rh = juce::jmin(24, (a.getHeight() - (rows - 1) * 4) / rows);
        for (size_t i = 0; i < polyBars.size(); ++i) {
            const int c = int(i) / rows, r = int(i) % rows;
            polyBars[i]->setBounds(a.getX() + c * (cw + 6), a.getY() + r * (rh + 4), cw, rh);
        }
    }
    if (ota) {
        auto r = strip().toNearestInt();
        r.removeFromLeft(28);   // "Sub"
        for (auto& b : subButtons) { b.setBounds(r.removeFromLeft(40)); r.removeFromLeft(2); }
        r.removeFromLeft(18);
        r.removeFromLeft(44);   // "Pulse"
        widthBar.setBounds(r.removeFromLeft(150));
        r.removeFromLeft(10);
        for (auto& b : pwmButtons) { b.setBounds(r.removeFromLeft(46)); r.removeFromLeft(2); }
    }
    shownStart = -2;   // restyle on the next refresh
}

int FmView::matchingStart() const
{
    for (size_t s = 0; s < fm().starts.size(); ++s) {
        bool same = fm().starts[s].algo < 0 || juce::roundToInt(bassSetting("fm_algo")) == fm().starts[s].algo;
        for (const auto& [id, v] : fm().starts[s].settings) same = same && std::abs(bassSetting(id.c_str()) - v) < 0.01f * std::max(1.f, std::abs(v));
        for (size_t i = 0; i < fm().params.size() && same; ++i)
            same = std::abs(param(int(i))->getValue() - drums::machineToNorm(fm().params[i], fm().starts[s].v[i])) < 0.004f;
        if (same) return int(s);
    }
    return -1;
}

void FmView::applyStart(int s)
{
    if (locked) return;
    UndoHistory::Group group(proc.history(), "Starting point");
    for (size_t i = 0; i < fm().params.size(); ++i) {
        begin(int(i)); setReal(int(i), fm().starts[size_t(s)].v[i]); end(int(i));
    }
    if (fm().starts[size_t(s)].algo >= 0) setBassChoice("fm_algo", fm().starts[size_t(s)].algo);   // the FM Synth: its algorithm too
    for (const auto& [id, v] : fm().starts[size_t(s)].settings)   // Poly: its layers, filter envelope, swell and vibrato too
        if (auto* prm = proc.apvts.getParameter(juce::String(def.id) + "_" + id)) {
            prm->beginChangeGesture(); prm->setValueNotifyingHost(prm->convertTo0to1(v)); prm->endChangeGesture();
        }
    shownStart = -2;
    proc.audition(slot, 0.85f);
}

void FmView::nudge()
{
    if (locked) return;
    UndoHistory::Group group(proc.history(), "Nudge");
    for (size_t i = 0; i < fm().params.size(); ++i) {
        if (fm().params[i].unit == drums::Unit::Note) continue;   // Bass: the note stays put
        const float range = i == 0 ? 0.025f : fm().params[i].unit == drums::Unit::FmRatio ? 0.02f : 0.08f;   // Tune moves least; a ratio mostly stays put
        auto* prm = param(int(i));
        begin(int(i));
        prm->setValueNotifyingHost(juce::jlimit(0.f, 1.f, prm->getValue() + (rng.nextFloat() * 2.f - 1.f) * range));
        end(int(i));
    }
    proc.audition(slot, 0.85f);
}

void FmView::refresh()
{
    // the scope zooms to the sound's length: the pad's up-and-down knob when that
    // is a length (FM), otherwise the knob called Decay (Bass)
    int lenKnob = fm().params[size_t(fm().yKnob)].unit == drums::Unit::Ms ? fm().yKnob : -1;
    for (size_t i = 0; i < fm().params.size() && lenKnob < 0; ++i) if (fm().params[i].id == "decay") lenKnob = int(i);
    if (lenKnob >= 0) {
        const auto& ls = fm().params[size_t(lenKnob)];
        scopeSeconds = juce::jlimit(0.12, 2.5, double(drums::machineToReal(ls, norm(lenKnob))) * 0.0025 + 0.05);
    }
    if (!poly && !waveMode) renderIfChanged(scopeSeconds);   // (Poly and Wave have no scope)
    const int m = matchingStart();
    if (m != shownStart) {
        shownStart = m;
        for (size_t i = 0; i < startButtons.size(); ++i) {
            const bool on = int(i) == m;
            startButtons[i]->setColour(juce::TextButton::buttonColourId, on ? Colours::accent : Colours::padBg);
            startButtons[i]->setColour(juce::TextButton::textColourOffId, on ? Colours::onAccent : Colours::text);
        }
    }
    for (auto& b : startButtons) b->setEnabled(!locked);
    nudgeButton.setEnabled(!locked);
    if (bass) {
        auto style = [](juce::TextButton& b, bool on) {
            b.setColour(juce::TextButton::buttonColourId, on ? Colours::accent : Colours::padBg);
            b.setColour(juce::TextButton::textColourOffId, on ? Colours::onAccent : Colours::text);
        };
        style(ladderButton, !ota); style(otaButton, ota);
        ladderButton.setEnabled(!locked); otaButton.setEnabled(!locked);
        if (ota) {
            const int sub = juce::roundToInt(bassSetting("bass_sub")), pwm = juce::roundToInt(bassSetting("bass_pwm"));
            for (int i = 0; i < 3; ++i) { style(subButtons[size_t(i)], i == sub); style(pwmButtons[size_t(i)], i == pwm); }
            for (auto& b : subButtons) b.setEnabled(!locked);
            for (auto& b : pwmButtons) b.setEnabled(!locked);
            widthBar.setEnabled(!locked);
        }
    }
    if (synth) {
        auto style = [](juce::TextButton& b, bool on) {
            b.setColour(juce::TextButton::buttonColourId, on ? Colours::accent : Colours::padBg);
            b.setColour(juce::TextButton::textColourOffId, on ? Colours::onAccent : Colours::text);
        };
        const int algo = juce::roundToInt(bassSetting("fm_algo")), vint = juce::roundToInt(bassSetting("fm_char"));
        for (auto& a : algoPictures) {
            const bool on = a.algo == algo;
            if (on != a.on || a.enabled == locked) { a.on = on; a.enabled = !locked; a.repaint(); }
        }
        style(cleanButton, vint == 0); style(vintageButton, vint == 1);
        cleanButton.setEnabled(!locked); vintageButton.setEnabled(!locked); attackBar.setEnabled(!locked);
    }
    for (auto& b : polyBars) b->setEnabled(!locked);
    if (waveMode) {
        for (auto& b : waveBars) b->setEnabled(!locked);
        loadTableButton.setEnabled(!locked); fromSampleButton.setEnabled(!locked);
        const std::array<float, 7> now { bassSetting("wave_table"), float(proc.waveTables().version(slot)), norm(1), norm(2),
                                         bassSetting("wave_warp"), bassSetting("wave_mode"), float(waveNoteTicks > 0) };
        if (waveNoteTicks > 0 && --waveNoteTicks == 0) waveNote.clear();
        if (now != shownWave) { shownWave = now; repaint(); }
        return;
    }
    if (poly) return;   // no pad
    const juce::Point<float> puck { norm(fm().xKnob), norm(fm().yKnob) };
    if (puck != shownPuck) { shownPuck = puck; repaint(); }
}

juce::Rectangle<float> FmView::polyArea() const { return { 14.f, 44.f, float(getWidth()) - 28.f, float(getHeight()) - 58.f }; }
juce::Rectangle<float> FmView::tableArea() const { return { 14.f, 40.f, 188.f, float(getHeight()) - 40.f - 36.f }; }
juce::Rectangle<float> FmView::waveBarArea() const { return { 212.f, 44.f, float(getWidth()) - 226.f, float(getHeight()) - 58.f }; }

std::shared_ptr<const drums::WaveTable> FmView::currentTable() const
{
    const int t = juce::roundToInt(bassSetting("wave_table"));
    if (t <= 0) return proc.waveTables().table(slot);
    const auto& b = drums::builtInTables();
    return t - 1 < int(b.size()) ? b[size_t(t - 1)] : nullptr;
}

void FmView::loadTable()
{
    if (locked) return;
    chooser = std::make_unique<juce::FileChooser>("Load a wavetable, or any sound", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
    juce::Component::SafePointer<FmView> safe(this);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe](const juce::FileChooser& fc) {
        if (safe == nullptr) return;
        const auto f = fc.getResult();
        if (f.existsAsFile()) safe->loadTableFile(f);
    });
}

void FmView::loadTableFile(const juce::File& f)
{
    const auto error = proc.waveTables().loadFile(slot, f);
    if (error.isEmpty()) {
        setBassChoice("wave_table", 0);
        const auto t = proc.waveTables().table(slot);
        waveNote = "Loaded " + f.getFileName() + ", " + juce::String(t ? t->frames : 0) + " frames";
        proc.audition(slot, 0.85f);
    } else waveNote = error;
    waveNoteTicks = 120;
    repaint();
}

void FmView::tableFromSample()
{
    if (locked) return;
    const auto smp = proc.samples().sample(slot);
    if (!smp || smp->frames < 64) waveNote = "This track has no sample. Load one on its Sample machine first.";
    else {
        proc.waveTables().fromSound(slot, smp->data.data() + drums::SampleData::Guard, smp->frames, smp->rate, proc.samples().info(slot).name.upToLastOccurrenceOf(".", false, false));
        setBassChoice("wave_table", 0);
        const auto t = proc.waveTables().table(slot);
        waveNote = "Made from the sample, " + juce::String(t ? t->frames : 0) + " frames";
        proc.audition(slot, 0.85f);
    }
    waveNoteTicks = 120;
    repaint();
}

void FmView::paintTable(juce::Graphics& g)
{
    const auto area = tableArea();
    g.setColour(Colours::well); g.fillRoundedRectangle(area, 6.f);
    const auto t = currentTable();
    auto inner = area.reduced(10.f, 8.f);
    g.setFont(uiFont(10.f));
    if (!t) {
        g.setColour(Colours::dim);
        g.drawFittedText("No table of its own yet. Load one, or make one from the track's sample.", inner.toNearestInt(), juce::Justification::centred, 3);
    } else {
        // the frames one behind another, the first at the front
        const int shown = juce::jmin(t->frames, 12);
        const float w = inner.getWidth() * 0.74f, h = inner.getHeight() * 0.5f;
        const float dx = (inner.getWidth() - w) / float(juce::jmax(1, shown - 1)), dy = (inner.getHeight() - h - 14.f) / float(juce::jmax(1, shown - 1));
        auto at = [&](float k) { return juce::Point<float>(inner.getX() + k * dx, inner.getBottom() - h * 0.5f - k * dy); };
        auto drawFrame = [&](float frame, float k, juce::Colour c, float thick, int warp, float amount) {
            juce::Path p;
            const auto o = at(k);
            for (int i = 0; i <= 96; ++i) {
                const double x = double(i) / 96.0;
                const float v = drums::wavePreview(*t, frame, warp, amount, std::min(x, 0.999999));
                const juce::Point<float> pt(o.x + float(x) * w, o.y - v * h * 0.46f);
                if (i == 0) p.startNewSubPath(pt); else p.lineTo(pt);
            }
            g.setColour(c); g.strokePath(p, juce::PathStrokeType(thick));
        };
        for (int k = shown - 1; k >= 0; --k) {
            const float frame = shown == 1 ? 0.f : float(k) * float(t->frames - 1) / float(shown - 1);
            drawFrame(frame, float(k), Colours::dim.withAlpha(0.25f + 0.25f * float(shown - k) / float(shown)), 1.f, drums::WarpBend, 0.f);
        }
        // the frame at Position, as Warp bends it
        const float pos = norm(1) * float(t->frames - 1);
        const float k = t->frames == 1 ? 0.f : pos * float(shown - 1) / float(t->frames - 1);
        drawFrame(pos, k, Colours::accent, 1.8f, juce::roundToInt(bassSetting("wave_warp")), norm(2));
        g.setColour(Colours::text);
        g.drawText(juce::String(t->name), inner.removeFromTop(13.f), juce::Justification::topLeft);
        g.setColour(Colours::dim);
        static const char* modes[] = { "Smooth", "Stepped", "Vintage" };
        g.drawText(juce::String(t->frames) + " frames, " + modes[juce::jlimit(0, 2, juce::roundToInt(bassSetting("wave_mode")))],
                   area.reduced(10.f, 8.f), juce::Justification::topRight);
    }
    if (waveNote.isNotEmpty()) {
        g.setColour(Colours::text);
        g.drawFittedText(waveNote, area.reduced(10.f, 6.f).removeFromBottom(14.f).toNearestInt(), juce::Justification::centredLeft, 1);
    }
}

void FmView::paint(juce::Graphics& g)
{
    drawViewBackground(g, getLocalBounds().toFloat());
    if (waveMode) {
        paintTable(g);
        g.setFont(uiFont(10.f)); g.setColour(Colours::dim);
        g.drawText(locked ? "Settings are for the whole track: they can't be locked on a step" : "Track settings. Pick a start, or Nudge the knobs.",
                   juce::Rectangle<float>(212.f, float(getHeight()) - 16.f, float(getWidth()) - 226.f, 13.f), juce::Justification::centredRight);
        return;
    }
    if (poly) {
        g.setFont(uiFont(10.f)); g.setColour(Colours::dim);
        g.drawText(locked ? "Settings are for the whole track: they can't be locked on a step" : "Track settings. Pick a start, or Nudge the knobs.",
                   juce::Rectangle<float>(14.f, float(getHeight()) - 16.f, float(getWidth()) - 28.f, 13.f), juce::Justification::centredRight);
        return;
    }
    const auto p = pad();
    g.setColour(Colours::well); g.fillRoundedRectangle(p, 6.f);

    // zones across the pad, named along the bottom
    const auto& zones = fm().xZones;
    g.setFont(uiFont(10.f));
    for (size_t i = 0; i < zones.size(); ++i) {
        const float x0 = p.getX() + p.getWidth() * float(i) / float(zones.size());
        const float w = p.getWidth() / float(zones.size());
        if (i > 0) { g.setColour(Colours::grid); g.drawVerticalLine(int(x0), p.getY(), p.getBottom()); }
        g.setColour(Colours::dim);
        g.drawText(zones[i], juce::Rectangle<float>(x0, p.getBottom() + 3.f, w, 13.f), juce::Justification::centred);
    }
    for (int i = 1; i < 4; ++i) { g.setColour(Colours::gridFaint); g.drawHorizontalLine(int(p.getY() + p.getHeight() * float(i) / 4.f), p.getX() + 1.f, p.getRight() - 1.f); }
    g.setColour(Colours::dim.withAlpha(0.8f)); g.setFont(uiFont(9.5f));
    const auto yName = juce::String(fm().params[size_t(fm().yKnob)].name);
    g.drawText(fm().yTop, p.reduced(6.f, 4.f), juce::Justification::topLeft);
    g.drawText(fm().yBottom, p.reduced(6.f, 4.f), juce::Justification::bottomLeft);
    if (fm().xZones.empty()) {   // no zones: name the sideways knob instead
        g.setColour(Colours::dim); g.setFont(uiFont(10.f));
        g.drawText(juce::String(fm().params[size_t(fm().xKnob)].name) + "  >", juce::Rectangle<float>(p.getX(), p.getBottom() + 3.f, p.getWidth(), 13.f), juce::Justification::centredRight);
        g.setColour(Colours::dim.withAlpha(0.8f)); g.setFont(uiFont(9.5f));
    }
    g.drawText(yName, p.reduced(6.f, 4.f), juce::Justification::topRight);

    // where the other starting points sit, then the puck
    for (size_t s = 0; s < fm().starts.size(); ++s) {
        const auto& st = fm().starts[s];
        const float sx = drums::machineToNorm(fm().params[size_t(fm().xKnob)], st.v[size_t(fm().xKnob)]);
        const float sy = drums::machineToNorm(fm().params[size_t(fm().yKnob)], st.v[size_t(fm().yKnob)]);
        const juce::Point<float> c { p.getX() + 8.f + (p.getWidth() - 16.f) * sx, p.getBottom() - 8.f - (p.getHeight() - 16.f) * sy };
        g.setColour(Colours::dim.withAlpha(0.6f)); g.drawEllipse(juce::Rectangle<float>(5.f, 5.f).withCentre(c), 1.f);
    }
    const juce::Point<float> c { p.getX() + 8.f + (p.getWidth() - 16.f) * shownPuck.x, p.getBottom() - 8.f - (p.getHeight() - 16.f) * shownPuck.y };
    const auto col = locked ? Colours::lock : Colours::accent;   // (locking: the lock colour)
    for (int i = 3; i >= 1; --i) { g.setColour(col.withAlpha(0.08f * float(4 - i))); g.fillEllipse(juce::Rectangle<float>(14.f + 5.f * float(i), 14.f + 5.f * float(i)).withCentre(c)); }
    g.setColour(col); g.fillEllipse(juce::Rectangle<float>(13.f, 13.f).withCentre(c));
    g.setColour(Colours::onAccent); g.fillEllipse(juce::Rectangle<float>(5.f, 5.f).withCentre(c));

    if (synth) {
        g.setColour(Colours::dim); g.setFont(uiFont(10.f));
        g.drawText("Algorithm", strip().withWidth(54.f), juce::Justification::centredLeft);
    }
    if (ota) {
        g.setColour(Colours::dim); g.setFont(uiFont(10.f));
        g.drawText("Sub", strip().withWidth(26.f), juce::Justification::centredLeft);
        g.drawText("Pulse", strip().withTrimmedLeft(28.f + 3 * 42.f + 18.f).withWidth(42.f), juce::Justification::centredLeft);
    }
    // scope
    const auto r = scope();
    g.setColour(Colours::well); g.fillRoundedRectangle(r, 6.f);
    g.setFont(uiFont(10.f)); g.setColour(Colours::dim);
    g.drawText(locked ? "Drag the pad to lock the selected trigs" : "Drag the pad. Pick a start, or Nudge.",
               juce::Rectangle<float>(r.getX(), r.getBottom() + 3.f, r.getWidth(), 13.f), juce::Justification::centredRight);
    if (wave.empty()) return;
    const float mid = r.getCentreY();
    float peak = 1e-6f; for (float v : wave) peak = std::max(peak, std::abs(v));
    const int cols = int(r.getWidth()) - 8;
    juce::Path shape;
    std::vector<float> lo(static_cast<size_t>(cols)), hi(static_cast<size_t>(cols));
    for (int col2 = 0; col2 < cols; ++col2) {
        const size_t a = wave.size() * size_t(col2) / size_t(cols), b = std::max(a + 1, wave.size() * size_t(col2 + 1) / size_t(cols));
        float mn = 0.f, mx = 0.f; for (size_t i = a; i < b && i < wave.size(); ++i) { mn = std::min(mn, wave[i]); mx = std::max(mx, wave[i]); }
        hi[size_t(col2)] = mid - mx / peak * (r.getHeight() * 0.44f); lo[size_t(col2)] = mid - mn / peak * (r.getHeight() * 0.44f);
    }
    const float x0 = r.getX() + 4.f;
    shape.startNewSubPath(x0, hi[0]);
    for (int i = 1; i < cols; ++i) shape.lineTo(x0 + float(i), hi[size_t(i)]);
    for (int i = cols - 1; i >= 0; --i) shape.lineTo(x0 + float(i), lo[size_t(i)]);
    shape.closeSubPath();
    g.setColour(Colours::accent.withAlpha(0.75f)); g.fillPath(shape);
}

void FmView::setFromPad(juce::Point<float> pt)
{
    const auto p = pad();
    const float x = juce::jlimit(0.f, 1.f, (pt.x - p.getX() - 8.f) / (p.getWidth() - 16.f));
    const float y = juce::jlimit(0.f, 1.f, (p.getBottom() - 8.f - pt.y) / (p.getHeight() - 16.f));
    setNorm(fm().xKnob, x);
    setNorm(fm().yKnob, y);
}

void FmView::mouseDown(const juce::MouseEvent& e)
{
    if (poly || waveMode || !pad().contains(e.position)) return;
    dragging = true;
    if (!locked) proc.history().beginGroup("Pad");
    begin(fm().xKnob); begin(fm().yKnob);
    setFromPad(e.position);
}

void FmView::mouseDrag(const juce::MouseEvent& e) { if (dragging) setFromPad(e.position); }

void FmView::mouseUp(const juce::MouseEvent&)
{
    if (!dragging) return;
    end(fm().xKnob); end(fm().yKnob);
    if (!locked) proc.history().endGroup();
    dragging = false;
    proc.audition(slot, 0.85f);   // hear where you landed
}

// ===========================================================================
// ---- sample view -----------------------------------------------------------------
// knobs used: 2 Start, 3 End, 4 Loop (all 0..1 of the sample)
SampleView::SampleView(DrumSynthProcessor& p, int slotIndex) : MachineViewBase(p, slotIndex)
{
    // zoom (v0.31): the wheel over the waveform, or these
    for (auto* b : { &zoomOutButton, &zoomInButton, &zoomFitButton, &zeroButton }) { b->setClickingTogglesState(false); addAndMakeVisible(*b); }
    zoomInButton.setTooltip("Zoom in, around the marker you last moved (or scroll the wheel over the waveform)");
    zoomOutButton.setTooltip("Zoom out");
    zoomFitButton.setTooltip("Show the whole sample");
    zeroButton.setTooltip("Markers you drag land on the nearest point where the wave crosses zero, so cuts don't click");
    zoomInButton.onClick = [this] {
        const float m = knob(drums::SampleCore::Start + focus);
        zoomAround(focus == LoopM && m <= 0.f ? knob(drums::SampleCore::Start) : m, 0.25f);
    };
    zoomOutButton.onClick = [this] { zoomAround(0.5f * (viewLo + viewHi), 4.f); };
    zoomFitButton.onClick = [this] { setView(0.f, 1.f); };
    zeroButton.onClick = [this] {
        proc.apvts.state.setProperty("sampleZero", !bool(proc.apvts.state.getProperty("sampleZero", true)), nullptr);
        styleButtons();
    };
    for (auto* b : { &linkedButton, &projectButton, &reverseButton, &loopButton, &browseButton, &resampleButton, &clearButton }) {
        b->setClickingTogglesState(false);
        addAndMakeVisible(*b);
    }
    resampleButton.setTooltip("Record the audio input, the mix or one track into this track's sample");
    resampleButton.onClick = [this] { footNote.clear(); showResample(!resampling); };
    // where to record from, and for how long (remembered with the project)
    sourceBox.addItem("The main mix", 1);
    sourceBox.addItem("Audio input", InputItem);
    sourceBox.addSeparator();
    for (size_t i = 0; i < drums::kitSlots().size(); ++i) sourceBox.addItem(proc.trackName(int(i)) + " only", int(i) + 2);
    sourceBox.setTooltip("What to record. Audio input is a mic, an instrument or another track in your DAW.");
    const char* lengths[] = { "1 beat", "2 beats", "1 bar", "2 bars", "4 bars" };
    for (int i = 0; i < 5; ++i) lengthBox.addItem(lengths[i], i + 1);
    lengthBox.setTooltip("How long the take is");
    sourceBox.setSelectedId(int(proc.apvts.state.getProperty("resampleSource", 1)), juce::dontSendNotification);
    lengthBox.setSelectedId(int(proc.apvts.state.getProperty("resampleLength", 3)), juce::dontSendNotification);
    sourceBox.onChange = [this] { proc.apvts.state.setProperty("resampleSource", sourceBox.getSelectedId(), nullptr); showResample(resampling); };
    lengthBox.onChange = [this] { proc.apvts.state.setProperty("resampleLength", lengthBox.getSelectedId(), nullptr); };
    // when to start and stop (v0.32)
    startBox.addItem("Auto", 1); startBox.addItem("On sound", 2); startBox.addItem("At once", 3);
    startBox.setTooltip("When the take starts. Auto starts at the next bar while playing, otherwise with the next sound. "
                        "On sound waits for the level and keeps a moment from just before. At once starts when you press Record.");
    stopBox.addItem("After length", 1); stopBox.addItem("On silence", 2); stopBox.addItem("When I stop", 3);
    stopBox.setTooltip("When the take ends. On silence ends it once the sound has stayed below the level for the gap. "
                       "When I stop records until you press Stop. A take is 30 seconds at most.");
    startBox.setSelectedId(int(proc.apvts.state.getProperty("recStart", 0)) + 1, juce::dontSendNotification);
    stopBox.setSelectedId(int(proc.apvts.state.getProperty("recStop", 0)) + 1, juce::dontSendNotification);
    startBox.onChange = [this] { proc.apvts.state.setProperty("recStart", startBox.getSelectedId() - 1, nullptr); showResample(resampling); };
    stopBox.onChange = [this] { proc.apvts.state.setProperty("recStop", stopBox.getSelectedId() - 1, nullptr); showResample(resampling); };
    ui::styleBar(thresholdBar, -70.0, 0.0, 1.0, [](double v) { return "Level " + juce::String(juce::roundToInt(v)) + " dB"; });
    thresholdBar.setTooltip("The level that counts as sound, for On sound, On silence and Catch. The line on the meter shows it.");
    thresholdBar.setValue(double(proc.apvts.state.getProperty("recThresholdDb", -40.0)), juce::dontSendNotification);
    thresholdBar.onValueChange = [this] { proc.apvts.state.setProperty("recThresholdDb", thresholdBar.getValue(), nullptr); repaint(); };
    ui::styleBar(silenceBar, 0.1, 3.0, 0.05, [](double v) { return "Gap " + juce::String(v, 2) + " s"; });
    silenceBar.setTooltip("How long the sound has to stay below the level to end the take");
    silenceBar.setValue(double(proc.apvts.state.getProperty("recSilenceSec", 0.5)), juce::dontSendNotification);
    silenceBar.onValueChange = [this] { proc.apvts.state.setProperty("recSilenceSec", silenceBar.getValue(), nullptr); };
    // the audio input
    const auto in = proc.inputSettings();
    channelBox.addItem("Left", 1); channelBox.addItem("Right", 2); channelBox.addItem("Both", 3);
    channelBox.setTooltip("Which input channel to record. Left for a mic or guitar in input 1. Both for a stereo synth, mixed to mono like every sample in DS-Unit.");
    channelBox.setSelectedId(in.channels + 1, juce::dontSendNotification);
    channelBox.onChange = [this] { saveInput(); };
    ui::styleBar(gainBar, -24.0, 36.0, 0.5, [](double v) { return "Gain " + juce::String(v, 1) + " dB"; });
    gainBar.setTooltip("Input gain. Set it so the loudest part reaches the top of the meter without turning red. Takes are levelled afterwards anyway.");
    gainBar.setValue(double(in.gainDb), juce::dontSendNotification);
    gainBar.onValueChange = [this] { saveInput(); };
    gainBar.setDoubleClickReturnValue(true, 0.0);
    monitorButton.setTooltip("Hear the input through DS-Unit. Use headphones with a mic, or it will howl.");
    lowCutButton.setTooltip("Take out rumble and handling thumps below 40 Hz. For a mic, not for a bass synth.");
    monitorButton.onClick = [this] { auto s = proc.inputSettings(); s.monitor = !s.monitor; proc.setInputSettings(s); styleButtons(); };
    lowCutButton.onClick = [this] { auto s = proc.inputSettings(); s.lowCut = !s.lowCut; proc.setInputSettings(s); styleButtons(); };
    catchButton.setTooltip("Keep what just came into the input, back to a pause of 2 seconds and up to 30 seconds back, even if you weren't recording");
    catchButton.onClick = [this] {
        const bool ok = proc.catchInput(slot, float(thresholdBar.getValue()));
        footNote = proc.takeResampleMessage(); footTicks = 160;
        if (ok) showResample(false);
        repaint();
    };
    recordButton.onClick = [this] {
        const auto st = proc.resampleState();
        if (st != DrumSynthProcessor::RecState::Idle && proc.resampleTarget() == slot) {
            if (st == DrumSynthProcessor::RecState::Recording) { proc.stopResample(); return; }   // keep what's recorded
            proc.cancelResample(); footNote = "Recording cancelled."; repaint(); return;
        }
        const int len = juce::jlimit(1, 5, lengthBox.getSelectedId());
        const int src = inputChosen() ? DrumSynthProcessor::InputSource : sourceBox.getSelectedId() - 2;
        proc.armResample(slot, src, double(DrumSynthProcessor::recordQuarters[len - 1]), recordOptions());
        footNote.clear();
    };
    for (auto* c : std::initializer_list<juce::Component*> { &sourceBox, &lengthBox, &recordButton, &startBox, &stopBox, &thresholdBar, &silenceBar,
                                                             &channelBox, &gainBar, &monitorButton, &lowCutButton, &catchButton }) addChildComponent(*c);
    for (auto* b : { &monitorButton, &lowCutButton, &catchButton }) b->setClickingTogglesState(false);
    // the root note (v0.32)
    ui::styleBar(rootBar, 0.0, 127.0, 1.0, [](double v) { return "Root " + juce::String(drums::noteName(juce::roundToInt(v))); });
    rootBar.setMouseDragSensitivity(300);
    rootBar.setTooltip("The note this sample plays at its own pitch. Keys, and notes in the Notes panel, play relative to it. Find works it out from the sound.");
    rootBar.setValue(proc.samples().root(slot), juce::dontSendNotification);
    rootBar.onValueChange = [this] { proc.samples().setRoot(slot, juce::roundToInt(rootBar.getValue()), 2); };
    rootBar.setDoubleClickReturnValue(true, 60.0);
    findButton.setTooltip("Find the note the sample plays, and set Fine to put it in tune. For a sung note or a synth note, not a drum.");
    findButton.onClick = [this] {
        UndoHistory::Group group(proc.history(), "Find root");
        const auto before = proc.samples().snapshot(slot);
        footNote = proc.findSampleRoot(slot); footTicks = 160;
        if (proc.samples().root(slot) != before.info.root) proc.history().addSample(slot, before, proc.samples().snapshot(slot));   // the root undoes too
        rootBar.setValue(proc.samples().root(slot), juce::dontSendNotification);
        repaint();
    };
    addAndMakeVisible(rootBar); addAndMakeVisible(findButton);
    findButton.setClickingTogglesState(false);
    // a recording in progress for this track: show it
    if (proc.resampleState() != DrumSynthProcessor::RecState::Idle && proc.resampleTarget() == slot) resampling = true;

    // beat slicing
    sliceButton.setTooltip("Slice mode. Cuts the sample at its hits or on a grid. Start, End and Loop then pick slices and can be locked per step.");
    sliceButton.onClick = [this] { editSlicing([](SampleBank::Slicing& s) { s.on = !s.on; }, false); };
    syncButton.setTooltip("Play the sample in time with the tempo without changing its pitch");
    syncButton.onClick = [this] { editSlicing([](SampleBank::Slicing& s) { s.sync = !s.sync; }, false); };
    syncModeBox.addItem(SampleBank::syncModeNames[0], 1);
    syncModeBox.addItem(SampleBank::syncModeNames[1], 2);
    syncModeBox.setTooltip("Beats moves each slice to its new time. Good for drums. " "Stretch time-stretches the whole loop, and Tune transposes it without changing its length. Good for melodic loops.");
    syncModeBox.onChange = [this] { const int m = syncModeBox.getSelectedId() - 1; editSlicing([m](SampleBank::Slicing& s) { s.syncMode = m; }, false); };
    stepsButton.setTooltip("One trig per slice, each locked to its slice. Replaces the track's trigs.");
    stepsButton.onClick = [this] { if (onToSteps) onToSteps(); };
    for (int i = 0; i < 5; ++i) cutBox.addItem(i == 0 ? juce::String("At hits") : juce::String("Every ") + SampleBank::sliceModeNames[i], i + 1);
    cutBox.setTooltip("Cut at the hits it finds or on an even grid");
    cutBox.onChange = [this] { const int m = cutBox.getSelectedId() - 1; editSlicing([m](SampleBank::Slicing& s) { s.mode = m; }, true); };
    ui::styleBar(sensBar, 0.0, 1.0, 0.01, [](double v) { return "Sens " + juce::String(juce::roundToInt(v * 100.0)) + "%"; });
    sensBar.setTooltip("Sensitivity. Higher gives quieter and closer hits their own slice.");
    sensBar.onValueChange = [this] { const float v = float(sensBar.getValue()); editSlicing([v](SampleBank::Slicing& s) { s.sens = v; }, true); };
    ui::styleBar(beatsBar, 1.0, 64.0, 1.0, [](double v) { return juce::String(int(v)) + (int(v) == 1 ? " beat" : " beats"); });
    beatsBar.setMouseDragSensitivity(200);
    beatsBar.setTooltip("The sample's length in beats. Sync plays it over this many beats.");
    beatsBar.onValueChange = [this] {
        const int b = int(beatsBar.getValue());
        editSlicing([b](SampleBank::Slicing& s) { s.beats = b; s.from = int(drums::slicer::BeatsFrom::You); },
                    proc.samples().info(slot).slicing.mode > 0);   // a grid follows the beats
    };
    halfButton.setTooltip("Halve the beats. For a loop that plays twice too fast.");
    doubleButton.setTooltip("Double the beats. For a loop that plays at half speed.");
    halfButton.onClick = [this] { beatsBar.setValue(juce::jmax(1, int(beatsBar.getValue()) / 2), juce::sendNotificationSync); };
    doubleButton.onClick = [this] { beatsBar.setValue(juce::jmin(64, int(beatsBar.getValue()) * 2), juce::sendNotificationSync); };
    for (auto* c : std::initializer_list<juce::Component*> { &sliceButton, &syncButton, &stepsButton, &cutBox, &sensBar, &beatsBar, &halfButton, &doubleButton, &syncModeBox }) addChildComponent(*c);
    shownSlicing = rowShown();
    linkedButton.setTooltip("Save a link to the file. Smaller projects, but the file must not move.");
    projectButton.setTooltip("Save the sample inside the project");
    reverseButton.setTooltip("Play backwards. Swaps Start and End.");
    loopButton.setTooltip("Loop from L to End while the note is held. Set Hold to Inf to sustain.");
    browseButton.setTooltip("Choose a WAV, AIFF, FLAC or Ogg file");
    linkedButton.onClick = [this] { proc.samples().setEmbedded(slot, false); };
    projectButton.onClick = [this] { proc.samples().setEmbedded(slot, true); };
    reverseButton.onClick = [this] {
        if (locked) return;
        const float s = param(drums::SampleCore::Start)->getValue(), e = param(drums::SampleCore::End)->getValue();
        UndoHistory::Group group(proc.history(), "Reverse");
        begin(drums::SampleCore::Start); begin(drums::SampleCore::End);
        param(drums::SampleCore::Start)->setValueNotifyingHost(e);
        param(drums::SampleCore::End)->setValueNotifyingHost(s);
        end(drums::SampleCore::Start); end(drums::SampleCore::End);
    };
    loopButton.onClick = [this] {
        if (locked) return;
        auto* lp = param(drums::SampleCore::Loop);
        begin(drums::SampleCore::Loop);
        lp->setValueNotifyingHost(knob(drums::SampleCore::Loop) > 0.f ? 0.f
                                  : std::max(0.003f, std::min(knob(drums::SampleCore::Start), knob(drums::SampleCore::End))));
        end(drums::SampleCore::Loop);
    };
    browseButton.onClick = [this] { browse(); };
    clearButton.setTooltip("Remove this track's sample");
    setRole(clearButton, Role::Danger);
    clearButton.onClick = [this] {
        if (locked || shownSample == nullptr) return;
        // loading and clearing samples are not on the Undo list, so ask first
        const auto info = proc.samples().info(slot);
        juce::String what = "\"" + info.name + "\" will be removed from " + juce::String(def.name) + ".";
        what << (info.embedded ? " It is saved inside the project, so this can't be undone (recordings also have a copy in Documents/" + app::folderName + "/Recordings)."
                               : " The file itself stays where it is.");
        // (made out here: MSVC reads 'this' in a nested lambda's capture as the outer lambda)
        juce::Component::SafePointer<SampleView> safe(this);
        juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon)
                                         .withTitle("Clear the sample?").withMessage(what)
                                         .withButton("Clear").withButton("Cancel").withAssociatedComponent(this),
                                     [safe](int result) {
                                         if (result == 1 && safe != nullptr && safe->onClear) safe->onClear();
                                     });
    };
}

void SampleView::browse()
{
    const auto info = proc.samples().info(slot);
    const auto start = info.path.isNotEmpty() ? juce::File(info.path).getParentDirectory()
                                              : juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    chooser = std::make_unique<juce::FileChooser>("Load a sample into " + juce::String(def.name), start, SampleBank::fileWildcard());
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safe = juce::Component::SafePointer<SampleView>(this)](const juce::FileChooser& fc) {
                             if (safe == nullptr) return;
                             const auto f = fc.getResult();
                             if (f.existsAsFile() && safe->onLoad) safe->onLoad(f);
                         });
}

void SampleView::resized()
{
    auto row = getLocalBounds().reduced(14, 0).withTrimmedTop(8).withHeight(20);
    resampleButton.setBounds(row.removeFromRight(70)); row.removeFromRight(4);
    browseButton.setBounds(row.removeFromRight(54)); row.removeFromRight(4);
    clearButton.setBounds(row.removeFromRight(44)); row.removeFromRight(8);
    projectButton.setBounds(row.removeFromRight(64)); row.removeFromRight(1);
    linkedButton.setBounds(row.removeFromRight(48)); row.removeFromRight(8);
    findButton.setBounds(row.removeFromRight(38)); row.removeFromRight(2);
    rootBar.setBounds(row.removeFromRight(70));
    const auto w = wave().toNearestInt();
    auto foot = footRect().toNearestInt();
    loopButton.setBounds(foot.removeFromRight(42)); foot.removeFromRight(4);
    reverseButton.setBounds(foot.removeFromRight(56)); foot.removeFromRight(4);
    sliceButton.setBounds(foot.removeFromRight(46)); foot.removeFromRight(4);
    syncButton.setBounds(foot.removeFromRight(46)); foot.removeFromRight(12);
    zeroButton.setBounds(foot.removeFromRight(42)); foot.removeFromRight(4);
    zoomFitButton.setBounds(foot.removeFromRight(32)); foot.removeFromRight(2);
    zoomInButton.setBounds(foot.removeFromRight(22)); foot.removeFromRight(2);
    zoomOutButton.setBounds(foot.removeFromRight(22));
    juce::ignoreUnused(w);
    updatePeaks();
    showResample(resampling);
}

// The recording page, top to bottom: what and when; the length, level and
// gap that apply; the input's channel, gain, meter, Monitor and Low cut (from
// the input); Record and Catch.
void SampleView::layoutRec()
{
    auto r = recArea();
    const bool in = inputChosen();
    const int start = startBox.getSelectedId() - 1, stop = stopBox.getSelectedId() - 1;
    const bool levelled = in || start == DrumSynthProcessor::StartOnSound || stop == DrumSynthProcessor::StopSilence;
    lengthBox.setVisible(resampling && stop == DrumSynthProcessor::StopLength);
    thresholdBar.setVisible(resampling && levelled);
    silenceBar.setVisible(resampling && stop == DrumSynthProcessor::StopSilence);
    for (auto* c : std::initializer_list<juce::Component*> { &channelBox, &gainBar, &monitorButton, &lowCutButton, &catchButton }) c->setVisible(resampling && in);
    auto r1 = r.removeFromTop(22);
    r1.removeFromLeft(38); sourceBox.setBounds(r1.removeFromLeft(140)); r1.removeFromLeft(12);
    r1.removeFromLeft(34); startBox.setBounds(r1.removeFromLeft(90)); r1.removeFromLeft(12);
    r1.removeFromLeft(30); stopBox.setBounds(r1.removeFromLeft(110));
    r.removeFromTop(6);
    auto r2 = r.removeFromTop(22);
    auto place = [](juce::Component& c, juce::Rectangle<int>& row, int w, int gap) { if (c.isVisible()) { c.setBounds(row.removeFromLeft(w)); row.removeFromLeft(gap); } };
    place(lengthBox, r2, 90, 8); place(thresholdBar, r2, 112, 8); place(silenceBar, r2, 96, 8);
    if (lengthBox.isVisible() || thresholdBar.isVisible() || silenceBar.isVisible()) r.removeFromTop(6);
    else r = r.withY(r2.getY()).withHeight(r.getBottom() - r2.getY());
    meterRect = {};
    if (in) {
        auto r3 = r.removeFromTop(22);
        channelBox.setBounds(r3.removeFromLeft(72)); r3.removeFromLeft(6);
        gainBar.setBounds(r3.removeFromLeft(104)); r3.removeFromLeft(8);
        lowCutButton.setBounds(r3.removeFromRight(62)); r3.removeFromRight(4);
        monitorButton.setBounds(r3.removeFromRight(66)); r3.removeFromRight(8);
        meterRect = r3;
        r.removeFromTop(6);
    }
    auto r4 = r.removeFromTop(24);
    recordButton.setBounds(r4.removeFromLeft(92));
    if (in) { r4.removeFromLeft(6); catchButton.setBounds(r4.removeFromLeft(64)); }
}

juce::Rectangle<int> SampleView::recArea() const
{
    const auto w = wave().toNearestInt();   // the waveform's place and the row under it
    return juce::Rectangle<int>(w.getX(), w.getY(), w.getWidth(), getHeight() - 6 - w.getY()).reduced(10, 8);
}

DrumSynthProcessor::RecordOptions SampleView::recordOptions() const
{
    DrumSynthProcessor::RecordOptions o;
    o.start = startBox.getSelectedId() - 1;
    o.stop = stopBox.getSelectedId() - 1;
    o.thresholdDb = float(thresholdBar.getValue());
    o.silenceSec = float(silenceBar.getValue());
    return o;
}

void SampleView::saveInput()
{
    auto s = proc.inputSettings();
    s.channels = channelBox.getSelectedId() - 1;
    s.gainDb = float(gainBar.getValue());
    proc.setInputSettings(s);
}

// The row under the waveform, left to right, skipping what isn't shown:
// where to cut and how keenly (slice mode), the length in beats, Sync's mode, To steps.
void SampleView::layoutRow()
{
    const auto w = wave().toNearestInt();
    auto row = juce::Rectangle<int>(w.getX(), w.getBottom() + 4, w.getWidth(), 22);
    auto place = [&](juce::Component& c, int width, int gap) { if (c.isVisible()) { c.setBounds(row.removeFromLeft(width)); row.removeFromLeft(gap); } };
    place(cutBox, 84, 4); place(sensBar, 84, 10);
    place(beatsBar, 78, 2); place(halfButton, 28, 2); place(doubleButton, 28, 10);
    place(syncModeBox, 128, 10);
    place(stepsButton, 68, 0);
}

void SampleView::showResample(bool show)
{
    resampling = show;
    for (auto* c : std::initializer_list<juce::Component*> { &sourceBox, &recordButton, &startBox, &stopBox }) c->setVisible(show);
    layoutRec();
    for (auto* c : std::initializer_list<juce::Component*> { &reverseButton, &loopButton, &sliceButton, &syncButton }) c->setVisible(!show && shownSample != nullptr);
    const bool row = !show && rowShown(), sl = row && slicing();
    const auto sc = proc.samples().info(slot).slicing;
    for (auto* c : std::initializer_list<juce::Component*> { &cutBox, &sensBar, &stepsButton }) c->setVisible(sl);
    for (auto* c : std::initializer_list<juce::Component*> { &beatsBar, &halfButton, &doubleButton }) c->setVisible(row);
    syncModeBox.setVisible(row && sc.sync);
    sensBar.setEnabled(sc.mode == 0);
    layoutRow();
    if (!show && proc.resampleState() != DrumSynthProcessor::RecState::Idle && proc.resampleTarget() == slot) proc.cancelResample();
    styleButtons();
    repaint();
}

void SampleView::styleButtons()
{
    const auto info = proc.samples().info(slot);
    const bool reversed = knob(drums::SampleCore::End) < knob(drums::SampleCore::Start);
    const bool looping = knob(drums::SampleCore::Loop) > 0.f;
    auto style = [](juce::TextButton& b, bool on) {
        b.setColour(juce::TextButton::buttonColourId, on ? Colours::accent : Colours::padBg);
        b.setColour(juce::TextButton::textColourOffId, on ? Colours::onAccent : Colours::text);
    };
    style(linkedButton, !info.embedded); style(projectButton, info.embedded);
    style(reverseButton, reversed); style(loopButton, looping);
    style(resampleButton, resampling);
    style(sliceButton, slicing());
    style(zeroButton, bool(proc.apvts.state.getProperty("sampleZero", true)));
    style(zoomOutButton, false); style(zoomInButton, false); style(zoomFitButton, viewHi - viewLo < 0.999f);
    for (auto* b : { &zoomOutButton, &zoomInButton, &zoomFitButton, &zeroButton }) b->setVisible(!resampling && shownSample != nullptr);
    style(syncButton, proc.samples().info(slot).slicing.sync);
    style(stepsButton, false); style(halfButton, false); style(doubleButton, false);
    const auto rs = proc.resampleTarget() == slot ? proc.resampleState() : DrumSynthProcessor::RecState::Idle;
    const bool busy = rs != DrumSynthProcessor::RecState::Idle;
    style(recordButton, !busy);
    recordButton.setButtonText(rs == DrumSynthProcessor::RecState::Recording ? "Stop" : busy ? "Cancel" : "Record");
    const auto in = proc.inputSettings();
    style(monitorButton, in.monitor); style(lowCutButton, in.lowCut); style(catchButton, false); style(findButton, false);
    catchButton.setEnabled(!busy);
    for (auto* c : std::initializer_list<juce::Component*> { &sourceBox, &startBox, &stopBox, &lengthBox }) c->setEnabled(!busy);
    rootBar.setVisible(shownSample != nullptr && !resampling); findButton.setVisible(shownSample != nullptr && !resampling);
    rootBar.setEnabled(!locked); findButton.setEnabled(!locked);
    resampleButton.setEnabled(!locked);
    clearButton.setEnabled(!locked && shownSample != nullptr && !resampling);
    for (auto* b : { &reverseButton, &loopButton }) b->setEnabled(!locked);
}

float SampleView::knob(int i) const
{
    const float v = norm(i);   // these knobs are linear 0..1 (the selected trig's lock while locking)
    return i == drums::SampleCore::Loop && v <= 0.0025f ? 0.f : v;
}

juce::Rectangle<float> SampleView::wave() const
{
    return getLocalBounds().toFloat().reduced(14.f, 0.f).withTrimmedTop(34.f).withTrimmedBottom(rowShown() && !resampling ? 54.f : 28.f);
}

juce::Rectangle<float> SampleView::footRect() const
{
    return getLocalBounds().toFloat().reduced(14.f, 0.f).withTrimmedTop(float(getHeight()) - 24.f).withHeight(20.f);
}

bool SampleView::slicing() const { return shownSample != nullptr && proc.samples().info(slot).slicing.on; }
bool SampleView::snapping() const { return shownSample != nullptr && SampleBank::snaps(proc.samples().info(slot).slicing); }
bool SampleView::rowShown() const { const auto s = proc.samples().info(slot).slicing; return shownSample != nullptr && (s.on || s.sync); }

void SampleView::editSlicing(const std::function<void(SampleBank::Slicing&)>& fn, bool redetect)
{
    auto s = proc.samples().info(slot).slicing;
    fn(s);
    proc.samples().setSlicing(slot, s, redetect);
    refresh();
}

// Where a marker shows: in slice mode, on the slice boundary it will play from
float SampleView::shownPos(int which, float v) const
{
    const auto info = proc.samples().info(slot);
    if (!snapping() || !shownSample || info.slicing.points.empty()) return v;
    const auto& pts = info.slicing.points;
    const int n = shownSample->frames;
    auto sliceAt = [&](double f) { int k = 0; while (k + 1 < int(pts.size()) && pts[size_t(k + 1)] <= f + 0.5) ++k; return k; };
    auto endOf = [&](int k) { return k + 1 < int(pts.size()) ? pts[size_t(k + 1)] : n; };
    const float s = knob(drums::SampleCore::Start), e = knob(drums::SampleCore::End);
    const bool rev = e < s;
    if (which == drums::SampleCore::Start) { const int k = sliceAt(v * n); return float(rev ? endOf(k) : pts[size_t(k)]) / float(n); }
    if (which == drums::SampleCore::End) {
        if (rev) return float(pts[size_t(sliceAt(v * n))]) / float(n);
        int k = sliceAt(s * n); while (k + 1 < int(pts.size()) && endOf(k) < v * n - 0.5) ++k;
        return float(endOf(k)) / float(n);
    }
    if (v <= 0.0025f) return v;
    const int k = sliceAt(v * n);
    return float(rev ? endOf(k) : pts[size_t(k)]) / float(n);
}

void SampleView::mouseDoubleClick(const juce::MouseEvent& e)
{
    // slice mode: double-click the waveform to add a slice, or on one to remove it
    if (resampling || locked || !snapping() || !wave().contains(e.position) || !shownSample) return;
    auto s = proc.samples().info(slot).slicing;
    const int frame = int(xToPos(e.position.x) * float(shownSample->frames));
    const int near = int(5.f / wave().getWidth() * float(shownSample->frames));
    s.points = drums::slicer::toggleAt(*shownSample, s.points, frame, near);
    proc.samples().setSlicing(slot, s, false);
    refresh();
}
float SampleView::posToX(float p) const { const auto w = wave(); return w.getX() + w.getWidth() * (p - viewLo) / (viewHi - viewLo); }
float SampleView::xToPos(float x) const { const auto w = wave(); return viewLo + (x - w.getX()) / w.getWidth() * (viewHi - viewLo); }

// Zoom (v0.31): show lo..hi of the sample, down to 32 frames across the waveform.
void SampleView::setView(float lo, float hi)
{
    const float minSpan = shownSample && shownSample->frames > 0 ? std::min(1.f, 32.f / float(shownSample->frames)) : 1.f;
    float span = juce::jlimit(minSpan, 1.f, hi - lo);
    lo = juce::jlimit(0.f, 1.f - span, lo);
    if (std::abs(lo - viewLo) < 1e-9f && std::abs(lo + span - viewHi) < 1e-9f) return;
    viewLo = lo; viewHi = lo + span;
    updatePeaks();
    styleButtons();
    repaint();
}

void SampleView::zoomAround(float pos, float factor)
{
    const float span = (viewHi - viewLo) * factor;
    // keep pos where it is on screen if it's showing, else put it in the middle
    const float frac = pos >= viewLo && pos <= viewHi ? (pos - viewLo) / (viewHi - viewLo) : 0.5f;
    setView(pos - frac * span, pos - frac * span + span);
}

void SampleView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wd)
{
    if (resampling || !shownSample || !wave().contains(e.position)) return;
    const float span = viewHi - viewLo;
    if (e.mods.isShiftDown() || std::abs(wd.deltaX) > std::abs(wd.deltaY)) {   // scroll along
        const float d = (std::abs(wd.deltaX) > std::abs(wd.deltaY) ? -wd.deltaX : -wd.deltaY) * span * 0.5f;
        setView(viewLo + d, viewHi + d);
        return;
    }
    zoomAround(xToPos(e.position.x), std::pow(2.f, -wd.deltaY * 4.f));
}

int SampleView::markerAt(juce::Point<float> pt) const
{
    if (shownSample == nullptr) return None;
    const auto w = wave();
    if (!w.expanded(6.f, 2.f).contains(pt)) return None;
    int best = None; float bestD = 9.f;
    for (int m : { (int) StartM, (int) EndM, (int) LoopM }) {
        if (m == LoopM && knob(drums::SampleCore::Loop) <= 0.f) continue;
        const float d = std::abs(pt.x - posToX(shownPos(drums::SampleCore::Start + m, knob(drums::SampleCore::Start + m))));
        if (d < bestD || (d == bestD && pt.y < w.getY() + 14.f)) { best = m; bestD = d; }
    }
    return best;
}

void SampleView::updatePeaks()
{
    const int cols = std::max(1, int(wave().getWidth()));
    peakLo.assign(size_t(cols), 0.f); peakHi.assign(size_t(cols), 0.f);
    if (!shownSample || shownSample->frames < 1) return;
    const float norm = 1.f / std::max(1e-4f, shownSample->peak);
    const int n = shownSample->frames;
    const double f0 = double(viewLo) * n, fpc = double(viewHi - viewLo) * n / cols;   // frames per column
    for (int c = 0; c < cols; ++c) {
        if (fpc < 1.0) {   // zoomed past one frame a column: the wave itself, between frames
            const double f = f0 + (double(c) + 0.5) * fpc;
            const int i = juce::jlimit(0, n - 1, int(f));
            const float t = float(f - i), x = shownSample->at(i) + t * (shownSample->at(std::min(n - 1, i + 1)) - shownSample->at(i));
            peakLo[size_t(c)] = peakHi[size_t(c)] = x * norm;
            continue;
        }
        const int a = int(f0 + double(c) * fpc), b = std::max(a + 1, int(f0 + double(c + 1) * fpc));
        float mn = 1e9f, mx = -1e9f;
        for (int i = a; i < b && i < n; ++i) { const float x = shownSample->at(i); mn = std::min(mn, x); mx = std::max(mx, x); }
        if (mn > mx) mn = mx = 0.f;
        if (fpc > 8.0) { mn = std::min(mn, 0.f); mx = std::max(mx, 0.f); }   // zoomed out: filled to the middle, as before
        peakLo[size_t(c)] = mn * norm; peakHi[size_t(c)] = mx * norm;
    }
}

void SampleView::refresh()
{
    bool dirty = false;
    const int v = proc.samples().version(slot);
    if (v != shownVersion) {
        shownVersion = v;
        if (proc.samples().sample(slot) != shownSample) { viewLo = 0.f; viewHi = 1.f; }   // a new sample: all of it
        shownSample = proc.samples().sample(slot);
        updatePeaks();
        dirty = true;
        const auto sc = proc.samples().info(slot).slicing;
        if (!rootBar.isMouseButtonDown()) rootBar.setValue(proc.samples().root(slot), juce::dontSendNotification);
        cutBox.setSelectedId(sc.mode + 1, juce::dontSendNotification);
        syncModeBox.setSelectedId(sc.syncMode + 1, juce::dontSendNotification);
        if (!sensBar.isMouseButtonDown()) sensBar.setValue(sc.sens, juce::dontSendNotification);
        if (!beatsBar.isMouseButtonDown()) beatsBar.setValue(sc.beats, juce::dontSendNotification);
        const bool row = rowShown();
        if (row != shownSlicing) { shownSlicing = row; resized(); }   // the row of controls comes and goes
        else showResample(resampling);
        if ((snapping() || shownSliceVersion >= 0) && onSlicingChanged) onSlicingChanged();
        shownSliceVersion = snapping() ? v : -1;
    }
    const std::array<float, 3> k { knob(drums::SampleCore::Start), knob(drums::SampleCore::End), knob(drums::SampleCore::Loop) };
    if (k != shownKnobs) { shownKnobs = k; dirty = true; }
    const float ph = drums::isSampleMachine(def, machine()) ? proc.samplePosition(slot) : -1.f;
    if (std::abs(ph - playhead) > 1e-4f) { playhead = ph; dirty = true; }
    // resampling: follow the recorder, and come back to the waveform when it's done
    const bool mine = proc.resampleTarget() == slot;
    const int rs = mine ? int(proc.resampleState()) : 0;
    const float pr = mine ? proc.resampleProgress() : 0.f;
    if (rs != shownRec || std::abs(pr - shownProgress) > 0.004f) {
        if (shownRec > 0 && rs == 0 && mine) {
            const auto m = proc.takeResampleMessage();
            if (m.isNotEmpty()) { footNote = m; footTicks = 120; if (!m.startsWith("Nothing")) showResample(false); }
        }
        shownRec = rs; shownProgress = pr; dirty = true;
    }
    if (footTicks > 0 && --footTicks == 0) { footNote.clear(); dirty = true; }
    if (resampling && inputChosen()) proc.noteInputWanted();   // the app opens the input while this page is up
    if (resampling && inputChosen()) {   // the input meter: jumps up, falls 1.2 dB a frame
        const float pk = proc.takeInputPeak();
        const float db = pk > 1e-6f ? juce::Decibels::gainToDecibels(pk) : -100.f;
        const float next = juce::jmax(db, meterDb - 1.2f);
        if (std::abs(next - meterDb) > 0.05f) { meterDb = next; repaint(meterRect.expanded(2)); }
    }
    const bool st = proc.samples().stretching(slot);
    if (st != shownStretching) { shownStretching = st; dirty = true; }
    if (dirty) { styleButtons(); repaint(); }
}

void SampleView::paint(juce::Graphics& g)
{
    drawViewBackground(g, getLocalBounds().toFloat());
    const auto info = proc.samples().info(slot);
    const auto w = wave();

    // name
    g.setFont(uiFont(12.f, true)); g.setColour(Colours::text);
    const int nameW = (rootBar.isVisible() ? rootBar.getX() : linkedButton.getX()) - 22;
    g.drawText(info.name.isEmpty() ? juce::String("No sample") : info.name, 14, 8, nameW, 20, juce::Justification::centredLeft, true);
    if (resampling) { paintResample(g); return; }

    g.setColour(Colours::well); g.fillRoundedRectangle(w, 6.f);
    if (shownSample) { g.setColour(Colours::grid); g.drawHorizontalLine(int(w.getCentreY()), w.getX(), w.getRight()); }

    // status line under the waveform
    g.setFont(uiFont(10.5f));
    const auto foot = footRect();
    juce::String left;
    if (info.loading) left = "Loading...";
    else if (shownSample) {
        left = juce::String(info.seconds, 2) + " s  /  " + juce::String(info.rate / 1000.0, 1) + " kHz";
        if (info.trimmed) left += "  /  cut to 30 s";
        if (!info.embedded) left += "  /  linked";
    }
    if (shownSample && rowShown()) {
        const auto& sc = info.slicing;
        static const char* from[] = { "a guess from its length", "from its hits", "from the file", "from its name", "recorded", "set by you" };
        left = juce::String(sc.beats) + (sc.beats == 1 ? " beat" : " beats")
             + " = " + juce::String(sc.beats * 60.0 / juce::jmax(0.001, info.seconds), 1) + " BPM (" + from[juce::jlimit(0, 5, sc.from)] + ")";
        if (snapping()) left = juce::String(int(sc.points.size())) + " slices  /  " + left;
        if (SampleBank::stretchOn(sc)) left += shownStretching ? "  /  Stretching..." : "  /  Stretched";
        if (locked && snapping()) left += "  |  Lock Start for a slice";
    }
    else if (shownSample) left += locked ? juce::String("  |  Drag S, E, L to lock") : juce::String("  |  Drag S, E, L. Wheel zooms.");
    if (shownSample && viewHi - viewLo < 0.999f)   // zoomed: what's shown
        left = juce::String((viewHi - viewLo) * info.seconds * 1000.0, (viewHi - viewLo) * info.seconds < 0.1 ? 1 : 0) + " ms shown (x"
             + juce::String(juce::roundToInt(1.f / (viewHi - viewLo))) + ")" + (rowShown() ? juce::String() : juce::String("  |  Shift-wheel scrolls"));
    if (footNote.isNotEmpty()) left = footNote;
    g.setColour(footNote.isNotEmpty() ? Colours::accent : Colours::dim);
    g.drawText(left, foot.withRight(float((zoomOutButton.isVisible() ? zoomOutButton : syncButton).getX()) - 6.f), juce::Justification::centredLeft, true);

    if (!shownSample) {
        g.setFont(uiFont(12.f));
        juce::String msg = "Drop a WAV, AIFF, FLAC or Ogg file here or on any pad, or Browse.";
        if (info.loading) msg = "Loading...";
        else if (info.missing) msg = "Couldn't find " + info.name + ". Browse to find it.";
        else if (info.error.isNotEmpty()) msg = info.error + ". Try another file.";
        g.setColour(info.missing || info.error.isNotEmpty() ? Colours::accent : Colours::dim);
        g.drawFittedText(msg, w.reduced(16.f, 8.f).toNearestInt(), juce::Justification::centred, 2);
    } else {
        g.saveState();
        g.reduceClipRegion(w.toNearestInt());   // zoomed: nothing drawn past the waveform's edges
        // waveform
        const float mid = w.getCentreY(), half = w.getHeight() * 0.46f;
        juce::Path shape;
        const int cols = int(peakHi.size());
        shape.startNewSubPath(w.getX(), mid - peakHi[0] * half);
        for (int c = 1; c < cols; ++c) shape.lineTo(w.getX() + float(c), mid - peakHi[size_t(c)] * half);
        for (int c = cols - 1; c >= 0; --c) shape.lineTo(w.getX() + float(c), mid - peakLo[size_t(c)] * half);
        shape.closeSubPath();
        g.setColour(Colours::text.withAlpha(0.55f)); g.fillPath(shape);
        const double fpc = double(viewHi - viewLo) * shownSample->frames / std::max(1, cols);
        if (fpc <= 8.0) {   // zoomed in: the wave as a line, and each frame as a dot when there's room
            juce::Path line;
            line.startNewSubPath(w.getX(), mid - peakHi[0] * half);
            for (int c = 1; c < cols; ++c) line.lineTo(w.getX() + float(c), mid - 0.5f * (peakHi[size_t(c)] + peakLo[size_t(c)]) * half);
            g.setColour(Colours::text.withAlpha(0.85f)); g.strokePath(line, juce::PathStrokeType(1.2f));
            if (fpc < 0.2) {
                const float nrm = 1.f / std::max(1e-4f, shownSample->peak);
                g.setColour(Colours::text);
                for (int i = int(viewLo * shownSample->frames); i <= int(viewHi * shownSample->frames) && i < shownSample->frames; ++i)
                    g.fillEllipse(posToX((float(i) + 0.5f) / float(shownSample->frames)) - 1.5f, mid - shownSample->at(i) * nrm * half - 1.5f, 3.f, 3.f);
            }
        }
        const float s = shownPos(drums::SampleCore::Start, knob(drums::SampleCore::Start)),
                    e = shownPos(drums::SampleCore::End, knob(drums::SampleCore::End)),
                    l = shownPos(drums::SampleCore::Loop, knob(drums::SampleCore::Loop));
        const float lo = std::min(s, e), hi = std::max(s, e);
        // slices: a line at each cut, numbered where there's room
        if (snapping()) {
            const auto& pts = info.slicing.points;
            g.setFont(uiFont(9.5f, true));
            float lastLabel = -100.f;
            for (size_t k = 0; k < pts.size(); ++k) {
                const float x = posToX(float(pts[k]) / float(shownSample->frames));
                if (k > 0) { g.setColour(Colours::kit.withAlpha(0.75f)); g.fillRect(juce::Rectangle<float>(x - 0.5f, w.getY(), 1.f, w.getHeight())); }
                const float nextX = k + 1 < pts.size() ? posToX(float(pts[k + 1]) / float(shownSample->frames)) : w.getRight();
                if (nextX - x >= 12.f && x - lastLabel >= 14.f) {
                    g.setColour(Colours::kit);
                    g.drawText(juce::String(int(k) + 1), juce::Rectangle<float>(x + 2.f, w.getBottom() - 13.f, 22.f, 12.f), juce::Justification::centredLeft, false);
                    lastLabel = x;
                }
            }
        }
        // shade what isn't played
        g.setColour(Colours::well.withAlpha(0.7f));
        g.fillRect(juce::Rectangle<float>(w.getX(), w.getY(), posToX(lo) - w.getX(), w.getHeight()));
        g.fillRect(juce::Rectangle<float>(posToX(hi), w.getY(), w.getRight() - posToX(hi), w.getHeight()));
        // loop region
        const bool looping = l > 0.f;
        if (looping) {
            const float lp = juce::jlimit(lo, hi, l);
            const float a = std::min(posToX(lp), posToX(e)), b = std::max(posToX(lp), posToX(e));
            g.setColour(Colours::lock.withAlpha(0.12f)); g.fillRect(juce::Rectangle<float>(a, w.getY(), b - a, w.getHeight()));
        }
        // direction: a chevron in the middle of the region
        {
            const float cx = (posToX(lo) + posToX(hi)) * 0.5f, cy = w.getBottom() - 9.f, d = e < s ? -1.f : 1.f;
            juce::Path chev;
            chev.startNewSubPath(cx - 3.f * d, cy - 4.f); chev.lineTo(cx + 3.f * d, cy); chev.lineTo(cx - 3.f * d, cy + 4.f);
            g.setColour(Colours::accent.withAlpha(0.8f)); g.strokePath(chev, juce::PathStrokeType(1.5f));
        }
        // playhead
        if (playhead >= 0.f) {
            g.setColour(Colours::text.withAlpha(0.9f));
            g.drawVerticalLine(int(posToX(playhead)), w.getY(), w.getBottom());
        }
        // markers
        auto marker = [&](float p, const char* label, juce::Colour c, int which) {
            const float x = posToX(p);
            const bool hot = which == drag || which == hover;
            g.setColour(locked ? Colours::lock.withAlpha(hot ? 1.f : 0.85f) : c.withAlpha(hot ? 1.f : 0.9f));
            g.fillRect(juce::Rectangle<float>(x - 0.8f, w.getY(), 1.6f, w.getHeight()));
            const auto tab = juce::Rectangle<float>(x - 8.f, w.getY(), 16.f, 13.f);
            g.fillRoundedRectangle(hot ? tab.expanded(1.f) : tab, 3.f);
            g.setColour(Colours::onAccent); g.setFont(uiFont(9.f, true));
            g.drawText(label, tab, juce::Justification::centred);
        };
        g.restoreState();
        g.saveState();
        g.reduceClipRegion(w.toNearestInt().expanded(8, 0));
        if (looping) marker(juce::jlimit(lo, hi, l), "L", Colours::lock, LoopM);
        marker(s, "S", Colours::accent, StartM);
        marker(e, "E", Colours::accent, EndM);
        g.restoreState();
        if (viewHi - viewLo < 0.999f) {
            // markers off to one side: an arrow at that edge
            auto edge = [&](float p, const char* label) {
                if (p >= viewLo && p <= viewHi) return;
                const bool left = p < viewLo;
                const float x = left ? w.getX() + 3.f : w.getRight() - 15.f;
                g.setColour(Colours::accent.withAlpha(0.85f)); g.setFont(uiFont(9.f, true));
                g.drawText(juce::String(left ? "< " : "") + label + (left ? "" : " >"), juce::Rectangle<float>(x, w.getY() + 16.f, 14.f, 12.f), juce::Justification::centred);
            };
            edge(s, "S"); edge(e, "E");
            // where the view is in the whole sample
            const auto bar = juce::Rectangle<float>(w.getX() + 6.f, w.getBottom() - 4.f, w.getWidth() - 12.f, 2.f);
            g.setColour(Colours::grid); g.fillRect(bar);
            g.setColour(Colours::accent);
            g.fillRect(juce::Rectangle<float>(bar.getX() + bar.getWidth() * viewLo, bar.getY(), std::max(2.f, bar.getWidth() * (viewHi - viewLo)), 2.f));
        }
    }

    if (dropHover) {
        g.setColour(Colours::accent.withAlpha(0.12f)); g.fillRoundedRectangle(getLocalBounds().toFloat(), 9.f);
        g.setColour(Colours::accent); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.f), 9.f, 2.f);
    }
}

void SampleView::paintResample(juce::Graphics& g)
{
    const auto r = recArea();
    g.setColour(Colours::well); g.fillRoundedRectangle(r.toFloat().expanded(10.f, 8.f), 6.f);
    g.setColour(Colours::text); g.setFont(uiFont(12.f));
    g.drawText("From", r.getX(), sourceBox.getY(), 38, 22, juce::Justification::centredLeft);
    g.drawText("Start", sourceBox.getRight() + 12, startBox.getY(), 34, 22, juce::Justification::centredLeft);
    g.drawText("Stop", startBox.getRight() + 12, stopBox.getY(), 30, 22, juce::Justification::centredLeft);
    const bool in = inputChosen();
    const float thrDb = float(thresholdBar.getValue());
    const bool levelled = thresholdBar.isVisible();
    if (in && !meterRect.isEmpty()) {   // the input level, -60 to 0 dB, with the level's line
        const auto m = meterRect.toFloat().withSizeKeepingCentre(float(meterRect.getWidth()), 10.f);
        auto xFor = [&](float db) { return m.getX() + m.getWidth() * juce::jlimit(0.f, 1.f, (db + 60.f) / 60.f); };
        g.setColour(Colours::track); g.fillRoundedRectangle(m, 3.f);
        if (meterDb > -60.f) {
            const auto fill = m.withRight(xFor(meterDb));
            g.setColour(meterDb > -1.f ? juce::Colour(0xffe0483e) : meterDb > -12.f ? Colours::accent : juce::Colour(0xff5fb56a));
            g.fillRoundedRectangle(fill, 3.f);
        }
        if (levelled) { g.setColour(Colours::text); g.fillRect(juce::Rectangle<float>(xFor(thrDb) - 1.f, m.getY() - 3.f, 2.f, m.getHeight() + 6.f)); }
    }
    const auto st = proc.resampleTarget() == slot ? proc.resampleState() : DrumSynthProcessor::RecState::Idle;
    const bool playing = proc.transportState() != DrumSynthProcessor::Stopped;
    const int start = startBox.getSelectedId() - 1, stop = stopBox.getSelectedId() - 1;
    juce::String msg;
    if (st == DrumSynthProcessor::RecState::Armed)
        msg = start == DrumSynthProcessor::StartAuto && playing ? "Waiting for the next bar..."
            : in ? "Waiting for the input to reach the level..." : "Waiting for a sound: play a pad or press Play";
    else if (st == DrumSynthProcessor::RecState::Recording || st == DrumSynthProcessor::RecState::Done)
        msg = "Recording " + juce::String(proc.resampleSeconds(), 1) + " s" + (stop == DrumSynthProcessor::StopPress ? juce::String(". Press Stop to keep it.") : juce::String());
    else if (footNote.isNotEmpty()) msg = footNote;
    else if (in && !proc.inputConnected())
        msg = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone
            ? "No signal. Choose an input in Options, and check its level."
            : "No signal. Send audio to DS-Unit's side-chain input in your DAW.";
    const int left = (catchButton.isVisible() ? catchButton.getRight() : recordButton.getRight()) + 10;
    const auto statusR = juce::Rectangle<int>(left, recordButton.getY(), r.getRight() - left, 24);
    if (st == DrumSynthProcessor::RecState::Recording && stop == DrumSynthProcessor::StopLength) {
        auto bar = statusR.toFloat().withSizeKeepingCentre(float(statusR.getWidth()), 8.f);
        g.setColour(Colours::track); g.fillRoundedRectangle(bar, 4.f);
        g.setColour(juce::Colour(0xffe0483e)); g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * proc.resampleProgress()), 4.f);
    } else {
        g.setColour(st == DrumSynthProcessor::RecState::Armed ? Colours::accent
                    : st == DrumSynthProcessor::RecState::Recording ? juce::Colour(0xffe0483e) : Colours::dim);
        g.setFont(uiFont(12.f));
        g.drawFittedText(msg, statusR, juce::Justification::centredLeft, 2);
    }
    // a line of help where there's room
    const int below = recordButton.getBottom() + 6;
    if (r.getBottom() - below >= 12) {
        g.setColour(Colours::dim); g.setFont(uiFont(11.f));
        g.drawFittedText(in ? "Takes are trimmed, levelled to -1 dB and given their note. A copy goes in Documents/" + app::folderName + "/Recordings."
                            : "It replaces this track's sample, levelled to -1 dB. A copy goes in Documents/" + app::folderName + "/Recordings.",
                         r.withTop(below), juce::Justification::topLeft, 2);
    }
}

void SampleView::mouseMove(const juce::MouseEvent& e)
{
    if (resampling) return;
    const int h = markerAt(e.position);
    if (h != hover) { hover = h; repaint(); }
    setMouseCursor(h != None ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void SampleView::mouseDown(const juce::MouseEvent& e)
{
    if (resampling) { drag = None; return; }
    drag = markerAt(e.position);
    if (drag != None) {
        dragStart = knob(drums::SampleCore::Start + drag);
        if (drag == LoopM) dragStart = juce::jlimit(std::min(knob(drums::SampleCore::Start), knob(drums::SampleCore::End)),
                                                    std::max(knob(drums::SampleCore::Start), knob(drums::SampleCore::End)), dragStart);
        dragX = e.position.x;
        focus = drag;
        begin(drums::SampleCore::Start + drag);
    } else if (shownSample && wave().contains(e.position)) {
        proc.audition(slot, 0.85f);   // click the waveform to hear it
    }
}

void SampleView::mouseDrag(const juce::MouseEvent& e)
{
    if (drag == None) return;
    const float scale = e.mods.isShiftDown() ? 0.1f : 1.f;   // Shift: fine adjustment
    const float dp = (e.position.x - dragX) / wave().getWidth() * (viewHi - viewLo) * scale;   // at the zoom shown
    dragX = e.position.x;
    dragStart = juce::jlimit(drag == LoopM ? 0.003f : 0.f, 1.f, dragStart + dp);
    setNorm(drums::SampleCore::Start + drag, dragStart);
}

void SampleView::mouseUp(const juce::MouseEvent& e)
{
    if (drag != None) finishDrag(e.mods.isShiftDown());
}

// A marker let go: onto the nearest zero crossing (within 5 ms) with Zero on,
// unless markers snap to slices. Start is played from where it landed.
void SampleView::finishDrag(bool)
{
    if (drag == None) return;
    const int which = drag;
    if (shownSample && !snapping() && bool(proc.apvts.state.getProperty("sampleZero", true)) && !(which == LoopM && dragStart <= 0.003f)) {
        const int n = shownSample->frames;
        const int f = juce::roundToInt(dragStart * float(n));
        const int z = drums::nearestZeroCrossing(*shownSample, f, int(0.005 * shownSample->rate));
        if (z != f) { dragStart = float(z) / float(n); setNorm(drums::SampleCore::Start + which, dragStart); }
    }
    end(drums::SampleCore::Start + which);
    focus = which;
    drag = None;
    repaint();
    if (which == StartM && !locked) proc.audition(slot, 0.85f);   // hear where it starts now
}

bool SampleView::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files) if (SampleBank::isAudioFile(f)) return true;
    return false;
}

void SampleView::filesDropped(const juce::StringArray& files, int, int)
{
    dropHover = false; repaint();
    for (const auto& f : files)
        if (SampleBank::isAudioFile(f)) { if (onLoad) onLoad(juce::File(f)); return; }
}


#pragma once

#include "PluginProcessor.h"
#include "Presets.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace ui {

// Works with JUCE 7 and 8 (JUCE 8 introduced FontOptions).
inline juce::Font uiFont(float size, bool bold = false)
{
#if JUCE_MAJOR_VERSION >= 8
    return juce::Font(juce::FontOptions(size, bold ? juce::Font::bold : juce::Font::plain));
#else
    return juce::Font(size, bold ? juce::Font::bold : juce::Font::plain);
#endif
}

// The skin's palette. Dark is the default; setSkin(1) switches to the light
// skin. The amber display and the LED meters stay dark in both, like the
// screen on a piece of hardware.
struct Colours {
    static inline juce::Colour bg      { 0xff1b1d21 };
    static inline juce::Colour panel   { 0xff24272d };
    static inline juce::Colour padBg   { 0xff2d3138 };
    static inline juce::Colour stepOff { 0xff202328 };
    static inline juce::Colour track   { 0xff3a3f47 };
    static inline juce::Colour text    { 0xffd9dbe0 };
    static inline juce::Colour dim     { 0xff8a909a };
    static inline juce::Colour accent  { 0xffe8a33d };
    static inline juce::Colour lock    { 0xff4fc3c7 };   // parameter locks
    static inline juce::Colour kit     { 0xff6c9ef0 };   // the kit's shared pages (the track's pages are amber)
    static inline juce::Colour onKit   { 0xff111418 };   // text on kit blue
    static inline juce::Colour util    { 0xffa08cf0 };   // the utility tracks
    static inline juce::Colour onAccent { 0xff1b1d21 };  // text and marks on amber
    static inline juce::Colour view    { 0xff17191c };   // machine view panels
    static inline juce::Colour well    { 0xff121417 };   // waveform and pad wells inside them
    static inline juce::Colour grid    { 0xff262a30 };
    static inline juce::Colour gridFaint { 0xff1e2125 };
    static inline juce::Colour padSel  { 0xff3a3329 };   // selected pad
    static inline juce::Colour stepOn  { 0xff33302a };   // step with a trig
    static inline juce::Colour ledOff  { 0xff3a3f47 };
    static inline juce::Colour ledOffOut { 0xff2a2d33 };
    static inline juce::Colour outline { 0xffffffff };   // the selected step's ring
    static inline juce::Colour mod     { 0xff9ad66b };   // the LFO: its rings on knobs and its tab
    // Button roles (v0.34): what a button does, at a glance. See Role below.
    static inline juce::Colour go      { 0xff4cbf7a };   // the transport: Play, Fill
    static inline juce::Colour open    { 0xffd9829f };   // opens a panel, and closes it again
    static inline juce::Colour danger  { 0xffe5605a };   // clears or deletes
    static inline float shadeAmt = 1.f, shineAmt = 1.f;
    static inline int skin = 0;
    static juce::Colour shade(float a) { return juce::Colours::black.withAlpha(juce::jlimit(0.f, 1.f, a * shadeAmt)); }
    static juce::Colour shine(float a) { return juce::Colours::white.withAlpha(juce::jlimit(0.f, 1.f, a * shineAmt)); }

    static void setSkin(int s) {
        skin = s;
        if (s == 1) {   // light: warm off-white case, dark text, a deeper amber for contrast
            bg = juce::Colour(0xffe6e3dc); panel = juce::Colour(0xfff3f1ec); padBg = juce::Colour(0xffe0ddd5);
            stepOff = juce::Colour(0xffd9d5cc); track = juce::Colour(0xffcac5ba); text = juce::Colour(0xff26272a);
            dim = juce::Colour(0xff7b776f); accent = juce::Colour(0xffde8f1f); lock = juce::Colour(0xff1f9aa0);
            kit = juce::Colour(0xff3a6fd0); onKit = juce::Colour(0xfffafafa); util = juce::Colour(0xff7458d0);
            onAccent = juce::Colour(0xff1d1e21); view = juce::Colour(0xffebe8e1); well = juce::Colour(0xfff7f6f2);
            grid = juce::Colour(0xffd9d4ca); gridFaint = juce::Colour(0xffe6e2da); padSel = juce::Colour(0xfff2dcb4);
            stepOn = juce::Colour(0xffefe1c6); ledOff = juce::Colour(0xffc6c1b6); ledOffOut = juce::Colour(0xffd6d2c9);
            outline = juce::Colour(0xff26272a); mod = juce::Colour(0xff4c9a2c);
            go = juce::Colour(0xff2a9a57); open = juce::Colour(0xffbe4f80); danger = juce::Colour(0xffcb4038);
            shadeAmt = 0.3f; shineAmt = 1.8f;
        } else {
            bg = juce::Colour(0xff1b1d21); panel = juce::Colour(0xff24272d); padBg = juce::Colour(0xff2d3138);
            stepOff = juce::Colour(0xff202328); track = juce::Colour(0xff3a3f47); text = juce::Colour(0xffd9dbe0);
            dim = juce::Colour(0xff8a909a); accent = juce::Colour(0xffe8a33d); lock = juce::Colour(0xff4fc3c7);
            kit = juce::Colour(0xff6c9ef0); onKit = juce::Colour(0xff111418); util = juce::Colour(0xffa08cf0);
            onAccent = juce::Colour(0xff1b1d21); view = juce::Colour(0xff17191c); well = juce::Colour(0xff121417);
            grid = juce::Colour(0xff262a30); gridFaint = juce::Colour(0xff1e2125); padSel = juce::Colour(0xff3a3329);
            stepOn = juce::Colour(0xff33302a); ledOff = juce::Colour(0xff3a3f47); ledOffOut = juce::Colour(0xff2a2d33);
            outline = juce::Colour(0xffffffff); mod = juce::Colour(0xff9ad66b);
            go = juce::Colour(0xff4cbf7a); open = juce::Colour(0xffd9829f); danger = juce::Colour(0xffe5605a);
            shadeAmt = 1.f; shineAmt = 1.f;
        }
    }
};

class LookAndFeel : public juce::LookAndFeel_V4 {
public:
    LookAndFeel();
    void applyPalette();   // after Colours::setSkin
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos,
                          float startAngle, float endAngle, juce::Slider&) override;
    void drawLinearSlider(juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                          juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;
};

// What a button does, shown by its colour (v0.34). Amber stays for what's
// selected or switched on, and blue for the kit's pages.
//   Open:   opens a panel (rose edge); lit rose while the panel is open
//   Close:  closes the panel it sits in (always lit rose, top right)
//   Go:     the transport (green edge); lit green while it runs
//   Danger: clears or deletes (red edge, red text)
enum class Role { None, Open, Close, Go, Danger };
void setRole(juce::Button& b, Role r);
Role roleOf(const juce::Button& b);
juce::Colour roleColour(Role r);

// A page tab you can also drag: the LFO's, dropped on a knob, sends the LFO there.
class DragTab : public juce::TextButton {
public:
    using juce::TextButton::TextButton;
    std::function<void(juce::Point<int> screen)> onDragMove, onDragEnd;
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragging && e.getDistanceFromDragStart() > 6) { dragging = true; setMouseCursor(juce::MouseCursor::DraggingHandCursor); }
        if (dragging) { if (onDragMove) onDragMove(e.getScreenPosition()); }
        else juce::TextButton::mouseDrag(e);
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!dragging) { juce::TextButton::mouseUp(e); return; }
        dragging = false;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        setState(juce::Button::buttonNormal);
        if (onDragEnd) onDragEnd(e.getScreenPosition());
    }
private:
    bool dragging = false;
};

// Slider whose double-click can run custom code (used to remove a parameter lock).
class LockableSlider : public juce::Slider {
public:
    using juce::Slider::Slider;
    std::function<void()> onDoubleClickReset;
    void mouseDoubleClick(const juce::MouseEvent& e) override {
        if (onDoubleClickReset) onDoubleClickReset(); else juce::Slider::mouseDoubleClick(e);
    }
};

// A pad: click to select the sound and hear it, right-click to mute its track.
class Pad : public juce::Component {
public:
    Pad(juce::String padName, juce::String noteName) : name(std::move(padName)), note(std::move(noteName)) {}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); }
        else if (onPress) onPress();
    }
    void mouseUp(const juce::MouseEvent& e) override { if (!e.mods.isPopupMenu() && onRelease) onRelease(); }
    void mouseDoubleClick(const juce::MouseEvent& e) override { if (!e.mods.isPopupMenu() && onDoubleClick) onDoubleClick(); }
    void setSelected(bool s) { if (s != selected) { selected = s; repaint(); } }
    void setLabel(const juce::String& n) { if (n != name) { name = n; repaint(); } }   // the track's name follows its sound
    bool utility = false;   // (unused since v0.27: every track is the same)
    // muted: right-clicked or M; soloed: S; silent: not heard because of mute or another track's solo
    void setTrackState(bool m, bool so, bool silent) {
        if (m != muted || so != soloed || silent != quiet) { muted = m; soloed = so; quiet = silent; repaint(); }
    }
    void flash() { glow = 1.f; repaint(); }
    void setDropHover(bool h) { if (h != dropHover) { dropHover = h; repaint(); } }   // a file is being dragged over it
    void decay() { if (glow > 0.01f) { glow *= 0.82f; repaint(); } else if (glow > 0.f) { glow = 0.f; repaint(); } }
    std::function<void()> onPress, onRelease, onRightClick, onDoubleClick;
private:
    juce::String name, note;
    bool selected = false, muted = false, soloed = false, quiet = false, dropHover = false;
    float glow = 0.f;
};

// What a step button needs to draw itself.
struct StepView {
    bool inRange = true, on = false, locks = false, retrig = false, selected = false, playing = false, accent = false;
    float vel = 0.f;
    float glow = 0.f;        // afterglow when the step has just played
    float bright = 1.f;      // LED brightness (dips with power-supply sag)
    juce::String cond;
    juce::String note;       // the note a trig plays, on a track that plays notes (v0.28)
    bool tie = false;
    int number = 1;
    // Looks the same on screen (the afterglow to within a step of its fade).
    bool looksLike(const StepView& o) const {
        return inRange == o.inRange && on == o.on && locks == o.locks && retrig == o.retrig && selected == o.selected
            && playing == o.playing && accent == o.accent && tie == o.tie && number == o.number && std::abs(vel - o.vel) < 1e-4f
            && std::abs(glow - o.glow) < 0.02f && std::abs(bright - o.bright) < 0.01f && cond == o.cond && note == o.note;
    }
};

class StepButton : public juce::Component {
public:
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() || e.mods.isCtrlDown() || e.mods.isCommandDown()) { if (onEdit) onEdit(e.mods.isShiftDown()); }
        else if (e.mods.isShiftDown()) { if (onAccent) onAccent(); }
        else if (onToggle) { onToggle(); held = true; }
    }
    void mouseUp(const juce::MouseEvent&) override { if (held) { held = false; if (onRelease) onRelease(); } }
    std::function<StepView()> view;
    // The window's timer calls this: it redraws only when the step looks different.
    void refresh() { if (view && !(drawn && view().looksLike(shown))) repaint(); }
    StepView shown;     // as last drawn
    bool drawn = false;
    std::function<void()> onToggle, onAccent, onRelease;   // onRelease: a step held down (for a note) is let go
    bool held = false;
    std::function<void(bool add)> onEdit;
};

// Amber dot-matrix display: two lines, each with a left and a right part.
class Display : public juce::Component {
public:
    Display();
    // graph >= 0: draw an envelope in dots (its decay set by 0..1) instead of the bottom-right text
    void set(const juce::String& tl, const juce::String& tr, const juce::String& bl, const juce::String& br, float brightness,
             float graph = -1.f);
    void paint(juce::Graphics&) override;
private:
    juce::Typeface::Ptr face;
    juce::String topL, topR, botL, botR;
    float bright = 1.f, graph = -1.f;
};

// LED bargraphs: output left and right, and compressor gain reduction (lights from the right).
class LedMeters : public juce::Component {
public:
    void update(float peakL, float peakR, float grDb, float brightness);   // call at the editor's frame rate
    void paint(juce::Graphics&) override;
private:
    static constexpr int N = 22;
    float levL = -100.f, levR = -100.f, holdL = -100.f, holdR = -100.f, gr = 0.f, bright = 1.f;
    int holdTimeL = 0, holdTimeR = 0;
};

// ---- Machine views: a picture of the current machine you can work with directly

// Shared plumbing: read and write a track's machine knobs in real units.
class MachineViewBase : public juce::Component {
public:
    MachineViewBase(DrumSynthProcessor& p, int slotIndex);
    virtual void refresh() {}                 // called by the editor's timer
    void setLocked(bool l) { locked = l; repaint(); }   // while trigs are selected, dragging locks them
    // set by the editor: the first selected trig's lock on a knob (its parameter value, or kUnlocked),
    // and writing one to every selected trig
    std::function<float(int)> readLock;
    std::function<void(int, float)> writeLock;
protected:
    int machine() const;
    const drums::ParamSpec* spec(int i) const;
    float real(int i) const;
    void setReal(int i, float v);
    float norm(int i) const;            // the knob 0..1 (the selected trig's lock while locking)
    void setNorm(int i, float n);       // (a lock on the selected trigs while locking)
    juce::String valueText(int i) const { return params[size_t(i)]->getText(norm(i), 32); }
    void begin(int i); void end(int i);
    std::vector<float> slotValues() const;     // all of the track's knob values (for previews)
    juce::RangedAudioParameter* param(int i) const { return params[size_t(i)]; }
    DrumSynthProcessor& proc;
    const int slot;
    const drums::SlotDef& def;
    std::vector<juce::RangedAudioParameter*> params;
    bool locked = false;
};

// Analog kick and toms: the pitch sweep and level envelope, with draggable handles.
class EnvelopeView : public MachineViewBase {
public:
    using MachineViewBase::MachineViewBase;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void refresh() override;
    juce::Point<float> testHandle(int h) const { return handlePos(h); }
    void testDrag(juce::Point<float> from, juce::Point<float> to) { pressAt(from); dragTo(to); release(); }
private:
    enum Handle { None = -1, SweepStart, SweepTime, Hold, DecayEnd };
    void pressAt(juce::Point<float>); void dragTo(juce::Point<float>); void release();
    juce::Rectangle<float> plot() const;
    float msToX(float ms) const; float xToMs(float x) const;
    juce::Point<float> handlePos(int h) const;
    int hit(juce::Point<float> p) const;
    float spanMs = 400.f;
    int drag = None, hover = None;
    std::array<float, 5> shown {};
};

// One hit drawn as a waveform: for every machine without its own view.
class ScopeView : public MachineViewBase {
public:
    using MachineViewBase::MachineViewBase;
    void paint(juce::Graphics&) override;
    void refresh() override;
protected:
    void renderIfChanged(double seconds);
    std::vector<float> wave, lastKey;
    int cooldown = 0;
};

// FM: named starting points, Nudge, an XY pad (the drum's character sideways,
// its length up and down) and a scope of the hit.
class FmView : public ScopeView {
public:
    FmView(DrumSynthProcessor& p, int slotIndex);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void refresh() override;
private:
    const drums::MachineDef& fm() const { return def.machines[size_t(fmIndex)]; }
    int fmIndex = drums::MachineFm;   // which machine (utility tracks have several FM voices)
    juce::Rectangle<float> pad() const;
    juce::Rectangle<float> scope() const;
    void applyStart(int i);
    void nudge();
    int matchingStart() const;
    void setFromPad(juce::Point<float> p);
    std::vector<std::unique_ptr<juce::TextButton>> startButtons;
    juce::TextButton nudgeButton { "Nudge" };
public:
    std::function<void()> onModel;   // Bass: the editor flips Ladder <-> OTA
    bool testSetBass(const char* id, float real);   // tests: an OTA setting
private:
    // the Bass: its model switch, and the OTA model's strip (sub type, width, PWM source)
    bool bass = false, ota = false;
    // the FM Synth: its strip (the algorithms as pictures, Attack, Clean or Vintage)
    struct AlgoPicture : juce::Component, juce::SettableTooltipClient {
        int algo = 0; bool on = false, enabled = true;
        std::function<void()> onPick;
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override { if (enabled && onPick) onPick(); }
    };
    bool synth = false;
    std::array<AlgoPicture, 6> algoPictures;
    juce::TextButton cleanButton { "Clean" }, vintageButton { "Vintage" };
    juce::Slider attackBar { juce::Slider::LinearBar, juce::Slider::TextBoxBelow };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attackAttachment;
    float stripHeight() const { return synth ? 44.f : ota ? 26.f : 0.f; }
    // Poly (v0.30): its track settings as a grid of bars, where the pad and scope go
    bool poly = false;
    std::vector<std::unique_ptr<juce::Slider>> polyBars;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> polyAttachments;
    juce::Rectangle<float> polyArea() const;
    // Wave (v0.37): its table drawn (the frame at Position as Warp bends it), Load Table and
    // From Sample, and its track settings as bars
    bool waveMode = false;
    std::vector<std::unique_ptr<juce::Slider>> waveBars;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> waveAttachments;
    juce::TextButton loadTableButton { "Load Table" }, fromSampleButton { "From Sample" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String waveNote; int waveNoteTicks = 0;
    std::array<float, 7> shownWave {};
    juce::Rectangle<float> tableArea() const;
    juce::Rectangle<float> waveBarArea() const;
    std::shared_ptr<const drums::WaveTable> currentTable() const;
    void loadTable();
    void paintTable(juce::Graphics&);
public:
    void tableFromSample();
    void loadTableFile(const juce::File& f);   // (tests call this directly)
    juce::String testWaveNote() const { return waveNote; }
    int testWaveBars() const { return int(waveBars.size()); }
    bool testSetSynth(const char* id, float real);   // tests: an FM Synth setting
    int testPolyBars() const { return int(polyBars.size()); }
    int testAlgo() const;
private:
    juce::TextButton ladderButton { "Ladder" }, otaButton { "OTA" };
    std::array<juce::TextButton, 3> subButtons, pwmButtons;
    juce::Slider widthBar { juce::Slider::LinearBar, juce::Slider::TextBoxBelow };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> widthAttachment;
    void setBassChoice(const char* id, int v);
    float bassSetting(const char* id) const;
    juce::Rectangle<float> strip() const;
    juce::Random rng;
    double scopeSeconds = 0.8;
    bool dragging = false;
    int shownStart = -2;
    juce::Point<float> shownPuck;
};

// Sample: the waveform with Start, End and Loop markers to drag, plus loading
// and storage. Accepts audio files dropped on it.
class SampleView : public MachineViewBase, public juce::FileDragAndDropTarget {
public:
    SampleView(DrumSynthProcessor& p, int slotIndex);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void refresh() override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { dropHover = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dropHover = false; repaint(); }
    void filesDropped(const juce::StringArray& files, int, int) override;
    std::function<void(const juce::File&)> onLoad;   // the editor loads the file (and switches machine)
    std::function<void()> onSlicingChanged;          // the editor relabels Start, End and Loop
    std::function<void()> onToSteps;                 // the editor writes one trig per slice
    std::function<void()> onClear;                   // the editor empties the track's sample
    void browse();
    void mouseDoubleClick(const juce::MouseEvent&) override;
    bool testClear() { if (!clearButton.isEnabled() || !onClear) return false; onClear(); refresh(); return true; }
    void testSlice(bool on, bool sync, int mode = 0) { auto s = proc.samples().info(slot).slicing; s.on = on; s.sync = sync; s.syncMode = mode; proc.samples().setSlicing(slot, s, false); refresh(); }
    // zoom (v0.31)
    void testZoom(float lo, float hi) { setView(lo, hi); }
    void testZoomIn() { zoomInButton.onClick(); }
    juce::Point<float> testView() const { return { viewLo, viewHi }; }
    float testPosToX(float p) const { return posToX(p); }
    float testXToPos(float x) const { return xToPos(x); }
    void testDragMarker(int which, float fromX, float toX) {   // which: 0 Start, 1 End
        const auto y = wave().getY() + 20.f;
        juce::ignoreUnused(fromX);
        drag = which; dragStart = knob(drums::SampleCore::Start + which); dragX = posToX(dragStart);
        begin(drums::SampleCore::Start + which);
        const float target = toX;
        dragStart = juce::jlimit(0.f, 1.f, dragStart + (target - dragX) / wave().getWidth() * (viewHi - viewLo));
        setNorm(drums::SampleCore::Start + which, dragStart);
        juce::ignoreUnused(y);
        finishDrag(false);
    }
private:
    enum Marker { None = -1, StartM, EndM, LoopM };
    // beat slicing
    juce::TextButton sliceButton { "Slice" }, syncButton { "Sync" }, stepsButton { "To steps" }, halfButton { "/2" }, doubleButton { "x2" };
    juce::ComboBox cutBox, syncModeBox;
    juce::Slider sensBar, beatsBar;
    bool slicing() const;    // slice mode
    bool snapping() const;   // markers snap to slices (slice mode, or Sync > Beats)
    bool rowShown() const;   // the row of slicing and Sync controls under the waveform
    void layoutRow();
    bool shownStretching = false;
    void editSlicing(const std::function<void(SampleBank::Slicing&)>& fn, bool redetect);
    float shownPos(int which, float v) const;   // a marker's place, snapped to slices in slice mode
    juce::Rectangle<float> footRect() const;
    bool shownSlicing = false;
    int shownSliceVersion = -1;
    juce::Rectangle<float> wave() const;
    float posToX(float p) const; float xToPos(float x) const;
    // zoom (v0.31): the part of the sample shown, 0..1, and the buttons
    float viewLo = 0.f, viewHi = 1.f;
    void setView(float lo, float hi);
    void zoomAround(float pos, float factor);
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::TextButton zoomOutButton { "-" }, zoomInButton { "+" }, zoomFitButton { "All" }, zeroButton { "Zero" };
    int focus = 0;   // the marker last moved (0 Start, 1 End, 2 Loop): + zooms in around it
    void finishDrag(bool shiftHeld);
    float knob(int i) const;               // Start/End/Loop as 0..1 of the sample
    int markerAt(juce::Point<float>) const;
    void updatePeaks();
    void styleButtons();
    juce::TextButton linkedButton { "Linked" }, projectButton { "In project" }, reverseButton { "Reverse" },
                     loopButton { "Loop" }, browseButton { "Browse" }, resampleButton { "Resample" }, clearButton { "Clear" };
    // resampling: record the mix or a track into this track's sample
    bool resampling = false;
    void showResample(bool show);
    void paintResample(juce::Graphics& g);
    juce::Rectangle<int> recArea() const;
    juce::ComboBox sourceBox, lengthBox;
    juce::TextButton recordButton { "Record" };
    // v0.32: when to start and stop, the level, and the audio input
    juce::ComboBox startBox, stopBox, channelBox;
    juce::Slider thresholdBar, silenceBar, gainBar;
    juce::TextButton monitorButton { "Monitor" }, lowCutButton { "Low cut" }, catchButton { "Catch" };
    bool inputChosen() const { return sourceBox.getSelectedId() == InputItem; }
    static constexpr int InputItem = 100;
    DrumSynthProcessor::RecordOptions recordOptions() const;
    void saveInput();
    void layoutRec();
    juce::Rectangle<int> meterRect;
    float meterDb = -100.f;
    // the root note (v0.32)
    juce::Slider rootBar;
    juce::TextButton findButton { "Find" };
    juce::String footNote;
    int shownRec = -1, footTicks = 0;
    float shownProgress = -1.f;
public:
    void testResample(bool show) { showResample(show); }
    void testRecordFrom(int itemId) { sourceBox.setSelectedId(itemId, juce::sendNotificationSync); }
    void testRecordModes(int start, int stop) { startBox.setSelectedId(start + 1, juce::sendNotificationSync); stopBox.setSelectedId(stop + 1, juce::sendNotificationSync); }
    void testRecord() { recordButton.onClick(); }
    void testCatch() { catchButton.onClick(); }
    void testFindRoot() { findButton.onClick(); }
    juce::String testFootNote() const { return footNote; }
    bool testShown(int which) const {   // 0 length, 1 level, 2 gap, 3 input row, 4 catch
        const juce::Component* c[] = { &lengthBox, &thresholdBar, &silenceBar, &channelBox, &catchButton };
        return which >= 0 && which < 5 && c[which]->isVisible(); }
    juce::String testRootText() { return rootBar.getTextFromValue(rootBar.getValue()); }
private:
    std::unique_ptr<juce::FileChooser> chooser;
    std::shared_ptr<const drums::SampleData> shownSample;
    std::vector<float> peakLo, peakHi;
    int shownVersion = -1, drag = None, hover = None;
    float dragStart = 0.f, dragX = 0.f, playhead = -1.f;
    std::array<float, 3> shownKnobs {};
    bool dropHover = false;
};

// Sounds and kits: a list to click through (each click loads, Undo goes
// back), saving under a name, deleting, and the folder they're kept in.
class PresetBrowser : public juce::Component, private juce::ListBoxModel {
public:
    explicit PresetBrowser(DrumSynthProcessor& p);
    void setSlot(int s);
    void showKits(bool kits);
    void refresh();
    void paint(juce::Graphics&) override;
    void resized() override;
    std::function<void()> onClose, onLoaded;
private:
    int getNumRows() override { return int(entries.size()); }
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void load(int row);
    void save();
    void remove();
    DrumSynthProcessor& proc;
    int slot = 0;
    bool kits = false;
    std::vector<presets::Entry> entries;
    juce::ListBox list { "Presets", this };
    juce::TextButton soundsTab, kitsTab { "Kits" }, saveButton { "Save" }, deleteButton { "Delete" },
                     folderButton { "Open folder" }, closeButton { "Close" };
    juce::TextEditor nameBox;
    juce::String status, loadedName;
};

// One knob with its name above and value below.
// Shared look for buttons that show an on/off state, and for value bars.
void styleToggle(juce::TextButton& b, bool on);
void styleBar(juce::Slider& s, double lo, double hi, double step, std::function<juce::String(double)> text);
void drawPanelFrame(juce::Graphics& g, juce::Rectangle<float> b, const juce::String& title, const juce::String& help);

// Generate: write a pattern in a style, Euclidean rhythms, Mutate and
// Humanise. Every button is one undo step.
class GeneratePanel : public juce::Component {
public:
    explicit GeneratePanel(DrumSynthProcessor& p);
    void setTrack(int t);          // the selected track (Euclidean, and "This track")
    void syncEuclid();             // read hits and steps back from the track
    void paint(juce::Graphics&) override;
    void resized() override;
    std::function<void()> onClose, onEdited;
    void restyle();
    // for tests and screenshots
    void testGenerate(int style, bool wholePattern, uint32_t seed);
private:
    void edit(const juce::String& name, const std::function<void(seq::Pattern&)>& fn, bool merge = false);
    void generate();
    void applyEuclid();
    void doMutate();
    void doHumanise();
    void styleScope();
    DrumSynthProcessor& proc;
    int track = 0;
    bool whole = true;
    bool syncing = false;
    juce::TextButton trackScope { "This track" }, patternScope { "Whole pattern" }, closeButton { "Close" };
    juce::ComboBox styleBox;
    juce::Slider density, variation, hits, steps, rotate, amount, velAmt, timeAmt;
    std::array<juce::TextButton, 3> barButtons;
    int bars = 1;
    juce::TextButton generateButton { "Generate" }, mutateButton { "Mutate" }, humaniseButton { "Humanise" };
    std::array<juce::Rectangle<int>, 4> columns;
    juce::Rectangle<int> ring;
    juce::String status;
};

// Song: rows that play patterns in order, each with repeats and mutes.
class SongPanel : public juce::Component, private juce::ListBoxModel {
public:
    explicit SongPanel(DrumSynthProcessor& p);
    void refresh();                 // rows changed (undo, project load)
    void tick();                    // follow the playing row
    void paint(juce::Graphics&) override;
    void resized() override;
    std::function<void()> onClose, onChanged;
    void restyle();
    int testRows() const { return proc.sequencer().song().numRows; }
    void testSelect(int r) { list.selectRow(r); }
    bool testFitShown() const { return fitButton.isVisible(); }
    void testFit() { fitLengths(); }
private:
    class RowView;
    int getNumRows() override;
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow(int row, bool selected, juce::Component* existing) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
public:
    void playFrom(int row);
private:
    void edit(const juce::String& name, const std::function<void(seq::Song&)>& fn, bool merge = false);
    void addRow(bool duplicate);
    void deleteRow();
    void moveRow(int dir);
    DrumSynthProcessor& proc;
    juce::ListBox list { "Song", this };
    juce::TextButton modeButton { "Song mode" }, loopButton { "Loop" }, closeButton { "Close" },
                     addButton { "Add row" }, dupButton { "Duplicate" }, deleteButton { "Delete" },
                     upButton { "Move up" }, downButton { "Move down" }, playButton { "Play from row" },
                     fitButton { "Fit lengths" };
    void fitLengths();
    juce::Array<int> shortPatterns() const;   // patterns in the song whose tracks run past their Pattern length
    int shownRow = -2;
    juce::String status;
};

// One control's value, whichever way it is edited: a hidden knob's slider, which
// is attached to the parameter or (with steps selected) writes a lock. Panels
// that draw a control differently go through this, so locks, undo and
// automation work as they do for knobs.
struct Ctl {
    juce::Slider* s = nullptr;
    juce::RangedAudioParameter* p = nullptr;
    explicit operator bool() const { return s != nullptr; }
    int mode() const { return s ? int(s->getProperties().getWithDefault("mode", 0)) : 0; }
    bool lockMode() const { return mode() == 1 || mode() == 2; }
    bool locked() const { return mode() == 2; }
    double get() const { return s ? s->getValue() : 0.0; }
    int index() const { return int(std::lround(get())); }
    void begin() const { if (p && !lockMode()) p->beginChangeGesture(); }
    void end() const { if (p && !lockMode()) p->endChangeGesture(); }
    void set(double v) const { if (s) s->setValue(v, juce::sendNotificationSync); }
    void tap(double v) const { begin(); set(v); end(); }   // one change, one undo step
    void reset() const;                                       // double-click: default, or remove the lock
    juce::String text(double v) const { return s ? s->getTextFromValue(v) : juce::String(); }
    // the colour a lit part takes: amber, or teal for a lock
    juce::Colour colour() const;
};

// A choice parameter as a column of chips (Filter type, a machine's Model...).
class ChoiceChips : public juce::Component, public juce::SettableTooltipClient, private juce::Slider::Listener {
public:
    ChoiceChips(juce::Slider& s, juce::RangedAudioParameter* p, juce::StringArray names,
                std::function<int(double)> toIndex, std::function<double(int)> toValue);
    ~ChoiceChips() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
private:
    void sliderValueChanged(juce::Slider*) override { repaint(); }
    juce::Rectangle<float> chip(int i) const;
    Ctl ctl;
    juce::StringArray names;
    std::function<int(double)> toIndex;
    std::function<double(int)> toValue;
};

struct Knob : public juce::Component {
    explicit Knob(const juce::String& label);
    void resized() override;
    LockableSlider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    juce::RangedAudioParameter* prm = nullptr;
    int paramIndex = -1;                   // the track's parameter it edits (the LFO can move it), or -1
    std::unique_ptr<ChoiceChips> chips;    // shown instead of the knob
    Ctl ctl() { return { &slider, prm }; }
};

// The LFO page (v0.22; two LFOs since v0.38): the shown LFO's wave, drawn live.
// Drag it up and down for Depth 1 (below the line turns it upside down) and
// sideways for Phase; the strip under it is Fade. Wave, Rate and Mode are
// chips; Free swaps the rates for a speed in Hz. Under them, three rows of
// what it moves, each with its own depth.
class LfoPanel : public juce::Component {
public:
    enum Which { Rate, Sync, Hz, Wave, Fade, Phase, Mode, Dest1, Depth1, Dest2, Depth2, Dest3, Depth3, NumWhich };   // drums::LfoKnob's order
    LfoPanel(DrumSynthProcessor& p, int slot, int lfo, std::array<Ctl, NumWhich> controls, juce::StringArray destNames,
             std::array<bool, 2> active, juce::String note);
    void tick();   // follow the LFO
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    std::function<void(const juce::String& name, const juce::String& value)> onShow;
    std::function<void(int lfo)> onPickLfo;   // the LFO 1 / LFO 2 chips
    // test hooks
    void testDragWave(float dx, float dy);
    void testFade(float x01);
    void testDepth(int row, double v) { const auto w = Which(Depth1 + 2 * row); c[size_t(w)].tap(v); repaint(); }
    void testDest(int row, int choice) { const auto w = Which(Dest1 + 2 * row); c[size_t(w)].tap(choice); repaint(); }
    void testSync(int i) { c[Sync].tap(i); repaint(); }
    void testHz(double hz) { c[Hz].tap(hz); repaint(); }
    void testPickLfo(int i) { if (onPickLfo) onPickLfo(i); }
    int lfoShown() const { return lfo; }
private:
    float shapeAt(int wave, double t) const;   // the wave at t cycles, before Depth and Fade
    void showOne(Which w);
    juce::Rectangle<float> waveTile(int i) const, rateChip(int i) const, syncChip(int i) const, modeChip(int i) const,
                           lfoChip(int i) const, destBox(int row) const, depthBar(int row) const;
    void destMenu(int row);
    DrumSynthProcessor& proc;
    int slot, lfo;
    std::array<Ctl, NumWhich> c;
    juce::StringArray dests;
    std::array<bool, 2> active;
    juce::String note;
    juce::Rectangle<float> wave, fadeBar, rows, hzBar;
    float shownPos = -1.f, shownOut = 0.f;
    enum Drag { None, WaveDrag, FadeDrag, HzDrag, DepthDrag } drag = None;
    int axis = 0;   // 0: not decided yet, 1: Depth, 2: Phase
    int dragRow = 0;
    double startDepth = 0.0, startPhase = 0.0;
};

// The arp page (v0.22): the notes it will play, lit as they play; drag a note's
// end for Gate. Under them the rhythm row: click a step to rest, Shift-click or
// hold it to accent, drag the end marker to shorten it. Chord chips and a
// keyboard for a chord of your own.
// The EQ pages' curve (v0.26): the response of the knobs above it, drawn
// over 20 Hz to 20 kHz and +-15 dB. It reads the parameters, so it follows
// automation too. Not interactive: the knobs are the controls.
class EqCurve : public juce::Component, private juce::Timer {
public:
    EqCurve(std::vector<juce::RangedAudioParameter*> p, bool masterEq, double sampleRate)
        : prms(std::move(p)), master(masterEq), fs(sampleRate) { setInterceptsMouseClicks(false, false); startTimerHz(20); }
    void paint(juce::Graphics& g) override;
private:
    void timerCallback() override;
    std::vector<float> values() const;
    std::vector<juce::RangedAudioParameter*> prms;
    bool master;
    double fs;
    std::vector<float> shown;
};

// The mixer (v0.26): a strip per track (its EQ at a glance, pan, a meter, its
// fader, mute and solo) and the master fader. It covers the pads and steps;
// the kit's effects show in the knob panel underneath while it is open.
class MixerPanel : public juce::Component {
public:
    explicit MixerPanel(DrumSynthProcessor& p);
    ~MixerPanel() override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    void tick();                                   // meters, mutes and solos (the editor's timer)
    void setMasterLevels(float l, float r);        // the output's peaks, as the top meters show them
    std::function<void(int)> onMute, onSolo, onOpenEq;
    std::function<void()> onClose;
    int testStripCount() const;
private:
    struct Strip;
    DrumSynthProcessor& proc;
    std::vector<std::unique_ptr<Strip>> strips;
    std::unique_ptr<juce::Slider> masterFader;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> masterAttach;
    juce::TextButton closeButton { "Close" };
    juce::Rectangle<int> masterArea;
    float masterL = 0.f, masterR = 0.f;
};

class ArpPanel : public juce::Component, private juce::Timer {
public:
    enum Which { Mode, Rate, Octaves, Gate, Chord, Latch, Rests, Accents, Length, Custom, NumWhich };
    ArpPanel(DrumSynthProcessor& p, int slot, std::array<Ctl, NumWhich> controls);
    ~ArpPanel() override;
    bool poly = false;   // the FM Synth: with Mode off, trigs and keys play the Chord at once
    void tick();
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    std::function<void(const juce::String& name, const juce::String& value)> onShow;
    // test hooks
    void testStep(int step, bool accent);
    void testKey(int key);
    void testGate(float cells);
    void testLength(int len);
    int testCells() const { return nCells; }
private:
    void timerCallback() override;   // a held step becomes an accent
    void layoutNotes();
    int intervals(int* out) const;   // the chord's notes, in semitones above the root
    int notePool(int* pool) const;   // the notes the arp is working from
    juce::Rectangle<float> noteStrip() const, stepCell(int i) const, chipRect(int row, int i) const, keyRect(int k) const;
    juce::Rectangle<float> lengthHandle() const;
    void toggleStep(int i, bool accent);
    void toggleKey(int k);
    void setGateFromX(float x);
    DrumSynthProcessor& proc;
    int slot;
    std::array<Ctl, NumWhich> c;
    std::array<int, 64> cells {};
    int nCells = 0, lit = -1, lastPlayed = -1, shownStep = -1;
    juce::String shownKey;
    enum Drag { None, GateDrag, LengthDrag, StepPress } drag = None;
    int pressStep = -1, dragCell = 0;
    bool pressAccented = false;
};

// ---- v0.19 workflow (Workflow.cpp) ------------------------------------------
// A pattern as a MIDI file, from running the sequencer offline (so conditions,
// micro timing, retrigs and swing come out as they play).
juce::File writePatternMidi(DrumSynthProcessor& p, int pattern, const juce::File& file);

// Bounce (v0.24): click for a menu (the pattern as a loop of 1, 2, 4 or 8
// passes, or the song); it renders in the background, showing how far it has
// got (click again to cancel), saves to Documents/DrumSynth/Bounces and shows
// the file. Once done, drag the button into your DAW for the last bounce.
class BounceButton : public juce::TextButton, private juce::Timer {
public:
    explicit BounceButton(DrumSynthProcessor& p);
    std::function<void(const juce::File& file, const juce::String& message)> onDone;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void clicked() override;
    void start(const DrumSynthProcessor::BounceSpec& spec);   // (tests too)
    juce::File lastFile() const { return last; }
    static juce::File fileFor(DrumSynthProcessor& p, const DrumSynthProcessor::BounceSpec& spec);
private:
    void timerCallback() override;
    DrumSynthProcessor& proc;
    juce::File last;
    bool dragging = false;
};

// Drag it into the DAW for the current pattern as MIDI; click to save the file.
class MidiDragButton : public juce::TextButton {
public:
    explicit MidiDragButton(DrumSynthProcessor& p);
    std::function<void(const juce::File&)> onSaved;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void clicked() override;
    juce::File write(bool keep) const;
private:
    DrumSynthProcessor& proc;
    bool dragging = false;
};

// Grid: every track's steps for one page at once.
class GridPanel : public juce::Component {
public:
    explicit GridPanel(DrumSynthProcessor& p);
    void setPage(int page);
    void setSelected(int t) { selected = t; repaint(); }
    void tick();   // follow the playheads
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void restyle();
    std::function<void()> onClose, onEdited;
    std::function<void(int)> onSelectTrack;
private:
public:
    juce::Rectangle<float> cellForTest(int t, int c) const { return cell(t, c); }
private:
    juce::Rectangle<float> cell(int track, int column) const;
    DrumSynthProcessor& proc;
    juce::TextButton closeButton { "Close" };
    std::array<juce::TextButton, 4> pageButtons;
    juce::Rectangle<int> cells;
    int page = 0, selected = 0, shown = -1;
};

// Notes (v0.28): the project's key and scale, a lane of pitches over the
// steps, and a keyboard, for putting melodies into a track's steps. Notes go
// in as Note locks (Tune on a Sample machine). The editor does the writing.
struct Melody {
    enum Mode { Hold, Step, Live };
    int root = 0, scale = 0, octave = 2, mode = Hold;   // octave: the keyboard starts at C(octave), C3 = 60
    bool inKey = false;
    static Melody get(const DrumSynthProcessor& p);
    void put(DrumSynthProcessor& p) const;
    int keyboardBase() const { return 12 * (octave + 2); }
    int laneBase() const { return keyboardBase() + root; }   // the lane: two octaves up from the key note
};

struct KeysView {
    bool notes = false;            // the track's machine plays notes
    bool chords = false;           // and plays chords (the FM Synth)
    juce::String track, machine;
    int length = 16, page = 0;
    std::array<int, 16> note {};   // -1: no trig
    std::array<std::vector<int>, 16> chord;   // every note the trig plays (its own and its chord's)
    std::array<bool, 16> tie {}, locked {};
    std::array<float, 16> hold {};  // the trig's own Hold in steps, when it has one (0: the knob's): drawn as the note's tail (v0.39)
    int cursor = -1, target = -1, playing = -1;   // columns on this page (-1: none)
};

class KeysPanel : public juce::Component {
public:
    explicit KeysPanel(DrumSynthProcessor& p);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void refresh();                          // settings may have changed (undo, a project)
    void restyle();
    void setKeyLit(int note, bool lit);      // keys played from the computer's keyboard
    std::function<KeysView()> view;
    std::function<void(int column, int note, bool add)> onLane;   // add: Shift-click, a note added to the step's chord
    std::function<void(int note, bool down, bool add)> onKeyChord;   // Shift-click on a key: added to the chord
    std::function<void(int note, bool down)> onKey;
    std::function<void()> onRest, onTie, onClose, onSettings;
#ifdef DRUMSYNTH_TEST_BUILD
public:
    juce::Rectangle<float> laneCellForTest(int column, int note) const { return laneCell(column, note); }
    juce::Rectangle<float> keyForTest(int note) const { return keyRect(note); }
#endif
private:
    DrumSynthProcessor& proc;
    juce::TextButton closeButton { "Close" }, inKeyButton { "In key" };
    std::array<juce::TextButton, 3> modeButtons;
    juce::TextButton octDown { "Oct -" }, octUp { "Oct +" }, restButton { "Rest" }, tieButton { "Tie" };
    juce::ComboBox rootBox, scaleBox;
    juce::Label keyLabel, scaleLabel;
    juce::Rectangle<int> lane, keys, laneLabels;
    std::vector<int> rows;                   // the lane's notes, top to bottom
    std::array<bool, 128> lit {};
    int mouseKey = -1;
    bool mouseAdd = false;
    void layoutRows();
    int rowFor(int note) const;
    juce::Rectangle<float> laneCell(int column, int note) const;
    juce::Rectangle<float> keyRect(int note) const;
    int keyAt(juce::Point<int> p) const;
    static bool isBlack(int note) { const int pc = note % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
};

// Perform: eight macro knobs that move the whole kit, live, changing nothing for good.
class PerformPanel : public juce::Component {
public:
    explicit PerformPanel(DrumSynthProcessor& p);
    void paint(juce::Graphics&) override;
    void resized() override;
    std::function<void()> onClose;
private:
    DrumSynthProcessor& proc;
    juce::TextButton closeButton { "Close" }, resetButton { "All off" };
    std::vector<std::unique_ptr<Knob>> knobs;
};

} // namespace ui

class DrumSynthEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer {
public:
    explicit DrumSynthEditor(DrumSynthProcessor&);
    ~DrumSynthEditor() override;
    static juce::PropertiesFile& settings();   // the app's own settings (skin, size, recent projects)

    void paint(juce::Graphics&) override;
    void resized() override;

    // audio files dropped on a pad load into that track's Sample machine
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void fileDragMove(const juce::StringArray&, int x, int y) override;
    void fileDragExit(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

#ifdef DRUMSYNTH_TEST_BUILD
    void testSelect(int track, std::vector<int> steps) { selectTrack(track); setSelection(std::move(steps)); timerCallback(); }
    void testPage(int p) { setKnobPage(p); timerCallback(); }
    void testMixer(bool show) { showMixer(show); timerCallback(); }
    ui::MixerPanel* testMixerPanel() { return mixerPanel.get(); }
    int testKnobPage() const { return knobPage; }
    int testLfoShown() const { return lfoShown; }
    void testShowLfo(int l) { lfoShown = l; rebuildKnobs(); }
    // the meter as drawn on screen, and what the timer last repainted for it
    juce::Rectangle<int> testMeterOnScreen() const { return (meterArea.toFloat() * uiScale).getSmallestIntegerContainer(); }
    juce::Rectangle<int> testLastMeterRepaint() const { return lastLayoutRepaint; }
    void testSkin(int s) { setSkin(s); timerCallback(); }
    void testPressPad(int t) { pads[size_t(t)]->onPress(); timerCallback(); }
    void testBrowser(bool show, bool kits) { showBrowser(show); if (show) browser->showKits(kits); timerCallback(); }
    void testGenerator(bool show) { showGenerator(show); timerCallback(); }
    void testSong(bool show) { showSong(show); timerCallback(); }
    void testGrid(bool show) { showGrid(show); timerCallback(); }
    void testPerform(bool show) { showPerform(show); timerCallback(); }
    juce::File testMidi() { return midiButton->write(false); }
    ui::BounceButton* testBounceButton() { return bounceButton.get(); }
    ui::GridPanel* gridPanelForTest() { return gridPanel.get(); }
    ui::GeneratePanel& testGeneratePanel() { return *generator; }
    ui::SongPanel& testSongPanel() { return *songPanel; }
    void testSelectTrack(int t) { selectTrack(t); timerCallback(); }
    // the Notes panel (v0.28)
    void testKeys(bool show) { showKeys(show); timerCallback(); }
    ui::KeysPanel* testKeysPanel() { return keysPanel.get(); }
    void testKey(int note) { uiKey(note, true); uiKey(note, false); }
    void testHoldStep(int step) { heldStep = step; }
    void testCursor(int step) { moveCursor(step); }
    void testRest() { keysPanel->onRest(); }
    void testTie() { keysPanel->onTie(); }
    void testLane(int column, int note, bool add = false) { keysPanel->onLane(column, note, add); }
    void testEntry(int note, float pos) { enterNote(note, 0.8f, pos); enterNoteUp(note); }
    void testKeyDown(int note, float pos) { enterNote(note, 0.8f, pos); }
    void testKeyUp(int note, float pos) { enterNoteUp(note, pos); }
    void testChord(std::vector<int> notes) { for (int n : notes) uiKey(n, true); for (int n : notes) uiKey(n, false); }
    std::vector<int> testStepNotes(int step) const { return stepNotes(track().steps[size_t(step)]); }
    void testTick() { timerCallback(); }
    // copying 16 steps (v0.34)
    void testShowStepPage(int p) { page = p; followButton.setToggleState(false, juce::dontSendNotification); refreshTrackControls(); }
    int testStepPage() const { return page; }
    void testCopySteps() { copyStepsButton.onClick(); }
    void testPasteSteps() { if (pasteStepsButton.isEnabled()) pasteStepsButton.onClick(); }
    void testCopyStepsToNext() { if (nextStepsButton.isEnabled()) nextStepsButton.onClick(); }
    bool testStepCopyShowing() const { return copyStepsButton.isVisible() && pasteStepsButton.isVisible() && nextStepsButton.isVisible(); }
    juce::String testStepCopyLabels() const { return copyStepsButton.getButtonText() + "|" + pasteStepsButton.getButtonText() + "|" + nextStepsButton.getButtonText(); }
    // every machine the track has is in its menu (v0.30)
    bool testMenuComplete() {
        refreshTrackControls();
        const auto& def = drums::kitSlots()[size_t(selectedTrack)];
        for (size_t i = 0; i < def.machines.size(); ++i) {
            bool found = false;
            for (int k = 0; k < machineBox.getNumItems(); ++k) found = found || machineBox.getItemId(k) == int(i) + 1;
            if (!found) return false;
        }
        return true;
    }
    int testStepNote(int step) const { return stepNote(track().steps[size_t(step)]); }

    ui::MachineViewBase* testMachineView() { return machineView.get(); }
    void testSetMachine(int m, int t) { setMachine(m, t); }
    void testSwitchBassModel(int t) { switchBassModel(t); timerCallback(); }
    bool testSetBass(const char* id, float real) { auto* v = dynamic_cast<ui::FmView*>(machineView.get()); const bool ok = v && v->testSetBass(id, real); timerCallback(); return ok; }
    bool testSetSynth(const char* id, float real) { auto* v = dynamic_cast<ui::FmView*>(machineView.get()); const bool ok = v && v->testSetSynth(id, real); timerCallback(); return ok; }
    int testAlgo() const { auto* v = dynamic_cast<ui::FmView*>(machineView.get()); return v ? v->testAlgo() : -2; }
    int testPolyBars() const { auto* v = dynamic_cast<ui::FmView*>(machineView.get()); return v ? v->testPolyBars() : -1; }
    ui::FmView* testFmView() { return dynamic_cast<ui::FmView*>(machineView.get()); }
    int testWaveBars() const { auto* v = dynamic_cast<ui::FmView*>(machineView.get()); return v ? v->testWaveBars() : -1; }
    bool testArpPoly() { setKnobPage(10); return arpPanel && arpPanel->poly; }
    void testSlicesToSteps(int t) { slicesToSteps(t); }
    void testSlice(bool on, bool sync, int mode = 0) { if (auto* v = dynamic_cast<ui::SampleView*>(machineView.get())) v->testSlice(on, sync, mode); timerCallback(); }
    ui::SampleView* testSampleView() { return dynamic_cast<ui::SampleView*>(machineView.get()); }
    bool testClearSample() { auto* v = dynamic_cast<ui::SampleView*>(machineView.get()); const bool ok = v && v->testClear(); timerCallback(); return ok; }
    ui::LfoPanel* testLfoPanel() { return lfoPanel.get(); }
    ui::ArpPanel* testArpPanel() { return arpPanel.get(); }
    // drag the LFO tab onto the knob at this index on the current page
    bool testDropLfo(int knob) {
        if (knob < 0 || knob >= int(knobs.size())) return false;
        const auto screen = knobs[size_t(knob)]->getScreenBounds().getCentre();
        lfoDragMove(screen); lfoDragEnd(screen); timerCallback(); return true;
    }
    float testModRing(int knob) const { return float(knobs[size_t(knob)]->slider.getProperties().getWithDefault("modDepth", 0.f)); }
    bool testKnobHasChips(int knob) const { return knob < int(knobs.size()) && knobs[size_t(knob)]->chips != nullptr; }
    bool testHasKnobLabel(const juce::String& t) const { for (const auto& k : knobs) if (k->label.getText() == t) return true; return false; }
    void testResampleView(bool show) { if (auto* v = dynamic_cast<ui::SampleView*>(machineView.get())) v->testResample(show); timerCallback(); }
    void testDragOverPad(int t, const juce::String& file) {
        const auto c = pads[size_t(t)]->getBounds().getCentre();
        fileDragMove(juce::StringArray(file), juce::roundToInt(float(c.x) * uiScale), juce::roundToInt(float(c.y) * uiScale));
    }
#endif

private:
    void timerCallback() override;

    // selection and refresh
    void selectTrack(int t);
    // machines
    std::array<std::unique_ptr<juce::TextButton>, 5> machineButtons;   // Analog, FM, Sample, and on the kick and snare Tri and Bridge
    juce::ComboBox machineBox;   // utility tracks: a menu of every machine
    int machineBoxTrack = -1;
    std::unique_ptr<ui::MachineViewBase> machineView;
    int shownMachine = -1;
    int currentMachine() const;
    void setMachine(int m, int track = -1, bool fresh = false);
    void switchBassModel(int track);   // the Bass: Ladder <-> OTA, keeping the shared knobs
    void slicesToSteps(int track);   // fresh: start from the machine's defaults
    void loadSample(int track, const juce::File& file);
    int padAt(int x, int y) const;
    void rebuildMachineView();
    juce::Rectangle<int> machineViewArea;
    void setSelection(std::vector<int> steps);
    void rebuildKnobs();
    void refreshPatternControls();
    void refreshTrackControls();
    void refreshStepEditor();

    // pattern data helpers
    int currentPattern() const { return proc.sequencer().current.load(); }
    const seq::Pattern& pattern() const { return proc.sequencer().state().patterns[currentPattern()]; }
    const seq::Track& track() const { return pattern().tracks[selectedTrack]; }
    // Pattern changes, all undoable. merge: a drag becomes one undo step.
    void editTrack(const std::function<void(seq::Track&)>& fn, const juce::String& name = "Edit track", bool merge = false);
    void editPattern(const std::function<void(seq::Pattern&)>& fn, const juce::String& name = "Edit pattern", bool merge = false);
    void editSelected(const std::function<void(seq::Step&)>& fn, const juce::String& name = "Edit step");
    void doUndo(bool redo);
    void refreshAfterUndo();
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" };
    juce::TextButton browserButton { "Sounds & Kits" };
    std::unique_ptr<ui::PresetBrowser> browser;   // made in the constructor (it needs proc)
    void showBrowser(bool show);
    // Generate and Song panels: open over the knob panel, one panel at a time
    juce::TextButton generateButton { "Generate" }, songButton { "Song" };
    std::unique_ptr<ui::GeneratePanel> generator;
    std::unique_ptr<ui::SongPanel> songPanel;
    void showGenerator(bool show);
    void showSong(bool show);
    // v0.19: Grid, Perform, and MIDI out
    juce::TextButton gridButton { "Grid" }, performButton { "Perform" }, mixerButton { "Mixer" };
    std::unique_ptr<ui::MixerPanel> mixerPanel;   // v0.26: over the pads and steps; the kit's pages show under it
    juce::Rectangle<int> mixerArea;
    int lastTrackPage = 0, lastKitPage = 4;   // the page each side of the mixer was on (4: Reverb)
    bool mixerOpen() const { return mixerPanel && mixerPanel->isVisible(); }
    void showMixer(bool show);
    juce::Rectangle<int> sendsLabel, chainLabel;   // the kit tabs' group names, while the mixer is open
    std::unique_ptr<ui::GridPanel> gridPanel;
    std::unique_ptr<ui::PerformPanel> performPanel;
    // Notes (v0.28): entering melodies
    std::unique_ptr<ui::KeysPanel> keysPanel;
    juce::TextButton keysButton { "Notes" };
    void showKeys(bool show);
    bool keysOpen() const { return keysPanel && keysPanel->isVisible(); }
    ui::KeysView keysView() const;
    // what a note goes into on this track's machine: 1 the Note knob (Bass, FM Synth), 2 Tune (Sample), 0 nothing
    int noteTarget() const;
    int stepNote(const seq::Step& s) const;   // the note a trig plays (-1: none)
    std::vector<int> stepNotes(const seq::Step& s) const;   // every note it plays: its own and its chord's (v0.29)
    bool chordTrack() const;                  // the track's machine plays chords (the FM Synth)
    void writeNote(int step, int note, float vel, bool tie, const juce::String& name, bool merge = false);
    void writeChord(int step, std::vector<int> notes, float vel, bool tie, const juce::String& name, bool merge = false);
    void addNote(int step, int note, float vel, const juce::String& name, bool merge = false);
    void removeNote(int step, int note);
    void enterNote(int note, float vel, float livePos, bool add = false);   // a key to write, by the Notes panel's mode
    void enterNoteUp(int note, float livePos = -1000.f);
    // Live record (v0.39): how long the keys were held goes on the step as its Hold (Poly and Wave),
    // with tied trigs every 16 steps for anything longer
    int liveStep = -1, liveTrack = -1;
    float liveStartPos = 0.f;
    void writeHeldLength(int step, float steps);
    std::vector<int> entryHeld, lastChord;    // keys down for entering (a chord), and the last chord entered (for Tie)
    int chordStep = -1;                       // the step a chord being played is going on
    void uiKey(int note, bool down);                    // a key from the panel or the computer's keyboard
    void moveCursor(int step);
    int heldStep = -1, laneTarget = -1, recCursor = 0, lastEntered = -1, previewNote = -1, previewTicks = 0;
    std::array<int, 20> qwertyNote {};                   // the note each held computer key is playing (-1: up)
    bool keyStateChanged(bool isKeyDown) override;
    std::unique_ptr<ui::MidiDragButton> midiButton;
    std::unique_ptr<ui::BounceButton> bounceButton;
    void showGrid(bool show);
    void showPerform(bool show);
    void closePanels(juce::Component* except = nullptr);
    bool shownSongMode = false;
    bool keyPressed(const juce::KeyPress&) override;
    void mouseDown(const juce::MouseEvent&) override;
    ui::StepView stepView(int column) const;

    void setupBar(juce::Slider& s, double lo, double hi, double step, std::function<juce::String(double)> text);

    DrumSynthProcessor& proc;
    ui::LookAndFeel lnf;

    // transport and pattern row
    juce::TextButton playButton { "Play" }, fillButton { "Fill" };
    juce::Slider tempoBar, swingBar, patternLengthBar;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> tempoAttachment;
    std::array<std::unique_ptr<juce::TextButton>, seq::NumPatterns> patternButtons;
    juce::TextButton copyButton { "Copy" }, pasteButton { "Paste" }, clearPatternButton { "Clear" };

    // pads
    std::vector<std::unique_ptr<ui::Pad>> pads;
    std::vector<uint32_t> lastHits;
    ui::Knob master { "Master" };
    std::vector<std::unique_ptr<juce::TextButton>> muteButtons, soloButtons;
    void refreshTrackStates();
    std::array<uint8_t, seq::MaxTracks> shownMutes {};   // last mute/solo state drawn
    juce::Slider accentBar;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> accentAttachment;
    juce::TextButton accentButton { "Accent" }, newUnitButton { "Swap Unit" };

    // display and meters
    ui::Display display;
    ui::LedMeters meters;
    struct WatchedParam { juce::RangedAudioParameter* p; juce::String group, name; float last; int slot = -1, index = -1; };
    std::vector<WatchedParam> watched;
    juce::String shownGroup, shownName, shownValue;
    float shownGraph = -1.f;   // >= 0: draw a time knob's envelope in dots (value 0..1)
    void showValue(const juce::String& group, const juce::String& name, const juce::String& value);
    void updateDisplay();
    std::array<float, 16> stepGlow {};
    int lastPlayhead = -1;
    float ledBright = 1.f;

    // track row
    juce::Slider trackLengthBar;
    juce::ComboBox scaleBox;
    std::array<std::unique_ptr<juce::TextButton>, 4> pageButtons;
    juce::TextButton followButton { "Follow" }, clearTrackButton { "Clear Track" };
    // 16 steps at a time (v0.34): copy the page shown, paste onto it, or copy it onto the next 16
    juce::TextButton copyStepsButton, pasteStepsButton, nextStepsButton;
    void copySteps();
    void pasteSteps(int toPage, const juce::String& name);
    void copyStepsToNext();
    void refreshStepCopyButtons();
    juce::Rectangle<int> stepHintRow;   // the hint beside them

    // steps
    std::array<std::unique_ptr<ui::StepButton>, 16> stepButtons;

    // trig editor
    juce::Slider velBar, microBar, retrigLenBar, fadeBar;
    juce::ComboBox condBox, rateBox;
    juce::TextButton retrigButton { "Retrig" }, clearLocksButton { "Clear Locks" }, doneButton { "Done" };

    // knob pages: 0 Sound, 1 Filter & FX (per sound, lockable); 2-5 shared effects
    // PageArp (v0.20) comes last so saved page numbers keep their meaning; its tab sits after LFO
    enum KnobPage { PageSound, PageFx, PageLfo, PageDelay, PageReverb, PageGated, PageChorus, PageDynamics, PageTape, PageCircuit, PageArp, PageLimiter,
                    PageEq, PageMasterEq,   // v0.26: the track's EQ and the master EQ (added last, so saved page numbers keep their meaning)
                    NumPages };   // (Limiter, v0.24: after Arp, so saved page numbers keep their meaning)
    std::array<std::unique_ptr<juce::TextButton>, NumPages> pageTabs;
    int knobPage = PageSound;
    int shownMidiKeys = 0; juce::uint32 midiShownAt = 0;   // the display's MIDI IN (v0.39)
    juce::String midiWhere() const { return proc.midiOmniOn() ? juce::String("any MIDI channel") : "MIDI channel " + juce::String(DrumSynthProcessor::channelForSlot(selectedTrack)); }
    int lfoShown = 0;   // which LFO the LFO page shows (v0.38); its tab drops that one onto a knob
    void setKnobPage(int p);
    static bool isKitPage(int p) { return p >= PageDelay && p != PageArp && p != PageEq; }
    bool sharedPage() const { return isKitPage(knobPage); }
    std::unique_ptr<ui::EqCurve> eqCurve;   // under the knobs on both EQ pages
    float shownLimGr = 0.f;   // the Limiter page's meter
    // the Limiter page's history: the last 5 s at the timer's 30 Hz (level in, reduction, short-term loudness)
    static constexpr int kHist = 150;
    std::array<float, kHist> histIn {}, histGr {}, histSt {};
    int histPos = 0;
    juce::TextButton loudResetButton { "Reset" };
    std::array<juce::TextButton, 3> targetButtons;
    void paintLimiterMeter(juce::Graphics& g);
public:

    bool testResetHit() { return getComponentAt(loudResetButton.getBounds().getCentre()) == &loudResetButton; }
    void testPressReset() { loudResetButton.onClick(); }
    bool testHistoryClear() const { for (float v : histSt) if (v > -100.f) return false; for (float v : histGr) if (v < 0.f) return false; return true; }
    bool testLimiterMeterShowing() const { return loudResetButton.isVisible() && targetButtons[0].isVisible(); }
    float testShownLimGr() const { return shownLimGr; }
private:
    bool arpAvailable() const;   // the selected track is on a keyboard machine
    void renameTrack(int t);
    juce::String shownTrackName;

    // knobs on the current page (base values, or parameter locks while steps are selected)
    std::vector<std::unique_ptr<ui::Knob>> knobs;
    std::vector<bool> knobBreaks;      // draw a divider before this knob
    // v0.22: the LFO and arp pages draw their own controls
    std::unique_ptr<ui::LfoPanel> lfoPanel;
    std::unique_ptr<ui::ArpPanel> arpPanel;
    juce::Label dragChip;              // follows the mouse while the LFO tab is dragged
    ui::Knob* dropTarget = nullptr;
    void lfoDragMove(juce::Point<int> screen);
    void lfoDragEnd(juce::Point<int> screen);
    ui::Knob* lfoTargetAt(juce::Point<int> screen) const;
    bool lfoAssignable(int paramIndex) const;
    void setLfoParam(int which, float real);   // the base value, or a lock on the selected steps
    float lfoParam(int which) const;
    void updateModRings();
    void updateFxLabels();
    std::vector<int> dividers;
    juce::Rectangle<int> meterArea, unitArea;

    int selectedTrack = 0, page = 0, shownPattern = -1, blink = 0;
    bool fillDown = false;
    std::vector<int> selection;   // selected steps (0..63) on the selected track
    juce::Rectangle<int> knobArea, trigRow, trackRow;
    // The window is resizable: everything is laid out at the design size and
    // drawn scaled, so the layout never reflows.
    float uiScale = 1.f;
    // repaint a rectangle given in layout units (paint draws everything scaled by uiScale)
    void repaintLayout(juce::Rectangle<int> r) {
        lastLayoutRepaint = (r.toFloat() * uiScale).getSmallestIntegerContainer().expanded(2);
        repaint(lastLayoutRepaint);
    }
    juce::Rectangle<int> lastLayoutRepaint;
    int tabSplit = 0;
    void applyScale();
    juce::TooltipWindow tooltips { this, 700 };
    // the menu: skin (saved for every project on this computer) and window size
    juce::TextButton menuButton { "Menu" };
    juce::Label projectLabel;          // the project's name, with * when it has changed
    bool shownChanged = false;
    void refreshProjectName();
    void afterProjectChange();         // New or Open: everything shown is different
    void showMenu();
    void setSkin(int s);
    void restyle(juce::Component& c);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumSynthEditor)
};

// The sounds and kits browser, and the knob component.

#include "PluginEditor.h"
#include "AppInfo.h"
#include "BinaryData.h"

using namespace ui;

// ---- preset browser ----------------------------------------------------------
PresetBrowser::PresetBrowser(DrumSynthProcessor& p) : proc(p)
{
    for (auto* b : { &soundsTab, &kitsTab, &saveButton, &deleteButton, &folderButton, &closeButton }) addAndMakeVisible(*b);
    soundsTab.onClick = [this] { showKits(false); };
    kitsTab.onClick = [this] { showKits(true); };
    saveButton.onClick = [this] { save(); };
    deleteButton.onClick = [this] { remove(); };
    setRole(deleteButton, Role::Danger);
    folderButton.onClick = [this] {
        const auto dir = kits ? presets::kitsFolder() : presets::soundsFolder(slot);
        dir.createDirectory();
        dir.revealToUser();
    };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    setRole(closeButton, Role::Close);
    saveButton.setTooltip("Save with the name on the left. Replaces a preset with the same name.");
    deleteButton.setTooltip("Move the selected preset to the bin");
    folderButton.setTooltip("Open the presets folder");
    nameBox.setTextToShowWhenEmpty("Name", Colours::dim);
    nameBox.setFont(uiFont(14.f));
    nameBox.onReturnKey = [this] { save(); };
    addAndMakeVisible(nameBox);
    list.setRowHeight(24);
    list.setColour(juce::ListBox::backgroundColourId, Colours::well);
    list.setOutlineThickness(0);
    addAndMakeVisible(list);
}

void PresetBrowser::setSlot(int s) { slot = s; refresh(); }
void PresetBrowser::showKits(bool k) { kits = k; status.clear(); refresh(); }

void PresetBrowser::refresh()
{
    entries = kits ? presets::listKits() : presets::listSounds(slot);
    const auto name = juce::String(drums::kitSlots()[size_t(slot)].name);
    soundsTab.setButtonText(name + " sounds");
    auto style = [](juce::TextButton& b, bool on) {
        b.setColour(juce::TextButton::buttonColourId, on ? Colours::accent : Colours::padBg);
        b.setColour(juce::TextButton::textColourOffId, on ? Colours::onAccent : Colours::text);
    };
    style(soundsTab, !kits); style(kitsTab, kits);
    list.setColour(juce::ListBox::backgroundColourId, Colours::well);
    list.updateContent();
    list.deselectAllRows();
    for (size_t i = 0; i < entries.size(); ++i)
        if (entries[i].name == loadedName) list.selectRow(int(i), true, true);
    repaint();
}

void PresetBrowser::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour(Colours::panel); g.fillRoundedRectangle(b, 10.f);
    g.setColour(Colours::accent.withAlpha(0.6f)); g.drawRoundedRectangle(b.reduced(0.5f), 10.f, 1.2f);
    g.setColour(Colours::text); g.setFont(uiFont(16.f, true));
    g.drawText("Sounds & Kits", 14, 10, 200, 22, juce::Justification::centredLeft);
    g.setColour(Colours::dim); g.setFont(uiFont(12.f));
    const auto help = kits ? juce::String("A kit is all fifteen sounds plus the delay, both reverbs, chorus and compressor. Click one to load it. Undo goes back.")
                           : juce::String("Click a sound to load it onto the ") + juce::String(drums::kitSlots()[size_t(slot)].name)
                             + ". Undo goes back. Sample sounds load onto any track.";
    g.drawText(help, 14, 34, getWidth() - 28, 16, juce::Justification::centredLeft);
    auto side = getLocalBounds().reduced(14).withTrimmedTop(52);
    side = side.removeFromRight(260);
    g.setColour(Colours::text); g.setFont(uiFont(12.f, true));
    g.drawText(kits ? "Save this kit as" : "Save this sound as", side.getX(), side.getY(), side.getWidth(), 16, juce::Justification::centredLeft);
    g.setColour(status.startsWith("Can't") ? Colours::accent : Colours::dim); g.setFont(uiFont(12.f));
    g.drawFittedText(status, side.getX(), side.getY() + 96, side.getWidth(), 34, juce::Justification::topLeft, 2);
    g.setColour(Colours::dim); g.setFont(uiFont(11.f));
    g.drawFittedText("Kept in Documents/" + app::folderName, side.getX(), side.getBottom() - 16, side.getWidth(), 16, juce::Justification::bottomLeft, 1);
}

void PresetBrowser::resized()
{
    auto r = getLocalBounds().reduced(14);
    auto top = r.removeFromTop(24);
    closeButton.setBounds(top.removeFromRight(64));
    top.removeFromRight(12);
    kitsTab.setBounds(top.removeFromRight(64)); top.removeFromRight(4);
    soundsTab.setBounds(top.removeFromRight(150));
    r.removeFromTop(28);
    auto side = r.removeFromRight(260);
    r.removeFromRight(14);
    list.setBounds(r);
    side.removeFromTop(20);
    auto row = side.removeFromTop(26);
    saveButton.setBounds(row.removeFromRight(60)); row.removeFromRight(6);
    nameBox.setBounds(row);
    side.removeFromTop(10);
    auto row2 = side.removeFromTop(26);
    deleteButton.setBounds(row2.removeFromLeft(70)); row2.removeFromLeft(6);
    folderButton.setBounds(row2.removeFromLeft(100));
}

void PresetBrowser::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (row < 0 || row >= int(entries.size())) return;
    const auto& e = entries[size_t(row)];
    if (selected) { g.setColour(Colours::accent.withAlpha(0.25f)); g.fillRect(0, 0, w, h); }
    g.setColour(Colours::text); g.setFont(uiFont(14.f));
    g.drawText(e.name, 10, 0, w - 120, h, juce::Justification::centredLeft, true);
    g.setColour(Colours::dim); g.setFont(uiFont(11.f));
    g.drawText(e.factory >= 0 ? "Factory" : (e.sample ? "Sample" : ""), w - 110, 0, 100, h, juce::Justification::centredRight);
}

void PresetBrowser::listBoxItemClicked(int row, const juce::MouseEvent&) { load(row); }

void PresetBrowser::load(int row)
{
    if (row < 0 || row >= int(entries.size())) return;
    const auto& e = entries[size_t(row)];
    std::unique_ptr<juce::XmlElement> x = e.factory >= 0 ? presets::factoryKit(proc, e.factory) : juce::parseXML(e.file);
    if (x == nullptr) { status = "Can't read " + e.name + "."; repaint(); return; }
    if (kits) {
        presets::loadKit(proc, *x);
        status = "Loaded the " + e.name + " kit.";
    } else if (presets::loadSound(proc, slot, *x)) {
        proc.audition(slot, 0.85f);
        status = "Loaded " + e.name + ".";
    } else {
        status = "Can't load " + e.name + " here: it's a sound for another drum.";
    }
    loadedName = e.name;
    nameBox.setText(e.factory >= 0 ? juce::String() : e.name, false);
    if (onLoaded) onLoaded();
    repaint();
}

void PresetBrowser::save()
{
    const auto name = nameBox.getText().trim();
    if (demo::on) { status = "Saving is switched off in the demo."; repaint(); demo::tell("Saving"); return; }
    if (name.isEmpty()) { status = "Can't save without a name: type one first."; repaint(); return; }
    const auto f = kits ? presets::saveKit(proc, name) : presets::saveSound(proc, slot, name);
    status = f.existsAsFile() ? "Saved " + presets::safeName(name) + "." : "Can't save to " + f.getParentDirectory().getFullPathName() + ".";
    loadedName = presets::safeName(name);
    refresh();
}

void PresetBrowser::remove()
{
    const int row = list.getSelectedRow();
    if (row < 0 || row >= int(entries.size()) || entries[size_t(row)].factory >= 0) {
        status = "Select one of your own presets to delete."; repaint(); return;
    }
    const auto e = entries[size_t(row)];
    e.file.moveToTrash();
    status = "Moved " + e.name + " to the bin.";
    loadedName.clear();
    refresh();
}

Knob::Knob(const juce::String& text)
{
    label.setText(text, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setFont(uiFont(12.f, true));
    label.setColour(juce::Label::textColourId, Colours::text);
    slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    slider.setColour(juce::Slider::textBoxTextColourId, Colours::text.withAlpha(0.85f));
    slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 72, 16);
    slider.setMouseDragSensitivity(220);
    slider.setTooltip("Drag up or down. Double-click to reset. Click the value to type one.");
    addAndMakeVisible(label);
    addAndMakeVisible(slider);
}

void Knob::resized()
{
    auto b = getLocalBounds();
    label.setBounds(b.removeFromTop(16));
    slider.setBounds(b);
    if (chips) chips->setBounds(b.withTrimmedTop(2));
}


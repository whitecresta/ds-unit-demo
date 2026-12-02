#include "Projects.h"
#include "AppInfo.h"
#include "PluginEditor.h"

namespace projects {
namespace {

std::unique_ptr<juce::FileChooser> chooser;   // kept alive while it is open

void addRecent(const juce::File& f)
{
    auto& s = DrumSynthEditor::settings();
    juce::StringArray list;
    list.addTokens(s.getValue("recentProjects"), "\n", {});
    list.removeString(f.getFullPathName());
    list.insert(0, f.getFullPathName());
    list.removeEmptyStrings();
    while (list.size() > 8) list.remove(list.size() - 1);
    s.setValue("recentProjects", list.joinIntoString("\n"));
    s.saveIfNeeded();
}

void failed(const juce::String& title, const juce::File& f)
{
    juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::WarningIcon, title, f.getFullPathName()), nullptr);
}

juce::File startFolder(DrumSynthProcessor& p)
{
    if (p.projectFile() != juce::File()) return p.projectFile().getParentDirectory();
    auto dir = app::projectsFolder();
    dir.createDirectory();
    return dir;
}

} // namespace

void askToSave(DrumSynthProcessor& p, std::function<void()> next, std::function<void()> cancelled)
{
    if (demo::on || !p.projectChanged()) { if (next) next(); return; }   // (the demo has nothing to save to)
    auto opts = juce::MessageBoxOptions::makeOptionsYesNoCancel(juce::MessageBoxIconType::QuestionIcon,
        "Save changes?", "Save the changes to " + p.projectName() + " first?", "Save", "Don't save", "Cancel");
    juce::AlertWindow::showAsync(opts, [&p, next, cancelled](int r) {
        if (r == 1) save(p, [next, cancelled](bool saved) { if (saved) { if (next) next(); } else if (cancelled) cancelled(); });
        else if (r == 2) { if (next) next(); }
        else if (cancelled) cancelled();
    });
}

void newProject(DrumSynthProcessor& p, std::function<void()> done)
{
    askToSave(p, [&p, done] { p.newProject(); if (done) done(); });
}

void openFile(DrumSynthProcessor& p, const juce::File& f, std::function<void()> done)
{
    askToSave(p, [&p, f, done] {
        if (!p.loadProject(f)) { failed("Couldn't open this project", f); return; }
        addRecent(f);
        if (done) done();
    });
}

void open(DrumSynthProcessor& p, std::function<void()> done)
{
    askToSave(p, [&p, done] {
        chooser = std::make_unique<juce::FileChooser>("Open project", startFolder(p), "*" + app::projectExtension);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [&p, done](const juce::FileChooser& fc) {
                const auto f = fc.getResult();
                if (f == juce::File()) return;
                if (!p.loadProject(f)) { failed("Couldn't open this project", f); return; }
                addRecent(f);
                if (done) done();
            });
    });
}

void saveAs(DrumSynthProcessor& p, std::function<void(bool)> done)
{
    if (demo::on) { demo::tell("Saving"); if (done) done(false); return; }
    const auto suggested = p.projectFile() != juce::File() ? p.projectFile()
                                                           : startFolder(p).getNonexistentChildFile("Untitled", app::projectExtension, false);
    chooser = std::make_unique<juce::FileChooser>("Save project", suggested, "*" + app::projectExtension);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::warnAboutOverwriting,
        [&p, done](const juce::FileChooser& fc) {
            auto f = fc.getResult();
            if (f == juce::File()) { if (done) done(false); return; }
            if (!f.hasFileExtension(app::projectExtension)) f = f.withFileExtension(app::projectExtension);
            const bool ok = p.saveProject(f);
            if (ok) addRecent(f); else failed("Couldn't save the project", f);
            if (done) done(ok);
        });
}

void save(DrumSynthProcessor& p, std::function<void(bool)> done)
{
    if (demo::on) { demo::tell("Saving"); if (done) done(false); return; }
    if (p.projectFile() == juce::File()) { saveAs(p, done); return; }
    const auto f = p.projectFile();
    const bool ok = p.saveProject(f);
    if (ok) addRecent(f); else failed("Couldn't save the project", f);
    if (done) done(ok);
}

juce::Array<juce::File> recent()
{
    juce::StringArray list;
    list.addTokens(DrumSynthEditor::settings().getValue("recentProjects"), "\n", {});
    juce::Array<juce::File> out;
    for (const auto& path : list)
        if (juce::File::isAbsolutePath(path) && juce::File(path).existsAsFile()) out.add(juce::File(path));
    return out;
}

void clearRecent()
{
    DrumSynthEditor::settings().removeValue("recentProjects");
    DrumSynthEditor::settings().saveIfNeeded();
}

} // namespace projects

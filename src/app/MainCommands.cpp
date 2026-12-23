#include "app/MainComponent.h"

// Commands and menus. The score editor adds its own commands, see EditorCommands.
namespace toanjam
{

void MainComponent::getAllCommands(juce::Array<juce::CommandID>& commands)
{
    commands.addArray({ fileNew, fileOpen, fileSave, fileSaveAs, fileExport, fileMixDown, filePrint, fileLibrary,
                        editUndo, editRedo, viewEditor, viewMeasure, viewReader, viewSheet, view3D, viewHighwayOptions, viewToggleDock, viewFullScreen,
                        transportPlay, transportStop, transportToStart, transportToEnd, transportBack, transportForward,
                        transportLoop, transportLoopStart, transportLoopEnd, transportMetronome, transportCountIn,
                        transportSlower, transportFaster, transportTrainer, transportRecord,
                        trackNext, trackPrevious, trackGhost, toolsTuner, toolsScales, toolsChords, optionsPreferences });
}

void MainComponent::getCommandInfo(juce::CommandID command, juce::ApplicationCommandInfo& info)
{
    using Key = juce::KeyPress;
    constexpr auto ctrl = juce::ModifierKeys::commandModifier;
    constexpr auto shift = juce::ModifierKeys::shiftModifier;
    const auto set = [&info](const char* name, const char* category, int key = 0, int modifiers = 0, bool ticked = false)
    {
        info.setInfo(name, name, category, 0);
        if (key != 0)
            info.addDefaultKeypress(key, juce::ModifierKeys(modifiers));
        info.setTicked(ticked);
    };

    switch (command)
    {
        case fileNew: set("New", "File", 'n', ctrl); break;
        case fileOpen: set("Open...", "File", 'o', ctrl); break;
        case fileSave: set("Save", "File", 's', ctrl); break;
        case fileSaveAs: set("Save as...", "File", 's', ctrl | shift); break;
        case fileExport: set("Export tab...", "File", 'e', ctrl); break;
        case fileMixDown: set("Export audio...", "File", 'e', ctrl | shift); break;
        case filePrint: set("Print track", "File", 'p', ctrl); break;
        case fileLibrary: set("Song library", "File", 'l', ctrl, libraryView_.isVisible()); break;
        case editUndo:
            set("Undo", "Edit", 'z', ctrl);
            info.setActive(document_.undoName().isNotEmpty());
            break;
        case editRedo:
            set("Redo", "Edit", 'y', ctrl);
            info.addDefaultKeypress('z', juce::ModifierKeys(ctrl | shift));
            info.setActive(document_.redoName().isNotEmpty());
            break;
        case viewEditor: set("Edit", "View", Key::F1Key, 0, viewMode_ == ViewMode::edit); break;
        case viewReader: set("Read", "View", Key::F2Key, 0, viewMode_ == ViewMode::read); break;
        case viewMeasure: set("Measure", "View", Key::F10Key, 0, viewMode_ == ViewMode::measure); break;
        case viewSheet: set("Tabs and chords", "View", Key::F9Key, 0, viewMode_ == ViewMode::sheet); break;
        case view3D: set("3D highway", "View", Key::F3Key, 0, viewMode_ == ViewMode::highway); break;
        case viewHighwayOptions:
            set("3D options", "View", Key::F4Key);
            info.setActive(viewMode_ == ViewMode::highway);
            break;
        case viewToggleDock:
            set("Bottom panel", "View", 'b', ctrl, dock_.isOpen());
            info.setActive(dock_.numPages() > 0);
            break;
        case viewFullScreen: set("Full screen", "View", Key::F11Key); break;
        case transportPlay: set("Play / pause", "Transport", Key::spaceKey); break;
        case transportStop: set("Stop", "Transport", Key::escapeKey); break;
        case transportToStart: set("To start", "Transport", Key::homeKey, ctrl); break;
        case transportToEnd: set("To end", "Transport", Key::endKey, ctrl); break;
        case transportBack: set("Back one bar", "Transport", ',', 0); break;
        case transportForward: set("Forward one bar", "Transport", '.', 0); break;
        case transportLoop: set("Loop", "Transport", 'l', shift, transport_.getLoopRegion().enabled); break;
        case transportLoopStart: set("Set loop start", "Transport", '[', 0); break;
        case transportLoopEnd: set("Set loop end", "Transport", ']', 0); break;
        case transportMetronome: set("Metronome", "Transport", 'm', shift, transport_.isMetronomeEnabled()); break;
        case transportCountIn: set("Count in", "Transport", 'c', shift, transport_.getCountInMeasures() > 0); break;
        case transportSlower: set("Slower", "Transport", Key::downKey, ctrl); break;
        case transportFaster: set("Faster", "Transport", Key::upKey, ctrl); break;
        case transportTrainer: set("Speed trainer", "Transport", Key::F6Key, ctrl, isToolShowing(command)); break;
        case transportRecord: set("Record", "Transport", 'r', ctrl, recording_.isActive()); break;
        case toolsTuner: set("Tuner", "Tools", Key::F5Key, 0, isToolShowing(command)); break;
        case toolsScales: set("Scales", "Tools", Key::F7Key, 0, isToolShowing(command)); break;
        case toolsChords: set("Chords", "Tools", Key::F8Key, 0, isToolShowing(command)); break;
        case trackNext: set("Next track", "Track", Key::pageDownKey, ctrl); break;
        case trackPrevious: set("Previous track", "Track", Key::pageUpKey, ctrl); break;
        case trackGhost:
            set("Show the other guitar faintly", "Track", 'g', shift, highway_.isGhostNotesVisible());
            info.setActive(document_.song()->ghostPartnerIndex(document_.activeTrackIndex()).has_value());
            break;
        case optionsPreferences: set("Preferences", "Options", ',', ctrl, isToolShowing(command)); break;
        default: break;
    }
}

bool MainComponent::perform(const InvocationInfo& info)
{
    switch (info.commandID)
    {
        case fileNew: files_.newSong(); break;
        case fileOpen: files_.chooseAndOpen(); break;
        case fileSave: files_.save(); break;
        case fileSaveAs: files_.saveAs(); break;
        case fileExport: files_.chooseAndExport(); break;
        case fileMixDown: files_.chooseAndMixDown(); break;
        case filePrint: files_.print(); break;
        case fileLibrary: showLibrary(!libraryView_.isVisible()); break;
        case editUndo: document_.undo(); break;
        case editRedo: document_.redo(); break;
        case viewEditor: setViewMode(ViewMode::edit); break;
        case viewReader: setViewMode(ViewMode::read); break;
        case viewMeasure: setViewMode(ViewMode::measure); break;
        case viewSheet: setViewMode(ViewMode::sheet); break;
        case view3D: setViewMode(ViewMode::highway); break;
        case viewHighwayOptions: showHighwayOptions(); break;
        case viewToggleDock: dock_.setOpen(!dock_.isOpen()); break;
        case viewFullScreen:
            if (auto* window = findParentComponentOfClass<juce::ResizableWindow>())
                window->setFullScreen(!window->isFullScreen());
            break;
        case transportPlay: transport_.togglePlayPause(); break;
        case transportStop: transport_.stop(); break;
        case transportToStart: transport_.seek(0.0); break;
        case transportToEnd: transport_.seek(transport_.getDurationSec()); break;
        case transportBack: seekByMeasures(-1); break;
        case transportForward: seekByMeasures(1); break;
        case transportLoop:
        {
            auto loop = transport_.getLoopRegion();
            if (loop.endSec <= loop.startSec)
                loop.endSec = transport_.getDurationSec();
            transport_.setLoopRegion(loop.startSec, loop.endSec, !loop.enabled);
            break;
        }
        case transportLoopStart: setLoopEdge(true); break;
        case transportLoopEnd: setLoopEdge(false); break;
        case transportMetronome: transport_.setMetronomeEnabled(!transport_.isMetronomeEnabled()); break;
        case transportCountIn: transport_.setCountInMeasures(transport_.getCountInMeasures() > 0 ? 0 : 1); break;
        case transportSlower: transportBar_.nudgeRate(-1); break;
        case transportFaster: transportBar_.nudgeRate(1); break;
        case transportRecord:
            if (const auto error = recording_.toggle(juce::String::fromUTF8(document_.song()->title.c_str())); error.isNotEmpty())
                showError("Recording", error);
            break;
        case transportTrainer:
        case toolsTuner:
        case toolsScales:
        case optionsPreferences:
        case toolsChords: toggleTool(info.commandID); break;
        case trackNext: stepTrack(1); break;
        case trackPrevious: stepTrack(-1); break;
        case trackGhost: highway_.setGhostNotesVisible(!highway_.isGhostNotesVisible()); break;
        default: return false;
    }
    commands_.commandStatusChanged();
    return true;
}

juce::StringArray MainComponent::getMenuBarNames()
{
    return { "File", "Edit", "View", "Track", "Measure", "Beat", "Note", "Label", "Transport", "Tools", "Options" };
}

juce::PopupMenu MainComponent::getMenuForIndex(int, const juce::String& name)
{
    juce::PopupMenu menu;
    const auto add = [&](std::initializer_list<int> ids)
    {
        for (const auto id : ids)
        {
            if (id == 0)
                menu.addSeparator();
            else
                menu.addCommandItem(&commands_, id);
        }
    };
    const auto addEditorMenu = [&](CommandMenu which)
    {
        const auto items = editor_.commands().menu(which, &commands_);
        for (juce::PopupMenu::MenuItemIterator item(items); item.next();)
            menu.addItem(item.getItem());
    };

    if (name == "File")
    {
        add({ fileNew, fileOpen });
        juce::PopupMenu recent;
        for (const auto& file : settings_.recentFiles())
            recent.addItem(file.getFileNameWithoutExtension(), file.existsAsFile(), false, [this, file] { openFile(file); });
        recent.addSeparator();
        recent.addItem("Clear list", [this] { settings_.clearRecentFiles(); });
        menu.addSubMenu("Open recent", recent, !settings_.recentFiles().isEmpty());
        add({ fileLibrary, 0, fileSave, fileSaveAs, 0, fileExport, fileMixDown, filePrint, 0 });
        menu.addItem("Quit", [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); });
    }
    else if (name == "Edit")
    {
        const auto item = [&](const char* verb, const juce::String& what, juce::CommandID id)
        {
            menu.addCommandItem(&commands_, id, what.isEmpty() ? juce::String(verb) : verb + (" " + what.toLowerCase()));
        };
        item("Undo", document_.undoName(), editUndo);
        item("Redo", document_.redoName(), editRedo);
        menu.addSeparator();
        addEditorMenu(CommandMenu::edit);
        menu.addSubMenu("Move", editor_.commands().menu(CommandMenu::navigate, &commands_));
    }
    else if (name == "Measure")
        addEditorMenu(CommandMenu::measure);
    else if (name == "Beat")
        addEditorMenu(CommandMenu::beat);
    else if (name == "Note")
        addEditorMenu(CommandMenu::note);
    else if (name == "Label")
        addEditorMenu(CommandMenu::label);
    else if (name == "View")
    {
        add({ viewEditor, viewMeasure, viewReader, viewSheet, view3D, viewHighwayOptions, 0, viewToggleDock, viewFullScreen });
    }
    else if (name == "Track")
    {
        const auto song = document_.song();
        for (std::size_t i = 0; i < song->tracks.size(); ++i)
            menu.addItem(juce::CharPointer_UTF8(song->tracks[i].name.c_str()), true, i == document_.activeTrackIndex(),
                         [this, i] { document_.setActiveTrackIndex(i); });
        add({ 0, trackPrevious, trackNext, 0, trackGhost, 0 });
        addEditorMenu(CommandMenu::track);
    }
    else if (name == "Transport")
    {
        add({ transportPlay, transportStop, 0, transportToStart, transportBack, transportForward, transportToEnd, 0,
              transportLoop, transportLoopStart, transportLoopEnd, 0, transportSlower, transportFaster, 0,
              transportTrainer, transportMetronome, transportCountIn, 0, transportRecord });
    }
    else if (name == "Tools")
    {
        add({ toolsTuner, toolsScales, toolsChords });
    }
    else if (name == "Options")
    {
        add({ optionsPreferences });
        menu.addItem("Dark theme", true, theme_.isDark(), [this] { setDarkTheme(!theme_.isDark()); });
    }
    return menu;
}

} // namespace toanjam

#include "app/MainComponent.h"

#include "app/FileAssociation.h"
#include "ingest/CdlcLoader.h"
#include "song/FixtureSong.h"

namespace toanjam
{

namespace
{
constexpr int kHeaderHeight = 52;
constexpr int kTransportHeight = 48;

bool isSongFile(const juce::File& file)
{
    return file.hasFileExtension("psarc");
}

void readLibraryMeta(const juce::File& file, LibraryEntry& entry)
{
    if (!file.hasFileExtension("psarc"))
        return;
    const auto meta = ingest::readCdlcMeta(file);
    entry.title = juce::CharPointer_UTF8(meta.title.c_str());
    entry.artist = juce::CharPointer_UTF8(meta.artist.c_str());
}
} // namespace

MainComponent::MainComponent(AppSettings& settings)
    : settings_(settings)
    , theme_(settings.values().getBoolValue("darkTheme", true))
    , header_(document_, transport_, commands_)
    , transportBar_(transport_, commands_)
    , highway_(transport_)
    , library_(settings.dataFolder().getChildFile("library.xml"), "*.psarc", readLibraryMeta)
    , libraryView_(library_)
{
    setLookAndFeel(&theme_);
    juce::LookAndFeel::setDefaultLookAndFeel(&theme_);

    commands_.registerAllCommandsForTarget(this);
    commands_.setFirstCommandTarget(this);
    if (const auto keys = settings_.values().getXmlValue("keyMappings"))
        commands_.getKeyMappings()->restoreFromXml(*keys);
    addKeyListener(commands_.getKeyMappings());
    setApplicationCommandManagerToWatch(&commands_);
    setWantsKeyboardFocus(true);

    addAndMakeVisible(header_);
    addAndMakeVisible(transportBar_);
    addAndMakeVisible(dock_);
    addAndMakeVisible(highway_);
    addChildComponent(libraryView_);

    dock_.onLayoutChanged = [this] { resized(); };
    dock_.setOpenHeight(settings_.values().getIntValue("dockHeight", 210));

    libraryView_.setFolders(settings_.libraryFolders());
    libraryView_.onOpen = [this](const juce::File& file) { openFile(file); };
    libraryView_.onClose = [this] { showLibrary(false); };
    libraryView_.onFoldersChanged = [this](const juce::StringArray& folders)
    {
        settings_.setLibraryFolders(folders);
        libraryView_.setFolders(folders);
        library_.scan(folders);
    };
    if (!settings_.libraryFolders().isEmpty())
        library_.scan(settings_.libraryFolders());

    ChannelState master;
    master.gain = static_cast<float>(settings_.values().getDoubleValue("masterGain", 0.8));
    transport_.setChannel(ChannelId::master, master);

    document_.addListener(this);
    document_.openSong(makeFixtureSong());
    setViewMode(ViewMode::highway);
    setSize(1280, 800);
    startTimerHz(30);
}

MainComponent::~MainComponent()
{
    ++openRequest_;
    loader_.removeAllJobs(true, 30000);

    auto& values = settings_.values();
    values.setValue("dockHeight", dock_.openHeight());
    values.setValue("masterGain", transport_.getChannel(ChannelId::master).gain);
    if (const auto keys = commands_.getKeyMappings()->createXml(true))
        values.setValue("keyMappings", keys.get());

    document_.removeListener(this);
    setApplicationCommandManagerToWatch(nullptr);
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

// ---------------------------------------------------------------- Opening files

void MainComponent::openFile(const juce::File& file)
{
    whenSafeToClose([this, file]
    {
        const auto request = ++openRequest_;
        loading_ = true;
        updateTitle();
        loader_.addJob([safe = juce::Component::SafePointer(this), file, request]
        {
            auto result = std::make_shared<ingest::CdlcLoadResult>(ingest::loadImportedSong(file));
            juce::MessageManager::callAsync([safe, file, request, result]
            {
                if (safe == nullptr || safe->openRequest_ != request)
                    return;
                safe->finishOpening([safe, file, result]
                {
                    safe->document_.openSong(std::move(result->song), file);
                    safe->settings_.addRecentFile(file);
                    if (!result->audioError.empty())
                        safe->showError("No audio", result->audioError);
                }, result->error);
            });
        });
    });
}

void MainComponent::finishOpening(std::function<void()> apply, const juce::String& error)
{
    loading_ = false;
    if (error.isEmpty())
    {
        apply();
        showLibrary(false);
    }
    else
    {
        showError("Could not open the song", error);
    }
    updateTitle();
}

void MainComponent::whenSafeToClose(std::function<void()> action)
{
    if (!document_.isModified())
    {
        action();
        return;
    }

    const auto options = juce::MessageBoxOptions::makeOptionsOkCancel(
        juce::MessageBoxIconType::QuestionIcon, "Discard changes?",
        "This song has changes that have not been saved.", "Discard", "Cancel", this);
    juce::AlertWindow::showAsync(options, [safe = juce::Component::SafePointer(this), action = std::move(action)](int choice)
    {
        if (choice == 1 && safe != nullptr)
            action();
    });
}

void MainComponent::chooseFileToOpen()
{
    const auto recent = settings_.recentFiles();
    chooser_ = std::make_unique<juce::FileChooser>("Open song", recent.isEmpty() ? juce::File() : recent[0], "*.psarc");
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this](const juce::FileChooser& fc)
                          {
                              if (fc.getResult().existsAsFile())
                                  openFile(fc.getResult());
                          });
}

void MainComponent::showError(const juce::String& title, const juce::String& message)
{
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, title, message, "OK", this);
}

bool MainComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    return std::any_of(files.begin(), files.end(), [](const auto& path) { return isSongFile(juce::File(path)); });
}

void MainComponent::filesDropped(const juce::StringArray& files, int, int)
{
    for (const auto& path : files)
        if (isSongFile(juce::File(path)))
            return openFile(juce::File(path));
}

// ---------------------------------------------------------------- Document

void MainComponent::songReplaced()
{
    const auto song = document_.song();
    transport_.stop();
    transport_.clearLoop();
    transport_.setSong(song);
    transport_.loadBackingFile(song->backingAudioPath.value_or(std::string()));
    highway_.setSong(song);
    highway_.setActiveTrackIndex(document_.activeTrackIndex());
    header_.refreshSong();
    header_.update();
    commands_.commandStatusChanged();
    updateTitle();
}

void MainComponent::songEdited()
{
    transport_.setSong(document_.song());
    highway_.setSong(document_.song());
    header_.refreshSong();
    commands_.commandStatusChanged();
    updateTitle();
}

void MainComponent::activeTrackChanged()
{
    highway_.setActiveTrackIndex(document_.activeTrackIndex());
    header_.refreshSong();
}

void MainComponent::updateTitle()
{
    if (!onTitleChanged)
        return;
    const juce::String title(juce::CharPointer_UTF8(document_.song()->title.c_str()));
    onTitleChanged(loading_ ? "Opening..." : title + (document_.isModified() ? " *" : ""));
}

void MainComponent::timerCallback()
{
    header_.update();
    transportBar_.update();
}

// ---------------------------------------------------------------- Transport helpers

void MainComponent::seekByMeasures(int count)
{
    const auto& timeline = document_.timeline();
    if (timeline.empty())
        return;

    const auto now = transport_.getPositionSec();
    auto index = static_cast<int>(std::upper_bound(timeline.begin(), timeline.end(), now + 0.01,
                                                   [](double t, const PlayedMeasure& m) { return t < m.startSec; })
                                  - timeline.begin()) - 1;
    // Going back first returns to the start of this bar, unless playback only just passed it.
    if (count < 0 && index >= 0 && now - timeline[static_cast<std::size_t>(index)].startSec > 0.4)
        ++count;
    index = juce::jlimit(0, static_cast<int>(timeline.size()) - 1, index + count);
    transport_.seek(timeline[static_cast<std::size_t>(index)].startSec);
}

void MainComponent::setLoopEdge(bool start)
{
    auto loop = transport_.getLoopRegion();
    const auto now = transport_.getPositionSec();
    if (start)
        loop = { now, loop.endSec > now ? loop.endSec : transport_.getDurationSec(), true };
    else
        loop = { loop.startSec < now ? loop.startSec : 0.0, now, true };
    transport_.setLoopRegion(loop.startSec, loop.endSec, true);
    commands_.commandStatusChanged();
}

void MainComponent::stepTrack(int delta)
{
    const auto count = static_cast<int>(document_.song()->tracks.size());
    if (count > 0)
        document_.setActiveTrackIndex(static_cast<std::size_t>(
            juce::negativeAwareModulo(static_cast<int>(document_.activeTrackIndex()) + delta, count)));
}

// ---------------------------------------------------------------- Layout

void MainComponent::setViewMode(ViewMode mode)
{
    viewMode_ = mode;
    showLibrary(false);
    commands_.commandStatusChanged();
}

void MainComponent::showLibrary(bool show)
{
    libraryView_.setVisible(show);
    highway_.setVisible(!show && viewMode_ == ViewMode::highway);
    if (show)
        libraryView_.focusSearch();
    else if (isShowing())
        grabKeyboardFocus();
    commands_.commandStatusChanged();
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(theme_.palette().background);
}

void MainComponent::resized()
{
    auto area = getLocalBounds();
    header_.setBounds(area.removeFromTop(kHeaderHeight));
    if (dock_.numPages() > 0)
        dock_.setBounds(area.removeFromBottom(juce::jmin(dock_.preferredHeight(), area.getHeight() / 2)));
    transportBar_.setBounds(area.removeFromBottom(kTransportHeight));
    highway_.setBounds(area);
    libraryView_.setBounds(area);
}

// ---------------------------------------------------------------- Commands and menus

void MainComponent::getAllCommands(juce::Array<juce::CommandID>& commands)
{
    commands.addArray({ fileOpen, fileLibrary, editUndo, editRedo, view3D, viewToggleDock, viewFullScreen,
                        transportPlay, transportStop, transportToStart, transportToEnd, transportBack, transportForward,
                        transportLoop, transportLoopStart, transportLoopEnd, transportMetronome, transportCountIn,
                        transportSlower, transportFaster, trackNext, trackPrevious, trackGhost, optionsAssociate });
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
        case fileOpen: set("Open...", "File", 'o', ctrl); break;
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
        case view3D: set("3D highway", "View", Key::F3Key, 0, viewMode_ == ViewMode::highway); break;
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
        case trackNext: set("Next track", "Track", Key::pageDownKey, ctrl); break;
        case trackPrevious: set("Previous track", "Track", Key::pageUpKey, ctrl); break;
        case trackGhost:
            set("Show the other guitar faintly", "Track", 'g', shift, highway_.isGhostNotesVisible());
            info.setActive(document_.song()->ghostPartnerIndex(document_.activeTrackIndex()).has_value());
            break;
        case optionsAssociate: set("Open .psarc files with ToanJam", "Options"); break;
        default: break;
    }
}

bool MainComponent::perform(const InvocationInfo& info)
{
    switch (info.commandID)
    {
        case fileOpen: chooseFileToOpen(); break;
        case fileLibrary: showLibrary(!libraryView_.isVisible()); break;
        case editUndo: document_.undo(); break;
        case editRedo: document_.redo(); break;
        case view3D: setViewMode(ViewMode::highway); break;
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
        case trackNext: stepTrack(1); break;
        case trackPrevious: stepTrack(-1); break;
        case trackGhost: highway_.setGhostNotesVisible(!highway_.isGhostNotesVisible()); break;
        case optionsAssociate: associatePsarcFiles(); break;
        default: return false;
    }
    commands_.commandStatusChanged();
    return true;
}

juce::StringArray MainComponent::getMenuBarNames()
{
    return { "File", "Edit", "View", "Track", "Transport", "Options" };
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

    if (name == "File")
    {
        add({ fileOpen });
        juce::PopupMenu recent;
        for (const auto& file : settings_.recentFiles())
            recent.addItem(file.getFileNameWithoutExtension(), file.existsAsFile(), false, [this, file] { openFile(file); });
        recent.addSeparator();
        recent.addItem("Clear list", [this] { settings_.clearRecentFiles(); });
        menu.addSubMenu("Open recent", recent, !settings_.recentFiles().isEmpty());
        add({ fileLibrary, 0 });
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
    }
    else if (name == "View")
    {
        add({ view3D, 0, viewToggleDock, viewFullScreen });
    }
    else if (name == "Track")
    {
        const auto song = document_.song();
        for (std::size_t i = 0; i < song->tracks.size(); ++i)
            menu.addItem(juce::CharPointer_UTF8(song->tracks[i].name.c_str()), true, i == document_.activeTrackIndex(),
                         [this, i] { document_.setActiveTrackIndex(i); });
        add({ 0, trackPrevious, trackNext, 0, trackGhost });
    }
    else if (name == "Transport")
    {
        add({ transportPlay, transportStop, 0, transportToStart, transportBack, transportForward, transportToEnd, 0,
              transportLoop, transportLoopStart, transportLoopEnd, 0, transportSlower, transportFaster, 0,
              transportMetronome, transportCountIn });
    }
    else if (name == "Options")
    {
        menu.addItem("Dark theme", true, theme_.isDark(), [this]
        {
            theme_.setDark(!theme_.isDark());
            settings_.values().setValue("darkTheme", theme_.isDark());
            sendLookAndFeelChange();
            if (onThemeChanged)
                onThemeChanged(theme_.isDark());
        });
        add({ optionsAssociate });
    }
    return menu;
}

} // namespace toanjam

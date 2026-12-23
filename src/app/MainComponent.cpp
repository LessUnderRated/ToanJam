#include "app/MainComponent.h"

#include "app/FileAssociation.h"
#include "app/Preferences.h"
#include "app/ToolWindow.h"
#include "ingest/CdlcLoader.h"
#include "library/SongPicker.h"
#include "modules/FretboardPanel.h"
#include "modules/MatrixPanel.h"
#include "modules/MixerPanel.h"
#include "modules/NoteEntry.h"
#include "modules/PianoPanel.h"
#include "modules/TimelinePanel.h"
#include "song/FixtureSong.h"
#include "tools/ChordBrowser.h"
#include "tools/ScaleBrowser.h"
#include "tools/SpeedTrainerPanel.h"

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

bool isAudioFile(const juce::File& file)
{
    return file.hasFileExtension("wav;mp3;ogg;flac;aif;aiff;wma;m4a");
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
    , overview_(document_, transport_)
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
    addAndMakeVisible(overview_);
    addAndMakeVisible(dock_);
    addAndMakeVisible(highway_);
    addChildComponent(libraryView_);

    loadPanelSettings();
    dock_.addPage("Mixer", std::make_unique<MixerPanel>(document_, transport_));
    dock_.addPage("Fretboard", std::make_unique<FretboardPanel>(document_, transport_));
    dock_.addPage("Piano", std::make_unique<PianoPanel>(document_, transport_));
    dock_.addPage("Measure", std::make_unique<MatrixPanel>(document_, transport_));
    dock_.addPage("Timeline", std::make_unique<TimelinePanel>(document_, transport_));
    dock_.showPage(settings_.values().getIntValue("dockPage", 0));
    dock_.setOpen(settings_.values().getBoolValue("dockOpen", true));
    dock_.onLayoutChanged = [this]
    {
        resized();
        commands_.commandStatusChanged();
    };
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
    savePanelSettings();
    tools_.clear();
    values.setValue("dockHeight", dock_.openHeight());
    values.setValue("dockPage", dock_.currentPage());
    values.setValue("dockOpen", dock_.isOpen());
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
            auto list = std::make_shared<ingest::CdlcSongList>(ingest::listCdlcSongs(file));
            juce::MessageManager::callAsync([safe, file, request, list]
            {
                if (safe == nullptr || safe->openRequest_ != request)
                    return;
                if (list->songs.size() < 2)
                    return safe->loadArchive(file, {});

                std::vector<SongPicker::Choice> choices;
                for (const auto& song : list->songs)
                    choices.push_back({ juce::String::fromUTF8(song.title.c_str()), juce::String::fromUTF8(song.artist.c_str()) });
                safe->loading_ = false;
                safe->updateTitle();
                SongPicker::show(file.getFileNameWithoutExtension(), std::move(choices), *safe,
                                 [safe, file, list](std::size_t index)
                                 {
                                     if (safe != nullptr)
                                         safe->loadArchive(file, list->songs[index].key);
                                 });
            });
        });
    });
}

void MainComponent::loadArchive(const juce::File& file, const std::string& songKey)
{
    const auto request = ++openRequest_;
    loading_ = true;
    updateTitle();
    loader_.addJob([safe = juce::Component::SafePointer(this), file, songKey, request]
    {
        auto result = std::make_shared<ingest::CdlcLoadResult>(ingest::loadImportedSong(file, songKey));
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
}

void MainComponent::setBackingTrack(const juce::File& file)
{
    document_.edit("Set backing track", [&](Score& score)
    {
        score.backingAudioPath = file.getFullPathName().toStdString();
    });
}

void MainComponent::loadBackingTrack()
{
    const auto path = document_.song()->backingAudioPath.value_or(std::string());
    if (path == backingPath_)
        return;
    backingPath_ = path;
    transport_.loadBackingFile(path);
    if (!path.empty() && !transport_.hasBackingAudio())
        showError("Could not play the backing track", juce::File(juce::String::fromUTF8(path.c_str())).getFileName());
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
    return std::any_of(files.begin(), files.end(), [](const auto& path)
    {
        return isSongFile(juce::File(path)) || isAudioFile(juce::File(path));
    });
}

void MainComponent::filesDropped(const juce::StringArray& files, int, int)
{
    for (const auto& path : files)
        if (isSongFile(juce::File(path)))
            return openFile(juce::File(path));
    for (const auto& path : files)
        if (isAudioFile(juce::File(path)))
            return setBackingTrack(juce::File(path));
}

// ---------------------------------------------------------------- Document

void MainComponent::songReplaced()
{
    const auto song = document_.song();
    transport_.stop();
    transport_.clearLoop();
    transport_.setSong(song);
    loadBackingTrack();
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
    loadBackingTrack();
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

    const auto keepScreenOn = transport_.isPlaying() && settings_.values().getBoolValue("keepScreenOn", true);
    if (juce::Desktop::isScreenSaverEnabled() == keepScreenOn)
        juce::Desktop::setScreenSaverEnabled(!keepScreenOn);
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

// ---------------------------------------------------------------- Panels and tools

void MainComponent::loadPanelSettings()
{
    const auto& stored = settings_.values();
    PanelSettings::Values values;
    values.leftHanded = stored.getBoolValue("leftHandedNeck", false);
    values.middleCOctave = juce::jlimit(3, 5, stored.getIntValue("middleCOctave", 4));
    values.labels = stored.getBoolValue("intervalLabels", false) ? NoteLabels::intervals : NoteLabels::names;
    panelSettings_->set(values);
}

void MainComponent::savePanelSettings()
{
    const auto& values = panelSettings_->values();
    auto& stored = settings_.values();
    stored.setValue("leftHandedNeck", values.leftHanded);
    stored.setValue("middleCOctave", values.middleCOctave);
    stored.setValue("intervalLabels", values.labels == NoteLabels::intervals);
}

bool MainComponent::isToolShowing(juce::CommandID command) const
{
    const auto tool = tools_.find(command);
    return tool != tools_.end() && tool->second->isVisible();
}

std::unique_ptr<juce::Component> MainComponent::makeTool(juce::CommandID command)
{
    if (command == transportTrainer)
    {
        auto trainer = std::make_unique<SpeedTrainerPanel>(document_, transport_);
        trainer->setSize(620, 300);
        return trainer;
    }
    if (command == toolsScales)
    {
        auto scales = std::make_unique<ScaleBrowser>(document_);
        scales->setSize(980, 330);
        return scales;
    }

    if (command == optionsPreferences)
        return makePreferences();

    auto chords = std::make_unique<ChordBrowser>(document_);
    chords->onInsert = [this](const ScoreChord& chord) { insertChord(chord); };
    chords->setSize(900, 600);
    return chords;
}

std::unique_ptr<juce::Component> MainComponent::makePreferences()
{
    auto general = std::make_unique<SettingsPage>();
    general->addHeading("Appearance");
    general->addChoice("Theme", { "Dark", "Light" }, theme_.isDark() ? 0 : 1, [this](int index) { setDarkTheme(index == 0); });
    general->addHeading("Instrument");
    general->addSwitch("Left-handed fretboard and piano tools", panelSettings_->values().leftHanded, [this](bool on)
    {
        auto values = panelSettings_->values();
        values.leftHanded = on;
        panelSettings_->set(values);
    });
    general->addChoice("Middle C is called", { "C3", "C4", "C5" }, panelSettings_->values().middleCOctave - 3, [this](int index)
    {
        auto values = panelSettings_->values();
        values.middleCOctave = index + 3;
        panelSettings_->set(values);
    });
    general->addHeading("Computer");
    general->addSwitch("Keep the screen on while playing", settings_.values().getBoolValue("keepScreenOn", true),
                       [this](bool on) { settings_.values().setValue("keepScreenOn", on); });
#if JUCE_WINDOWS
    general->addButton("Open .psarc files with ToanJam", "Set as default", [] { associatePsarcFiles(); });
#endif

    auto about = std::make_unique<SettingsPage>();
    about->addHeading("ToanJam " TOANJAM_VERSION);
    about->addText("A free guitar practice app: play along, read tab and write your own.\n"
                   "\n"
                   "Free software under the GNU Affero General Public License 3.\n"
                   "It comes with no warranty.");
    about->addButton("Source code", "Open on GitHub",
                     [] { juce::URL("https://github.com/LessUnderRated/ToanJam").launchInDefaultBrowser(); });

    auto preferences = std::make_unique<Preferences>();
    preferences->addPage("General", std::move(general));
    preferences->addPage("Shortcuts", std::make_unique<juce::KeyMappingEditorComponent>(*commands_.getKeyMappings(), true));
    preferences->addPage("About", std::move(about));
    return preferences;
}

void MainComponent::setDarkTheme(bool dark)
{
    theme_.setDark(dark);
    settings_.values().setValue("darkTheme", dark);
    sendLookAndFeelChange();
    for (auto& [command, window] : tools_)
        if (window != nullptr)
        {
            window->sendLookAndFeelChange();
            applyTitleBarTheme(*window, dark);
        }
    if (onThemeChanged)
        onThemeChanged(dark);
}

void MainComponent::toggleTool(juce::CommandID command)
{
    auto& window = tools_[command];
    if (command == optionsPreferences && !isToolShowing(command))
        window = nullptr; // its values may have changed elsewhere since it was built
    if (window == nullptr)
    {
        juce::ApplicationCommandInfo info(command);
        getCommandInfo(command, info);
        window = std::make_unique<ToolWindow>(info.shortName, makeTool(command), commands_.getKeyMappings(), *this);
    }
    window->setVisible(!window->isVisible());
}

void MainComponent::insertChord(const ScoreChord& chord)
{
    const auto cursor = document_.cursor();
    const auto inserted = editNotes(document_, "Insert chord", [&](Score& score)
    {
        const auto first = std::find_if(chord.frets.begin(), chord.frets.end(), [](int fret) { return fret >= 0; });
        if (first == chord.frets.end())
            return false;

        auto& track = score.tracks[cursor.track];
        auto& beats = track.measures[static_cast<std::size_t>(cursor.measure)]
                          .voices[static_cast<std::size_t>(cursor.voice)].beats;
        const auto index = static_cast<std::size_t>(cursor.beat);
        // An empty spot first gets a beat of the chosen length; a filled one keeps its rhythm.
        if ((index >= beats.size() || beats[index].isRest())
            && !toggleNote(score, cursor, { static_cast<int>(first - chord.frets.begin()), *first },
                           panelSettings_->values().entryDuration))
            return false;

        auto& beat = beats[index];
        beat.notes.clear();
        for (std::size_t s = 0; s < chord.frets.size(); ++s)
        {
            if (chord.frets[s] < 0)
                continue;
            ScoreNote note;
            note.stringIndex = static_cast<int>(s);
            note.fret = chord.frets[s];
            beat.notes.push_back(note);
        }
        beat.chord = chord;
        dropBrokenTies(track, cursor.measure, cursor.voice);
        return true;
    });
    if (!inserted)
        showError("Could not insert the chord", "There is no room for a note at the cursor.");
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
    overview_.setBounds(area.removeFromBottom(OverviewBar::kHeight));
    highway_.setBounds(area);
    libraryView_.setBounds(area);
}

// ---------------------------------------------------------------- Commands and menus

void MainComponent::getAllCommands(juce::Array<juce::CommandID>& commands)
{
    commands.addArray({ fileOpen, fileLibrary, editUndo, editRedo, view3D, viewToggleDock, viewFullScreen,
                        transportPlay, transportStop, transportToStart, transportToEnd, transportBack, transportForward,
                        transportLoop, transportLoopStart, transportLoopEnd, transportMetronome, transportCountIn,
                        transportSlower, transportFaster, transportTrainer, trackNext, trackPrevious, trackGhost,
                        toolsScales, toolsChords, optionsPreferences });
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
        case transportTrainer: set("Speed trainer", "Transport", 't', shift, isToolShowing(command)); break;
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
        case transportTrainer:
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
    return { "File", "Edit", "View", "Track", "Transport", "Tools", "Options" };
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
              transportTrainer, transportMetronome, transportCountIn });
    }
    else if (name == "Tools")
    {
        add({ toolsScales, toolsChords });
    }
    else if (name == "Options")
    {
        add({ optionsPreferences });
        menu.addItem("Dark theme", true, theme_.isDark(), [this] { setDarkTheme(!theme_.isDark()); });
    }
    return menu;
}

} // namespace toanjam

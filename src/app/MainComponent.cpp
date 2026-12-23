#include "app/MainComponent.h"

#include "formats/ScoreFormats.h"
#include "fx/FxPanel.h"
#include "highway/HighwaySettingsPanel.h"
#include "ingest/CdlcLoader.h"
#include "modules/FretboardPanel.h"
#include "modules/MixerPanel.h"
#include "modules/PianoPanel.h"
#include "modules/TimelinePanel.h"
#include "plugins/PluginHostPanel.h"
#include "song/FixtureSong.h"

namespace toanjam
{

namespace
{
constexpr int kHeaderHeight = 52;
constexpr int kTransportHeight = 48;

void readLibraryMeta(const juce::File& file, LibraryEntry& entry)
{
    if (file.hasFileExtension("psarc"))
    {
        const auto meta = ingest::readCdlcMeta(file);
        entry.title = juce::String::fromUTF8(meta.title.c_str());
        entry.artist = juce::String::fromUTF8(meta.artist.c_str());
        return;
    }
    const auto meta = readScoreMeta(file);
    entry.title = meta.title;
    entry.artist = meta.artist;
}
} // namespace

MainComponent::MainComponent(AppSettings& settings)
    : settings_(settings)
    , theme_(settings.values().getBoolValue("darkTheme", true))
    , effects_(settings.dataFolder().getChildFile("Presets"))
    , plugins_(settings.values().getFile().withFileExtension("plugins"))
    , files_(document_, transport_, settings, *this)
    , recording_(transport_, settings)
    , header_(document_, transport_, commands_)
    , transportBar_(transport_, commands_)
    , overview_(document_, transport_)
    , highway_(transport_)
    , viewer_(document_, transport_)
    , sheet_(document_, transport_)
    , measureView_(document_, transport_)
    , editor_(document_, transport_)
    , library_(settings.dataFolder().getChildFile("library.xml"), SongFiles::readablePatterns(), readLibraryMeta)
    , libraryView_(library_)
{
    for (const auto& [key, set] : { std::pair { "accentColour", &Theme::setAccent }, std::pair { "highlightColour", &Theme::setHighlight },
                                    std::pair { "muteColour", &Theme::setMute } })
        if (const auto colour = settings_.values().getValue(key); colour.isNotEmpty())
            (theme_.*set)(juce::Colour::fromString(colour));
    setLookAndFeel(&theme_);
    juce::LookAndFeel::setDefaultLookAndFeel(&theme_);

    editor_.handlesShortcuts = false;
    commands_.registerAllCommandsForTarget(this);
    commands_.registerAllCommandsForTarget(&editor_.commands());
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
    addChildComponent(viewer_);
    addChildComponent(sheet_);
    addChildComponent(measureView_);
    addChildComponent(editor_);
    addChildComponent(libraryView_);

    loadPanelSettings();
    dock_.addPage("Mixer", std::make_unique<MixerPanel>(document_, transport_));
    dock_.addPage("Fretboard", std::make_unique<FretboardPanel>(document_, transport_));
    dock_.addPage("Piano", std::make_unique<PianoPanel>(document_, transport_));
    dock_.addPage("Timeline", std::make_unique<TimelinePanel>(document_, transport_));
    effects_.restoreState(settings_.values().getValue("effects"));
    dock_.addPage("Effects", std::make_unique<FxPanel>(effects_, presetSwitcher_, document_, transport_));
    transport_.setInsert(ChannelId::playAlong, effects_.chain());
    presetSwitcher_.onMapEdited = [this]
    {
        document_.markUnsaved();
        header_.refreshSong();
        updateTitle();
    };
    files_.onSaving = [this](juce::DynamicObject& project) { project.setProperty("effectPresets", presetSwitcher_.map().toVar()); };
    files_.onRestoring = [this](const juce::var& project) { presetSwitcher_.setMap(PresetMap::fromVar(project["effectPresets"])); };

    auto pluginPanel = std::make_unique<PluginHostPanel>(plugins_.host(), commands_.getKeyMappings());
    pluginPanel->setManagePluginsAction([this] { showPluginPreferences(); });
    dock_.addPage("Plugin host", std::move(pluginPanel));
    plugins_.host().chain()->setPlayHead(&playHead_);
    transport_.setInsert(ChannelId::pluginHost, plugins_.host().chain());
    const auto lastPage = settings_.values().getValue("dockPageName");
    for (int i = 0; i < dock_.numPages(); ++i)
        if (dock_.pageName(i) == lastPage)
            dock_.showPage(i);
    dock_.setOpen(settings_.values().getBoolValue("dockOpen", true));
    dock_.onLayoutChanged = [this]
    {
        resized();
        commands_.commandStatusChanged();
    };
    dock_.setOpenHeight(settings_.values().getIntValue("dockHeight", 210));

    libraryView_.setFolders(settings_.libraryFolders());
    libraryView_.onOpen = [this](const juce::File& file) { files_.open(file); };
    libraryView_.onClose = [this] { showLibrary(false); };
    libraryView_.onFoldersChanged = [this](const juce::StringArray& folders)
    {
        settings_.setLibraryFolders(folders);
        libraryView_.setFolders(folders);
        library_.scan(folders);
    };
    if (!settings_.libraryFolders().isEmpty())
        library_.scan(settings_.libraryFolders());

    sheet_.setMode(static_cast<SheetMode>(juce::jlimit(0, 2, settings_.values().getIntValue("sheetMode", 0))));
    sheet_.onModeChanged = [this] { settings_.values().setValue("sheetMode", static_cast<int>(sheet_.mode())); };
    measureView_.setZoom(static_cast<float>(settings_.values().getDoubleValue("measureZoom", 1.0)));
    measureView_.setAutoFit(settings_.values().getBoolValue("measureAutoFit", false));
    measureView_.setContinuous(settings_.values().getBoolValue("measureContinuous", false));
    files_.onBusyChanged = [this] { updateTitle(); };
    files_.onOpened = [this] { showLibrary(false); };

    highway_.setSettings(HighwaySettings::fromValueTree(
        juce::ValueTree::fromXml(settings_.values().getValue("highway"))));

    if (const auto device = settings_.values().getXmlValue("audioDevice"))
        transport_.openAudioDevice(device.get());
    transport_.setInputChannel(settings_.values().getIntValue("inputChannel", 0), settings_.values().getBoolValue("inputStereo", false));
    ChannelState master;
    master.gain = static_cast<float>(settings_.values().getDoubleValue("masterGain", 0.8));
    transport_.setChannel(ChannelId::master, master);

    document_.addListener(this);
    document_.openSong(makeFixtureSong());
    setViewMode(static_cast<ViewMode>(juce::jlimit(0, 4, settings_.values().getIntValue("viewMode", static_cast<int>(ViewMode::highway)))));
    setSize(1280, 800);
    startTimerHz(30);

    if (const auto chain = plugins_.skippedChain(); chain != juce::File())
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer(this), chain]
        {
            if (safe != nullptr)
                safe->showError("Your plugins were left out",
                                "ToanJam closed unexpectedly while starting them last time. The chain was kept in\n"
                                    + chain.getFullPathName() + "\nand can be opened again in the plugin host.");
        });
}

MainComponent::~MainComponent()
{
    transport_.stopRecording();
    savePanelSettings();
    tools_.clear();

    auto& values = settings_.values();
    values.setValue("effects", effects_.saveState());
    values.setValue("lastTrack", static_cast<int>(document_.activeTrackIndex()));
    values.setValue("dockHeight", dock_.openHeight());
    values.setValue("dockPageName", dock_.pageName(dock_.currentPage()));
    values.setValue("dockOpen", dock_.isOpen());
    values.setValue("measureZoom", measureView_.zoom());
    values.setValue("measureAutoFit", measureView_.isAutoFit());
    values.setValue("measureContinuous", measureView_.isContinuous());
    values.setValue("viewMode", static_cast<int>(viewMode_));
    values.setValue("masterGain", transport_.getChannel(ChannelId::master).gain);
    values.setValue("inputChannel", transport_.getInputChannel());
    values.setValue("inputStereo", transport_.isInputStereo());
    if (const auto device = transport_.createDeviceState())
        values.setValue("audioDevice", device.get());
    if (const auto keys = commands_.getKeyMappings()->createXml(true))
        values.setValue("keyMappings", keys.get());

    document_.removeListener(this);
    setApplicationCommandManagerToWatch(nullptr);
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

// ---------------------------------------------------------------- Files dropped on the window

bool MainComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    return std::any_of(files.begin(), files.end(), [](const auto& path)
    {
        return SongFiles::canOpen(juce::File(path)) || SongFiles::isAudio(juce::File(path));
    });
}

void MainComponent::filesDropped(const juce::StringArray& files, int, int)
{
    for (const auto& path : files)
        if (SongFiles::canOpen(juce::File(path)))
            return files_.open(juce::File(path));
    for (const auto& path : files)
        if (SongFiles::isAudio(juce::File(path)))
            return files_.setBackingTrack(juce::File(path));
}

void MainComponent::showError(const juce::String& title, const juce::String& message)
{
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, title, message, "OK", this);
}

// ---------------------------------------------------------------- Document

void MainComponent::songReplaced()
{
    transport_.stop();
    transport_.clearLoop();
    transport_.resetTrackChannels(); // the mixer of the last song means nothing to this one
    transport_.setSong(document_.song());
    presetSwitcher_.setMap({}); // a project brings its own
    presetSwitcher_.setSong(document_.song(), document_.timeline());
    loadBackingTrack();
    highway_.setSong(document_.song());
    highway_.setActiveTrackIndex(document_.activeTrackIndex());
    header_.refreshSong();
    header_.update();
    commands_.commandStatusChanged();
    updateTitle();
}

void MainComponent::songEdited()
{
    transport_.setSong(document_.song());
    presetSwitcher_.setSong(document_.song(), document_.timeline());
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

void MainComponent::loadBackingTrack()
{
    const auto path = document_.song()->backingAudioPath.value_or(std::string());
    if (path == backingPath_)
        return;
    backingPath_ = path;
    transport_.loadBackingFile(path);
    if (!path.empty() && !transport_.hasBackingAudio())
        showError("Could not play the backing track", juce::String::fromUTF8(path.c_str()));
}

void MainComponent::updateTitle()
{
    if (!onTitleChanged)
        return;
    const auto title = juce::String::fromUTF8(document_.song()->title.c_str());
    onTitleChanged(files_.isBusy() ? "Opening..." : title + (document_.isModified() ? " *" : ""));
}

void MainComponent::timerCallback()
{
    transport_.advanceFrame();
    presetSwitcher_.update(transport_);
    const auto position = transport_.getPositionSec();
    playHead_.set(position, document_.song()->bpmAt(position) * transport_.getPlaybackRate(), transport_.isPlaying());
    header_.update();
    transportBar_.update();

    const auto page = viewer_.isVisible() ? viewer_.visibleMusic() : sheet_.isVisible() ? sheet_.visibleMusic()
                    : editor_.isVisible() ? editor_.canvas().visibleMusic()
                    : measureView_.isVisible() ? std::optional(measureView_.visibleMusic()) : std::nullopt;
    overview_.setPageRange(page ? std::optional(timesOf(document_, *page, transport_.getPositionSec())) : std::nullopt);

    if (const auto recording = recording_.isActive(); recording != wasRecording_)
    {
        wasRecording_ = recording;
        commands_.commandStatusChanged();
    }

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

// ---------------------------------------------------------------- Layout

void MainComponent::setViewMode(ViewMode mode)
{
    viewMode_ = mode;
    showLibrary(false);
}

void MainComponent::showLibrary(bool show)
{
    libraryView_.setVisible(show);
    highway_.setVisible(!show && viewMode_ == ViewMode::highway);
    viewer_.setVisible(!show && viewMode_ == ViewMode::read);
    sheet_.setVisible(!show && viewMode_ == ViewMode::sheet);
    measureView_.setVisible(!show && viewMode_ == ViewMode::measure);
    editor_.setVisible(!show && viewMode_ == ViewMode::edit);
    if (show)
        libraryView_.focusSearch();
    else if (isShowing())
        grabKeyboardFocus();
    commands_.commandStatusChanged();
}

void MainComponent::showHighwayOptions()
{
    auto panel = std::make_unique<HighwaySettingsPanel>(highway_.getSettings());
    panel->setLookAndFeel(&theme_);
    panel->onChange = [this](const HighwaySettings& changed)
    {
        highway_.setSettings(changed);
        settings_.values().setValue("highway", changed.toValueTree().toXmlString());
        commands_.commandStatusChanged();
    };
    // On the desktop: the highway is a native view and would cover anything inside the window.
    juce::CallOutBox::launchAsynchronously(std::move(panel), header_.optionsButtonOnScreen(), nullptr);
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(theme_.palette().background);
}

void MainComponent::resized()
{
    auto area = getLocalBounds();
    header_.setBounds(area.removeFromTop(kHeaderHeight));
    dock_.setBounds(area.removeFromBottom(juce::jmin(dock_.preferredHeight(), area.getHeight() / 2)));
    transportBar_.setBounds(area.removeFromBottom(kTransportHeight));
    overview_.setBounds(area.removeFromBottom(OverviewBar::kHeight));
    for (auto* view : std::initializer_list<juce::Component*> { &highway_, &viewer_, &sheet_, &measureView_, &editor_, &libraryView_ })
        view->setBounds(area);
}

} // namespace toanjam

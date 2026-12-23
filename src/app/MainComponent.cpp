#include "app/MainComponent.h"

#include "ingest/CdlcLoader.h"
#include "song/FixtureSong.h"

#include <array>
#include <stdexcept>

namespace toanjam
{

MainComponent::StubPanel::StubPanel(const juce::String& title)
    : title_(title)
{
}

void MainComponent::StubPanel::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black);
    g.setColour(juce::Colour(0xff666666));
    g.setFont(juce::Font(juce::FontOptions(13.0f)));
    g.drawFittedText(title_, getLocalBounds(), juce::Justification::centred, 1);
}

void MainComponent::TimeReadout::setElapsedSec(double seconds)
{
    const auto clamped = juce::jmax(0.0, seconds);
    const auto tenthsTotal = static_cast<int>(clamped * 10.0);
    const auto tenths = tenthsTotal % 10;
    const auto totalSec = tenthsTotal / 10;
    const auto minutes = totalSec / 60;
    const auto secs = totalSec % 60;
    auto next = juce::String(minutes) + ":" + juce::String(secs).paddedLeft('0', 2) + "."
                + juce::String(tenths);
    if (next == text_)
        return;
    text_ = std::move(next);
    repaint();
}

void MainComponent::TimeReadout::paint(juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    if (bounds.getWidth() < 4.0f || bounds.getHeight() < 4.0f)
        return;

    constexpr float bezelRadius = 3.0f;
    g.setColour(juce::Colour(0xff0c0c0c));
    g.fillRoundedRectangle(bounds, bezelRadius);
    g.setColour(juce::Colour(0xff2a2a2a));
    g.drawRoundedRectangle(bounds.reduced(0.5f), bezelRadius, 1.0f);

    auto lcd = bounds.reduced(2.4f, 2.4f);
    constexpr float lcdRadius = 1.6f;

    juce::ColourGradient lcdGrad(juce::Colour(0xff9a5c24), lcd.getCentreX(), lcd.getY(),
                                 juce::Colour(0xff6e3c12), lcd.getCentreX(), lcd.getBottom(), false);
    lcdGrad.addColour(0.42, juce::Colour(0xff87501c));
    g.setGradientFill(lcdGrad);
    g.fillRoundedRectangle(lcd, lcdRadius);

    g.setColour(juce::Colour(0x28e08a38));
    g.drawRoundedRectangle(lcd.reduced(0.4f), lcdRadius, 1.0f);

    g.setColour(juce::Colour(0x66000000));
    g.fillRect(lcd.getX() + 0.5f, lcd.getY(), lcd.getWidth() - 1.0f, 1.6f);
    g.setColour(juce::Colour(0x33000000));
    g.fillRect(lcd.getX(), lcd.getBottom() - 1.4f, lcd.getWidth(), 1.4f);

    auto sheen = lcd.reduced(1.1f, 1.0f);
    sheen.setHeight(sheen.getHeight() * 0.36f);
    juce::ColourGradient glass(juce::Colour(0x38e6b070), sheen.getCentreX(), sheen.getY(),
                               juce::Colour(0x00a86828), sheen.getCentreX(), sheen.getBottom(), false);
    g.setGradientFill(glass);
    g.fillRoundedRectangle(sheen, 1.0f);

    auto textArea = lcd.reduced(3.0f, 0.0f).toNearestInt();
    g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 12.5f, juce::Font::bold)));
    g.setColour(juce::Colour(0x55140804));
    g.drawFittedText(text_, textArea.translated(0, 1), juce::Justification::centred, 1);
    g.setColour(juce::Colour(0xff1c0e06));
    g.drawFittedText(text_, textArea, juce::Justification::centred, 1);
}

namespace
{
constexpr int kTopBarHeight = 38;
constexpr int kBottomPanelHeight = 140;
constexpr int kVolumeStripWidth = 76;
constexpr int kOpacityStripWidth = 76;

void markMedia(juce::Component& component)
{
    component.getProperties().set("media", true);
}

void placeAligned(int& x, int y, int height, juce::Component& component, int width, int gapAfter)
{
    component.setBounds(x, y, width, height);
    x += width + gapAfter;
}
} // namespace

MainComponent::MainComponent(juce::File initialSong)
    : highway_(transport_)
{
    juce::LookAndFeel::setDefaultLookAndFeel(&theme_);
    setLookAndFeel(&theme_);
    setWantsKeyboardFocus(true);

    for (auto* button : { &openButton_, &editModeButton_, &viewModeButton_, &highwayModeButton_ })
        addAndMakeVisible(*button);

    for (auto* label : { &titleLabel_, &timeSigLabel_, &bpmLabel_ })
        addAndMakeVisible(*label);

    addAndMakeVisible(levelSlider_);
    addAndMakeVisible(trackBox_);
    addAndMakeVisible(ghostButton_);
    addAndMakeVisible(timeReadout_);
    addAndMakeVisible(centerStack_);
    addAndMakeVisible(volumeKnob_);
    addAndMakeVisible(gridOpacityKnob_);
    addAndMakeVisible(numberOpacityKnob_);
    addAndMakeVisible(stringOpacityKnob_);
    addAndMakeVisible(bottomPanel_);

    centerStack_.addAndMakeVisible(highway_);
    centerStack_.addChildComponent(editStub_);
    centerStack_.addChildComponent(viewStub_);

    markMedia(startButton_);
    markMedia(rewindButton_);
    markMedia(playButton_);
    markMedia(forwardButton_);
    markMedia(endButton_);
    markMedia(recordButton_);
    markMedia(loopButton_);
    markMedia(rateBox_);
    markMedia(metronomeButton_);
    markMedia(countInButton_);
    markMedia(seekSlider_);
    for (auto* control : { static_cast<juce::Component*>(&startButton_),
                           static_cast<juce::Component*>(&rewindButton_),
                           static_cast<juce::Component*>(&playButton_),
                           static_cast<juce::Component*>(&forwardButton_),
                           static_cast<juce::Component*>(&endButton_),
                           static_cast<juce::Component*>(&recordButton_),
                           static_cast<juce::Component*>(&loopButton_),
                           static_cast<juce::Component*>(&rateBox_),
                           static_cast<juce::Component*>(&metronomeButton_),
                           static_cast<juce::Component*>(&countInButton_),
                           static_cast<juce::Component*>(&seekSlider_) })
        addAndMakeVisible(*control);

    bottomPanel_.addAndMakeVisible(mixerStub_);
    bottomPanel_.addChildComponent(scoreStub_);
    bottomPanel_.addChildComponent(timelineStub_);
    bottomPanel_.addChildComponent(pluginStub_);
    bottomPanel_.addAndMakeVisible(bottomPanelSelector_);
    bottomPanelSelector_.getProperties().set("panelSelector", true);
    bottomPanelSelector_.addItem("Mixer", 1);
    bottomPanelSelector_.addItem("Score", 2);
    bottomPanelSelector_.addItem("Timeline", 3);
    bottomPanelSelector_.addItem("Plugins", 4);
    bottomPanelSelector_.setSelectedId(1, juce::dontSendNotification);
    bottomPanelSelector_.onChange = [this] { setBottomPage(bottomPanelSelector_.getSelectedId()); };
    setBottomPage(1);

    titleLabel_.setFont(juce::Font(juce::FontOptions(13.0f)));
    titleLabel_.setJustificationType(juce::Justification::centredLeft);
    titleLabel_.setColour(juce::Label::textColourId, juce::Colour(0xfff2f2f2));
    titleLabel_.setMinimumHorizontalScale(0.45f);

    timeSigLabel_.setFont(juce::Font(juce::FontOptions(12.0f)));
    timeSigLabel_.setJustificationType(juce::Justification::centred);
    timeSigLabel_.setColour(juce::Label::textColourId, juce::Colour(0xff8a8a8a));

    bpmLabel_.setFont(juce::Font(juce::FontOptions(12.0f)));
    bpmLabel_.setJustificationType(juce::Justification::centred);
    bpmLabel_.setColour(juce::Label::textColourId, juce::Colour(0xff8a8a8a));

    initSessionSettings();
    loadSessionSettings();

    levelSlider_.setSliderStyle(juce::Slider::LinearVertical);
    levelSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    levelSlider_.setRange(0.0, 1.0, 0.01);
    levelSlider_.setValue(volumeKnob_.getValue(), juce::dontSendNotification);
    auto applyOutputGain = [this](float gain, bool fromKnob)
    {
        transport_.setOutputGain(gain);
        if (fromKnob)
            levelSlider_.setValue(gain, juce::dontSendNotification);
        else
            volumeKnob_.setValue(gain, juce::dontSendNotification);
        persistSessionSettings();
    };
    levelSlider_.onValueChange = [this, applyOutputGain]
    {
        applyOutputGain(static_cast<float>(levelSlider_.getValue()), false);
    };
    volumeKnob_.onValueChange = [this, applyOutputGain]
    {
        applyOutputGain(volumeKnob_.getValue(), true);
    };
    transport_.setOutputGain(volumeKnob_.getValue());

    gridOpacityKnob_.onValueChange = [this]
    {
        highway_.setGridOpacity(gridOpacityKnob_.getValue());
        persistSessionSettings();
    };
    stringOpacityKnob_.onValueChange = [this]
    {
        highway_.setStringOpacity(stringOpacityKnob_.getValue());
        persistSessionSettings();
    };
    numberOpacityKnob_.onValueChange = [this]
    {
        highway_.setNumberOpacity(numberOpacityKnob_.getValue());
        persistSessionSettings();
    };
    highway_.setGridOpacity(gridOpacityKnob_.getValue());
    highway_.setStringOpacity(stringOpacityKnob_.getValue());
    highway_.setNumberOpacity(numberOpacityKnob_.getValue());

    seekSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
    seekSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    seekSlider_.getProperties().set("compactSeek", true);
    seekSlider_.onDragStart = [this]
    {
        scrubbing_ = true;
        resumeAfterScrub_ = transport_.isPlaying();
        if (resumeAfterScrub_)
            transport_.pause();
    };
    seekSlider_.onValueChange = [this]
    {
        if (scrubbing_ || seekSlider_.isMouseButtonDown())
            transport_.seek(seekSlider_.getValue());
    };
    seekSlider_.onDragEnd = [this]
    {
        transport_.seek(seekSlider_.getValue());
        if (resumeAfterScrub_)
            transport_.play();
        resumeAfterScrub_ = false;
        scrubbing_ = false;
    };

    rateBox_.addItem("0.5x", 1);
    rateBox_.addItem("0.75x", 2);
    rateBox_.addItem("1x", 3);
    rateBox_.addItem("1.25x", 4);
    rateBox_.setSelectedId(3, juce::dontSendNotification);
    trackBox_.setTextWhenNothingSelected("Arrangement");
    trackBox_.onChange = [this]
    {
        const auto id = trackBox_.getSelectedId();
        if (id > 0)
            setActiveTrack(static_cast<std::size_t>(id - 1));
    };
    ghostButton_.setClickingTogglesState(true);
    ghostButton_.setTooltip("Show the other guitar as grey ghost notes");
    ghostButton_.onClick = [this]
    {
        highway_.setGhostNotesVisible(ghostButton_.getToggleState());
    };
    rateBox_.onChange = [this]
    {
        const auto rates = std::array { 0.5, 0.75, 1.0, 1.25 };
        const auto index = juce::jlimit(0, 3, rateBox_.getSelectedId() - 1);
        transport_.setPlaybackRate(rates[static_cast<std::size_t>(index)]);
    };

    playButton_.getProperties().set("emphasis", false);
    recordButton_.setComponentID("record");

    highwayModeButton_.setClickingTogglesState(true);
    highwayModeButton_.setToggleState(true, juce::dontSendNotification);
    editModeButton_.setClickingTogglesState(true);
    viewModeButton_.setClickingTogglesState(true);

    editModeButton_.onClick = [this] { setViewMode(ViewMode::edit); };
    viewModeButton_.onClick = [this] { setViewMode(ViewMode::view); };
    highwayModeButton_.onClick = [this] { setViewMode(ViewMode::highway3d); };

    openButton_.onClick = [this]
    {
        auto chooser = std::make_shared<juce::FileChooser>("Open song", juce::File(),
                                                          "*.gp5;*.gp;*.psarc;*.xml");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this, chooser](const juce::FileChooser& fc)
                             {
                                 const auto file = fc.getResult();
                                 if (file == juce::File())
                                     return;

                                 loadSongFile(file);
                             });
    };

    recordButton_.onClick = [this] { showStubMessage("Recorder"); };

    startButton_.onClick = [this] { transport_.seek(0.0); };
    rewindButton_.onClick = [this] { transport_.seek(transport_.getPositionSec() - 2.0); };
    playButton_.onClick = [this]
    {
        transport_.togglePlayPause();
        playButton_.setButtonText(transport_.isPlaying() ? "Pause" : "Play");
        playButton_.getProperties().set("emphasis", transport_.isPlaying());
        playButton_.repaint();
    };
    forwardButton_.onClick = [this] { transport_.seek(transport_.getPositionSec() + 2.0); };
    endButton_.onClick = [this] { transport_.seek(transport_.getDurationSec()); };

    loopButton_.onClick = [this]
    {
        if (loopButton_.getToggleState())
            transport_.setLoopRegion(0.0, transport_.getDurationSec() * 0.5, true);
        else
            transport_.clearLoop();
    };

    transport_.setListener([this] { updateTimeDisplay(); });

    if (initialSong.existsAsFile())
        loadSongFile(initialSong);
    else if (const auto defaultPsarc = ingest::findDefaultPsarc(); defaultPsarc.existsAsFile())
        loadSongFile(defaultPsarc);
    else
        loadFixtureSong();

    setViewMode(ViewMode::highway3d);
    setSize(1280, 800);
    startTimerHz(30);

    const auto disableFocus = [](auto& self, juce::Component& component) -> void
    {
        component.setWantsKeyboardFocus(false);
        for (auto* child : component.getChildren())
            self(self, *child);
    };
    for (auto* child : getChildren())
        disableFocus(disableFocus, *child);
}

MainComponent::~MainComponent()
{
    persistSessionSettings();
    appProperties_.saveIfNeeded();
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

void MainComponent::initSessionSettings()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "ToanJam";
    options.filenameSuffix = "settings";
    options.osxLibrarySubFolder = "Application Support";
    options.folderName = "ToanJam";
    appProperties_.setStorageParameters(options);
}

void MainComponent::loadSessionSettings()
{
    auto* settings = appProperties_.getUserSettings();
    if (settings == nullptr)
        return;

    const auto volume = juce::jlimit(0.0f, 1.0f, static_cast<float>(settings->getDoubleValue("volume", 0.5)));
    const auto grid = juce::jlimit(0.0f, 1.0f, static_cast<float>(settings->getDoubleValue("gridOpacity", 0.42)));
    const auto strings = juce::jlimit(0.0f, 1.0f, static_cast<float>(settings->getDoubleValue("stringOpacity", 0.70)));
    const auto numbers = juce::jlimit(0.0f, 1.0f, static_cast<float>(settings->getDoubleValue("numberOpacity", 1.0)));

    volumeKnob_.setValue(volume, juce::dontSendNotification);
    gridOpacityKnob_.setValue(grid, juce::dontSendNotification);
    numberOpacityKnob_.setValue(numbers, juce::dontSendNotification);
    stringOpacityKnob_.setValue(strings, juce::dontSendNotification);
}

void MainComponent::persistSessionSettings()
{
    auto* settings = appProperties_.getUserSettings();
    if (settings == nullptr)
        return;

    settings->setValue("volume", static_cast<double>(volumeKnob_.getValue()));
    settings->setValue("gridOpacity", static_cast<double>(gridOpacityKnob_.getValue()));
    settings->setValue("numberOpacity", static_cast<double>(numberOpacityKnob_.getValue()));
    settings->setValue("stringOpacity", static_cast<double>(stringOpacityKnob_.getValue()));
}

void MainComponent::loadFixtureSong()
{
    applySong(makeFixtureSong(), "Loaded fixture song");
}

void MainComponent::loadSongFile(const juce::File& file)
{
    if (file.getFileExtension().equalsIgnoreCase(".psarc"))
    {
        transport_.pause();
        highway_.setSong(nullptr);

        try
        {
            const auto result = ingest::loadImportedSong(file);
            if (!result.ok())
            {
                highway_.setSong(&song_);
                juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::WarningIcon,
                                                       "Import failed",
                                                       juce::String(result.error));
                return;
            }

            applySong(result.song, "Loaded " + file.getFileName());
            if (!result.audioError.empty())
                juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::InfoIcon,
                                                       "Audio",
                                                       juce::String(result.audioError));
        }
        catch (const std::exception& ex)
        {
            highway_.setSong(&song_);
            juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::WarningIcon,
                                                   "Import failed",
                                                   juce::String(ex.what()));
        }
        return;
    }

    juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::InfoIcon,
                                           "Import",
                                           "Import for " + file.getFileName() + " is not implemented yet.");
}

void MainComponent::applySong(const Song& song, const juce::String& statusMessage)
{
    transport_.pause();
    highway_.setSong(nullptr);

    song_ = song;
    transport_.setDurationSec(song_.durationSec());
    transport_.seek(0.0);
    if (song_.backingAudioPath.has_value())
        transport_.loadBackingFile(*song_.backingAudioPath);
    else
        transport_.loadBackingFile({});
    rebuildExtraKnobs();
    highway_.setSong(&song_);
    setActiveTrack(0);
    refreshTrackBox();
    titleLabel_.setText(juce::String(song_.artist) + " - " + juce::String(song_.title), juce::dontSendNotification);
    bpmLabel_.setText(juce::String(song_.bpmAt(0.0), 0), juce::dontSendNotification);
    seekSlider_.setRange(0.0, juce::jmax(0.001, transport_.getDurationSec()), 0.001);
    seekSlider_.setValue(0.0, juce::dontSendNotification);
    updateTimeDisplay();

    juce::ignoreUnused(statusMessage);
}

void MainComponent::refreshTrackBox()
{
    trackBox_.clear(juce::dontSendNotification);

    if (song_.tracks.empty())
    {
        trackBox_.addItem("No tracks", 1);
        trackBox_.setSelectedId(1, juce::dontSendNotification);
        trackBox_.setEnabled(false);
        updateGhostButton();
        return;
    }

    for (std::size_t i = 0; i < song_.tracks.size(); ++i)
    {
        auto name = juce::String(song_.tracks[i].name);
        if (name.isEmpty())
            name = "Track " + juce::String(static_cast<int>(i + 1));
        trackBox_.addItem(name, static_cast<int>(i + 1));
    }

    trackBox_.setEnabled(true);
    trackBox_.setSelectedId(static_cast<int>(activeTrackIndex_ + 1), juce::dontSendNotification);
    updateGhostButton();
}

void MainComponent::updateGhostButton()
{
    const auto hasPartner = song_.ghostPartnerIndex(activeTrackIndex_).has_value();
    ghostButton_.setEnabled(hasPartner);
    if (!hasPartner && ghostButton_.getToggleState())
    {
        ghostButton_.setToggleState(false, juce::dontSendNotification);
        highway_.setGhostNotesVisible(false);
    }
}

void MainComponent::setActiveTrack(std::size_t index)
{
    if (song_.tracks.empty())
    {
        activeTrackIndex_ = 0;
        highway_.setActiveTrackIndex(0);
        updateGhostButton();
        return;
    }

    activeTrackIndex_ = juce::jlimit(static_cast<std::size_t>(0), song_.tracks.size() - 1, index);
    highway_.setActiveTrackIndex(activeTrackIndex_);
    if (trackBox_.getNumItems() > 0 && trackBox_.getSelectedId() != static_cast<int>(activeTrackIndex_ + 1))
        trackBox_.setSelectedId(static_cast<int>(activeTrackIndex_ + 1), juce::dontSendNotification);
    updateGhostButton();
}

void MainComponent::setViewMode(ViewMode mode)
{
    viewMode_ = mode;
    editModeButton_.setToggleState(mode == ViewMode::edit, juce::dontSendNotification);
    viewModeButton_.setToggleState(mode == ViewMode::view, juce::dontSendNotification);
    highwayModeButton_.setToggleState(mode == ViewMode::highway3d, juce::dontSendNotification);

    highway_.setVisible(mode == ViewMode::highway3d);
    editStub_.setVisible(mode == ViewMode::edit);
    viewStub_.setVisible(mode == ViewMode::view);

    const auto showHighwayKnobs = mode == ViewMode::highway3d;
    gridOpacityKnob_.setVisible(showHighwayKnobs);
    numberOpacityKnob_.setVisible(showHighwayKnobs);
    stringOpacityKnob_.setVisible(showHighwayKnobs);
    resized();
}

void MainComponent::setBottomPage(int pageId)
{
    mixerStub_.setVisible(pageId == 1);
    scoreStub_.setVisible(pageId == 2);
    timelineStub_.setVisible(pageId == 3);
    pluginStub_.setVisible(pageId == 4);
}

void MainComponent::rebuildExtraKnobs()
{
    extraKnobs_.clear();
    resized();
    repaint();
}

void MainComponent::updateTimeDisplay()
{
    const auto position = transport_.getPositionSec();
    timeReadout_.setElapsedSec(position);
    if (!scrubbing_)
        seekSlider_.setValue(position, juce::dontSendNotification);
}

void MainComponent::showStubMessage(const juce::String& feature)
{
    juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::InfoIcon, feature, feature + " is not implemented yet.");
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black);
    g.setColour(juce::Colour(0xff242424));

    g.fillRect(0, kTopBarHeight, getWidth(), 1);
    g.fillRect(0, getHeight() - kBottomPanelHeight, getWidth(), 1);

    const auto bottomY = getHeight() - kBottomPanelHeight;
    auto dividerX = kVolumeStripWidth;
    g.fillRect(dividerX, bottomY, 1, kBottomPanelHeight);
    for (size_t i = 0; i < extraKnobs_.size(); ++i)
    {
        dividerX += 1 + kVolumeStripWidth;
        g.fillRect(dividerX, bottomY, 1, kBottomPanelHeight);
    }

    if (viewMode_ == ViewMode::highway3d)
        g.fillRect(getWidth() - kOpacityStripWidth * 2, bottomY, 1, kBottomPanelHeight);
}

void MainComponent::resized()
{
    auto bounds = getLocalBounds();
    auto top = bounds.removeFromTop(kTopBarHeight).reduced(8, 6);
    const auto y = top.getY();
    const auto h = top.getHeight();

    openButton_.setBounds(top.removeFromLeft(48));
    top.removeFromLeft(6);
    trackBox_.setBounds(top.removeFromLeft(112));
    top.removeFromLeft(4);
    ghostButton_.setBounds(top.removeFromLeft(48));
    top.removeFromLeft(8);

    highwayModeButton_.setBounds(top.removeFromRight(42));
    viewModeButton_.setBounds(top.removeFromRight(42));
    editModeButton_.setBounds(top.removeFromRight(42));
    top.removeFromRight(6);
    levelSlider_.setBounds(top.removeFromRight(14));
    top.removeFromRight(6);
    timeReadout_.setBounds(top.removeFromRight(90));
    top.removeFromRight(4);
    bpmLabel_.setBounds(top.removeFromRight(30));
    timeSigLabel_.setBounds(top.removeFromRight(26));
    top.removeFromRight(8);

    recordButton_.setBounds(top.removeFromRight(30));
    top.removeFromRight(3);
    countInButton_.setBounds(top.removeFromRight(40));
    top.removeFromRight(3);
    metronomeButton_.setBounds(top.removeFromRight(40));
    top.removeFromRight(3);
    rateBox_.setBounds(top.removeFromRight(46));
    top.removeFromRight(3);
    loopButton_.setBounds(top.removeFromRight(40));
    top.removeFromRight(8);

    constexpr int navW = 24;
    constexpr int playW = 48;
    constexpr int gap = 3;
    const auto seekW = juce::jlimit(72, 128, top.getWidth() / 4);
    const auto transportW = navW * 4 + playW + gap * 4 + 8 + seekW;
    auto transport = top.removeFromRight(juce::jmin(transportW, juce::jmax(0, top.getWidth() - 48)));
    top.removeFromRight(8);
    titleLabel_.setBounds(top);

    auto x = transport.getX();
    placeAligned(x, y, h, startButton_, navW, gap);
    placeAligned(x, y, h, rewindButton_, navW, gap);
    placeAligned(x, y, h, playButton_, playW, gap);
    placeAligned(x, y, h, forwardButton_, navW, gap);
    placeAligned(x, y, h, endButton_, navW, 8);
    placeAligned(x, y, h, seekSlider_, seekW, 0);

    auto bottomArea = bounds.removeFromBottom(kBottomPanelHeight);
    volumeKnob_.setBounds(bottomArea.removeFromLeft(kVolumeStripWidth));
    for (auto& knob : extraKnobs_)
    {
        bottomArea.removeFromLeft(1);
        knob->setBounds(bottomArea.removeFromLeft(kVolumeStripWidth));
    }

    const auto showHighwayKnobs = viewMode_ == ViewMode::highway3d;
    if (showHighwayKnobs)
    {
        auto opacityArea = bottomArea.removeFromRight(kOpacityStripWidth * 2);
        auto topRow = opacityArea.removeFromTop(opacityArea.getHeight() / 2);
        gridOpacityKnob_.setBounds(topRow.removeFromRight(kOpacityStripWidth));
        numberOpacityKnob_.setBounds(opacityArea.removeFromLeft(kOpacityStripWidth));
        stringOpacityKnob_.setBounds(opacityArea);
    }

    bottomPanel_.setBounds(bottomArea);

    auto panelBounds = bottomPanel_.getLocalBounds();
    bottomPanelSelector_.setBounds(panelBounds.getWidth() - 124, 6, 116, 24);
    mixerStub_.setBounds(panelBounds);
    scoreStub_.setBounds(panelBounds);
    timelineStub_.setBounds(panelBounds);
    pluginStub_.setBounds(panelBounds);

    centerStack_.setBounds(bounds);
    highway_.setBounds(centerStack_.getLocalBounds());
    editStub_.setBounds(centerStack_.getLocalBounds());
    viewStub_.setBounds(centerStack_.getLocalBounds());
}

juce::StringArray MainComponent::getMenuBarNames()
{
    return { "File", "Edit", "View", "Track", "Transport", "Options", "Tools", "Help" };
}

juce::PopupMenu MainComponent::getMenuForIndex(int topLevelMenuIndex, const juce::String& menuName)
{
    juce::PopupMenu menu;

    if (menuName == "File")
    {
        menu.addItem(1, "Open...");
        menu.addItem(2, "Save...");
        menu.addSeparator();
        menu.addItem(3, "Quit");
    }
    else if (menuName == "View")
    {
        menu.addItem(10, "3D Mode");
        menu.addItem(11, "Viewer Mode");
        menu.addItem(12, "Editor Mode");
    }
    else if (menuName == "Track")
    {
        if (song_.tracks.empty())
        {
            menu.addItem(200, "No tracks", false);
        }
        else
        {
            for (std::size_t i = 0; i < song_.tracks.size(); ++i)
            {
                auto name = juce::String(song_.tracks[i].name);
                if (name.isEmpty())
                    name = "Track " + juce::String(static_cast<int>(i + 1));
                menu.addItem(200 + static_cast<int>(i), name, true, i == activeTrackIndex_);
            }
        }
    }
    else if (menuName == "Transport")
    {
        menu.addItem(20, "Play / Pause");
        menu.addItem(21, "Stop");
    }
    else
    {
        menu.addItem(100 + topLevelMenuIndex, menuName + " (stub)");
    }

    return menu;
}

void MainComponent::menuItemSelected(int menuItemID, int topLevelMenuIndex)
{
    if (menuItemID == 1)
        openButton_.triggerClick();
    else if (menuItemID == 2)
        showStubMessage("Save");
    else if (menuItemID == 3)
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    else if (menuItemID == 10)
        setViewMode(ViewMode::highway3d);
    else if (menuItemID == 11)
        setViewMode(ViewMode::view);
    else if (menuItemID == 12)
        setViewMode(ViewMode::edit);
    else if (menuItemID == 20)
        playButton_.triggerClick();
    else if (menuItemID == 21)
        transport_.stop();
    else if (menuItemID >= 200 && menuItemID < 200 + static_cast<int>(song_.tracks.size()))
        setActiveTrack(static_cast<std::size_t>(menuItemID - 200));
    else
        showStubMessage(getMenuBarNames()[topLevelMenuIndex]);
}

bool MainComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& path : files)
    {
        const auto ext = juce::File(path).getFileExtension().toLowerCase();
        if (ext == ".gp5" || ext == ".gp" || ext == ".psarc" || ext == ".xml"
            || ext == ".musicxml")
            return true;
    }

    return false;
}

void MainComponent::filesDropped(const juce::StringArray& files, int, int)
{
    if (!files.isEmpty())
        loadSongFile(juce::File(files[0]));
}

bool MainComponent::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
    {
        playButton_.triggerClick();
        return true;
    }
    if (key == juce::KeyPress::leftKey)
    {
        rewindButton_.triggerClick();
        return true;
    }
    if (key == juce::KeyPress::rightKey)
    {
        forwardButton_.triggerClick();
        return true;
    }

    return false;
}

void MainComponent::visibilityChanged()
{
    if (isShowing())
        grabKeyboardFocus();
}

void MainComponent::startHighwayLivePlay()
{
    highwayLivePlay_ = true;
    livePlayUntilMs_ = juce::Time::getMillisecondCounterHiRes() + 12000.0;
    transport_.seek(11.0);
    transport_.play();
}

void MainComponent::startHighwayScan()
{
    highwayScan_ = true;
    scanPosSec_ = 0.0;
    transport_.pause();
    transport_.seek(0.0);
}

void MainComponent::timerCallback()
{
    if (highwayLivePlay_ && juce::Time::getMillisecondCounterHiRes() >= livePlayUntilMs_)
    {
        highwayLivePlay_ = false;
        transport_.pause();
        if (auto* app = juce::JUCEApplication::getInstance())
            app->systemRequestedQuit();
    }

    if (highwayScan_)
    {
        scanPosSec_ += 0.50;
        const auto duration = transport_.getDurationSec();
        if (scanPosSec_ >= duration)
        {
            highwayScan_ = false;
            juce::Logger::writeToLog("highway scan complete");
            if (auto* app = juce::JUCEApplication::getInstance())
                app->systemRequestedQuit();
        }
        else
        {
            transport_.seek(scanPosSec_);
        }
    }

    updateTimeDisplay();
    volumeKnob_.pushPeak(transport_.consumeOutputPeak());
    playButton_.setButtonText(transport_.isPlaying() ? "Pause" : "Play");
    playButton_.getProperties().set("emphasis", transport_.isPlaying());
    playButton_.repaint();
}

} // namespace toanjam

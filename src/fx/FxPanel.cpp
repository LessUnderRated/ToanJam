#include "fx/FxPanel.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kMargin = 10;
constexpr int kBarHeight = 34;
constexpr int kMeterColumn = 26;
constexpr double kClipHoldSec = 3.0;
constexpr const char* kSoundFiles = "wav;aif;aiff;flac";
} // namespace

FxPanel::FxPanel(FxSession& session, PresetSwitcher& switcher, SongDocument& document, TransportEngine& transport)
    : ModulePanel(document, transport), session_(session), switcher_(switcher), bar_(session), strip_(session), editor_(session)
{
    setIdleRate(30); // the guitar moves the meters without the song playing
    for (auto* child : std::initializer_list<juce::Component*> { &bar_, &strip_, &editor_, &inputMeter_, &outputMeters_[0], &outputMeters_[1] })
        addAndMakeVisible(*child);
    strip_.onSelect = [this](FxModule module) { editor_.show(module); };
    bar_.onSongParts = [this]
    {
        songPartsMenu(switcher_, session_, *document_.score(), document_.timeline(), transport_.getPositionSec())
            .showMenuAsync(juce::PopupMenu::Options().withTargetComponent(bar_.songParts()));
    };
    editor_.onLoadImpulse = [this]
    {
        chooser_ = std::make_unique<juce::FileChooser>("Load an impulse response", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
                                                       "*.wav;*.aif;*.aiff;*.flac");
        chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& chooser)
        {
            if (const auto file = chooser.getResult(); file != juce::File())
                loadImpulse(file);
        });
    };
    session_.addChangeListener(&sessionListener_);
    refresh();
}

FxPanel::~FxPanel() { session_.removeChangeListener(&sessionListener_); }

void FxPanel::refresh()
{
    shownParts_ = switcher_.map().entries.size();
    bar_.refresh(static_cast<int>(shownParts_));
    strip_.refresh();
    editor_.refresh();
}

void FxPanel::loadImpulse(const juce::File& file)
{
    bar_.report(session_.loadImpulse(file));
    strip_.select(FxModule::cabinet);
}

void FxPanel::frame()
{
    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const auto elapsed = juce::jlimit(0.0, 0.25, now - std::exchange(lastFrameSec_, now));
    auto& chain = *session_.chain();
    const auto peak = chain.consumeInputPeak();
    if (chain.consumeClippedSamples() > 0)
        clippedSec_ = now;
    inputMeter_.advance(peak, elapsed);

    const auto fall = juce::Decibels::decibelsToGain(static_cast<float>(-40.0 * elapsed));
    const auto shown = [](float gain) { return std::round(juce::Decibels::gainToDecibels(gain, -100.0f) * 2.0f) * 0.5f; };
    FxLevels levels;
    inputPeak_ = juce::jmax(peak, inputPeak_ * fall);
    levels.inputDb = shown(inputPeak_);
    for (std::size_t side = 0; side < outputMeters_.size(); ++side)
    {
        const auto out = chain.consumeOutputPeak(static_cast<int>(side));
        outputMeters_[side].advance(out, elapsed);
        outputPeak_[side] = juce::jmax(out, outputPeak_[side] * fall);
        levels.outputDb[side] = shown(outputPeak_[side]);
    }
    levels.gateOpen = chain.isGateOpen();
    levels.reductionDb = std::round(chain.compressorReductionDb() * 10.0f) * 0.1f;
    levels.clipping = now - clippedSec_ < kClipHoldSec;
    strip_.setLevels(levels);
    editor_.setLevels(levels);
    bar_.setClipping(levels.clipping);
    editor_.setBpm(std::round(document_.song()->bpmAt(transport_.getPositionSec()) * transport_.getPlaybackRate() * 10.0) / 10.0);
    if (shownParts_ != switcher_.map().entries.size())
        refresh();
}

bool FxPanel::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::pageUpKey || key == juce::KeyPress::pageDownKey)
    {
        session_.step(key == juce::KeyPress::pageDownKey ? 1 : -1);
        return true;
    }
    if (key == juce::KeyPress('f', juce::ModifierKeys::commandModifier, 0))
    {
        bar_.openBrowser();
        return true;
    }
    return false;
}

bool FxPanel::isInterestedInFileDrag(const juce::StringArray& files)
{
    // Other sound files are for the window behind, which plays them as the backing track.
    const juce::File file(files[0]);
    return files.size() == 1 && (file.hasFileExtension("json") || (file.hasFileExtension(kSoundFiles) && strip_.selected() == FxModule::cabinet));
}

void FxPanel::filesDropped(const juce::StringArray& files, int, int)
{
    const juce::File file(files[0]);
    if (file.hasFileExtension("json"))
        bar_.importFile(file);
    else
        loadImpulse(file);
}

void FxPanel::resized()
{
    auto area = getLocalBounds().reduced(kMargin, 0);
    bar_.setBounds(area.removeFromTop(kBarHeight));
    area.removeFromBottom(6);

    const auto labels = 14;
    auto left = area.removeFromLeft(kMeterColumn), right = area.removeFromRight(kMeterColumn);
    inputMeter_.setBounds(left.withTrimmedBottom(labels).removeFromLeft(10));
    right = right.withTrimmedBottom(labels).removeFromRight(18);
    outputMeters_[0].setBounds(right.removeFromLeft(8));
    outputMeters_[1].setBounds(right.removeFromRight(8));

    // The chain gets about a third: names alone when low, larger signs when there is room.
    strip_.setBounds(area.removeFromTop(juce::jlimit(34, 84, area.getHeight() * 2 / 5)));
    area.removeFromTop(6);
    editor_.setBounds(area);
}

void FxPanel::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    g.setColour(palette.muted);
    g.setFont(Theme::uiFont(10.5f));
    const auto y = getHeight() - 6 - 14;
    g.drawText("In", inputMeter_.getX() - 4, y + 1, 18, 14, juce::Justification::centred, false);
    g.drawText("Out", outputMeters_[0].getX() - 3, y + 1, 24, 14, juce::Justification::centred, false);
}

} // namespace toanjam

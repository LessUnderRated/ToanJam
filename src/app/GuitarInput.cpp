#include "app/GuitarInput.h"

#include "app/Theme.h"

namespace toanjam
{

namespace
{
constexpr int kFeedHz = 60;
constexpr int kMaxFeed = 8192; // samples per tick; more than a slow frame at 192 kHz needs
constexpr int kStereoItem = 1000;
} // namespace

LiveTuner::LiveTuner(SongDocument& document, TransportEngine& transport)
    : transport_(transport)
    , tuner_(document)
    , samples_(static_cast<std::size_t>(kMaxFeed))
    , timer_(*this, kFeedHz, [this] { feed(); })
{
    addAndMakeVisible(tuner_);
    setSize(460, 360);
}

LiveTuner::~LiveTuner()
{
    listen(false);
}

void LiveTuner::visibilityChanged()
{
    listen(isShowing());
}

void LiveTuner::listen(bool on)
{
    if (on && !transport_.isInputEnabled())
    {
        problem_ = transport_.setInputEnabled(true);
        openedInput_ = problem_.isEmpty();
        repaint();
    }
    else if (!on && std::exchange(openedInput_, false) && !transport_.isMonitoringEnabled()
             && !transport_.getRecordingStatus().active)
    {
        transport_.setInputEnabled(false);
    }
}

void LiveTuner::feed()
{
    listen(true); // the window may have become visible without this component hearing of it
    const auto total = transport_.readInput(nullptr, 0);
    const auto fresh = static_cast<int>(juce::jlimit<std::int64_t>(0, kMaxFeed, total - received_));
    received_ = total;
    if (fresh == 0)
        return;
    transport_.readInput(samples_.data(), fresh);
    tuner_.pushSamples(samples_.data(), fresh, transport_.getSampleRate());
}

void LiveTuner::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    if (problem_.isEmpty())
        return;
    g.setColour(palette.record);
    g.setFont(Theme::uiFont(13.0f));
    g.drawFittedText(problem_, getLocalBounds().removeFromBottom(26).reduced(12, 0), juce::Justification::centred, 1);
}

void LiveTuner::resized()
{
    tuner_.setBounds(getLocalBounds().withTrimmedBottom(problem_.isEmpty() ? 0 : 26));
}

AudioPage::AudioPage(TransportEngine& transport)
    : transport_(transport)
    , selector_(transport.getDeviceManager(), 0, 2, 0, 2, false, false, true, false)
{
    channelBox_.setTitle("Guitar input");
    channelBox_.onChange = [this]
    {
        const auto id = channelBox_.getSelectedId();
        if (id > 0)
            transport_.setInputChannel((id - 1) % kStereoItem, id > kStereoItem);
    };
    monitorButton_.setToggleState(transport_.isMonitoringEnabled(), juce::dontSendNotification);
    monitorButton_.onClick = [this]
    {
        const auto on = monitorButton_.getToggleState();
        const auto error = on ? transport_.setInputEnabled(true) : juce::String();
        transport_.setMonitoringEnabled(on && error.isEmpty());
        monitorButton_.setToggleState(transport_.isMonitoringEnabled(), juce::dontSendNotification);
        problem_.setText(error, juce::dontSendNotification);
    };
    problem_.setColour(juce::Label::textColourId, Theme::of(*this).record);

    for (auto* child : std::initializer_list<juce::Component*> { &selector_, &channelLabel_, &channelBox_, &monitorButton_, &problem_ })
        addAndMakeVisible(*child);
    transport_.getDeviceManager().addChangeListener(this);
    refreshChannels();
}

AudioPage::~AudioPage()
{
    transport_.getDeviceManager().removeChangeListener(this);
}

void AudioPage::refreshChannels()
{
    const auto names = transport_.getInputChannelNames();
    channelBox_.clear(juce::dontSendNotification);
    for (int i = 0; i < names.size(); ++i)
        channelBox_.addItem(names[i], i + 1);
    for (int i = 0; i + 1 < names.size(); i += 2)
        channelBox_.addItem(names[i] + " + " + names[i + 1], kStereoItem + i + 1);
    channelBox_.setTextWhenNothingSelected(names.isEmpty() ? "Choose an input device above" : "Choose");
    channelBox_.setEnabled(!names.isEmpty());
    if (transport_.getInputChannel() < names.size())
        channelBox_.setSelectedId(transport_.getInputChannel() + 1 + (transport_.isInputStereo() ? kStereoItem : 0),
                                  juce::dontSendNotification);
}

void AudioPage::resized()
{
    auto area = getLocalBounds();
    auto bottom = area.removeFromBottom(100);
    selector_.setBounds(area);
    auto row = bottom.removeFromTop(34);
    channelBox_.setBounds(row.removeFromRight(juce::jmin(280, row.getWidth() / 2)).reduced(0, 3));
    channelLabel_.setBounds(row);
    monitorButton_.setBounds(bottom.removeFromTop(32));
    problem_.setBounds(bottom);
}

} // namespace toanjam

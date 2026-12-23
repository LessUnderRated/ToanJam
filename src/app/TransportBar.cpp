#include "app/TransportBar.h"

#include "app/Commands.h"
#include "app/Theme.h"

namespace toanjam
{

const std::vector<int>& TransportBar::ratePercentages()
{
    static const std::vector<int> rates { 25, 40, 50, 60, 70, 75, 80, 85, 90, 95, 100, 110, 125, 150, 200 };
    return rates;
}

TransportBar::TransportBar(TransportEngine& transport, juce::ApplicationCommandManager& commands)
    : transport_(transport)
    , commands_(commands)
{
    add(player_, Icon::toStart, "To start", transportToStart);
    add(player_, Icon::back, "Back one bar", transportBack);
    add(player_, Icon::stop, "Stop", transportStop);
    playButton_ = &add(player_, Icon::play, "Play or pause", transportPlay);
    add(player_, Icon::forward, "Forward one bar", transportForward);
    add(player_, Icon::toEnd, "To end", transportToEnd);
    add(practice_, Icon::loop, "Loop the selected bars", transportLoop);
    add(practice_, Icon::trainer, "Speed trainer", transportTrainer);
    add(practice_, Icon::metronome, "Metronome", transportMetronome);
    add(practice_, Icon::countIn, "Count in", transportCountIn);
    add(recording_, Icon::record, "Record", transportRecord).setOnColour(Palette::dark().record);

    rateLabel_.setFont(Theme::uiFont(13.0f));
    rateLabel_.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(rateLabel_);

    rateBox_.setTitle("Playback speed");
    rateBox_.setTooltip("Playback speed. Pitch does not change. Type any value from 25 to 200");
    rateBox_.setEditableText(true);
    for (const auto percent : ratePercentages())
        rateBox_.addItem(juce::String(percent) + "%", percent);
    rateBox_.onChange = [this] { applyRateText(); };
    addAndMakeVisible(rateBox_);
    update();
}

IconButton& TransportBar::add(std::vector<std::unique_ptr<IconButton>>& group, Icon icon, const juce::String& tip,
                              juce::CommandID command)
{
    auto& button = *group.emplace_back(std::make_unique<IconButton>(icon, tip));
    button.setCommandToTrigger(&commands_, command, true);
    addAndMakeVisible(button);
    return button;
}

void TransportBar::applyRateText()
{
    const auto percent = rateBox_.getText().retainCharacters("0123456789.").getDoubleValue();
    if (percent > 0.0)
        transport_.setPlaybackRate(percent / 100.0);
    shownPercent_ = 0;
    update();
}

void TransportBar::nudgeRate(int steps)
{
    const auto& rates = ratePercentages();
    const auto current = juce::roundToInt(transport_.getPlaybackRate() * 100.0);
    auto index = static_cast<int>(std::lower_bound(rates.begin(), rates.end(), current) - rates.begin());
    if (steps > 0 && index < static_cast<int>(rates.size()) && rates[static_cast<std::size_t>(index)] > current)
        --steps; // between two presets, going up lands on the next one
    index = juce::jlimit(0, static_cast<int>(rates.size()) - 1, index + steps);
    transport_.setPlaybackRate(rates[static_cast<std::size_t>(index)] / 100.0);
    update();
}

void TransportBar::update()
{
    playButton_->setIcon(transport_.isPlaying() ? Icon::pause : Icon::play);

    const auto percent = juce::roundToInt(transport_.getPlaybackRate() * 100.0);
    if (percent != shownPercent_ && !rateBox_.hasKeyboardFocus(true))
    {
        shownPercent_ = percent;
        rateBox_.setText(juce::String(percent) + "%", juce::dontSendNotification);
    }
}

void TransportBar::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.surface);
    g.setColour(palette.line);
    g.fillRect(0, 0, getWidth(), 1);
    for (const auto x : dividers_)
        g.fillRect(x, 12, 1, getHeight() - 24);
}

void TransportBar::resized()
{
    constexpr int buttonWidth = 36;
    constexpr int gap = 14;
    constexpr int rateWidth = 46 + 6 + 78;
    const auto count = static_cast<int>(player_.size() + practice_.size() + recording_.size());
    auto area = getLocalBounds().withSizeKeepingCentre(count * buttonWidth + rateWidth + gap * 4, getHeight() - 10);

    for (auto& button : player_)
        button->setBounds(area.removeFromLeft(buttonWidth));
    dividers_[0] = area.getX() + gap / 2;
    area.removeFromLeft(gap);
    rateLabel_.setBounds(area.removeFromLeft(46));
    area.removeFromLeft(6);
    rateBox_.setBounds(area.removeFromLeft(78).withSizeKeepingCentre(78, 26));
    area.removeFromLeft(gap);
    for (auto& button : practice_)
        button->setBounds(area.removeFromLeft(buttonWidth));
    dividers_[1] = area.getX() + gap / 2;
    area.removeFromLeft(gap);
    for (auto& button : recording_)
        button->setBounds(area.removeFromLeft(buttonWidth));
}

} // namespace toanjam

#pragma once

#include <JuceHeader.h>

#include "app/Icons.h"
#include "audio/TransportEngine.h"

namespace toanjam
{

// Playback controls. Buttons fire app commands, so keys and menus stay in step.
class TransportBar final : public juce::Component
{
public:
    TransportBar(TransportEngine& transport, juce::ApplicationCommandManager& commands);

    void update(); // call from the UI timer
    void nudgeRate(int steps);

    static const std::vector<int>& ratePercentages();

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    IconButton& add(std::vector<std::unique_ptr<IconButton>>& group, Icon icon, const juce::String& tip,
                    juce::CommandID command);
    void applyRateText();

    TransportEngine& transport_;
    juce::ApplicationCommandManager& commands_;
    std::vector<std::unique_ptr<IconButton>> player_;
    std::vector<std::unique_ptr<IconButton>> practice_;
    std::vector<std::unique_ptr<IconButton>> recording_;
    IconButton* playButton_ = nullptr;
    juce::Label rateLabel_ { {}, "Speed" };
    juce::ComboBox rateBox_;
    int shownPercent_ = 0;
    int dividers_[2] {};
};

} // namespace toanjam

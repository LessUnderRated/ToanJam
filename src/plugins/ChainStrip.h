#pragma once

#include <array>

#include <JuceHeader.h>

#include "modules/LevelMeter.h"
#include "plugins/PluginChain.h"

namespace toanjam
{

// Level control at one end of the chain: a fader with a stereo meter, and mute at the output.
class ChainStrip final : public juce::Component
{
public:
    static constexpr int kWidth = 78;

    ChainStrip(PluginChain& chain, bool isOutput);

    void advance(double elapsedSec); // meters, and gains changed elsewhere

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    PluginChain& chain_;
    const bool isOutput_;
    std::unique_ptr<juce::Slider> fader_;
    std::array<LevelMeter, 2> meters_;
    std::unique_ptr<juce::Button> mute_; // null at the input
    juce::Rectangle<int> readout_;
};

} // namespace toanjam

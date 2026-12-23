#pragma once

#include <functional>

#include <JuceHeader.h>

namespace toanjam
{

// Shows a colour and lets the user change it: a few to pick from, or any other. The first of
// them is the colour the app comes with. Reports every step while a colour is being found.
class ColourButton final : public juce::Button
{
public:
    ColourButton(const juce::String& name, juce::Colour colour, juce::Colour original, std::function<void(juce::Colour)> changed);

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    void clicked() override;

private:
    juce::Colour colour_;
    const juce::Colour original_;
    const std::function<void(juce::Colour)> changed_;
};

} // namespace toanjam

#pragma once

#include <JuceHeader.h>

namespace toanjam
{

enum class Icon
{
    toStart, back, stop, play, pause, forward, toEnd,
    loop, trainer, metronome, countIn, record, recordSettings,
    library, open, save, undo, redo, tuner,
    edit, view, sheet, measure, highway, chevronDown, chevronUp, settings
};

// Icons are drawn on a 24 x 24 grid.
void drawIcon(juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour);

class IconButton final : public juce::Button
{
public:
    IconButton(Icon icon, const juce::String& tooltip);

    void setIcon(Icon icon);
    void setOnColour(juce::Colour colour) { onColour_ = colour; } // icon colour while toggled on
    void setFilledWhenOn(bool filled) { filledWhenOn_ = filled; }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    Icon icon_;
    juce::Colour onColour_;
    bool filledWhenOn_ = false;
};

} // namespace toanjam

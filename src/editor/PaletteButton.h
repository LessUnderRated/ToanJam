#pragma once

#include "app/Theme.h"

namespace toanjam
{

// Button of the tool palette: a word, a music symbol, or a small drawing. It keeps the
// keyboard focus where the score is and shows whether its command is on for the selection.
class PaletteButton final : public juce::TextButton
{
public:
    using Draw = std::function<void(juce::Graphics&, juce::Rectangle<float>, juce::Colour)>;

    explicit PaletteButton(const juce::String& text = {});

    void setGlyph(char32_t code, float pixelsPerSpace);
    void setDrawing(Draw draw) { draw_ = std::move(draw); }
    void setDropDown(bool dropDown) { dropDown_ = dropDown; } // small arrow: opens more choices
    void setLeftAligned(bool left) { leftAligned_ = left; }

    std::function<bool()> isOn;      // polled by refresh()
    std::function<bool()> isUsable;
    std::function<juce::String()> currentText;
    void refresh();

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    Draw draw_;
    bool dropDown_ = false;
    bool leftAligned_ = false;
};

// Centres a music glyph in an area.
void drawGlyphCentred(juce::Graphics& g, char32_t code, juce::Rectangle<float> area, float pixelsPerSpace);

} // namespace toanjam

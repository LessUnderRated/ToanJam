#pragma once

#include <map>

#include <JuceHeader.h>

namespace toanjam
{

// Writes filled shapes as a vector PDF. Coordinates are points from the top left of the page.
class PdfWriter
{
public:
    void beginPage(float width, float height);
    void fillPath(const juce::Path& path, const juce::AffineTransform& transform, juce::Colour colour);
    void fillRect(juce::Rectangle<float> area, juce::Colour colour);
    // Stores the outline once under `symbol` and stamps it wherever it is used again.
    void fillSymbol(int symbol, const juce::Path& path, const juce::AffineTransform& transform, juce::Colour colour);

    bool write(juce::OutputStream& out) const;

private:
    struct Page
    {
        float width = 0.0f, height = 0.0f;
        juce::MemoryOutputStream content;
        juce::Colour colour = juce::Colours::black;
    };

    void setColour(juce::Colour colour);

    std::vector<std::unique_ptr<Page>> pages_;
    std::map<int, juce::Path> symbols_;
};

} // namespace toanjam

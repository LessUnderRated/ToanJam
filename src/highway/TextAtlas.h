#pragma once

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include <JuceHeader.h>

namespace toanjam::highway
{

// Technique symbols, drawn as paths and kept in the atlas next to the letters.
enum class Mark : juce::juce_wchar
{
    hammerOn = 0xe000,
    pullOff,
    dead,
    accent,
    heavyAccent,
    vibrato,
    tremolo,
    harmonic,
    pinchHarmonic,
    bend,
    slideUp,
    slideDown,
    staccato,
    end
};

inline juce::String markText(Mark mark) { return juce::String::charToString(static_cast<juce::juce_wchar>(mark)); }

// Letters and symbols as signed distance fields, so that they stay sharp at any size and
// can carry an outline. Characters are added the first time they are asked for.
class TextAtlas
{
public:
    static constexpr int kSize = 1536;

    struct Glyph
    {
        // Quad and advance in units of the height of a capital, from the pen position on the baseline.
        float left = 0.0f;
        float bottom = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        float advance = 0.0f;
        float u0 = 0.0f;
        float v0 = 0.0f;
        float u1 = 0.0f;
        float v1 = 0.0f;
    };

    TextAtlas();

    const Glyph& glyph(juce::juce_wchar character);
    float width(const juce::String& text); // in capital heights

    const std::vector<std::uint8_t>& pixels() const { return pixels_; }
    int revision() const { return revision_; } // changes when pixels do

private:
    Glyph add(const juce::Path& path, float advance);

    juce::Font font_;
    float capHeight_ = 1.0f;
    std::vector<std::uint8_t> pixels_;
    std::unordered_map<juce::juce_wchar, Glyph> glyphs_;
    int used_ = 0;
    int revision_ = 0;
};

} // namespace toanjam::highway

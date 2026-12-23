#pragma once

#include <JuceHeader.h>

namespace toanjam
{

// How the 3D highway looks. Brightness and glow are multipliers of the designed look.
struct HighwaySettings
{
    static constexpr float kMinSeconds = 1.5f;
    static constexpr float kMaxSeconds = 8.0f;

    float visibleSeconds = 4.0f; // note speed: time from the horizon to the strings
    bool leftHanded = false;     // nut on the right
    bool lowStringAtBottom = false;
    bool colourBlindPalette = false;
    bool ghostNotes = false; // show the partner guitar part faintly
    float gridBrightness = 1.0f;
    float stringBrightness = 1.0f;
    float numberOpacity = 1.0f;
    float glow = 1.0f;

    bool operator==(const HighwaySettings&) const = default;

    juce::ValueTree toValueTree() const;
    // Missing or damaged values fall back to the defaults.
    static HighwaySettings fromValueTree(const juce::ValueTree& tree);
};

} // namespace toanjam

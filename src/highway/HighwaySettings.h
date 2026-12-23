#pragma once

#include <JuceHeader.h>

namespace toanjam
{

enum class HighwayLook
{
    stage, // solid blocks in a dark space, fret numbers standing on the board
    lane   // open frames with the fret number inside, the hand's frets strongly lit
};

enum class HighwayCamera
{
    still, // one framing for the whole track
    followHand
};

// How the 3D highway looks. Brightness and glow are multipliers of the designed look.
struct HighwaySettings
{
    static constexpr float kMinSeconds = 1.5f;
    static constexpr float kMaxSeconds = 8.0f;

    HighwayLook look = HighwayLook::stage;
    bool leftHanded = false; // mirrors the neck, so that the nut is on the right
    bool lowStringAtBottom = false;
    HighwayCamera camera = HighwayCamera::still;
    float visibleSeconds = 4.0f; // note speed: time from the horizon to the strings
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

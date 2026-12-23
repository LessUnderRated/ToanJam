#pragma once

#include <JuceHeader.h>

namespace toanjam
{

enum class HighwayLook
{
    stage, // solid tiles in the string colours with dark numbers
    lane   // dark tiles in coloured frames with white numbers
};

enum class HighwayCameraHeight
{
    low, // close to the strings, more depth
    high // looks down more, notes in a row stand further apart
};

enum class HighwayCamera
{
    still, // one framing for the whole track
    followHand
};

enum class HighwayBackdrop
{
    stars,
    snow, // falls while the song plays
    none
};

enum class HighwayGlow
{
    none,
    soft // a halo around what sounds, always behind the notes
};

// How the 3D highway looks. Brightness is a multiplier of the designed look.
struct HighwaySettings
{
    static constexpr float kMinSeconds = 1.5f;
    static constexpr float kMaxSeconds = 8.0f;
    static constexpr float kMinReveal = 0.5f;
    static constexpr float kMaxReveal = 4.0f;
    static constexpr float kMaxTransparency = 0.8f;

    HighwayLook look = HighwayLook::stage;
    HighwayCameraHeight cameraHeight = HighwayCameraHeight::low;
    float revealSeconds = 1.8f; // a note opens from a dash into its numbered tile this long before it is played
    float noteTransparency = 0.15f; // of the blocks; their numbers stay solid
    float stringTransparency = 0.0f;
    bool leftHanded = false; // mirrors the neck, so that the nut is on the right
    bool lowStringAtBottom = false;
    HighwayCamera camera = HighwayCamera::still;
    float visibleSeconds = 4.0f; // note speed: time from the horizon to the strings
    HighwayBackdrop backdrop = HighwayBackdrop::stars;
    HighwayGlow glow = HighwayGlow::none;
    bool colourBlindPalette = false;
    bool ghostNotes = false; // show the partner guitar part faintly
    float gridBrightness = 1.0f;
    float stringBrightness = 1.0f;

    bool operator==(const HighwaySettings&) const = default;

    juce::ValueTree toValueTree() const;
    // Missing or damaged values fall back to the defaults.
    static HighwaySettings fromValueTree(const juce::ValueTree& tree);
};

} // namespace toanjam

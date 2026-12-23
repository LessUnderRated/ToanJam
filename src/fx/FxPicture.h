#pragma once

#include <vector>

#include <JuceHeader.h>

#include "fx/FxSettings.h"

namespace toanjam
{

struct Palette;

// A module's sign, drawn on a 24 x 24 grid like the app's icons.
void drawFxGlyph(juce::Graphics& g, FxModule module, juce::Rectangle<float> area, juce::Colour colour);

// What the meters say right now.
struct FxLevels
{
    float inputDb = -100.0f;
    bool gateOpen = true;
    float reductionDb = 0.0f;
    std::array<float, 2> outputDb { -100.0f, -100.0f };
    bool clipping = false;

    bool operator==(const FxLevels&) const = default;
};

// Shows what the selected module does: a tone curve, the echoes in time, the shape of a decay.
class FxPicture final : public juce::Component
{
public:
    FxPicture() { setInterceptsMouseClicks(false, false); }

    void show(FxModule module, const FxSettings& settings, double bpm, const juce::File& impulseFile);
    void setLevels(const FxLevels& levels);

    void paint(juce::Graphics& g) override;

private:
    using Area = juce::Rectangle<float>;

    void paintInput(juce::Graphics& g, Area area, const Palette& palette);
    void paintCompressor(juce::Graphics& g, Area area, const Palette& palette);
    void paintDrive(juce::Graphics& g, Area area, const Palette& palette);
    void paintResponse(juce::Graphics& g, Area area, const Palette& palette);
    void paintModulation(juce::Graphics& g, Area area, const Palette& palette);
    void paintDelay(juce::Graphics& g, Area area, const Palette& palette);
    void paintReverb(juce::Graphics& g, Area area, const Palette& palette);
    void paintOutput(juce::Graphics& g, Area area, const Palette& palette);
    double responseDb(double hz) const;

    FxModule module_ = FxModule::amp;
    FxSettings settings_;
    double bpm_ = 120.0;
    FxLevels levels_;

    juce::String impulseKey_;
    std::vector<float> impulseDb_; // of the cabinet, evenly spaced over the pitch range drawn
};

} // namespace toanjam

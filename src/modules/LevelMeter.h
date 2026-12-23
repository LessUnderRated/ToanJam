#pragma once

#include <JuceHeader.h>

namespace toanjam
{

// Peak meter behaviour: rises at once, falls steadily, and remembers the last peak a while.
class MeterBallistics
{
public:
    static constexpr float kFloorDb = -60.0f;

    // Returns true when the picture changes.
    bool advance(float peak, double elapsedSec);
    float levelDb() const { return levelDb_; }
    float holdDb() const { return holdDb_; }

private:
    float levelDb_ = kFloorDb;
    float holdDb_ = kFloorDb;
    double holdLeftSec_ = 0.0;
};

class LevelMeter final : public juce::Component
{
public:
    LevelMeter() { setInterceptsMouseClicks(false, false); }

    void advance(float peak, double elapsedSec);
    void paint(juce::Graphics& g) override;

private:
    MeterBallistics ballistics_;
};

// Fader scale shared by meters and faders: 0 at the bottom, 1 at the top of the travel.
constexpr float kFaderTopDb = 3.5f; // gain 1.5
float faderPosition(float decibels);
float faderDecibels(float position);

} // namespace toanjam

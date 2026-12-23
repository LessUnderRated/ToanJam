#pragma once

#include <array>

#include "audio/AudioTypes.h"
#include "audio/Biquad.h"

namespace toanjam
{

// Runs the backing track's tone controls, gliding to new settings. Flat leaves every sample alone.
class BackingEqualizer
{
public:
    void prepare(double sampleRate);
    void process(const BackingEq& target, float* left, float* right, int frames);

private:
    struct Band
    {
        Biquad left, right;
        float gainDb = 0.0f;
    };

    double sampleRate_ = 48000.0;
    std::array<Band, BackingEq::bandCount> bands_ {};
};

} // namespace toanjam

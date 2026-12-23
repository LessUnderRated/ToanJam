#pragma once

#include <optional>
#include <vector>

#include "fx/FxSettings.h"

namespace toanjam::fx
{

constexpr double kLongestImpulseSec = 0.1;

struct ImpulseSamples
{
    std::vector<float> taps;
    double sampleRate = 48000.0;
};

// The response of a loudspeaker box and a close microphone, worked out from a description of
// its resonance, cone and size. No recordings are involved.
ImpulseSamples makeCabinetImpulse(CabModel model, double sampleRate);

// Reads the first channel of an audio file, without the silence some files start with, up to
// kLongestImpulseSec. Nothing when it cannot be read or is silent.
std::optional<ImpulseSamples> readImpulse(const juce::File& file);

// At another rate, and scaled so that a guitar comes out about as loud as it went in.
std::vector<float> fitImpulse(const ImpulseSamples& impulse, double sampleRate);

} // namespace toanjam::fx

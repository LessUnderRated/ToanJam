#pragma once

#include <vector>

#include <JuceHeader.h>

namespace toanjam
{

struct PitchEstimate
{
    double frequencyHz = 0.0; // 0 = no steady pitch
    double clarity = 0.0;     // 0-1, how periodic the sound is
    float level = 0.0f;       // RMS

    bool isPitched() const { return frequencyHz > 0.0; }
};

// Finds the pitch of a monophonic sound with the McLeod pitch method (McLeod and Wyvill,
// "A smarter way to find pitch", 2005): the first strong peak of a normalised
// autocorrelation, then refined on the furthest period that still fits the window.
// Covers B0 to E6 and beyond. Not thread safe; one instance per caller.
class PitchDetector
{
public:
    static constexpr double kMinHz = 28.0;
    static constexpr double kMaxHz = 1500.0;

    explicit PitchDetector(double sampleRate);

    int windowSize() const { return windowSize_; }
    double sampleRate() const { return sampleRate_; }

    // Reads windowSize() samples.
    PitchEstimate detect(const float* samples);

private:
    void computeCorrelation(const float* samples);
    double peakNear(int lag, int reach) const; // interpolated position, 0 when there is none

    const double sampleRate_;
    const int windowSize_;
    juce::dsp::FFT fft_;
    juce::dsp::IIR::Filter<float> lowPass_;
    std::vector<float> filtered_;
    std::vector<float> spectrum_;
    std::vector<float> correlation_; // normalised, by lag
};

} // namespace toanjam

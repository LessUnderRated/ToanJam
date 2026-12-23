#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include <JuceHeader.h>

namespace toanjam
{

// A backing file in memory. Its length is known at once; the samples arrive from a
// background thread, front to back, many times faster than they are played.
class BackingTrack
{
public:
    // Null when the file cannot be read.
    static std::shared_ptr<BackingTrack> open(const juce::File& file);
    static std::shared_ptr<BackingTrack> fromBuffer(juce::AudioBuffer<float> samples, double sampleRate);
    ~BackingTrack();

    double sampleRate() const { return sampleRate_; }
    juce::int64 lengthFrames() const { return samples_.getNumSamples(); }
    double lengthSec() const { return static_cast<double>(lengthFrames()) / sampleRate_; }

    // Frames decoded so far, counted from the start. Safe on any thread.
    juce::int64 readyFrames() const { return ready_.load(std::memory_order_acquire); }
    bool isReady() const { return readyFrames() >= lengthFrames(); }
    const float* channel(int index) const { return samples_.getReadPointer(juce::jmin(index, samples_.getNumChannels() - 1)); }

private:
    class Decoder;

    BackingTrack(juce::AudioBuffer<float> samples, double sampleRate, juce::int64 ready);

    juce::AudioBuffer<float> samples_;
    double sampleRate_;
    std::atomic<juce::int64> ready_;
    std::unique_ptr<Decoder> decoder_;
};

// The track as if it had been recorded at the device's sample rate. Reading is allocation
// free and works from any position; matching rates copy samples untouched.
class BackingReader
{
public:
    BackingReader(std::shared_ptr<const BackingTrack> track, double deviceRate);

    double deviceRate() const { return deviceRate_; }
    const std::shared_ptr<const BackingTrack>& track() const { return track_; }

    // Frames before the start, after the end or not yet decoded read as silence.
    void read(juce::int64 firstFrame, int frames, float* left, float* right) const;

private:
    static constexpr int kPhases = 256;

    void resample(juce::int64 firstFrame, int frames, const float* source, float* output) const;

    std::shared_ptr<const BackingTrack> track_;
    double deviceRate_;
    double ratio_;             // file frames per device frame
    int halfWidth_ = 0;        // of the interpolation kernel, in file frames
    std::vector<float> kernel_; // (kPhases + 1) rows of 2 * halfWidth_ taps
};

} // namespace toanjam

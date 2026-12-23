#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include <JuceHeader.h>

#include "audio/Limiter.h"
#include "audio/MixerStrip.h"

namespace toanjam
{

struct RecordingSettings
{
    // What goes into the file, added together. A single dry side is recorded in the centre.
    enum Source : std::uint32_t
    {
        inputLeft = 1,
        inputRight = 2,
        processedInput = 4, // after the play-along channel and the plugin host
        score = 8,
        backing = 16,
        metronome = 32 // and the count-in
    };

    juce::File file; // .wav, .flac or .ogg; an existing file is replaced
    std::uint32_t sources = processedInput | score | backing;
};

struct RecordingStatus
{
    bool active = false;
    double seconds = 0.0;
    float peak = 0.0f;      // highest level since the last query
    bool damaged = false;   // the disk could not keep up and samples were lost
    juce::File file;
};

// The signals of one chunk that a recording can pick from.
struct RecordBuses
{
    struct Stereo { const float* left; const float* right; };
    Stereo input, processed, score, backing, metronome;
};

// One take. The audio thread pushes into a lock-free queue; a background thread mixes,
// limits and writes. What the player heard is moved back by the round trip through the
// device, so a recorded guitar sits on the beat it was played to.
class Recording final : private juce::Thread
{
public:
    Recording(const RecordingSettings& settings, std::unique_ptr<juce::AudioFormatWriter> writer, int roundTripFrames);
    ~Recording() override;

    void push(const RecordBuses& buses, int frames); // audio thread
    void finish(); // call once the audio thread has let go; the file is complete on return

    double sampleRate() const { return sampleRate_; }
    RecordingStatus status();

private:
    void run() override;
    void drain();

    enum Lane { liveLeft, liveRight, playedLeft, playedRight, laneCount };

    RecordingSettings settings_;
    std::unique_ptr<juce::AudioFormatWriter> writer_;
    double sampleRate_;
    juce::AbstractFifo fifo_;
    juce::AudioBuffer<float> queue_;
    juce::AudioBuffer<float> mix_;
    std::vector<float> delay_; // interleaved stereo
    std::size_t delayIndex_ = 0;
    Limiter limiter_;
    PeakMeter meter_;
    std::atomic<std::int64_t> framesQueued_ { 0 };
    std::atomic<bool> damaged_ { false };
};

} // namespace toanjam

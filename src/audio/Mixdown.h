#pragma once

#include <functional>
#include <memory>

#include <JuceHeader.h>

#include "audio/EngineCore.h"

namespace toanjam
{

struct MixdownSettings
{
    juce::File file; // .wav, .flac or .ogg
    bool metronome = false;
};

// Renders the whole song to a file with its own copy of the engine, so playback can go on
// meanwhile. TransportEngine makes one from the current mixer settings; run() may then be
// called from any thread.
class Mixdown
{
public:
    // Everything the pointers in the control state refer to.
    struct Parts
    {
        std::shared_ptr<const SongPlan> plan;
        std::shared_ptr<const BackingTrack> backing;
        std::shared_ptr<const SoundFont> soundFont;
        EngineControl control;
    };

    Mixdown(const MixdownSettings& settings, Parts parts);
    ~Mixdown();

    // progress gets 0 to 1 and stops the job by returning false. Returns an error message,
    // empty when the file was written or the job was stopped; a stopped job leaves no file.
    juce::String run(const std::function<bool(double)>& progress);

private:
    MixdownSettings settings_;
    Parts parts_;
    double sampleRate_;
    std::unique_ptr<ScoreSynth> synth_;
    std::unique_ptr<BackingReader> reader_;
    std::unique_ptr<EngineCore> core_;
};

} // namespace toanjam

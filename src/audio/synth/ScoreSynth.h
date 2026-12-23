#pragma once

#include <memory>
#include <vector>

#include <JuceHeader.h>

#include "audio/MixerStrip.h"
#include "audio/synth/TrackSynth.h"

namespace toanjam
{

// Every score track's synth plus the room they share. Created on the message thread;
// after that only the audio thread touches it.
class ScoreSynth
{
public:
    // font may be null for the built-in sounds. The room and the tracks that are the same in
    // the synth this one replaces are carried over with everything still ringing in them.
    ScoreSynth(const SongPlan& shape, double sampleRate, std::shared_ptr<const SoundFont> font,
               const ScoreSynth* replaced = nullptr);

    bool fits(const SongPlan& plan, double sampleRate, const std::shared_ptr<const SoundFont>& font) const;

    void jump(const SongPlan& plan, double songSec);
    void relocate(const SongPlan& plan, double songSec);
    void releaseAll();

    void beginChunk(const SongPlan& plan, const StripArray& strips, bool rolling, double songSec);
    void render(const SongPlan& plan, const PlaySpan& span);
    // Runs each track through its mixer strip and adds the result to the bus.
    void mixInto(float* left, float* right, int frames, StripArray& strips);

private:
    struct Room
    {
        juce::Reverb reverb;
        int tailFrames = 0; // still ringing for this long
    };

    double sampleRate_;
    std::shared_ptr<const SoundFont> font_;
    std::vector<TrackEvents> shape_; // without notes
    std::vector<std::shared_ptr<TrackSynth>> tracks_;
    std::shared_ptr<Room> room_;
    std::array<float, kChunkFrames> sendLeft_ {};
    std::array<float, kChunkFrames> sendRight_ {};
};

} // namespace toanjam

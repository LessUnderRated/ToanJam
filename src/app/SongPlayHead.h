#pragma once

#include <atomic>

#include <JuceHeader.h>

namespace toanjam
{

// Tells plugins the tempo, so that their echoes can keep time with the song. Set on the
// message thread, read on the audio thread.
class SongPlayHead final : public juce::AudioPlayHead
{
public:
    void set(double positionSec, double bpm, bool playing)
    {
        positionSec_ = positionSec;
        bpm_ = bpm;
        playing_ = playing;
    }

    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm(bpm_.load());
        info.setTimeInSeconds(positionSec_.load());
        info.setIsPlaying(playing_.load());
        return info;
    }

private:
    std::atomic<double> positionSec_ { 0.0 };
    std::atomic<double> bpm_ { 120.0 };
    std::atomic<bool> playing_ { false };
};

} // namespace toanjam

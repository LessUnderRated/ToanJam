#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include <JuceHeader.h>

#include "song/SongTypes.h"

namespace toanjam
{

// Mixer strips. Score tracks follow at ChannelId::track(i).
struct ChannelId
{
    enum Fixed { master, metronome, backing, playAlong, pluginHost, firstTrack };
    int value = master;

    ChannelId() = default;
    ChannelId(Fixed fixed) : value(fixed) {}
    static ChannelId track(std::size_t index)
    {
        ChannelId id;
        id.value = firstTrack + static_cast<int>(index);
        return id;
    }
    bool operator==(const ChannelId&) const = default;
};

struct ChannelState
{
    float gain = 1.0f; // linear, 0-1.5
    float pan = 0.0f;  // -1 left, 1 right
    bool muted = false;
    bool solo = false;
};

struct LoopRegion
{
    double startSec = 0.0;
    double endSec = 0.0;
    bool enabled = false;

    bool isActive() const { return enabled && endSec > startSec + 0.05; }
};

// Raises the playback rate each time the loop comes round.
struct SpeedTrainer
{
    bool enabled = false;
    double startRate = 0.6;
    double targetRate = 1.0;
    double step = 0.05;
    int repeatsPerStep = 1;
};

class BackingAudio;

class TransportEngine
{
public:
    using Listener = std::function<void()>;

    TransportEngine();
    ~TransportEngine();

    void setListener(Listener listener);
    void setSong(std::shared_ptr<const Song> song); // notes for the synth, beats for the click

    void setLoopRegion(double startSec, double endSec, bool enabled);
    void clearLoop();
    LoopRegion getLoopRegion() const;
    void setSpeedTrainer(const SpeedTrainer& trainer);
    SpeedTrainer getSpeedTrainer() const;

    void setMetronomeEnabled(bool enabled);
    bool isMetronomeEnabled() const;
    void setCountInMeasures(int measures); // 0 = off
    int getCountInMeasures() const;
    // Beats left in the running count-in, 0 when not counting.
    int getCountInBeatsRemaining() const;

    void setChannel(ChannelId id, const ChannelState& state);
    ChannelState getChannel(ChannelId id) const;
    float consumePeak(ChannelId id);

    juce::AudioDeviceManager& getDeviceManager();

    double getPositionSec() const;
    double getPlaybackRate() const;
    bool isPlaying() const;
    double getDurationSec() const;
    bool hasBackingAudio() const;

    void setDurationSec(double durationSec);
    void setPlaybackRate(double rate);
    void setOutputGain(float gain);
    float getOutputGain() const;
    float consumeOutputPeak();
    void loadBackingFile(const std::string& path);
    void seek(double positionSec);
    void play();
    void pause();
    void stop();
    void togglePlayPause();

    void advanceFrame();

private:
    Listener listener_;
    std::unique_ptr<BackingAudio> backing_;
    std::shared_ptr<const Song> song_;
    std::map<int, ChannelState> channels_;
    SpeedTrainer trainer_;
    bool metronome_ = false;
    int countInMeasures_ = 0;
    std::atomic<double> positionSec_ { 0.0 };
    std::atomic<double> playbackRate_ { 1.0 };
    std::atomic<double> durationSec_ { 0.0 };
    std::atomic<bool> playing_ { false };
    std::atomic<bool> loopEnabled_ { false };
    std::atomic<double> loopStartSec_ { 0.0 };
    std::atomic<double> loopEndSec_ { 0.0 };
    std::atomic<float> outputGain_ { 0.5f };
    double lastFrameTimeSec_ = 0.0;
};

} // namespace toanjam

#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace toanjam
{

class BackingAudio;

class TransportEngine
{
public:
    using Listener = std::function<void()>;

    TransportEngine();
    ~TransportEngine();

    void setListener(Listener listener);
    void setLoopRegion(double startSec, double endSec, bool enabled);
    void clearLoop();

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

#include "audio/TransportEngine.h"

#include "audio/BackingAudio.h"

#include <JuceHeader.h>

namespace toanjam
{

TransportEngine::TransportEngine()
    : backing_(std::make_unique<BackingAudio>())
{
}

TransportEngine::~TransportEngine() = default;

void TransportEngine::setListener(Listener listener)
{
    listener_ = std::move(listener);
}

void TransportEngine::setLoopRegion(double startSec, double endSec, bool enabled)
{
    loopStartSec_ = startSec;
    loopEndSec_ = endSec;
    loopEnabled_ = enabled;
}

void TransportEngine::clearLoop()
{
    loopEnabled_ = false;
}

double TransportEngine::getPositionSec() const
{
    return positionSec_.load();
}

double TransportEngine::getPlaybackRate() const
{
    return playbackRate_.load();
}

bool TransportEngine::isPlaying() const
{
    return playing_.load();
}

double TransportEngine::getDurationSec() const
{
    return durationSec_.load();
}

bool TransportEngine::hasBackingAudio() const
{
    return backing_ != nullptr && backing_->isLoaded();
}

void TransportEngine::setDurationSec(double durationSec)
{
    durationSec_ = durationSec;
}

void TransportEngine::setPlaybackRate(double rate)
{
    playbackRate_ = juce::jlimit(0.25, 1.5, rate);
    if (backing_ != nullptr)
        backing_->setPlaybackRate(playbackRate_.load());
}

void TransportEngine::setOutputGain(float gain)
{
    outputGain_ = juce::jlimit(0.0f, 1.0f, gain);
    if (backing_ != nullptr)
        backing_->setGain(outputGain_.load());
}

float TransportEngine::getOutputGain() const
{
    return outputGain_.load();
}

float TransportEngine::consumeOutputPeak()
{
    return backing_ != nullptr ? backing_->consumeOutputPeak() : 0.0f;
}

void TransportEngine::loadBackingFile(const std::string& path)
{
    if (backing_ == nullptr)
        backing_ = std::make_unique<BackingAudio>();

    if (path.empty() || !backing_->load(juce::File(path)))
    {
        backing_->unload();
        return;
    }

    const auto audioLength = backing_->getLengthSec();
    if (audioLength > durationSec_.load())
        durationSec_ = audioLength;

    backing_->setGain(outputGain_.load());
    backing_->setPlaybackRate(playbackRate_.load());
    backing_->seek(positionSec_.load());
}

void TransportEngine::seek(double positionSec)
{
    const auto duration = durationSec_.load();
    const auto clamped = juce::jlimit(0.0, duration, positionSec);
    positionSec_ = clamped;
    if (backing_ != nullptr && backing_->isLoaded())
        backing_->seek(clamped);
}

void TransportEngine::play()
{
    lastFrameTimeSec_ = juce::Time::getMillisecondCounterHiRes() * 0.001;
    playing_ = true;
    if (backing_ != nullptr && backing_->isLoaded())
        backing_->play();
}

void TransportEngine::pause()
{
    playing_ = false;
    if (backing_ != nullptr)
        backing_->pause();
}

void TransportEngine::stop()
{
    playing_ = false;
    positionSec_ = 0.0;
    if (backing_ != nullptr)
        backing_->stop();
}

void TransportEngine::togglePlayPause()
{
    if (playing_)
        pause();
    else
        play();
}

void TransportEngine::advanceFrame()
{
    if (backing_ != nullptr && backing_->isLoaded())
    {
        positionSec_ = backing_->getPositionSec();

        if (playing_ && !backing_->isPlaying())
        {
            const auto duration = durationSec_.load();
            if (positionSec_.load() >= duration - 0.05)
            {
                if (loopEnabled_.load() && loopEndSec_.load() > loopStartSec_.load())
                {
                    seek(loopStartSec_.load());
                    play();
                }
                else
                {
                    playing_ = false;
                    positionSec_ = duration;
                }
            }
        }

        if (listener_)
            listener_();
        return;
    }

    if (!playing_)
        return;

    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const auto delta = now - lastFrameTimeSec_;
    lastFrameTimeSec_ = now;

    auto position = positionSec_.load() + delta * playbackRate_.load();
    const auto duration = durationSec_.load();

    if (loopEnabled_)
    {
        const auto loopStart = loopStartSec_.load();
        const auto loopEnd = loopEndSec_.load();

        if (loopEnd > loopStart && position >= loopEnd)
            position = loopStart;
    }

    if (position >= duration)
    {
        if (loopEnabled_ && loopEndSec_.load() > loopStartSec_.load())
            position = loopStartSec_.load();
        else
        {
            position = duration;
            playing_ = false;
        }
    }

    positionSec_ = position;

    if (listener_)
        listener_();
}

} // namespace toanjam

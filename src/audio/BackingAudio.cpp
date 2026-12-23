#include "audio/BackingAudio.h"

#include <atomic>
#include <cmath>
#include <limits>

namespace toanjam
{

namespace
{
class BufferAudioSource final : public juce::PositionableAudioSource
{
public:
    void setBuffer(const juce::AudioBuffer<float>* buffer)
    {
        buffer_ = buffer;
        length_ = buffer != nullptr ? buffer->getNumSamples() : 0;
        position_.store(0);
    }

    void prepareToPlay(int, double) override {}
    void releaseResources() override {}

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        info.clearActiveBufferRegion();
        if (buffer_ == nullptr || length_ <= 0)
            return;

        auto pos = position_.load();
        if (pos >= length_)
            return;

        const auto toCopy = juce::jmin(static_cast<juce::int64>(info.numSamples), length_ - pos);
        const auto channels = juce::jmin(info.buffer->getNumChannels(), buffer_->getNumChannels());
        for (int ch = 0; ch < channels; ++ch)
            info.buffer->copyFrom(ch, info.startSample, *buffer_, ch, static_cast<int>(pos),
                                  static_cast<int>(toCopy));
        position_.store(pos + toCopy);
    }

    void setNextReadPosition(juce::int64 newPosition) override
    {
        position_.store(juce::jlimit(static_cast<juce::int64>(0), length_, newPosition));
    }

    juce::int64 getNextReadPosition() const override { return position_.load(); }
    juce::int64 getTotalLength() const override { return length_; }
    bool isLooping() const override { return false; }

private:
    const juce::AudioBuffer<float>* buffer_ = nullptr;
    std::atomic<juce::int64> position_ { 0 };
    juce::int64 length_ = 0;
};
} // namespace

class BackingAudio::PeakMeterSource final : public juce::AudioSource
{
public:
    void setSource(juce::AudioSource* source) { source_ = source; }

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override
    {
        if (source_ != nullptr)
            source_->prepareToPlay(samplesPerBlockExpected, sampleRate);
    }

    void releaseResources() override
    {
        if (source_ != nullptr)
            source_->releaseResources();
    }

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        if (source_ == nullptr)
        {
            info.clearActiveBufferRegion();
            peak_.store(0.0f, std::memory_order_relaxed);
            return;
        }

        source_->getNextAudioBlock(info);

        if (info.buffer == nullptr || info.numSamples <= 0)
            return;

        const auto blockPeak = info.buffer->getMagnitude(info.startSample, info.numSamples);
        const auto current = peak_.load(std::memory_order_relaxed);
        if (blockPeak > current)
            peak_.store(blockPeak, std::memory_order_relaxed);
    }

    float consumePeak()
    {
        return peak_.exchange(0.0f, std::memory_order_relaxed);
    }

private:
    juce::AudioSource* source_ = nullptr;
    std::atomic<float> peak_ { 0.0f };
};

BackingAudio::BackingAudio()
    : meterSource_(std::make_unique<PeakMeterSource>())
{
    formatManager_.registerBasicFormats();

    const auto error = deviceManager_.initialiseWithDefaultDevices(0, 2);
    if (error.isNotEmpty())
        juce::Logger::writeToLog("Audio device init: " + error);

    meterSource_->setSource(&transportSource_);
    sourcePlayer_.setSource(meterSource_.get());
    deviceManager_.addAudioCallback(&sourcePlayer_);
}

BackingAudio::~BackingAudio()
{
    deviceManager_.removeAudioCallback(&sourcePlayer_);
    sourcePlayer_.setSource(nullptr);
    transportSource_.stop();
    transportSource_.setSource(nullptr);
    bufferSource_.reset();
    pcm_.setSize(0, 0);
    deviceManager_.closeAudioDevice();
}

bool BackingAudio::load(const juce::File& file)
{
    if (!file.existsAsFile())
    {
        unload();
        return false;
    }

    auto reader = std::unique_ptr<juce::AudioFormatReader>(formatManager_.createReaderFor(file));
    if (reader == nullptr)
    {
        unload();
        return false;
    }

    const auto sampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : 48000.0;
    const auto samples64 = juce::jmax(static_cast<juce::int64>(0), reader->lengthInSamples);
    if (samples64 > std::numeric_limits<int>::max())
    {
        unload();
        return false;
    }

    const auto samples = static_cast<int>(samples64);
    const auto channels = juce::jmax(1, static_cast<int>(reader->numChannels));
    juce::AudioBuffer<float> decoded(channels, juce::jmax(1, samples));
    if (samples > 0)
        reader->read(&decoded, 0, samples, 0, true, true);

    {
        const juce::ScopedLock sl(deviceManager_.getAudioCallbackLock());
        transportSource_.stop();
        transportSource_.setSource(nullptr);
        bufferSource_.reset();
        pcm_ = std::move(decoded);
        readerSampleRate_ = sampleRate;
        auto source = std::make_unique<BufferAudioSource>();
        source->setBuffer(&pcm_);
        bufferSource_ = std::move(source);
        applySource();
        loaded_ = true;
        const auto seconds = 0.0;
        transportSource_.setPosition(seconds / juce::jmax(0.25, playbackRate_));
        bufferSource_->setNextReadPosition(0);
    }

    return true;
}

void BackingAudio::unload()
{
    const juce::ScopedLock sl(deviceManager_.getAudioCallbackLock());
    transportSource_.stop();
    transportSource_.setSource(nullptr);
    bufferSource_.reset();
    pcm_.setSize(0, 0);
    loaded_ = false;
}

void BackingAudio::applySource()
{
    if (bufferSource_ == nullptr)
        return;

    const auto presentedRate = readerSampleRate_ * juce::jmax(0.25, playbackRate_);
    transportSource_.setSource(bufferSource_.get(), 0, nullptr, presentedRate);
}

void BackingAudio::play()
{
    if (loaded_)
        transportSource_.start();
}

void BackingAudio::pause()
{
    transportSource_.stop();
}

void BackingAudio::stop()
{
    transportSource_.stop();
    seek(0.0);
}

void BackingAudio::seek(double positionSec)
{
    const juce::ScopedLock sl(deviceManager_.getAudioCallbackLock());
    if (!loaded_ || bufferSource_ == nullptr)
        return;

    const auto seconds = juce::jlimit(0.0, getLengthSec(), positionSec);
    const auto samples = static_cast<juce::int64>(std::llround(seconds * readerSampleRate_));
    transportSource_.setPosition(seconds / juce::jmax(0.25, playbackRate_));
    bufferSource_->setNextReadPosition(samples);
}

void BackingAudio::setGain(float gain)
{
    transportSource_.setGain(juce::jlimit(0.0f, 1.0f, gain));
}

void BackingAudio::setPlaybackRate(double rate)
{
    const auto nextRate = juce::jlimit(0.25, 1.5, rate);
    const juce::ScopedLock sl(deviceManager_.getAudioCallbackLock());
    const auto position = (loaded_ && bufferSource_ != nullptr && readerSampleRate_ > 0.0)
        ? static_cast<double>(bufferSource_->getNextReadPosition()) / readerSampleRate_
        : 0.0;
    const auto wasPlaying = loaded_ && transportSource_.isPlaying();
    playbackRate_ = nextRate;
    applySource();
    if (loaded_ && bufferSource_ != nullptr)
    {
        const auto seconds = juce::jlimit(0.0, getLengthSec(), position);
        const auto samples = static_cast<juce::int64>(std::llround(seconds * readerSampleRate_));
        transportSource_.setPosition(seconds / juce::jmax(0.25, playbackRate_));
        bufferSource_->setNextReadPosition(samples);
    }
    if (wasPlaying)
        transportSource_.start();
}

bool BackingAudio::isLoaded() const
{
    return loaded_;
}

bool BackingAudio::isPlaying() const
{
    return loaded_ && transportSource_.isPlaying();
}

double BackingAudio::getPositionSec() const
{
    if (!loaded_ || bufferSource_ == nullptr || readerSampleRate_ <= 0.0)
        return 0.0;

    return static_cast<double>(bufferSource_->getNextReadPosition()) / readerSampleRate_;
}

double BackingAudio::getLengthSec() const
{
    if (!loaded_ || readerSampleRate_ <= 0.0)
        return 0.0;

    return static_cast<double>(pcm_.getNumSamples()) / readerSampleRate_;
}

juce::int64 BackingAudio::getSamplePosition() const
{
    return bufferSource_ != nullptr ? bufferSource_->getNextReadPosition() : 0;
}

float BackingAudio::consumeOutputPeak()
{
    return meterSource_ != nullptr ? meterSource_->consumePeak() : 0.0f;
}

} // namespace toanjam

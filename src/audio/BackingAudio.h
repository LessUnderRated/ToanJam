#pragma once

#include <JuceHeader.h>

namespace toanjam
{

class BackingAudio
{
public:
    BackingAudio();
    ~BackingAudio();

    bool load(const juce::File& file);
    void unload();

    void play();
    void pause();
    void stop();
    void seek(double positionSec);
    void setGain(float gain);
    void setPlaybackRate(double rate);

    bool isLoaded() const;
    bool isPlaying() const;
    double getPositionSec() const;
    double getLengthSec() const;
    juce::int64 getSamplePosition() const;
    float consumeOutputPeak();
    juce::AudioDeviceManager& getDeviceManager() { return deviceManager_; }

private:
    class PeakMeterSource;

    void applySource();

    juce::AudioDeviceManager deviceManager_;
    juce::AudioFormatManager formatManager_;
    juce::AudioSourcePlayer sourcePlayer_;
    juce::AudioTransportSource transportSource_;
    std::unique_ptr<PeakMeterSource> meterSource_;
    juce::AudioBuffer<float> pcm_;
    std::unique_ptr<juce::PositionableAudioSource> bufferSource_;
    double readerSampleRate_ = 44100.0;
    double playbackRate_ = 1.0;
    bool loaded_ = false;
};

} // namespace toanjam

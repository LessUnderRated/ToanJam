#pragma once

#include <JuceHeader.h>

#include "audio/TransportEngine.h"
#include "modules/VisibleTimer.h"
#include "tools/TunerComponent.h"

namespace toanjam
{

// The tuner with the live input behind it. Opens the input while it is on screen and closes
// it again if nothing else had it open.
class LiveTuner final : public juce::Component
{
public:
    LiveTuner(SongDocument& document, TransportEngine& transport);
    ~LiveTuner() override;

    TunerComponent& tuner() { return tuner_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;

private:
    void listen(bool on);
    void feed();

    TransportEngine& transport_;
    TunerComponent tuner_;
    juce::String problem_;
    std::vector<float> samples_;
    std::int64_t received_ = 0;
    bool openedInput_ = false;
    VisibleTimer timer_;
};

// Preferences page: driver, devices, and which input the guitar is plugged into.
class AudioPage final : public juce::Component,
                        private juce::ChangeListener
{
public:
    explicit AudioPage(TransportEngine& transport);
    ~AudioPage() override;

    void resized() override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refreshChannels(); }
    void refreshChannels();

    TransportEngine& transport_;
    juce::AudioDeviceSelectorComponent selector_;
    juce::Label channelLabel_ { {}, "Guitar input" };
    juce::ComboBox channelBox_;
    juce::ToggleButton monitorButton_ { "Hear my guitar through ToanJam" };
    juce::Label problem_;
};

} // namespace toanjam

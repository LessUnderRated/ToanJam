#pragma once

#include <JuceHeader.h>

#include "audio/TransportEngine.h"
#include "song/SongDocument.h"

namespace toanjam
{

// Position, meter and tempo readout. Click to switch between bars and clock time.
class PlaybackDisplay final : public juce::Component,
                              public juce::SettableTooltipClient
{
public:
    PlaybackDisplay(const SongDocument& document, const TransportEngine& transport);

    void update(); // call from the UI timer; repaints only when the text changes

    void paint(juce::Graphics& g) override;
    void mouseUp(const juce::MouseEvent& event) override;

private:
    const SongDocument& document_;
    const TransportEngine& transport_;
    bool showBars_ = true;
    juce::String position_;
    juce::String meter_;
    juce::String tempo_;
};

} // namespace toanjam

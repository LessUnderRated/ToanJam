#pragma once

#include <JuceHeader.h>

#include "app/AppSettings.h"
#include "audio/TransportEngine.h"

namespace toanjam
{

// The record button: what a take contains, where it goes and what happens around it, as
// chosen in the preferences.
class RecordingSession final
{
public:
    RecordingSession(TransportEngine& transport, AppSettings& settings);

    // Starts or finishes a take. Returns an error message, or nothing.
    juce::String toggle(const juce::String& songTitle);
    bool isActive() const { return transport_.getRecordingStatus().active; }

    juce::File folder() const;
    std::unique_ptr<juce::Component> makePage(); // for the preferences window

private:
    juce::String start(const juce::String& songTitle);
    juce::String finish();
    bool option(const char* name, bool fallback) const { return settings_.values().getBoolValue(name, fallback); }

    TransportEngine& transport_;
    AppSettings& settings_;
    std::unique_ptr<juce::FileChooser> chooser_;
    bool openedInput_ = false;
};

} // namespace toanjam

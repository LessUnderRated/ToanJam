#pragma once

#include "modules/ModulePanel.h"
#include "modules/NeckView.h"
#include "modules/PanelToolbar.h"

namespace toanjam
{

// The active track's neck with the notes at the cursor or playhead. Click to add or remove.
class FretboardPanel final : public ModulePanel
{
public:
    FretboardPanel(SongDocument& document, TransportEngine& transport);

    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;

private:
    void contentChanged() override;
    void playbackMoved(double positionSec, bool playing) override;
    void toggle(StringFret position);

    PanelToolbar toolbar_;
    juce::ToggleButton intervals_ { "Intervals" };
    juce::ToggleButton leftHanded_ { "Left-handed" };
    NeckView neck_;
    juce::String drumText_; // shown in place of the neck on percussion tracks
};

} // namespace toanjam

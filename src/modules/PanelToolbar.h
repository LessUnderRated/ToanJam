#pragma once

#include <vector>

#include <JuceHeader.h>

#include "modules/PanelSettings.h"
#include "song/SongDocument.h"

namespace toanjam
{

// A flat button with a chevron, for stepping through beats or shapes.
class StepButton final : public juce::Button
{
public:
    StepButton(bool forward, const juce::String& tooltip);
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    const bool forward_;
};

// The row every module shares: track, previous and next beat, entry duration and scale,
// with room on the right for the module's own controls.
class PanelToolbar final : public juce::Component,
                           private SongDocument::Listener,
                           private juce::ChangeListener
{
public:
    static constexpr int kHeight = 36;

    enum Parts { track = 1, steps = 2, duration = 4, scale = 8, all = 15 };

    PanelToolbar(SongDocument& document, int parts = all);
    ~PanelToolbar() override;

    // What the arrows do; by default they move the document's cursor by one beat.
    std::function<void(int direction)> onStep;

    // Right-hand controls, added from left to right. The caller keeps them alive.
    void addTool(juce::Component& tool, int width);
    void addTool(juce::ToggleButton& toggle); // as wide as its label needs

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void songReplaced() override { refresh(); }
    void songEdited() override { refresh(); }
    void activeTrackChanged() override { refresh(); }
    void changeListenerCallback(juce::ChangeBroadcaster*) override { refresh(); }
    void refresh();
    void addLabelled(juce::Label& label, juce::Component& control);

    SongDocument& document_;
    juce::SharedResourcePointer<PanelSettings> settings_;
    const int parts_;

    juce::Label trackLabel_ { {}, "Track" };
    juce::ComboBox trackBox_;
    juce::StringArray trackNames_;
    StepButton previous_ { false, "Previous beat" };
    StepButton next_ { true, "Next beat" };
    juce::Label durationLabel_ { {}, "New notes" };
    juce::ComboBox durationBox_;
    juce::Label scaleLabel_ { {}, "Scale" };
    juce::ComboBox rootBox_;
    juce::ComboBox scaleBox_;

    struct Tool
    {
        juce::Component* component;
        int width;
    };
    std::vector<Tool> tools_;
};

} // namespace toanjam

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <JuceHeader.h>

#include "highway/HighwaySettings.h"

namespace toanjam
{

// The look options as a small form, meant for a popover. It has its final size from the start.
class HighwaySettingsPanel final : public juce::Component
{
public:
    explicit HighwaySettingsPanel(const HighwaySettings& settings);
    ~HighwaySettingsPanel() override;

    std::function<void(const HighwaySettings&)> onChange; // only for changes the user makes
    void setSettings(const HighwaySettings& settings);
    const HighwaySettings& getSettings() const { return settings_; }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    struct Row
    {
        juce::String label; // empty when the control draws its own
        std::unique_ptr<juce::Component> control;
        std::function<void()> refresh; // shows the current setting
        std::function<juce::String()> value; // written to the right of a slider
        bool startsGroup = false;
        juce::Rectangle<int> bounds;
    };

    template <typename Value>
    void addChoice(const juce::String& label, Value HighwaySettings::*field, const juce::StringArray& names);
    void addSwitch(const juce::String& label, bool HighwaySettings::*field);
    void addSlider(const juce::String& label, float HighwaySettings::*field, float low, float high, bool seconds);
    Row& addRow(const juce::String& label, std::unique_ptr<juce::Component> control, std::function<void()> refresh);
    void changed();
    void refresh();

    HighwaySettings settings_;
    std::vector<Row> rows_;
    juce::TextButton resetButton_ { "Reset to defaults" };
};

} // namespace toanjam

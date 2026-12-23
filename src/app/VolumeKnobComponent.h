#pragma once

#include <JuceHeader.h>

namespace toanjam
{

class VolumeKnobComponent final : public juce::Component
{
public:
    explicit VolumeKnobComponent(juce::String label = "VOL", bool showMeter = true);

    void setLabel(juce::String label);
    const juce::String& getLabel() const { return label_; }

    void setValue(float newValue, juce::NotificationType notification = juce::sendNotification);
    float getValue() const { return value_; }

    void pushPeak(float peak);

    std::function<void()> onValueChange;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    float angleForValue(float v) const;
    void drawMeter(juce::Graphics& g) const;
    void drawKnob(juce::Graphics& g) const;
    void drawLabel(juce::Graphics& g) const;

    juce::Rectangle<int> meterBounds_;
    juce::Rectangle<int> labelBounds_;
    juce::Rectangle<int> knobBounds_;
    juce::String label_;
    bool showMeter_ = true;
    float value_ = 0.5f;
    float meterDisplay_ = 0.0f;
    float dragStartValue_ = 0.5f;
};

} // namespace toanjam

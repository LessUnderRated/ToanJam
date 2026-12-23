#pragma once

#include <memory>

#include <JuceHeader.h>

#include "fx/FxSession.h"

namespace toanjam
{

// One parameter of the selected module: a dial or a list, with its name, and for a dial the
// value, which can be typed as well. Low rows put the text beside the dial.
class FxControl final : public juce::Component
{
public:
    static constexpr int kStackedHeight = 72; // from here on the text goes under the dial

    FxControl(FxSession& session, FxParam param);
    ~FxControl() override;

    FxParam param() const { return param_; }
    void refresh(); // takes the value over from the session

    static int widthFor(FxParam param, int height);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class Dial;
    class ValueLabel;

    FxSession& session_;
    const FxParam param_;
    std::unique_ptr<Dial> dial_; // either these two
    std::unique_ptr<ValueLabel> value_;
    std::unique_ptr<juce::ComboBox> list_; // or this
    juce::Rectangle<int> name_;
};

} // namespace toanjam

#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <JuceHeader.h>

#include "fx/FxControl.h"
#include "fx/FxPicture.h"

namespace toanjam
{

// The controls of the selected module, with a picture of what they do once there is room.
// Three layouts: a single row; a row with the picture beside it; and, when tall, the picture
// across the top.
class FxModuleEditor final : public juce::Component
{
public:
    explicit FxModuleEditor(FxSession& session);

    void show(FxModule module);
    void refresh(); // after the session changed
    void setBpm(double bpm);
    void setLevels(const FxLevels& levels) { picture_.setLevels(levels); }

    std::function<void()> onLoadImpulse;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    FxSession& session_;
    FxModule module_ = FxModule::amp;
    double bpm_ = 120.0;
    std::vector<std::unique_ptr<FxControl>> controls_;
    FxPicture picture_;
    juce::TextButton load_ { "Load file..." };
    juce::Rectangle<int> heading_;
};

} // namespace toanjam

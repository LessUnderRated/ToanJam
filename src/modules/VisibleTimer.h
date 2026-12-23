#pragma once

#include <functional>

#include <JuceHeader.h>

namespace toanjam
{

// Calls back at a steady rate while a component is on screen, and not at all while it or any
// parent is hidden. The first call comes as soon as the component appears.
class VisibleTimer final : private juce::ComponentMovementWatcher,
                           private juce::Timer
{
public:
    VisibleTimer(juce::Component& component, int hz, std::function<void()> tick);

    void setRate(int hz);
    bool isRunning() const { return isTimerRunning(); }

private:
    using juce::ComponentMovementWatcher::componentMovedOrResized;
    using juce::ComponentMovementWatcher::componentVisibilityChanged;
    void componentMovedOrResized(bool, bool) override {}
    void componentPeerChanged() override { componentVisibilityChanged(); }
    void componentVisibilityChanged() override;
    void timerCallback() override { tick_(); }

    int hz_;
    std::function<void()> tick_;
};

} // namespace toanjam

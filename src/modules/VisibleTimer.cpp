#include "modules/VisibleTimer.h"

namespace toanjam
{

VisibleTimer::VisibleTimer(juce::Component& component, int hz, std::function<void()> tick)
    : juce::ComponentMovementWatcher(&component), hz_(hz), tick_(std::move(tick))
{
}

void VisibleTimer::setRate(int hz)
{
    if (std::exchange(hz_, hz) != hz && isTimerRunning())
        startTimerHz(hz);
}

void VisibleTimer::componentVisibilityChanged()
{
    const auto* watched = getComponent();
    if (watched == nullptr || !watched->isShowing())
    {
        stopTimer();
    }
    else if (!isTimerRunning())
    {
        startTimerHz(hz_);
        tick_();
    }
}

} // namespace toanjam

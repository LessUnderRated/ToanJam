#include "highway/PlayheadClock.h"

#include <algorithm>
#include <cmath>

namespace toanjam::highway
{

namespace
{
constexpr double kJumpSec = 0.12;    // a bigger difference is a seek or a loop
constexpr double kSettleSec = 0.5;   // time constant of the correction
constexpr double kMaxLeadSec = 0.10; // how far to run on when readings stop coming
} // namespace

double PlayheadClock::advance(double clockSec, double transportSec, bool running, double rate)
{
    const auto elapsed = std::clamp(clockSec - lastClock_, 0.0, 0.25);
    lastClock_ = clockSec;

    const auto fresh = transportSec != lastReading_;
    const auto sinceReading = clockSec - lastReadingClock_;
    if (fresh)
    {
        lastReading_ = transportSec;
        lastReadingClock_ = clockSec;
    }

    // Hold still until the audio really moves after play is pressed.
    if (!running || !moving_)
    {
        moving_ = running && fresh;
        return shown_ = transportSec;
    }

    shown_ += elapsed * rate;
    if (fresh)
    {
        const auto error = transportSec - shown_;
        if (std::abs(error) > kJumpSec * std::max(1.0, rate))
            shown_ = transportSec;
        else
            shown_ += error * (1.0 - std::exp(-sinceReading / kSettleSec));
    }
    return shown_ = std::min(shown_, lastReading_ + kMaxLeadSec * std::max(1.0, rate));
}

} // namespace toanjam::highway

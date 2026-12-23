#include "modules/TimeAxis.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

void TimeAxis::setWidth(float width)
{
    const auto all = showsAll();
    width_ = std::max(1.0f, width);
    if (all)
        showAll();
    clamp();
}

void TimeAxis::setDuration(double durationSec)
{
    durationSec_ = std::max(0.1, durationSec);
    clamp();
}

double TimeAxis::coarsest() const
{
    return std::max(kFinestSecPerPixel, durationSec_ / static_cast<double>(width_));
}

void TimeAxis::clamp()
{
    secPerPixel_ = std::clamp(secPerPixel_, kFinestSecPerPixel, coarsest());
    startSec_ = std::clamp(startSec_, 0.0, std::max(0.0, durationSec_ - secPerPixel_ * static_cast<double>(width_)));
}

void TimeAxis::showAll()
{
    secPerPixel_ = coarsest();
    startSec_ = 0.0;
}

bool TimeAxis::showsAll() const
{
    return secPerPixel_ >= coarsest() * 0.999;
}

void TimeAxis::zoomAround(float x, double factor)
{
    const auto anchor = timeAt(x);
    secPerPixel_ = std::clamp(secPerPixel_ / factor, kFinestSecPerPixel, coarsest());
    startSec_ = anchor - static_cast<double>(x) * secPerPixel_;
    clamp();
}

void TimeAxis::zoomTo(double secPerPixel)
{
    secPerPixel_ = secPerPixel;
    clamp();
}

void TimeAxis::scrollTo(double startSec)
{
    startSec_ = startSec;
    clamp();
}

bool TimeAxis::reveal(double timeSec)
{
    if (timeSec >= startSec_ && timeSec <= end())
        return false;
    const auto before = startSec_;
    scrollTo(timeSec - static_cast<double>(width_) * secPerPixel_ * 0.1);
    return startSec_ != before;
}

double TimeAxis::rulerStep(float minPixels) const
{
    const auto wanted = static_cast<double>(minPixels) * secPerPixel_;
    for (const auto step : { 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0 })
        if (step >= wanted)
            return step;
    return 600.0;
}

} // namespace toanjam

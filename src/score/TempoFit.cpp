#include "score/TempoFit.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace toanjam
{

namespace
{

constexpr double kFastestQuarterSec = 1.0e-3;

double roundestBetween(double low, double high)
{
    const auto middle = std::isfinite(high) ? (low + high) / 2.0 : low;
    for (const auto step : { 1.0, 0.5, 0.1, 0.01, 0.001 })
        if (const auto candidate = std::round(middle / step) * step; candidate >= low && candidate <= high)
            return candidate;
    return middle;
}

} // namespace

std::vector<TempoStep> fitTempo(const std::vector<double>& quarters, const std::vector<double>& times,
                                double toleranceSec)
{
    std::vector<TempoStep> steps;
    const auto count = std::min(quarters.size(), times.size());
    std::size_t start = 0;
    auto shortest = kFastestQuarterSec; // range of quarter lengths that still fit every point since start
    auto longest = std::numeric_limits<double>::infinity();

    const auto finish = [&]
    {
        const auto bpm = roundestBetween(60.0 / longest, 60.0 / shortest);
        if (steps.empty() || steps.back().bpm != bpm)
            steps.push_back({ start, bpm });
    };

    for (std::size_t i = 1; i < count; ++i)
    {
        const auto fit = [&]
        {
            const auto length = quarters[i] - quarters[start];
            const auto elapsed = times[i] - times[start];
            const auto low = std::max(shortest, (elapsed - toleranceSec) / length);
            const auto high = std::min(longest, std::max(kFastestQuarterSec, (elapsed + toleranceSec) / length));
            if (low > high)
                return false;
            shortest = low;
            longest = high;
            return true;
        };
        if (fit())
            continue;

        finish();
        start = i - 1;
        shortest = kFastestQuarterSec;
        longest = std::numeric_limits<double>::infinity();
        fit();
    }
    if (count > 1)
        finish();
    return steps;
}

} // namespace toanjam

#pragma once

#include <cstddef>
#include <vector>

namespace toanjam
{

struct TempoStep
{
    std::size_t index = 0; // the point where this tempo starts
    double bpm = 120.0;    // quarter notes per minute
};

// The fewest, roundest tempos that keep every point of a hand-placed grid within the
// tolerance. quarters and times describe the same points and must both increase.
std::vector<TempoStep> fitTempo(const std::vector<double>& quarters, const std::vector<double>& times,
                                double toleranceSec);

} // namespace toanjam

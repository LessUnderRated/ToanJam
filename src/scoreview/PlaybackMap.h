#pragma once

#include <vector>

#include "song/SongDocument.h"

namespace toanjam
{

struct TickRange
{
    int measure = 0;
    int from = 0;
    int to = 0;

    bool operator==(const TickRange&) const = default;
};

// When a position is played; of several passes, the one closest to `nowSec`.
double nearestTimeOf(const SongDocument& document, ScorePosition position, double nowSec);

// The parts of the score heard between two times, one entry per measure pass.
std::vector<TickRange> ticksBetween(const SongDocument& document, double startSec, double endSec);

} // namespace toanjam

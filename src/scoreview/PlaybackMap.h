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

struct MusicSpan
{
    ScorePosition from, to;
};

// When a position is played; of several passes, the one closest to `nowSec`.
double nearestTimeOf(const SongDocument& document, ScorePosition position, double nowSec);

// The parts of the score heard between two times, one entry per measure pass.
std::vector<TickRange> ticksBetween(const SongDocument& document, double startSec, double endSec);

// When a span is played; of several passes, the one closest to `nowSec`.
juce::Range<double> timesOf(const SongDocument& document, const MusicSpan& span, double nowSec);

} // namespace toanjam

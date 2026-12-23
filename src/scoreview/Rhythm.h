#pragma once

#include <vector>

#include "score/Score.h"

namespace toanjam
{

struct BeatSpan
{
    int start = 0; // ticks from the start of the measure
    int length = 0;

    int end() const { return start + length; }
};

// Beat positions with tuplet fractions carried exactly, so a septuplet ends on the beat
// even though each of its notes has a rounded tick count.
std::vector<BeatSpan> beatSpans(const Voice& voice);

enum class MeasureFill { empty, exact, underfull, overfull };
MeasureFill measureFill(const Voice& voice, const MeasureHeader& header);

// First and last beat index, inclusive.
struct BeatGroup
{
    int first = 0;
    int last = 0;
};

struct TupletGroup : BeatGroup
{
    int notes = 3;
    int space = 2;
};

std::vector<TupletGroup> tupletGroups(const Voice& voice);
std::vector<BeatGroup> beamGroups(const Voice& voice, const MeasureHeader& header);

// Beams or flags the value carries: 0 for a quarter or longer, 1 for an eighth ...
int beamCount(const Duration& duration);

} // namespace toanjam

#pragma once

#include <vector>

#include "score/BarGrid.h"
#include "score/Quantiser.h"
#include "score/Score.h"

namespace toanjam
{

struct SpelledDuration
{
    int tick = 0; // from the start of the song
    Duration duration;
};

// Writes the stretch [from, to) of one bar as note values that add up to it exactly and show
// the beat, the way a reader expects. Several values mean a tie, or a row of rests.
std::vector<SpelledDuration> spell(const Bar& bar, const std::vector<Cell>& cells, int from, int to, bool rest);

} // namespace toanjam

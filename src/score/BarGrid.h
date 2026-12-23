#pragma once

#include <vector>

#include "song/SongTypes.h"

namespace toanjam
{

struct Bar
{
    int numerator = 4;
    int denominator = 4;
    int startTick = 0;             // from the start of the song
    std::vector<double> beatTimes; // one per beat, then the end of the bar

    int beatTicks() const;
    bool isCompound() const { return denominator == 8 && numerator % 3 == 0; } // counted in dotted quarters
    int endTick() const { return startTick + numerator * beatTicks(); }
};

// The song's authored beats as whole bars, extended where notes lie outside them.
std::vector<Bar> barsOf(const Song& song);

} // namespace toanjam

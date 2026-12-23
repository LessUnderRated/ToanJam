#pragma once

#include <vector>

#include "score/BarGrid.h"

namespace toanjam
{

// A stretch of at most one beat that counts either straight or in triplets.
struct Cell
{
    int start = 0;
    int length = 0;
    bool triplet = false;

    int end() const { return start + length; }
    int smallestStep() const { return triplet ? 80 : length % 120 == 0 ? 120 : 60; }
};

struct Placement
{
    int tick = 0;     // from the start of the song
    int graceOf = -1; // the note this one ornaments, which sits on the same tick or just after
    bool onBeat = false; // for grace notes: takes its time from the main note
};

struct QuantisedRhythm
{
    std::vector<Cell> cells;           // contiguous over the whole song
    std::vector<Placement> placements; // one per note
};

// Finds the simplest rhythm that explains when the notes (sorted by time) are played. Each
// beat, or half beat, picks its own straight or triplet grid, no finer than 32nds. Two notes
// share a string and a tick only when the first is a grace note of the second.
QuantisedRhythm quantise(const std::vector<Bar>& bars, const std::vector<Note>& notes);

// A moment as a position in the bars, not rounded to any grid.
double tickAt(const std::vector<Bar>& bars, double timeSec);

const Cell& cellAt(const std::vector<Cell>& cells, int tick);
Cell& cellAt(std::vector<Cell>& cells, int tick);

} // namespace toanjam

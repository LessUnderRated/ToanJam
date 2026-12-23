#pragma once

#include <vector>

#include "song/SongTypes.h"

namespace toanjam
{

// Works out where the fretting hand sits for notes sorted by time. Every fretted note and
// slide target lies inside the position in force at that moment. Covers startSec to endSec.
std::vector<HandPosition> inferHandPositions(const std::vector<Note>& notes, double startSec, double endSec);

} // namespace toanjam

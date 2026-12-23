#pragma once

#include <vector>

#include "score/Score.h"
#include "score/ScoreClock.h"

namespace toanjam
{

// Plays one notated track through: every note as it sounds, with chords and hand positions.
Track compileTrack(const ScoreTrack& source, const std::vector<MeasureHeader>& headers, const ScoreClock& clock);

} // namespace toanjam

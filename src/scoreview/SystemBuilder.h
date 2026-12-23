#pragma once

#include "scoreview/ScoreLayout.h"
#include "scoreview/TrackPlan.h"

namespace toanjam
{

struct SystemRange
{
    int first = 0;
    int last = 0;
};

// Chooses which measures share a line so that all lines are about equally full.
std::vector<SystemRange> breakIntoSystems(const TrackPlan& plan, float width);

// Spaces the measures of one line across `width` (0 = natural width) and engraves them.
SystemLayout buildSystem(TrackPlan& plan, SystemRange range, float width);

} // namespace toanjam

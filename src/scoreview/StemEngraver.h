#pragma once

#include "scoreview/StaffCanvas.h"
#include "scoreview/TrackPlan.h"

namespace toanjam
{

// One stem to draw: from the note furthest from its end, out to at least `end`.
struct Stem
{
    const BeatPlan* beat = nullptr;
    float x = 0.0f; // centre of the stem
    float start = 0.0f;
    float end = 0.0f; // where the stem would stop on its own
    bool up = true;
};

// Draws stems with their flags or beams, plus tuplet numbers and brackets, for one measure.
// `stems` has one entry per beat of the measure; beats without a stem have beat == nullptr.
void drawStems(const TrackPlan& plan, const MeasurePlan& measure, std::vector<Stem> stems, bool slopedBeams,
               StaffCanvas& out);

} // namespace toanjam

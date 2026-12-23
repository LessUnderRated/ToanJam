#pragma once

#include "scoreview/StaffCanvas.h"
#include "scoreview/TrackPlan.h"

namespace toanjam
{

// Standard notation for one system: heads, stems, rests, ties, slurs, articulations.
void engraveStaff(const SystemSpan& span, StaffCanvas& out);

} // namespace toanjam

#pragma once

#include "scoreview/StaffCanvas.h"
#include "scoreview/TrackPlan.h"

namespace toanjam
{

// Tablature for one system: strings, fret numbers, slides, legato curves, brush arrows and,
// when the notation is hidden, the rhythm.
void engraveTab(const SystemSpan& span, StaffCanvas& out);

} // namespace toanjam

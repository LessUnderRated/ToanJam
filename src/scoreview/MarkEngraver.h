#pragma once

#include "scoreview/StaffCanvas.h"
#include "scoreview/TrackPlan.h"

namespace toanjam
{

// Everything written over and under the staves in rows: techniques, dynamics, text, chord
// names, alternate endings, section labels and tempo. Techniques go over the tab when it is
// shown; the rest goes with the top staff. Either canvas may be null, not both.
void engraveMarks(const SystemSpan& span, StaffCanvas* staff, StaffCanvas* tab);

} // namespace toanjam

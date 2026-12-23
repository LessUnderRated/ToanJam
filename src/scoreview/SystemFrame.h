#pragma once

#include "scoreview/StaffCanvas.h"
#include "scoreview/TrackPlan.h"

// Clefs, signatures and bar lines: the parts of a system both staves share.
namespace toanjam
{

struct StaffPair
{
    StaffCanvas* staff = nullptr; // null when that staff is hidden, or both to only measure
    StaffCanvas* tab = nullptr;
};

// Everything between a bar line and the first beat. Returns the x where beats may start.
float drawOpening(const TrackPlan& plan, int measure, bool systemStart, float x, StaffPair out);
// Room the measure's closing bar line takes, repeat dots included.
float closingWidth(const TrackPlan& plan, int measure);
// Warning at the end of a system that the next one changes key or time. Returns its width.
float drawCourtesy(const TrackPlan& plan, int nextMeasure, float x, StaffPair out);

void drawBarLines(const SystemSpan& span, StaffCanvas& out);

} // namespace toanjam

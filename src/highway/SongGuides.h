#pragma once

#include "highway/PreparedSong.h"

namespace toanjam::highway
{

// Fills in what surrounds the notes: hand positions, fret numbers, arpeggio spans and
// the framing the camera follows. Expects the notes and onsets to be there already.
void prepareGuides(PreparedTrack& out, const Track& track);

// The authored beat grid, or one made from the tempo map when there is none.
std::vector<BeatLine> prepareBeats(const Song& song);

} // namespace toanjam::highway

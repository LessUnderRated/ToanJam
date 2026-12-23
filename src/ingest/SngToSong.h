#pragma once

#include "ingest/SngParser.h"
#include "ingest/SongManifest.h"
#include "song/SongTypes.h"

namespace toanjam::ingest
{

// Beats, time signatures, tempo map and sections. They are the same in every arrangement.
void applyTiming(Song& song, const RsSng& sng);

// The arrangement at its full difficulty.
Track makeTrack(const RsSng& sng, const ArrangementInfo& info);

} // namespace toanjam::ingest

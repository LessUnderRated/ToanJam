#pragma once

#include "song/SongTypes.h"

namespace toanjam
{

// Every technique, chord kind and instrument the highway has to draw, four beats of two
// seconds per topic. Tracks: lead, rhythm, five string bass, drums, eight string.
Song makeHighwayDemoSong();
constexpr double kDemoTopicSec = 4.0;

// Six minutes of sixteenth notes with chords on every beat, for timing.
Song makeDenseHighwaySong();

} // namespace toanjam

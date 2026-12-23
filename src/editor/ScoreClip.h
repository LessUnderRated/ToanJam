#pragma once

#include "editor/ScoreEdits.h"

// Copied music. A selection that covers whole measures is kept as measures and pasted as
// measures; anything else is a run of beats that is pasted into the time it covers.
namespace toanjam::edits
{

struct ScoreClip
{
    std::vector<Beat> beats;

    std::vector<MeasureHeader> headers;             // with `tracks`, set for whole measures
    std::vector<std::vector<TrackMeasure>> tracks;  // one track, or all of them
    bool allTracks = false;

    bool isEmpty() const { return beats.empty() && headers.empty(); }
    bool isMeasures() const { return !headers.empty(); }
};

ScoreClip copyBeats(const Score& score, const BeatRange& range);
ScoreClip copyMeasures(const Score& score, int first, int last, std::optional<std::size_t> onlyTrack = {});
bool coversWholeMeasures(const Score& score, const BeatRange& range);

// Lays beats over the music from `at` on: whatever starts in the time they cover is replaced,
// notes that would cross a bar line are split and tied, and measures are added at the end if
// the score runs out. Returns the beat after the last one pasted.
BeatAddress pasteBeats(Score& score, std::size_t track, int voice, BeatAddress at, const std::vector<Beat>& beats);

// Replaces measures from `at` on, or makes room for them first. One track's measures go
// to `track`; copies of all tracks go back to theirs and bring their signatures along.
void pasteMeasures(Score& score, std::size_t track, int at, const ScoreClip& clip, bool insert);

// Values that add up to a length, longest first. Lengths no plain or dotted value fits
// end a little short.
std::vector<Duration> durationsFor(int ticks);

} // namespace toanjam::edits

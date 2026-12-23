#pragma once

#include <vector>

#include "score/Score.h"

// Picks strings and frets for notes that only come with a pitch.
namespace toanjam::formats
{

// Puts a pitch on the free string that needs the lowest fret. False when nothing can play it.
bool placePitch(const Beat& beat, const ScoreTrack& track, int pitch, ScoreNote& note);

// Every group holds the pitches of one chord, in playing order. The result has a string and
// fret for each pitch, or a string of -1 for pitches that do not fit on the instrument.
struct Fingering
{
    int stringIndex = -1;
    int fret = 0;
};
std::vector<std::vector<Fingering>> chooseFingerings(const std::vector<std::vector<int>>& groups,
                                                     const std::vector<int>& tuning);

// The tuning, among common ones, that suits an instrument and the range it plays.
std::vector<int> chooseTuning(bool isBass, int lowestPitch, int highestPitch);

} // namespace toanjam::formats

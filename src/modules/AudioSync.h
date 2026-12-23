#pragma once

#include <optional>
#include <vector>

#include "score/Score.h"

// Lining the score up with a recording: pinned barlines and tempo tapped along.
namespace toanjam
{

constexpr double kShortestMeasureSec = 0.1;

// Pins the start of a measure to a moment in the audio, between the pinned bars around it.
// Pins inside those bars stretch along. The first pin also holds the first measure where it
// is, so the music before does not slide away. With moveLater set, everything pinned later
// travels by the same amount.
bool pinMeasure(Score& score, const std::vector<PlayedMeasure>& timeline, int measureIndex, double audioSec,
                bool moveLater = false);
bool unpinMeasure(Score& score, int measureIndex);
std::optional<double> pinnedTime(const Score& score, int measureIndex); // empty = not pinned

// Steady tempo from taps, as the straight line that fits them best.
class TapTempo
{
public:
    struct Result
    {
        double beatsPerMinute = 120.0;
        double firstBeatSec = 0.0; // evened out over all taps
        int beats = 0;
    };

    void tap(double timeSec); // starts over after a pause or a jump back
    void reset() { taps_.clear(); }
    int count() const { return static_cast<int>(taps_.size()); }
    std::optional<Result> result() const; // from the third tap on

private:
    std::vector<double> taps_;
};

// Gives a measure the tapped tempo and pins the bars that were tapped through. The first tap
// is taken as the measure's first beat.
bool applyTapTempo(Score& score, const std::vector<PlayedMeasure>& timeline, int measureIndex,
                   const TapTempo::Result& tapped);

} // namespace toanjam

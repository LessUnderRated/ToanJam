#pragma once

#include <optional>
#include <vector>

#include "score/Score.h"

// Lining the score up with a recording: pinned barlines and tempo tapped along.
namespace toanjam
{

constexpr double kShortestMeasureSec = 0.1;

// Pins the start of a measure to a moment in the audio, between the pins around it. The first
// pin also holds the first measure where it is, so the music before does not slide away.
// With moveLater set, all later pins travel by the same amount.
bool pinMeasure(Score& score, const std::vector<PlayedMeasure>& timeline, int measureIndex, double audioSec,
                bool moveLater = false);
bool unpinMeasure(Score& score, int measureIndex);
bool isPinned(const Score& score, int measureIndex);

// Steady tempo from taps, as the straight line that fits them best.
class TapTempo
{
public:
    struct Result
    {
        double beatsPerMinute = 120.0;
        double firstBeatSec = 0.0; // evened out over all taps
    };

    void tap(double timeSec); // starts over after a pause or a jump back
    void reset() { taps_.clear(); }
    int count() const { return static_cast<int>(taps_.size()); }
    std::optional<Result> result() const; // from the third tap on

private:
    std::vector<double> taps_;
};

// Gives a measure the tapped tempo and pins it to the first tap.
bool applyTapTempo(Score& score, const std::vector<PlayedMeasure>& timeline, int measureIndex,
                   const TapTempo::Result& tapped);

} // namespace toanjam

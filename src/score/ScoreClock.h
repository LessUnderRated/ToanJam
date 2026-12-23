#pragma once

#include <cstddef>
#include <vector>

#include "score/Score.h"

namespace toanjam
{

// Turns places in a score into seconds. Follows the tempo marks, then bends them to the
// sync points: straight between two points, and at the nearest pair's speed outside them.
class ScoreClock
{
public:
    explicit ScoreClock(const Score& score);

    const std::vector<PlayedMeasure>& timeline() const { return timeline_; } // contiguous
    double timeAt(std::size_t played, double tick) const;                    // played: index into timeline()

private:
    struct Knot
    {
        double tempoSec = 0.0; // by the tempo marks alone
        double audioSec = 0.0;
    };

    void pin(const std::vector<SyncPoint>& points, const std::vector<int>& order);
    double toAudio(double tempoSec) const;

    std::vector<double> starts_; // by the tempo marks alone
    std::vector<double> secPerTick_;
    std::vector<Knot> knots_;
    double speedBefore_ = 1.0; // recording seconds per tempo second outside the knots
    double speedAfter_ = 1.0;
    std::vector<PlayedMeasure> timeline_;
};

} // namespace toanjam

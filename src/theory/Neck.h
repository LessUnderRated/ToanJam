#pragma once

#include <vector>

namespace toanjam::theory
{

// A tuned neck. Frets count from the capo, so fret 0 is the open string as it sounds.
struct Neck
{
    static constexpr int kLastFret = 24; // physical, counted from the nut

    std::vector<int> tuning { 40, 45, 50, 55, 59, 64 }; // low to high, without the capo
    int capo = 0;

    int strings() const { return static_cast<int>(tuning.size()); }
    int lastFret() const { return kLastFret - capo; }
    int pitch(int string, int fret) const { return tuning[static_cast<std::size_t>(string)] + capo + fret; }

    std::vector<int> openPitches() const
    {
        auto pitches = tuning;
        for (auto& pitch : pitches)
            pitch += capo;
        return pitches;
    }

    bool operator==(const Neck&) const = default;
};

} // namespace toanjam::theory

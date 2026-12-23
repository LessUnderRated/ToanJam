#pragma once

#include <optional>
#include <string>
#include <vector>

#include "theory/Notes.h"

namespace toanjam::theory
{

struct ScaleType
{
    std::string name;
    std::string group; // library heading
    std::vector<Interval> intervals;
};

const std::vector<ScaleType>& scaleLibrary();
int scaleIndex(const std::string& name); // -1 when unknown

struct Scale
{
    Scale(int rootPitchClass, const ScaleType& type);

    std::string name() const; // "Eb Dorian"
    int rootPitchClass() const { return root.pitchClass(); }
    std::optional<Interval> intervalOf(int pitchClass) const; // empty outside the scale
    std::optional<NoteName> spell(int pitchClass) const;

    NoteName root;
    const ScaleType* type = nullptr;
};

// One playable box: frets on each string that fall under the hand around startFret.
struct ScalePosition
{
    int startFret = 0;
    std::vector<std::vector<int>> frets; // per string, low to high

    int lowestFret() const;
    int highestFret() const;
};

// A box starting on each scale degree along the lowest string, in fret order.
std::vector<ScalePosition> scalePositions(const Scale& scale, const std::vector<int>& openPitches, int lastFret);

} // namespace toanjam::theory

#pragma once

#include "highway/HighwaySettings.h"

namespace toanjam::highway
{

// Where things sit in the scene. x runs along the neck, y up, z into the distance;
// the strings hang above the floor at z = 0, which is the moment of playing.
class SceneLayout
{
public:
    static constexpr float kLength = 35.0f; // from the strings to the horizon
    static constexpr float kNearZ = -3.2f;  // the floor runs on a little towards the player
    static constexpr float kStringSpacing = 0.485f;

    SceneLayout(int stringCount, int fretCount, const HighwaySettings& settings);

    int stringCount() const { return stringCount_; }
    int fretCount() const { return fretCount_; }

    float wireX(float fret) const; // 0 = nut
    float fretX(float fret) const; // where the finger goes; fractional while sliding
    float cellWidth(int fret) const;
    float towardsBridge() const { return direction_; } // sign of x for rising pitch

    float stringY(int stringIndex) const;
    float bottomY() const { return kLowestRow - 0.16f; } // of the fretboard that stands at the strings
    float topY() const;
    // Notes set out low over the board and climb in a straight line to their string. This is the
    // share of the string's height they have reached this far away.
    float climbAt(float z) const;

    float timeZ(double secondsAhead) const { return static_cast<float>(secondsAhead) * unitsPerSecond_; }
    double secondsAhead(float z) const { return z / unitsPerSecond_; }

private:
    static constexpr float kLowestRow = 0.675f;
    static constexpr float kClimb = 0.35f; // of the height, over the whole length

    int stringCount_;
    int fretCount_;
    bool lowAtBottom_;
    float direction_;
    float unitsPerSecond_;
};

} // namespace toanjam::highway

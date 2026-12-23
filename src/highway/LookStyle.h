#pragma once

#include "highway/HighwaySettings.h"
#include "highway/SceneMath.h"

namespace toanjam::highway
{

// Where the camera stands when it shows the strings at their designed size. Backing away
// scales height and back together, so the picture keeps its composition.
struct CameraPose
{
    float height = 8.0f;
    float back = 8.7f;
    float pitch = 0.445f; // radians downwards
    float followShare = 0.55f;     // how much of the hand's movement a following camera makes
    float followHalfWidth = 8.0f;  // least stretch of neck to either side while following
    float followDistance = 0.95f;  // closest it goes
};

// Everything that differs between the looks, apart from how a note is built.
struct LookStyle
{
    CameraPose pose;
    bool openFrames = false; // notes are frames with their number inside, not solid blocks
    Ink sky;                 // behind everything
    Ink skyGlow;             // around the vanishing point
    float stars = 0.0f;
    Ink grid;
    Ink lane;     // light added to the frets under the hand
    Ink laneEdge;
};

const LookStyle& styleOf(HighwayLook look);

} // namespace toanjam::highway

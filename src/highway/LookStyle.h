#pragma once

#include "highway/HighwaySettings.h"
#include "highway/SceneMath.h"

namespace toanjam::highway
{

// Where the camera stands when it shows the strings at their designed size. Backing away
// scales height and back together, so the picture keeps its composition.
struct CameraPose
{
    float height = 0.0f;
    float back = 0.0f;
    float pitch = 0.0f; // radians downwards
    float tanHalfFov = 0.0f; // from the middle to the top of the picture
    float followShare = 0.0f;     // how much of the hand's movement a following camera makes
    float followHalfWidth = 0.0f; // least stretch of neck to either side while following
    float followDistance = 0.0f;  // closest it goes
};

// Everything that differs between the looks, apart from how a tile is built.
struct LookStyle
{
    CameraPose low;
    CameraPose high;
    bool darkTiles = false; // dark in a coloured frame, not solid in the string colour
    Ink sky;                // behind everything
    Ink skyGlow;            // around the vanishing point
    float stars = 0.0f;
    Ink grid;
    Ink lane; // the frets under the hand
};

const LookStyle& styleOf(HighwayLook look);
const CameraPose& poseFor(const HighwaySettings& settings);

} // namespace toanjam::highway

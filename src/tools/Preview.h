#pragma once

#include <vector>

namespace toanjam
{

// A note for a tool to play back so the user can hear a scale or chord.
struct PreviewNote
{
    int midi = 60;
    double startSec = 0.0;
    double lengthSec = 0.4;
};

using Preview = std::vector<PreviewNote>;

} // namespace toanjam

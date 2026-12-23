#pragma once

#include <algorithm>

#include "song/SongTypes.h"

namespace toanjam
{

constexpr int kDefaultDynamic = 95; // forte; dynamics are 16 apart from ppp = 15

// How loud a note really is once its own accents are counted on top of the beat's dynamic.
inline int velocityFor(int dynamic, std::uint32_t techniques)
{
    if (hasTechnique(techniques, Technique::heavyAccent))
        dynamic += 32;
    else if (hasTechnique(techniques, Technique::accent))
        dynamic += 16;
    if (hasTechnique(techniques, Technique::ghostNote))
        dynamic -= 24;
    return std::clamp(dynamic, 1, 127);
}

} // namespace toanjam

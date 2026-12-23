#pragma once

#include <JuceHeader.h>

namespace toanjam
{

// Dynamic marks as steps from ppp (0) to fff (7), sixteen velocities apart.
constexpr int kDynamicLevels = 8;

inline int dynamicLevel(int velocity)
{
    return juce::jlimit(0, kDynamicLevels - 1, (velocity - 7) / 16);
}

inline int dynamicVelocity(int level)
{
    return 15 + level * 16;
}

} // namespace toanjam

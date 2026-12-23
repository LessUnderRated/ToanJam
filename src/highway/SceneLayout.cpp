#include "highway/SceneLayout.h"

#include <algorithm>
#include <cmath>

namespace toanjam::highway
{

namespace
{
// Cells narrow towards the bridge like a real neck, but only halve over two octaves
// so that high frets stay wide enough to read.
constexpr float kFirstCell = 1.2f;
constexpr float kCellRatio = 0.9737f;
} // namespace

SceneLayout::SceneLayout(int stringCount, int fretCount, const HighwaySettings& settings)
    : stringCount_(std::max(1, stringCount)),
      fretCount_(std::max(1, fretCount)),
      lowAtBottom_(settings.lowStringAtBottom),
      direction_(settings.leftHanded ? -1.0f : 1.0f),
      unitsPerSecond_(kLength / std::max(0.5f, settings.visibleSeconds))
{
}

float SceneLayout::wireX(float fret) const
{
    return direction_ * kFirstCell * (1.0f - std::pow(kCellRatio, fret)) / (1.0f - kCellRatio);
}

float SceneLayout::fretX(float fret) const
{
    return wireX(std::max(0.5f, fret) - 0.5f);
}

float SceneLayout::cellWidth(int fret) const
{
    return kFirstCell * std::pow(kCellRatio, static_cast<float>(std::max(1, fret) - 1));
}

float SceneLayout::stringY(int stringIndex) const
{
    const auto index = std::clamp(stringIndex, 0, stringCount_ - 1);
    return kLowestRow + kStringSpacing * static_cast<float>(lowAtBottom_ ? index : stringCount_ - 1 - index);
}

float SceneLayout::topY() const
{
    return kLowestRow + kStringSpacing * static_cast<float>(stringCount_ - 1) + 0.24f;
}

float SceneLayout::climbAt(float z) const
{
    return 1.0f - kClimb * std::clamp(z / kLength, 0.0f, 1.0f);
}

} // namespace toanjam::highway

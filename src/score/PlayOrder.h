#pragma once

#include <vector>

#include "score/Score.h"

namespace toanjam
{

// Measure indices in the order they are heard, with repeats and alternate endings played out.
std::vector<int> playOrder(const std::vector<MeasureHeader>& measures);

} // namespace toanjam

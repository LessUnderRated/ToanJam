#pragma once

#include <string>
#include <vector>

namespace toanjam
{

struct NamedTuning
{
    std::string name;
    std::vector<int> pitches; // low to high
};

const std::vector<NamedTuning>& commonTunings();

} // namespace toanjam

#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace toanjam::ingest
{

std::vector<std::uint8_t> zlibInflate(std::span<const std::uint8_t> compressed);

} // namespace toanjam::ingest

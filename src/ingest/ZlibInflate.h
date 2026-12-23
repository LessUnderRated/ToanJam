#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace toanjam::ingest
{

// Throws std::runtime_error if the data is damaged. The size hint only avoids reallocation.
std::vector<std::uint8_t> zlibInflate(std::span<const std::uint8_t> compressed, std::size_t sizeHint = 0);

} // namespace toanjam::ingest

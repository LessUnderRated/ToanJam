#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace toanjam::ingest
{

struct WemConvertResult
{
    std::vector<std::uint8_t> ogg;
    std::string error;

    [[nodiscard]] bool ok() const { return error.empty() && !ogg.empty(); }
};

// Converts Audiokinetic Wwise RIFF Vorbis (.wem) to standard Ogg Vorbis.
WemConvertResult convertWemToOgg(std::span<const std::uint8_t> wemBytes);

} // namespace toanjam::ingest

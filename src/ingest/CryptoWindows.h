#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace toanjam::ingest
{

std::vector<std::uint8_t> aesCfbDecryptPsarcToc(std::span<const std::uint8_t> cipherText);
std::vector<std::uint8_t> aesCtrDecryptSng(std::span<const std::uint8_t> cipherText,
                                             std::span<const std::uint8_t> iv,
                                             std::span<const std::uint8_t> key);

} // namespace toanjam::ingest

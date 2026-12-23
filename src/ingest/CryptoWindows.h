#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace toanjam::ingest
{

enum class SngPlatform { pc, mac };

// The PSARC table of contents: AES-256-CFB with a zero IV.
std::vector<std::uint8_t> decryptPsarcToc(std::span<const std::uint8_t> cipherText);

// SNG payloads: AES-256-CTR, so the same call encrypts and decrypts.
std::vector<std::uint8_t> cryptSng(std::span<const std::uint8_t> input, std::span<const std::uint8_t> iv,
                                   SngPlatform platform);

} // namespace toanjam::ingest

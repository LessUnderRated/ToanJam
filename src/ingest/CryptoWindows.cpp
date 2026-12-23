#include "ingest/CryptoWindows.h"

#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <bcrypt.h>

// Keys and cipher modes from Rocksmith2014.NET (MIT, Copyright (c) 2020 Tapio Malmberg).
namespace toanjam::ingest
{

namespace
{

constexpr std::size_t kBlockSize = 16;
using Key = std::array<std::uint8_t, 32>;

constexpr Key kPsarcKey {
    0xC5, 0x3D, 0xB2, 0x38, 0x70, 0xA1, 0xA2, 0xF7, 0x1C, 0xAE, 0x64, 0x06, 0x1F, 0xDD, 0x0E, 0x11,
    0x57, 0x30, 0x9D, 0xC8, 0x52, 0x04, 0xD4, 0xC5, 0xBF, 0xDF, 0x25, 0x09, 0x0D, 0xF2, 0x57, 0x2C,
};

constexpr Key kSngKeyPc {
    0xCB, 0x64, 0x8D, 0xF3, 0xD1, 0x2A, 0x16, 0xBF, 0x71, 0x70, 0x14, 0x14, 0xE6, 0x96, 0x19, 0xEC,
    0x17, 0x1C, 0xCA, 0x5D, 0x2A, 0x14, 0x2E, 0x3E, 0x59, 0xDE, 0x7A, 0xDD, 0xA1, 0x8A, 0x3A, 0x30,
};

constexpr Key kSngKeyMac {
    0x98, 0x21, 0x33, 0x0E, 0x34, 0xB9, 0x1F, 0x70, 0xD0, 0xA4, 0x8C, 0xBD, 0x62, 0x59, 0x93, 0x12,
    0x69, 0x70, 0xCE, 0xA0, 0x91, 0x92, 0xC0, 0xE6, 0xCD, 0xA6, 0x76, 0xCC, 0x98, 0x38, 0x28, 0x9D,
};

void check(NTSTATUS status)
{
    if (status < 0)
        throw std::runtime_error("AES is not available on this system");
}

struct AlgorithmCloser
{
    void operator()(void* handle) const { BCryptCloseAlgorithmProvider(handle, 0); }
};

struct KeyCloser
{
    void operator()(void* handle) const { BCryptDestroyKey(handle); }
};

// Both modes we need are built from plain block encryption, done here in one call.
std::vector<std::uint8_t> encryptBlocks(const Key& key, std::vector<std::uint8_t> blocks)
{
    BCRYPT_ALG_HANDLE rawAlgorithm = nullptr;
    check(BCryptOpenAlgorithmProvider(&rawAlgorithm, BCRYPT_AES_ALGORITHM, nullptr, 0));
    const std::unique_ptr<void, AlgorithmCloser> algorithm(rawAlgorithm);

    check(BCryptSetProperty(algorithm.get(), BCRYPT_CHAINING_MODE,
                            reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_ECB)),
                            static_cast<ULONG>(sizeof(BCRYPT_CHAIN_MODE_ECB)), 0));

    BCRYPT_KEY_HANDLE rawKey = nullptr;
    check(BCryptGenerateSymmetricKey(algorithm.get(), &rawKey, nullptr, 0, const_cast<PUCHAR>(key.data()),
                                     static_cast<ULONG>(key.size()), 0));
    const std::unique_ptr<void, KeyCloser> keyHandle(rawKey);

    ULONG written = 0;
    const auto size = static_cast<ULONG>(blocks.size());
    check(BCryptEncrypt(keyHandle.get(), blocks.data(), size, nullptr, nullptr, 0, blocks.data(), size, &written, 0));
    return blocks;
}

std::vector<std::uint8_t> xorWith(std::span<const std::uint8_t> input, const std::vector<std::uint8_t>& keystream)
{
    std::vector<std::uint8_t> output(input.size());
    std::transform(input.begin(), input.end(), keystream.begin(), output.begin(),
                   [](std::uint8_t a, std::uint8_t b) { return static_cast<std::uint8_t>(a ^ b); });
    return output;
}

std::size_t roundUpToBlock(std::size_t size)
{
    return (size + kBlockSize - 1) / kBlockSize * kBlockSize;
}

} // namespace

std::vector<std::uint8_t> decryptPsarcToc(std::span<const std::uint8_t> cipherText)
{
    if (cipherText.empty())
        return {};

    // Each keystream block is the previous cipher block, encrypted; the first uses the zero IV.
    std::vector<std::uint8_t> chain(roundUpToBlock(cipherText.size()));
    std::copy_n(cipherText.begin(), chain.size() - kBlockSize, chain.begin() + kBlockSize);
    return xorWith(cipherText, encryptBlocks(kPsarcKey, std::move(chain)));
}

std::vector<std::uint8_t> cryptSng(std::span<const std::uint8_t> input, std::span<const std::uint8_t> iv,
                                   SngPlatform platform)
{
    if (iv.size() != kBlockSize)
        throw std::runtime_error("SNG initialisation vector has the wrong size");
    if (input.empty())
        return {};

    std::vector<std::uint8_t> counters(roundUpToBlock(input.size()));
    std::array<std::uint8_t, kBlockSize> counter {};
    std::copy(iv.begin(), iv.end(), counter.begin());
    for (std::size_t offset = 0; offset < counters.size(); offset += kBlockSize)
    {
        std::copy(counter.begin(), counter.end(), counters.begin() + static_cast<std::ptrdiff_t>(offset));
        for (auto digit = counter.rbegin(); digit != counter.rend() && ++*digit == 0; ++digit) {}
    }

    const auto& key = platform == SngPlatform::mac ? kSngKeyMac : kSngKeyPc;
    return xorWith(input, encryptBlocks(key, std::move(counters)));
}

} // namespace toanjam::ingest

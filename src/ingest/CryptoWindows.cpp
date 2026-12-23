#include "ingest/CryptoWindows.h"

#include <array>
#include <algorithm>
#include <cstring>
#include <stdexcept>

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <bcrypt.h>

namespace toanjam::ingest
{

namespace
{

constexpr std::array<std::uint8_t, 32> kPsarcKey {
    0xC5, 0x3D, 0xB2, 0x38, 0x70, 0xA1, 0xA2, 0xF7, 0x1C, 0xAE, 0x64, 0x06, 0x1F, 0xDD, 0x0E, 0x11,
    0x57, 0x30, 0x9D, 0xC8, 0x52, 0x04, 0xD4, 0xC5, 0xBF, 0xDF, 0x25, 0x09, 0x0D, 0xF2, 0x57, 0x2C,
};

constexpr std::array<std::uint8_t, 32> kSngKeyPc {
    0xCB, 0x64, 0x8D, 0xF3, 0xD1, 0x2A, 0x16, 0xBF, 0x71, 0x70, 0x14, 0x14, 0xE6, 0x96, 0x19, 0xEC,
    0x17, 0x1C, 0xCA, 0x5D, 0x2A, 0x14, 0x2E, 0x3E, 0x59, 0xDE, 0x7A, 0xDD, 0xA1, 0x8A, 0x3A, 0x30,
};

void throwOnFailure(NTSTATUS status, const char* message)
{
    if (status < 0)
        throw std::runtime_error(message);
}

void incrementCounter(std::uint8_t* counter, std::size_t length)
{
    for (std::size_t i = length; i-- > 0;)
    {
        if (++counter[i] != 0)
            break;
    }
}

std::vector<std::uint8_t> aesEcbEncryptBlock(std::span<const std::uint8_t> key,
                                             std::span<const std::uint8_t> block)
{
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_KEY_HANDLE keyHandle = nullptr;
    throwOnFailure(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_AES_ALGORITHM, nullptr, 0),
                   "AES provider open failed");

    throwOnFailure(BCryptSetProperty(algorithm,
                                     BCRYPT_CHAINING_MODE,
                                     reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_ECB)),
                                     static_cast<ULONG>(sizeof(BCRYPT_CHAIN_MODE_ECB)),
                                     0),
                   "AES ECB mode failed");

    DWORD objectLength = 0;
    DWORD keyLength = 0;
    throwOnFailure(BCryptGetProperty(algorithm,
                                     BCRYPT_OBJECT_LENGTH,
                                     reinterpret_cast<PUCHAR>(&objectLength),
                                     sizeof(objectLength),
                                     &keyLength,
                                     0),
                   "AES object length failed");

    std::vector<std::uint8_t> keyObject(objectLength);
    throwOnFailure(BCryptGenerateSymmetricKey(algorithm,
                                              &keyHandle,
                                              keyObject.data(),
                                              objectLength,
                                              const_cast<PUCHAR>(key.data()),
                                              static_cast<ULONG>(key.size()),
                                              0),
                   "AES key generation failed");

    ULONG resultSize = 0;
    std::vector<std::uint8_t> output(block.size());
    throwOnFailure(BCryptEncrypt(keyHandle,
                                 const_cast<PUCHAR>(block.data()),
                                 static_cast<ULONG>(block.size()),
                                 nullptr,
                                 nullptr,
                                 0,
                                 output.data(),
                                 static_cast<ULONG>(output.size()),
                                 &resultSize,
                                 0),
                   "AES ECB encrypt failed");

    BCryptDestroyKey(keyHandle);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return output;
}

// PSARC TOC uses AES-256-CFB with a zero IV. Ported from opensmith PsarcReader/PSARC.cpp.
std::vector<std::uint8_t> aesCfbDecryptInPlace(std::span<const std::uint8_t> cipherText)
{
    std::vector<std::uint8_t> output(cipherText.begin(), cipherText.end());
    std::array<std::uint8_t, 16> chain {};

    constexpr std::size_t kBlockSize = 16;
    std::size_t offset = 0;

    while (offset < output.size())
    {
        const auto keystream = aesEcbEncryptBlock(kPsarcKey, chain);
        const auto chunkSize = std::min(kBlockSize, output.size() - offset);

        std::array<std::uint8_t, kBlockSize> cipherBlock {};
        std::memcpy(cipherBlock.data(), output.data() + offset, chunkSize);

        for (std::size_t i = 0; i < chunkSize; ++i)
            output[offset + i] ^= keystream[i];

        std::memset(chain.data(), 0, chain.size());
        std::memcpy(chain.data(), cipherBlock.data(), chunkSize);
        offset += chunkSize;
    }

    return output;
}

} // namespace

std::vector<std::uint8_t> aesCfbDecryptPsarcToc(std::span<const std::uint8_t> cipherText)
{
    return aesCfbDecryptInPlace(cipherText);
}

std::vector<std::uint8_t> aesCtrDecryptSng(std::span<const std::uint8_t> cipherText,
                                           std::span<const std::uint8_t> iv,
                                           std::span<const std::uint8_t> key)
{
    if (iv.size() != 16)
        throw std::runtime_error("aesCtrDecryptSng: invalid IV size");

    const auto& aesKey = key.empty() ? kSngKeyPc : key;
    if (aesKey.size() != 32)
        throw std::runtime_error("aesCtrDecryptSng: invalid key size");

    std::array<std::uint8_t, 16> counter {};
    std::memcpy(counter.data(), iv.data(), 16);

    std::vector<std::uint8_t> output(cipherText.size());
    std::size_t offset = 0;

    while (offset < cipherText.size())
    {
        const auto keystream = aesEcbEncryptBlock(aesKey, counter);
        incrementCounter(counter.data(), counter.size());

        const auto blockSize = std::min<std::size_t>(16, cipherText.size() - offset);
        for (std::size_t i = 0; i < blockSize; ++i)
            output[offset + i] = cipherText[offset + i] ^ keystream[i];

        offset += blockSize;
    }

    return output;
}

} // namespace toanjam::ingest

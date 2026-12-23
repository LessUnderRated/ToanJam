#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace toanjam::ingest
{

// Bounds-checked cursor over a byte buffer. Throws std::runtime_error past the end.
class ByteReader
{
public:
    explicit ByteReader(std::span<const std::uint8_t> data) : data_(data) {}

    std::size_t position() const { return pos_; }
    std::size_t remaining() const { return data_.size() - pos_; }

    void skip(std::size_t count) { take(count); }

    std::uint8_t readU8() { return take(1)[0]; }
    std::int8_t readI8() { return static_cast<std::int8_t>(readU8()); }

    std::int16_t readI16LE() { return static_cast<std::int16_t>(readLE(2)); }
    std::uint32_t readU32LE() { return static_cast<std::uint32_t>(readLE(4)); }
    std::int32_t readI32LE() { return static_cast<std::int32_t>(readLE(4)); }

    float readF32LE()
    {
        const auto bits = readU32LE();
        float value = 0.0f;
        std::memcpy(&value, &bits, sizeof(value));
        if (!std::isfinite(value))
            throw std::runtime_error("Damaged number");
        return value;
    }

    // Big-endian unsigned integer of 1 to 8 bytes.
    std::uint64_t readBE(std::size_t bytes)
    {
        std::uint64_t value = 0;
        for (const auto byte : take(bytes))
            value = value << 8 | byte;
        return value;
    }

    std::uint32_t readU32BE() { return static_cast<std::uint32_t>(readBE(4)); }

    std::span<const std::uint8_t> take(std::size_t count)
    {
        if (count > remaining())
            throw std::runtime_error("Unexpected end of data");
        const auto bytes = data_.subspan(pos_, count);
        pos_ += count;
        return bytes;
    }

    // Zero-terminated text in a fixed-size field.
    std::string readFixedString(std::size_t length)
    {
        const auto bytes = take(length);
        return std::string(bytes.begin(), std::find(bytes.begin(), bytes.end(), std::uint8_t { 0 }));
    }

    // Length prefix of an array whose elements need at least elementSize bytes each.
    std::size_t readArrayCount(std::size_t elementSize)
    {
        const auto count = readI32LE();
        if (count < 0 || static_cast<std::size_t>(count) > remaining() / elementSize)
            throw std::runtime_error("Array length does not fit the data");
        return static_cast<std::size_t>(count);
    }

private:
    std::uint64_t readLE(std::size_t bytes)
    {
        std::uint64_t value = 0;
        const auto source = take(bytes);
        for (std::size_t i = 0; i < bytes; ++i)
            value |= static_cast<std::uint64_t>(source[i]) << (8 * i);
        return value;
    }

    std::span<const std::uint8_t> data_;
    std::size_t pos_ = 0;
};

} // namespace toanjam::ingest

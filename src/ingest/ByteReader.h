#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace toanjam::ingest
{

class ByteReader
{
public:
    explicit ByteReader(std::span<const std::uint8_t> data)
        : data_(data)
    {
    }

    [[nodiscard]] std::size_t position() const { return pos_; }
    [[nodiscard]] std::size_t remaining() const { return data_.size() - pos_; }
    [[nodiscard]] bool eof() const { return pos_ >= data_.size(); }

    void skip(std::size_t count)
    {
        if (pos_ + count > data_.size())
            throw std::runtime_error("ByteReader: unexpected end of data");
        pos_ += count;
    }

    std::uint8_t readU8()
    {
        if (pos_ >= data_.size())
            throw std::runtime_error("ByteReader: unexpected end of data");
        return data_[pos_++];
    }

    std::int8_t readI8() { return static_cast<std::int8_t>(readU8()); }

    std::uint16_t readU16LE()
    {
        std::uint8_t bytes[2];
        readBytes(bytes, 2);
        return static_cast<std::uint16_t>(bytes[0]) | (static_cast<std::uint16_t>(bytes[1]) << 8);
    }

    std::uint16_t readU16BE()
    {
        std::uint8_t bytes[2];
        readBytes(bytes, 2);
        return (static_cast<std::uint16_t>(bytes[0]) << 8) | static_cast<std::uint16_t>(bytes[1]);
    }

    std::uint32_t readU24BE()
    {
        std::uint8_t bytes[4] { 0, 0, 0, 0 };
        readBytes(bytes + 1, 3);
        return (static_cast<std::uint32_t>(bytes[0]) << 24) | (static_cast<std::uint32_t>(bytes[1]) << 16)
             | (static_cast<std::uint32_t>(bytes[2]) << 8) | static_cast<std::uint32_t>(bytes[3]);
    }

    std::int16_t readI16LE()
    {
        const auto value = readU16LE();
        return static_cast<std::int16_t>(value);
    }

    std::int32_t readI32LE()
    {
        std::uint8_t bytes[4];
        readBytes(bytes, 4);
        std::int32_t value = 0;
        std::memcpy(&value, bytes, 4);
        return value;
    }

    std::uint32_t readU32LE()
    {
        return static_cast<std::uint32_t>(readI32LE());
    }

    std::uint64_t readU64LE()
    {
        std::uint8_t bytes[8];
        readBytes(bytes, 8);
        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i)
            value |= static_cast<std::uint64_t>(bytes[i]) << (8 * i);
        return value;
    }

    std::int32_t readI32BE()
    {
        std::uint8_t bytes[4];
        readBytes(bytes, 4);
        return (static_cast<std::int32_t>(bytes[0]) << 24) | (static_cast<std::int32_t>(bytes[1]) << 16)
             | (static_cast<std::int32_t>(bytes[2]) << 8) | static_cast<std::int32_t>(bytes[3]);
    }

    std::uint32_t readU32BE()
    {
        return static_cast<std::uint32_t>(readI32BE());
    }

    std::uint64_t readU40BE()
    {
        std::uint8_t bytes[8] { 0, 0, 0, 0, 0, 0, 0, 0 };
        readBytes(bytes + 3, 5);
        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i)
            value = (value << 8) | bytes[i];
        return value;
    }

    float readF32LE()
    {
        std::uint8_t bytes[4];
        readBytes(bytes, 4);
        float value = 0.0f;
        std::memcpy(&value, bytes, 4);
        return value;
    }

    double readF64LE()
    {
        std::uint8_t bytes[8];
        readBytes(bytes, 8);
        double value = 0.0;
        std::memcpy(&value, bytes, 8);
        return value;
    }

    std::vector<std::uint8_t> readBytes(std::size_t count)
    {
        if (pos_ + count > data_.size())
            throw std::runtime_error("ByteReader: unexpected end of data");
        std::vector<std::uint8_t> out(count);
        std::memcpy(out.data(), data_.data() + pos_, count);
        pos_ += count;
        return out;
    }

    std::string readFixedString(std::size_t length)
    {
        const auto bytes = readBytes(length);
        const auto end = std::find(bytes.begin(), bytes.end(), static_cast<std::uint8_t>(0));
        return std::string(bytes.begin(), end);
    }

    std::int32_t readArrayCount()
    {
        return readI32LE();
    }

    void skipArray(std::size_t elementSize, std::int32_t count)
    {
        skip(elementSize * static_cast<std::size_t>(count));
    }

private:
    void readBytes(std::uint8_t* dest, std::size_t count)
    {
        if (pos_ + count > data_.size())
            throw std::runtime_error("ByteReader: unexpected end of data");
        std::memcpy(dest, data_.data() + pos_, count);
        pos_ += count;
    }

    std::span<const std::uint8_t> data_;
    std::size_t pos_ = 0;
};

} // namespace toanjam::ingest

#pragma once

#include "formats/ImportSupport.h"

namespace toanjam::formats
{

// Reads numbers from a file image, throwing at its end instead of running past it.
class ByteReader
{
public:
    explicit ByteReader(Bytes bytes)
        : bytes_(bytes)
    {
    }

    std::size_t remaining() const { return bytes_.size() - position_; }
    bool atEnd() const { return remaining() == 0; }

    // A view into the file, valid as long as the file image is.
    Bytes read(std::size_t count)
    {
        if (count > remaining())
            throw FormatError("The file is damaged or incomplete");
        const auto result = bytes_.subspan(position_, count);
        position_ += count;
        return result;
    }

    void skip(std::size_t count) { read(count); }

    std::uint8_t readU8() { return read(1)[0]; }
    std::int8_t readI8() { return static_cast<std::int8_t>(readU8()); }

    std::uint16_t readU16LE() { return juce::ByteOrder::littleEndianShort(read(2).data()); }
    std::int16_t readI16LE() { return static_cast<std::int16_t>(readU16LE()); }
    std::uint32_t readU32LE() { return juce::ByteOrder::littleEndianInt(read(4).data()); }
    std::int32_t readI32LE() { return static_cast<std::int32_t>(readU32LE()); }

    std::uint16_t readU16BE() { return juce::ByteOrder::bigEndianShort(read(2).data()); }
    std::uint32_t readU24BE() { return static_cast<std::uint32_t>(juce::ByteOrder::bigEndian24Bit(read(3).data())); }
    std::uint32_t readU32BE() { return juce::ByteOrder::bigEndianInt(read(4).data()); }

private:
    Bytes bytes_;
    std::size_t position_ = 0;
};

} // namespace toanjam::formats

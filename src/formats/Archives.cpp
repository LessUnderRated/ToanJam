// The Guitar Pro 6 container follows TuxGuitar's GPXFileSystem (LGPL-2.1, Julian Gabriel
// Casadesus and contributors).

#include "formats/Archives.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace toanjam::formats
{

namespace
{
constexpr std::size_t kSectorSize = 0x1000;

bool startsWith(Bytes bytes, const char* magic)
{
    return bytes.size() >= 4 && std::memcmp(bytes.data(), magic, 4) == 0;
}

std::uint32_t readInt(Bytes bytes, std::size_t offset)
{
    if (offset + 4 > bytes.size())
        throw FormatError("The file is damaged or incomplete");
    return juce::ByteOrder::littleEndianInt(bytes.data() + offset);
}

class BitReader
{
public:
    explicit BitReader(Bytes bytes)
        : bytes_(bytes)
    {
    }

    bool atEnd() const { return position_ >= bytes_.size() * 8; }

    std::uint32_t readBit()
    {
        if (atEnd())
            throw FormatError("The file is damaged or incomplete");
        const auto bit = (bytes_[position_ / 8] >> (7 - position_ % 8)) & 1u;
        ++position_;
        return bit;
    }

    std::uint32_t readBits(int count)
    {
        std::uint32_t value = 0;
        for (int i = 0; i < count; ++i)
            value = (value << 1) | readBit();
        return value;
    }

    std::uint32_t readBitsReversed(int count)
    {
        std::uint32_t value = 0;
        for (int i = 0; i < count; ++i)
            value |= readBit() << i;
        return value;
    }

private:
    Bytes bytes_;
    std::size_t position_ = 0;
};

std::vector<std::uint8_t> decompress(Bytes bytes)
{
    const auto expected = readInt(bytes, 0);
    if (expected > kMaxTextBytes * 2)
        throw FormatError("The file is damaged");

    std::vector<std::uint8_t> out;
    BitReader bits(bytes.subspan(4));
    // The last few bits are padding, too short for another chunk.
    while (out.size() < expected && !bits.atEnd())
    {
        if (bits.readBit() == 1)
        {
            const auto wordSize = static_cast<int>(bits.readBits(4));
            const auto distance = bits.readBitsReversed(wordSize);
            const auto length = std::min(distance, bits.readBitsReversed(wordSize));
            if (distance > out.size())
                throw FormatError("The file is damaged");
            const auto from = out.size() - distance;
            for (std::uint32_t i = 0; i < length; ++i)
                out.push_back(out[from + i]);
        }
        else
        {
            const auto length = bits.readBitsReversed(2);
            for (std::uint32_t i = 0; i < length; ++i)
                out.push_back(static_cast<std::uint8_t>(bits.readBits(8)));
        }
    }
    return out;
}

// Sectors that start with 2 describe a file: its name, size and the sectors it occupies.
juce::MemoryBlock extractFromSectors(Bytes bytes, const juce::String& path)
{
    for (auto offset = kSectorSize; offset + 0x98 <= bytes.size(); offset += kSectorSize)
    {
        if (readInt(bytes, offset) != 2)
            continue;
        const auto nameBytes = bytes.subspan(offset + 4, 127);
        const auto nameEnd = std::find(nameBytes.begin(), nameBytes.end(), std::uint8_t { 0 });
        const juce::String name(decodeText(Bytes(nameBytes.begin(), nameEnd)));
        const auto size = readInt(bytes, offset + 0x8c);

        juce::MemoryBlock content;
        auto lastSector = offset;
        for (auto entry = offset + 0x94;; entry += 4)
        {
            const auto sector = static_cast<std::size_t>(readInt(bytes, entry)) * kSectorSize;
            if (sector == 0)
                break;
            if (sector >= bytes.size() || content.getSize() > bytes.size())
                throw FormatError("The file is damaged or incomplete");
            content.append(bytes.data() + sector, std::min(kSectorSize, bytes.size() - sector));
            lastSector = sector;
        }
        if (name == path)
        {
            if (content.getSize() < size)
                throw FormatError("The file is damaged or incomplete");
            content.setSize(size);
            return content;
        }
        offset = std::max(offset, lastSector);
    }
    throw FormatError("The file holds no score");
}
} // namespace

ZipArchive::ZipArchive(std::unique_ptr<juce::InputStream> stream)
    : zip_(std::move(stream))
{
    if (zip_.getNumEntries() == 0)
        throw FormatError("The file is damaged or incomplete");
}

std::optional<juce::MemoryBlock> ZipArchive::read(const juce::String& path, std::size_t maxBytes) const
{
    if (!contains(path))
        return std::nullopt;
    auto content = readStart(path, maxBytes + 1);
    if (content.getSize() > maxBytes)
        throw FormatError("The file is too large");
    return content;
}

juce::MemoryBlock ZipArchive::readStart(const juce::String& path, std::size_t maxBytes) const
{
    juce::MemoryBlock content;
    const std::unique_ptr<juce::InputStream> stream(zip_.createStreamForEntry(zip_.getIndexOfFileName(path)));
    std::array<char, 32768> buffer;
    while (stream != nullptr && content.getSize() < maxBytes)
    {
        const auto wanted = std::min(buffer.size(), maxBytes - content.getSize());
        const auto count = stream->read(buffer.data(), static_cast<int>(wanted));
        if (count <= 0)
            break;
        content.append(buffer.data(), static_cast<std::size_t>(count));
    }
    return content;
}

juce::String ZipArchive::findBySuffix(const juce::String& suffix) const
{
    for (int i = 0; i < zip_.getNumEntries(); ++i)
        if (const auto& name = zip_.getEntry(i)->filename; name.endsWithIgnoreCase(suffix))
            return name;
    return {};
}

bool looksLikeGpx(Bytes bytes) { return startsWith(bytes, "BCFZ") || startsWith(bytes, "BCFS"); }

juce::MemoryBlock extractFromGpx(Bytes bytes, const juce::String& path)
{
    if (!startsWith(bytes, "BCFZ"))
        return extractFromSectors(bytes.subspan(4), path);
    const auto unpacked = decompress(bytes.subspan(4));
    if (!startsWith(unpacked, "BCFS"))
        throw FormatError("The file is damaged");
    return extractFromSectors(Bytes(unpacked).subspan(4), path);
}

} // namespace toanjam::formats

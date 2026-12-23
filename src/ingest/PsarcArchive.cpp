#include "ingest/PsarcArchive.h"

#include "ingest/ByteReader.h"
#include "ingest/CryptoWindows.h"
#include "ingest/ZlibInflate.h"

#include <algorithm>
#include <stdexcept>

namespace toanjam::ingest
{

namespace
{

constexpr std::uint32_t kHeaderSize = 32;
constexpr std::uint32_t kEntrySize = 30;
constexpr std::uint32_t kEncryptedTocFlag = 4;
constexpr std::uint32_t kLargestHint = 1u << 24;

// Block sizes are stored in just enough bytes to hold the largest one.
std::size_t blockSizeWidth(std::uint32_t blockSize)
{
    std::size_t width = 1;
    for (std::uint64_t limit = 256; limit < blockSize; limit *= 256)
        ++width;
    return width;
}

bool looksDeflated(const std::vector<std::uint8_t>& block)
{
    return block.size() >= 2 && block[0] == 0x78 && block[1] == 0xDA;
}

std::vector<std::string> splitLines(const std::vector<std::uint8_t>& text)
{
    juce::StringArray lines;
    lines.addLines(juce::String::fromUTF8(reinterpret_cast<const char*>(text.data()), static_cast<int>(text.size())));
    lines.removeEmptyStrings();

    std::vector<std::string> names;
    for (const auto& line : lines)
        names.push_back(line.replaceCharacter('\\', '/').toStdString());
    return names;
}

} // namespace

PsarcArchive::PsarcArchive(const juce::File& file) : stream_(file.createInputStream())
{
    if (stream_ == nullptr)
        throw std::runtime_error("Could not open " + file.getFullPathName().toStdString());

    const auto headerBytes = read(0, kHeaderSize);
    ByteReader header(headerBytes);
    if (header.readFixedString(4) != "PSAR")
        throw std::runtime_error("Not a Rocksmith song archive");
    header.skip(4); // version
    if (header.readFixedString(4) != "zlib")
        throw std::runtime_error("Unsupported archive compression");

    const auto tocEnd = header.readU32BE();
    const auto entrySize = header.readU32BE();
    const auto entryCount = header.readU32BE();
    blockSize_ = header.readU32BE();
    const auto encrypted = header.readU32BE() == kEncryptedTocFlag;
    if (tocEnd < kHeaderSize || entrySize != kEntrySize || entryCount == 0 || blockSize_ == 0)
        throw std::runtime_error("Damaged archive header");

    auto tocBytes = read(kHeaderSize, tocEnd - kHeaderSize);
    if (encrypted)
        tocBytes = decryptPsarcToc(tocBytes);

    ByteReader toc(tocBytes);
    std::vector<Entry> entries;
    entries.reserve(std::min<std::size_t>(entryCount, tocBytes.size() / kEntrySize));
    for (std::uint32_t i = 0; i < entryCount; ++i)
    {
        toc.skip(16); // MD5 of the name; the name list is in the same order
        Entry entry;
        entry.firstBlock = toc.readU32BE();
        entry.length = toc.readBE(5);
        entry.offset = toc.readBE(5);
        entries.push_back(entry);
    }

    const auto width = blockSizeWidth(blockSize_);
    while (toc.remaining() >= width)
        blockSizes_.push_back(static_cast<std::uint32_t>(toc.readBE(width)));

    // The first entry has no name: it is the list of names for the others.
    names_ = splitLines(inflate(entries.front()));
    entries_.assign(entries.begin() + 1, entries.end());
}

const PsarcArchive::Entry* PsarcArchive::find(const std::string& name) const
{
    const auto index = static_cast<std::size_t>(std::find(names_.begin(), names_.end(), name) - names_.begin());
    return index < std::min(names_.size(), entries_.size()) ? &entries_[index] : nullptr;
}

std::uint64_t PsarcArchive::length(const std::string& name) const
{
    const auto* entry = find(name);
    return entry != nullptr ? entry->length : 0;
}

std::vector<std::uint8_t> PsarcArchive::extract(const std::string& name)
{
    const auto* entry = find(name);
    if (entry == nullptr)
        throw std::runtime_error("Archive has no file named " + name);
    return inflate(*entry);
}

std::vector<std::uint8_t> PsarcArchive::read(std::uint64_t offset, std::uint64_t size)
{
    const auto total = static_cast<std::uint64_t>(stream_->getTotalLength());
    if (offset > total || size > total - offset || size > 0x7fffffff)
        throw std::runtime_error("Archive is cut short");

    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!stream_->setPosition(static_cast<juce::int64>(offset))
        || stream_->read(bytes.data(), static_cast<int>(size)) != static_cast<int>(size))
        throw std::runtime_error("Could not read the archive");
    return bytes;
}

std::vector<std::uint8_t> PsarcArchive::inflate(const Entry& entry)
{
    std::vector<std::uint8_t> output;
    output.reserve(static_cast<std::size_t>(
        std::min<std::uint64_t>(entry.length, static_cast<std::uint64_t>(stream_->getTotalLength()) * 8)));

    auto offset = entry.offset;
    for (std::size_t block = entry.firstBlock; output.size() < entry.length; ++block)
    {
        if (block >= blockSizes_.size())
            throw std::runtime_error("Damaged archive block table");

        const auto storedSize = blockSizes_[block] == 0 ? blockSize_ : blockSizes_[block];
        auto bytes = read(offset, storedSize);
        offset += storedSize;

        // Nothing marks a block as compressed, and a raw WEM block can start with the same two
        // bytes as a zlib stream. A block that does not inflate is therefore raw.
        if (looksDeflated(bytes))
        {
            try
            {
                bytes = zlibInflate(bytes, std::min(blockSize_, kLargestHint));
            }
            catch (const std::runtime_error&)
            {
            }
        }
        output.insert(output.end(), bytes.begin(), bytes.end());
    }

    output.resize(static_cast<std::size_t>(entry.length));
    return output;
}

} // namespace toanjam::ingest

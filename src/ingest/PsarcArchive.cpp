#include "ingest/PsarcArchive.h"

#include "ingest/ByteReader.h"
#include "ingest/CryptoWindows.h"
#include "ingest/ZlibInflate.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <stdexcept>

#include <juce_cryptography/juce_cryptography.h>

namespace toanjam::ingest
{

namespace
{

std::vector<std::uint8_t> readFileBytes(const std::string& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("Failed to open PSARC: " + path);

    input.seekg(0, std::ios::end);
    const auto size = input.tellg();
    input.seekg(0, std::ios::beg);

    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    input.read(reinterpret_cast<char*>(bytes.data()), size);
    return bytes;
}

std::vector<std::uint8_t> md5Digest(const std::string& name)
{
    if (name.empty())
        return std::vector<std::uint8_t>(16, 0);

    juce::MD5 md5(name.c_str(), static_cast<int>(name.size()));
    const auto block = md5.getRawChecksumData();
    const auto* data = static_cast<const std::uint8_t*>(block.getData());
    return std::vector<std::uint8_t>(data, data + block.getSize());
}

bool hasZlibHeader(const std::uint8_t* data, std::size_t size)
{
    if (size < 2)
        return false;

    const auto header = static_cast<std::uint16_t>(data[0]) << 8 | static_cast<std::uint16_t>(data[1]);
    return header == 0x78DA;
}

int getZType(std::uint32_t blockSizeAlloc)
{
    int zType = 1;
    std::uint32_t num = 256;

    while (num < blockSizeAlloc)
    {
        num *= 256;
        ++zType;
    }

    return zType;
}

std::vector<std::string> parseManifest(const std::vector<std::uint8_t>& data)
{
    std::vector<std::string> lines;
    std::string current;

    for (const auto byte : data)
    {
        if (byte == '\n')
        {
            if (!current.empty())
                lines.push_back(current);
            current.clear();
        }
        else if (byte != '\r')
        {
            current.push_back(static_cast<char>(byte));
        }
    }

    if (!current.empty())
        lines.push_back(current);

    return lines;
}

std::string normalisePath(const std::string& path)
{
    std::string out = path;
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
}

} // namespace

PsarcArchive PsarcArchive::openFile(const std::string& path)
{
    PsarcArchive archive;
    archive.fileData_ = readFileBytes(path);

    ByteReader reader(archive.fileData_);
    const auto magic = reader.readBytes(4);
    if (std::string(magic.begin(), magic.end()) != "PSAR")
        throw std::runtime_error("Invalid PSARC magic");

    reader.skip(2); // version major
    reader.skip(2); // version minor
    const auto compression = reader.readBytes(4);
    if (std::string(compression.begin(), compression.end()) != "zlib")
        throw std::runtime_error("Unsupported PSARC compression");

    const auto tocLength = reader.readU32BE();
    const auto tocEntrySize = reader.readU32BE();
    const auto tocEntryCount = reader.readU32BE();
    archive.blockSizeAlloc_ = reader.readU32BE();
    const auto archiveFlags = reader.readU32BE();

    const auto tocSize = tocLength - 32;
    std::vector<std::uint8_t> tocBytes;

    if (archiveFlags == 4)
    {
        const auto encrypted = reader.readBytes(tocSize);
        tocBytes = aesCfbDecryptPsarcToc(encrypted);
    }
    else
    {
        tocBytes = reader.readBytes(tocSize);
    }

    ByteReader tocReader(tocBytes);
    for (std::uint32_t i = 0; i < tocEntryCount; ++i)
    {
        PsarcEntry entry;
        entry.nameDigest = tocReader.readBytes(16);
        entry.zIndexBegin = tocReader.readU32BE();
        entry.length = tocReader.readU40BE();
        entry.offset = tocReader.readU40BE();
        entry.id = static_cast<int>(i);
        archive.entries_.push_back(std::move(entry));
    }

    const auto zType = getZType(archive.blockSizeAlloc_);
    const auto blockSizeTableLength = tocSize - static_cast<int>(tocEntryCount * tocEntrySize);
    const auto blockSizeCount = static_cast<std::size_t>(blockSizeTableLength / zType);

    for (std::size_t i = 0; i < blockSizeCount; ++i)
    {
        switch (zType)
        {
            case 2: archive.blockSizes_.push_back(tocReader.readU16BE()); break;
            case 3: archive.blockSizes_.push_back(tocReader.readU24BE()); break;
            case 4: archive.blockSizes_.push_back(tocReader.readU32BE()); break;
            default: throw std::runtime_error("Unexpected PSARC zType");
        }
    }

    if (archive.entries_.empty())
        throw std::runtime_error("PSARC has no entries");

    const auto manifestData = archive.inflateEntry(archive.entries_.front());
    archive.manifest_ = parseManifest(manifestData);
    archive.entries_.erase(archive.entries_.begin());

    return archive;
}

int PsarcArchive::findEntryIndex(const std::string& name) const
{
    const auto digest = md5Digest(name);
    for (std::size_t i = 0; i < entries_.size(); ++i)
    {
        if (entries_[i].nameDigest == digest)
            return static_cast<int>(i);
    }

    const auto normalised = normalisePath(name);
    for (std::size_t i = 0; i < manifest_.size(); ++i)
    {
        if (normalisePath(manifest_[i]) == normalised)
            return static_cast<int>(i);
    }

    return -1;
}

std::vector<std::uint8_t> PsarcArchive::inflateEntry(const PsarcEntry& entry) const
{
    std::vector<std::uint8_t> output;
    output.reserve(static_cast<std::size_t>(entry.length));

    std::size_t zIndex = entry.zIndexBegin;
    std::size_t fileOffset = static_cast<std::size_t>(entry.offset);

    while (output.size() < entry.length)
    {
        if (zIndex >= blockSizes_.size())
            throw std::runtime_error("PSARC block index out of range");

        const auto blockSize = blockSizes_[zIndex];
        const auto chunkSize = blockSize == 0 ? blockSizeAlloc_ : blockSize;

        if (fileOffset + chunkSize > fileData_.size())
            throw std::runtime_error("PSARC block read out of range");

        const auto* chunk = fileData_.data() + fileOffset;
        fileOffset += chunkSize;

        if (blockSize == 0)
        {
            output.insert(output.end(), chunk, chunk + blockSizeAlloc_);
        }
        else if (hasZlibHeader(chunk, chunkSize))
        {
            try
            {
                const auto inflated = zlibInflate({ chunk, chunkSize });
                output.insert(output.end(), inflated.begin(), inflated.end());
            }
            catch (...)
            {
                output.insert(output.end(), chunk, chunk + chunkSize);
            }
        }
        else
        {
            output.insert(output.end(), chunk, chunk + chunkSize);
        }

        ++zIndex;
    }

    if (output.size() > entry.length)
        output.resize(static_cast<std::size_t>(entry.length));

    return output;
}

std::vector<std::uint8_t> PsarcArchive::extractByName(const std::string& name) const
{
    const auto index = findEntryIndex(name);
    if (index < 0)
        throw std::runtime_error("PSARC entry not found: " + name);

    return inflateEntry(entries_[static_cast<std::size_t>(index)]);
}

std::optional<std::string> PsarcArchive::findFirst(const std::string& needle) const
{
    for (const auto& path : manifest_)
    {
        if (path.find(needle) != std::string::npos)
            return path;
    }

    return std::nullopt;
}

std::vector<std::string> PsarcArchive::findAll(const std::string& needle) const
{
    std::vector<std::string> matches;
    for (const auto& path : manifest_)
    {
        if (path.find(needle) != std::string::npos)
            matches.push_back(path);
    }

    return matches;
}

std::uint64_t PsarcArchive::uncompressedLength(const std::string& name) const
{
    const auto index = findEntryIndex(name);
    if (index < 0)
        return 0;

    return entries_[static_cast<std::size_t>(index)].length;
}

} // namespace toanjam::ingest

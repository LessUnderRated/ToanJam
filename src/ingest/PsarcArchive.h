#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <juce_core/juce_core.h>

namespace toanjam::ingest
{

// Read-only view of a PSARC file. Entries are read from disk on demand, so opening a
// large pack is cheap. Not thread safe: give each thread its own archive.
class PsarcArchive
{
public:
    explicit PsarcArchive(const juce::File& file); // throws std::runtime_error

    const std::vector<std::string>& names() const { return names_; }
    std::uint64_t length(const std::string& name) const; // uncompressed; 0 if missing
    std::vector<std::uint8_t> extract(const std::string& name);

private:
    struct Entry
    {
        std::uint32_t firstBlock = 0;
        std::uint64_t length = 0;
        std::uint64_t offset = 0;
    };

    const Entry* find(const std::string& name) const;
    std::vector<std::uint8_t> read(std::uint64_t offset, std::uint64_t size);
    std::vector<std::uint8_t> inflate(const Entry& entry);

    std::unique_ptr<juce::FileInputStream> stream_;
    std::uint32_t blockSize_ = 0;
    std::vector<std::uint32_t> blockSizes_; // stored size of each block; 0 = a full raw block
    std::vector<Entry> entries_;            // in the order of names_
    std::vector<std::string> names_;
};

} // namespace toanjam::ingest

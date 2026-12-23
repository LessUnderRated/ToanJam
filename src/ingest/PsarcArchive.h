#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace toanjam::ingest
{

struct PsarcEntry
{
    std::vector<std::uint8_t> nameDigest;
    std::uint32_t zIndexBegin = 0;
    std::uint64_t length = 0;
    std::uint64_t offset = 0;
    int id = 0;
};

class PsarcArchive
{
public:
    static PsarcArchive openFile(const std::string& path);

    [[nodiscard]] const std::vector<std::string>& manifest() const { return manifest_; }
    [[nodiscard]] std::vector<std::uint8_t> extractByName(const std::string& name) const;
    [[nodiscard]] std::optional<std::string> findFirst(const std::string& needle) const;
    [[nodiscard]] std::vector<std::string> findAll(const std::string& needle) const;
    [[nodiscard]] std::uint64_t uncompressedLength(const std::string& name) const;

private:
    PsarcArchive() = default;

    [[nodiscard]] std::vector<std::uint8_t> inflateEntry(const PsarcEntry& entry) const;
    [[nodiscard]] int findEntryIndex(const std::string& name) const;

    std::vector<std::uint8_t> fileData_;
    std::uint32_t blockSizeAlloc_ = 65536;
    std::vector<std::uint32_t> blockSizes_;
    std::vector<PsarcEntry> entries_;
    std::vector<std::string> manifest_;
};

} // namespace toanjam::ingest

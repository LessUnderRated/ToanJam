#pragma once

#include <memory>
#include <optional>

#include "formats/ImportSupport.h"

namespace toanjam::formats
{

class ZipArchive
{
public:
    explicit ZipArchive(std::unique_ptr<juce::InputStream> stream);

    bool contains(const juce::String& path) const { return zip_.getIndexOfFileName(path) >= 0; }
    std::optional<juce::MemoryBlock> read(const juce::String& path, std::size_t maxBytes) const;
    // At most maxBytes from the start of a file.
    juce::MemoryBlock readStart(const juce::String& path, std::size_t maxBytes) const;
    // The first file whose name ends with the suffix.
    juce::String findBySuffix(const juce::String& suffix) const;

private:
    mutable juce::ZipFile zip_;
};

// Guitar Pro 6 keeps its files in a container of its own, usually compressed.
bool looksLikeGpx(Bytes bytes);
juce::MemoryBlock extractFromGpx(Bytes bytes, const juce::String& path);

} // namespace toanjam::formats

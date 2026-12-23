#pragma once

#include <optional>
#include <string>

#include "song/SongTypes.h"

namespace juce
{
class File;
}

namespace toanjam::ingest
{

struct CdlcLoadResult
{
    Song song;
    std::string error;
    std::string loadedPath;
    std::string audioError;
    std::string debugReport;

    [[nodiscard]] bool ok() const { return error.empty(); }
};

CdlcLoadResult loadCdlcFromFile(const juce::File& file);
CdlcLoadResult loadImportedSong(const juce::File& file);
juce::File findDefaultPsarc();

struct CdlcMeta
{
    std::string artist;
    std::string title;
    std::string error;
};

CdlcMeta readCdlcMeta(const juce::File& file);
std::string renameDlcDirectory(const juce::File& dir, bool dryRun);

} // namespace toanjam::ingest

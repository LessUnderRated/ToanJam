#pragma once

#include <string>
#include <vector>

#include "ingest/SongManifest.h"
#include "song/SongTypes.h"

// Rocksmith 2014 archives (.psarc), PC and Mac. Every call works on its own data, so
// any of them may run on any thread, several at a time.
namespace toanjam::ingest
{

struct CdlcLoadResult
{
    Song song;
    std::string error;      // nothing was loaded
    std::string audioError; // the song loaded, but without its recording

    bool ok() const { return error.empty(); }
};

struct CdlcSongList
{
    std::vector<CdlcSongInfo> songs;
    std::string error;
};

struct CdlcMeta
{
    std::string artist;
    std::string title;
    std::string error;
};

// Packs hold several songs. An empty key loads the first one.
CdlcSongList listCdlcSongs(const juce::File& file);
CdlcLoadResult loadImportedSong(const juce::File& file, const std::string& songKey = {});

// Artist and title of the first song. Reads a few kilobytes, whatever the archive's size.
CdlcMeta readCdlcMeta(const juce::File& file);

} // namespace toanjam::ingest

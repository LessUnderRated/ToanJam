#include "ingest/CdlcLoader.h"

#include "ingest/SngParser.h"
#include "ingest/SngToSong.h"
#include "ingest/SongAudio.h"

#include <algorithm>
#include <stdexcept>

namespace toanjam::ingest
{

namespace
{

std::vector<CdlcSongInfo> requireSongs(PsarcArchive& archive)
{
    auto songs = listSongs(archive);
    if (songs.empty())
        throw std::runtime_error("This archive has no guitar or bass arrangements.");
    return songs;
}

CdlcLoadResult load(const juce::File& file, const std::string& songKey)
{
    PsarcArchive archive(file);
    const auto songs = requireSongs(archive);
    const auto chosen = songKey.empty() ? songs.begin()
                                        : std::find_if(songs.begin(), songs.end(),
                                                       [&](const CdlcSongInfo& s) { return s.key == songKey; });
    if (chosen == songs.end())
        throw std::runtime_error("This archive has no song called " + songKey);

    CdlcLoadResult result;
    const auto manifest = readSongManifest(archive, *chosen);
    result.song.title = manifest.info.title.empty() ? file.getFileNameWithoutExtension().toStdString()
                                                    : manifest.info.title;
    result.song.artist = manifest.info.artist.empty() ? "Unknown Artist" : manifest.info.artist;
    result.song.album = manifest.info.album;

    for (const auto& arrangement : manifest.arrangements)
    {
        const auto sng = parseSng(unpackSng(archive.extract(arrangement.sngName)));
        if (sng.vocalCount > 0 || sng.levels.empty())
            continue;
        if (result.song.beats.empty())
            applyTiming(result.song, sng);
        result.song.tracks.push_back(makeTrack(sng, arrangement));
    }
    if (result.song.tracks.empty())
        throw std::runtime_error("This song has no guitar or bass arrangements.");
    fixSwappedGuitars(result.song);

    try
    {
        result.song.backingAudioPath =
            prepareSongAudio(archive, file, manifest.soundBank, songs.size() == 1).getFullPathName().toStdString();
    }
    catch (const std::runtime_error& problem)
    {
        result.audioError = problem.what();
    }
    return result;
}

} // namespace

CdlcSongList listCdlcSongs(const juce::File& file)
{
    CdlcSongList list;
    try
    {
        PsarcArchive archive(file);
        list.songs = requireSongs(archive);
    }
    catch (const std::exception& problem)
    {
        list.error = problem.what();
    }
    return list;
}

CdlcLoadResult loadImportedSong(const juce::File& file, const std::string& songKey)
{
    try
    {
        return load(file, songKey);
    }
    catch (const std::exception& problem)
    {
        CdlcLoadResult result;
        result.error = problem.what();
        return result;
    }
}

CdlcMeta readCdlcMeta(const juce::File& file)
{
    CdlcMeta meta;
    if (const auto list = listCdlcSongs(file); list.error.empty())
    {
        meta.title = list.songs.front().title;
        meta.artist = list.songs.front().artist;
    }
    else
    {
        meta.error = list.error;
    }
    return meta;
}

} // namespace toanjam::ingest

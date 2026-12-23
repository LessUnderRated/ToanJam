#pragma once

#include <array>
#include <string>
#include <vector>

#include "ingest/PsarcArchive.h"
#include "song/SongTypes.h"

namespace toanjam::ingest
{

struct CdlcSongInfo
{
    std::string key; // identifies the song inside its archive
    std::string title;
    std::string artist;
    std::string album;
};

struct ArrangementInfo
{
    std::string sngName; // archive entry holding the notes
    std::string trackName;
    TrackRole role = TrackRole::other;
    int midiProgram = 27; // for the tone it starts with
    std::array<int, 4> tonePrograms { -1, -1, -1, -1 }; // for the tones it switches to; -1 = none
    int pitchShift = 0; // semitones the whole tuning is off concert pitch
    bool tunedAsBass = false; // its tuning counts from a bass, not from a guitar
};

struct SongManifest
{
    CdlcSongInfo info;
    std::string soundBank; // file name of the bank that names the audio; may be empty
    std::vector<ArrangementInfo> arrangements; // lead, rhythm, bass, others
};

// Every playable song in the archive, in archive order. Reads the song index only.
std::vector<CdlcSongInfo> listSongs(PsarcArchive& archive);

SongManifest readSongManifest(PsarcArchive& archive, const CdlcSongInfo& song);

} // namespace toanjam::ingest

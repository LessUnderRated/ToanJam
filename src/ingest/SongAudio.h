#pragma once

#include <string>

#include "ingest/PsarcArchive.h"

namespace toanjam::ingest
{

// Decodes a song's recording to Ogg Vorbis in ToanJam's own cache folder and returns it.
// Repeated calls for an unchanged archive return the cached file without reading the audio.
// soundBank may be empty for an archive that holds one song.
// Throws std::runtime_error when there is nothing to play.
juce::File prepareSongAudio(PsarcArchive& archive, const juce::File& archiveFile, const std::string& soundBank,
                            bool onlySong);

} // namespace toanjam::ingest

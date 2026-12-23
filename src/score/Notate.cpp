#include "score/Score.h"

namespace toanjam
{

NotatedSong notateSong(const Song& song)
{
    NotatedSong result;
    auto& score = result.score;
    score.title = song.title;
    score.artist = song.artist;
    score.album = song.album;
    score.backingAudioPath = song.backingAudioPath;
    score.initialTempoBpm = song.bpmAt(0.0);

    for (std::size_t i = 0; i < song.beats.size(); ++i)
    {
        if (song.beats[i].beatInMeasure != 0)
            continue;
        if (!result.timeline.empty())
            result.timeline.back().endSec = song.beats[i].timeSec;
        result.timeline.push_back({ static_cast<int>(result.timeline.size()), song.beats[i].timeSec,
                                    song.beats.back().timeSec });
    }

    score.measures.resize(result.timeline.size());
    for (const auto& source : song.tracks)
    {
        ScoreTrack track;
        track.name = source.name;
        track.role = source.role;
        if (!source.tuningMidi.empty())
            track.tuningMidi = source.tuningMidi;
        track.capo = source.capo;
        track.midiProgram = source.midiProgram;
        track.percussion = source.percussion;
        track.colourArgb = source.colourArgb;
        track.measures.resize(score.measures.size());
        score.tracks.push_back(std::move(track));
    }
    return result;
}

} // namespace toanjam

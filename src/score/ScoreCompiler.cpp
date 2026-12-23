#include "score/Score.h"

#include <algorithm>

namespace toanjam
{

CompiledScore compileScore(const Score& score)
{
    CompiledScore result;
    auto& song = result.song;
    song.title = score.title;
    song.artist = score.artist;
    song.album = score.album;
    song.backingAudioPath = score.backingAudioPath;

    auto time = 0.0;
    for (std::size_t m = 0; m < score.measures.size(); ++m)
    {
        const auto& header = score.measures[m];
        const auto bpm = std::max(1.0, score.tempoAt(static_cast<int>(m)));
        const auto length = 60.0 / bpm * header.ticks() / kTicksPerQuarter;
        result.timeline.push_back({ static_cast<int>(m), time, time + length });
        song.tempoMap.push_back({ time, bpm });
        song.timeSignatures.push_back({ time, header.numerator, header.denominator });
        for (int beat = 0; beat < header.numerator; ++beat)
            song.beats.push_back({ time + length * beat / header.numerator, static_cast<int>(m), beat });
        time += length;
    }

    for (const auto& source : score.tracks)
    {
        Track track;
        track.name = source.name;
        track.role = source.role;
        track.tuningMidi = source.tuningMidi;
        track.capo = source.capo;
        track.midiProgram = source.midiProgram;
        track.percussion = source.percussion;
        track.colourArgb = source.colourArgb;
        track.volume = source.volume;
        track.pan = source.pan;
        track.muted = source.muted;

        for (const auto& played : result.timeline)
        {
            if (static_cast<std::size_t>(played.measureIndex) >= source.measures.size())
                continue;
            const auto& header = score.measures[static_cast<std::size_t>(played.measureIndex)];
            const auto secPerTick = (played.endSec - played.startSec) / std::max(1, header.ticks());
            for (const auto& voice : source.measures[static_cast<std::size_t>(played.measureIndex)].voices)
            {
                auto tick = 0;
                for (const auto& beat : voice.beats)
                {
                    for (const auto& scoreNote : beat.notes)
                    {
                        Note note;
                        note.timeSec = played.startSec + tick * secPerTick;
                        note.durationSec = beat.duration.ticks() * secPerTick;
                        note.stringIndex = scoreNote.stringIndex;
                        note.fret = scoreNote.fret;
                        note.velocity = beat.velocity;
                        note.techniques = scoreNote.techniques;
                        track.notes.push_back(std::move(note));
                    }
                    tick += beat.duration.ticks();
                }
            }
        }

        std::sort(track.notes.begin(), track.notes.end(), [](const Note& a, const Note& b)
        {
            return a.timeSec != b.timeSec ? a.timeSec < b.timeSec : a.stringIndex < b.stringIndex;
        });
        song.tracks.push_back(std::move(track));
    }

    return result;
}

} // namespace toanjam

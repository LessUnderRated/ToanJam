#include "song/FixtureSong.h"

namespace toanjam
{

namespace
{
constexpr int kStandardTuning[] = { 40, 45, 50, 55, 59, 64 }; // E2..E4

Note makeNote(double time, int stringIndex, int fret, double duration = 0.35)
{
    Note note;
    note.timeSec = time;
    note.durationSec = duration;
    note.stringIndex = stringIndex;
    note.fret = fret;
    return note;
}
} // namespace

Song makeFixtureSong()
{
    Song song;
    song.title = "Fixture Riff";
    song.artist = "ToanJam";
    song.tempoMap = { { 0.0, 122.0 } };
    song.timeSignatures = { { 0.0, 4, 4 } };

    Track lead;
    lead.name = "Lead";
    lead.role = TrackRole::lead;
    lead.tuningMidi.assign(std::begin(kStandardTuning), std::end(kStandardTuning));

    const double beat = 60.0 / 122.0;
    lead.notes = {
        makeNote(0.0 * beat, 5, 3),
        makeNote(0.5 * beat, 4, 5),
        makeNote(1.0 * beat, 3, 7, 0.5),
        makeNote(1.5 * beat, 2, 7),
        makeNote(2.0 * beat, 1, 5),
        makeNote(2.5 * beat, 0, 3, 0.6),
        makeNote(3.5 * beat, 5, 5),
        makeNote(4.0 * beat, 4, 7, 0.45),
        makeNote(4.5 * beat, 3, 9),
        makeNote(5.0 * beat, 2, 7, 0.5),
        makeNote(5.5 * beat, 1, 5),
        makeNote(6.0 * beat, 0, 3, 0.7),
        makeNote(7.0 * beat, 5, 3),
        makeNote(7.5 * beat, 4, 5),
        makeNote(8.0 * beat, 3, 7, 0.55),
        makeNote(8.5 * beat, 2, 9),
        makeNote(9.0 * beat, 1, 7, 0.4),
        makeNote(9.5 * beat, 0, 5, 0.8),
    };

    song.tracks.push_back(std::move(lead));

    Track rhythm;
    rhythm.name = "Rhythm";
    rhythm.role = TrackRole::rhythm;
    rhythm.tuningMidi.assign(std::begin(kStandardTuning), std::end(kStandardTuning));
    rhythm.notes = {
        makeNote(0.0 * beat, 0, 3, 1.8),
        makeNote(0.0 * beat, 1, 5, 1.8),
        makeNote(2.0 * beat, 0, 5, 1.8),
        makeNote(2.0 * beat, 1, 7, 1.8),
        makeNote(4.0 * beat, 0, 3, 1.8),
        makeNote(4.0 * beat, 1, 5, 1.8),
        makeNote(6.0 * beat, 2, 5, 1.8),
        makeNote(6.0 * beat, 3, 5, 1.8),
        makeNote(8.0 * beat, 0, 3, 1.8),
        makeNote(8.0 * beat, 1, 5, 1.8),
    };
    song.tracks.push_back(std::move(rhythm));
    song.rebuildBeatsFromTempoMap();
    return song;
}

} // namespace toanjam

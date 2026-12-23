#include "HighwayDemoSong.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

namespace
{
constexpr double kEighth = 0.25;

struct Writer
{
    Track track;
    double time = 0.0;

    Note& add(int string, int fret, double length, std::uint32_t techniques = 0)
    {
        Note note;
        note.timeSec = time;
        note.durationSec = length;
        note.stringIndex = string;
        note.fret = fret;
        note.techniques = techniques;
        track.notes.push_back(note);
        return track.notes.back();
    }

    Note& next(int string, int fret, double step, double length, std::uint32_t techniques = 0)
    {
        auto& note = add(string, fret, length, techniques);
        time += step;
        return note;
    }

    Note& bend(int string, int fret, double step, double length, std::vector<std::pair<double, float>> points)
    {
        const auto start = time;
        auto& note = next(string, fret, step, length, 0u | Technique::bend);
        for (const auto& [at, semitones] : points)
        {
            note.bends.push_back({ start + at, semitones });
            note.maxBend = std::max(note.maxBend, semitones);
        }
        return note;
    }

    void strum(int chordId, double step, double length, std::uint32_t techniques = 0)
    {
        const auto& shape = track.chordTemplates[static_cast<std::size_t>(chordId)].frets;
        for (std::size_t s = 0; s < shape.size(); ++s)
            if (shape[s] >= 0)
                add(static_cast<int>(s), shape[s], length, techniques | Technique::chord).chordId = chordId;
        time += step;
    }

    void hand(double at, int fret, int width = 4) { track.handPositions.push_back({ at, 0.0, fret, width }); }
};

constexpr std::uint32_t only(Technique t) { return static_cast<std::uint32_t>(t); }

Track makeLead()
{
    Writer w;
    auto& t = w.track;
    t.name = "Lead";
    t.role = TrackRole::lead;
    t.tuningMidi = { 40, 45, 50, 55, 59, 64 };
    t.chordTemplates = { { "G", { 3, 2, 0, 0, 0, 3 }, {} }, { "C", { -1, 3, 2, 0, 1, 0 }, {} },
                         { "Em7", { 0, 2, 2, 0, 3, 0 }, {} }, { "D/F#", { 2, 0, 0, 2, 3, 2 }, {} },
                         { "A5", { 5, 7, 7, -1, -1, -1 }, {} }, { "Am", { 5, 7, 7, 5, 5, 5 }, {} },
                         { "F#m7b5", { -1, 9, 10, 9, 10, -1 }, {} } };

    // Riff with hammer-ons, pull-offs and open strings
    w.time = 4.0;
    w.hand(0.0, 5);
    for (const auto& [string, fret, technique] :
         std::initializer_list<std::tuple<int, int, Technique>> {
             { 0, 0, Technique::none }, { 0, 5, Technique::none }, { 0, 8, Technique::hammerOn }, { 0, 5, Technique::pullOff },
             { 1, 5, Technique::none }, { 1, 7, Technique::hammerOn }, { 2, 5, Technique::none }, { 2, 7, Technique::hammerOn },
             { 0, 0, Technique::none }, { 3, 5, Technique::none }, { 3, 7, Technique::none }, { 4, 8, Technique::none },
             { 5, 5, Technique::none }, { 5, 8, Technique::tap }, { 5, 5, Technique::pullOff }, { 4, 8, Technique::none } })
        w.next(string, fret, kEighth, fret == 0 ? 0.24 : 0.12, only(technique));

    // Bends: full and held, half and released, one and a half, a pre-bend coming down
    w.time = 8.0;
    w.hand(8.0, 7);
    w.bend(3, 9, 1.0, 0.9, { { 0.0, 0.0f }, { 0.25, 2.0f } });
    w.bend(4, 8, 1.0, 0.9, { { 0.1, 0.0f }, { 0.3, 1.0f }, { 0.55, 1.0f }, { 0.75, 0.0f } });
    w.bend(4, 10, 1.0, 0.9, { { 0.0, 0.0f }, { 0.4, 3.0f } });
    w.bend(5, 10, 1.0, 0.9, { { 0.0, 2.0f }, { 0.4, 2.0f }, { 0.7, 0.0f } });

    // Slides up, down, out of a note, and into the next one
    w.time = 12.0;
    w.next(2, 5, 1.0, 0.85, only(Technique::slide)).slideTo = 9;
    w.hand(12.0, 5, 5);
    w.next(1, 10, 1.0, 0.85, only(Technique::slide)).slideTo = 7;
    w.hand(13.0, 7);
    w.next(3, 9, 1.0, 0.7, Technique::slide | Technique::unpitchedSlide).slideUnpitchTo = 2;
    w.next(4, 7, 0.5, 0.5, Technique::slide | Technique::linkNext).slideTo = 10;
    w.next(4, 10, 0.5, 0.45, only(Technique::vibrato));

    // Vibrato, tremolo picking, trill, whammy bar
    w.time = 16.0;
    w.next(3, 9, 1.0, 0.95, only(Technique::vibrato));
    w.next(5, 10, 1.0, 0.95, only(Technique::tremoloPicking));
    w.next(4, 8, 1.0, 0.95, only(Technique::trill));
    {
        const auto start = w.time;
        auto& dive = w.next(2, 7, 1.0, 0.95, only(Technique::tremoloBar));
        dive.bends = { { start, 0.0f }, { start + 0.4, -3.0f }, { start + 0.9, 0.0f } };
        dive.maxBend = 0.0f;
    }

    // Open chords, strummed with repeats
    w.time = 20.0;
    w.hand(20.0, 1);
    for (const auto chord : { 0, 1, 2, 3 })
    {
        w.strum(chord, 0.5, 0.45);
        w.strum(chord, 0.25, 0.2);
        w.strum(chord, 0.25, 0.2);
    }

    // Power chords: palm muted run, accents, dead strums
    w.time = 24.0;
    w.hand(24.0, 5);
    w.strum(4, 0.5, 0.45, only(Technique::accent));
    for (int i = 0; i < 4; ++i)
        w.strum(4, kEighth, 0.1, only(Technique::palmMute));
    for (int i = 0; i < 2; ++i)
        w.strum(4, kEighth, 0.05, only(Technique::mute));
    w.strum(5, 0.5, 0.45);
    w.strum(5, 0.5, 0.45);
    w.strum(5, 0.5, 0.45, only(Technique::heavyAccent));
    for (int i = 0; i < 4; ++i)
        w.next(0, i == 3 ? 5 : 0, 0.125, 0.06, only(Technique::palmMute));

    // One of each mark
    w.time = 28.0;
    w.hand(28.0, 10);
    const std::uint32_t marks[] { only(Technique::harmonic), Technique::harmonic | Technique::pinchHarmonic,
                                  only(Technique::mute), only(Technique::accent), only(Technique::heavyAccent),
                                  only(Technique::staccato), only(Technique::ghostNote), only(Technique::palmMute) };
    for (int i = 0; i < 8; ++i)
        w.next(i % 6, 10 + (i * 2) % 4, 0.5, 0.1, marks[i]);

    // Arpeggio held as a chord shape
    w.time = 32.0;
    w.hand(32.0, 9);
    t.chordSpans.push_back({ 32.0, 35.9, 6, true });
    const auto arpeggioEnd = 35.8;
    for (const auto& [string, fret] : std::initializer_list<std::pair<int, int>> { { 1, 9 }, { 2, 10 }, { 3, 9 }, { 4, 10 },
                                                                                   { 3, 9 }, { 2, 10 }, { 3, 9 }, { 4, 10 } })
        w.next(string, fret, 0.5, arpeggioEnd - w.time, only(Technique::letRing));

    // From the first position to the end of the neck
    w.time = 36.0;
    w.hand(36.0, 1);
    w.next(5, 1, 0.5, 0.4);
    w.next(5, 3, 0.5, 0.4);
    w.hand(37.0, 12);
    w.next(4, 12, 0.5, 0.4);
    w.next(5, 15, 0.5, 0.4);
    w.hand(38.0, 19, 6);
    w.next(4, 20, 0.5, 0.4);
    w.next(5, 24, 1.0, 0.9, only(Technique::vibrato));
    w.next(5, 22, 0.5, 0.4, only(Technique::fadeOut));

    // Open strings held under moving notes
    w.time = 40.0;
    w.hand(40.0, 2);
    w.add(0, 0, 3.8, only(Technique::letRing));
    for (int i = 0; i < 8; ++i)
        w.next(3 + i % 2, 2 + i % 4, 0.5, 0.45);
    return t;
}

Track makeRhythm()
{
    Writer w;
    w.track.name = "Rhythm";
    w.track.role = TrackRole::rhythm;
    w.track.tuningMidi = { 40, 45, 50, 55, 59, 64 };
    w.track.chordTemplates = { { "E5", { 0, 2, 2, -1, -1, -1 }, {} }, { "G5", { 3, 5, 5, -1, -1, -1 }, {} } };
    w.time = 4.0;
    while (w.time < 44.0)
        w.strum(static_cast<int>(w.time / 2.0) % 2, 0.5, 0.4);
    return w.track;
}

Track makeBass()
{
    Writer w;
    w.track.name = "Bass";
    w.track.role = TrackRole::bass;
    w.track.tuningMidi = { 23, 28, 33, 38, 43 };
    w.time = 4.0;
    while (w.time < 44.0)
    {
        w.next(1, 0, 0.5, 0.4, only(Technique::slap));
        w.next(3, 2, 0.25, 0.1, only(Technique::pop));
        w.next(1, 0, 0.25, 0.1, only(Technique::mute));
        w.next(0, 3, 0.5, 0.45);
        w.next(2, 5, 0.5, 0.45, only(Technique::slide)).slideTo = 7;
    }
    return w.track;
}

Track makeDrums()
{
    Track track;
    track.name = "Drums";
    track.percussion = true;
    int step = 0;
    for (auto time = 4.0; time < 44.0; time += kEighth, ++step)
    {
        const auto hit = [&](int key)
        {
            Note note;
            note.timeSec = time;
            note.durationSec = 0.1;
            note.stringIndex = key % 11; // whatever a file happens to hold
            note.fret = key;
            track.notes.push_back(note);
        };
        hit(step % 16 == 15 ? 49 : step % 8 == 7 ? 46 : 42);
        if (step % 4 == 0)
            hit(36);
        if (step % 4 == 2)
            hit(38);
        if (step % 16 == 13)
            hit(48);
        if (step % 16 == 14)
            hit(41);
    }
    return track;
}

Track makeEightString()
{
    Writer w;
    w.track.name = "Eight string";
    w.track.role = TrackRole::other;
    w.track.tuningMidi = { 30, 35, 40, 45, 50, 55, 59, 64 };
    w.time = 4.0;
    for (int i = 0; w.time < 44.0; ++i)
        w.next(i % 8, i % 5 == 0 ? 0 : 1 + (i * 3) % 7, kEighth, i % 5 == 0 ? 0.2 : 0.05, i % 3 == 0 ? only(Technique::palmMute) : 0u);
    return w.track;
}
} // namespace

Song makeHighwayDemoSong()
{
    Song song;
    song.title = "Highway demo";
    song.artist = "ToanJam";
    song.tempoMap = { { 0.0, 120.0 } };
    song.timeSignatures = { { 0.0, 4, 4 } };
    song.tracks = { makeLead(), makeRhythm(), makeBass(), makeDrums(), makeEightString() };
    const std::vector<std::string> names { "Intro", "Riff",  "Bends",    "Slides",  "Vibrato", "Open chords",
                                           "Mutes", "Marks", "Arpeggio", "Climb", "Outro" };
    for (std::size_t i = 0; i < names.size(); ++i)
        song.sections.push_back({ kDemoTopicSec * static_cast<double>(i), kDemoTopicSec * static_cast<double>(i + 1), names[i] });
    song.rebuildBeatsFromTempoMap();
    return song;
}

Song makeDenseHighwaySong()
{
    Song song;
    song.tempoMap = { { 0.0, 160.0 } };
    Track track;
    track.role = TrackRole::lead;
    track.tuningMidi = { 40, 45, 50, 55, 59, 64 };
    constexpr double kStep = 60.0 / 160.0 / 4.0;
    for (int i = 0; i < 3840; ++i)
    {
        Note note;
        note.timeSec = 1.0 + i * kStep;
        if (i % 4 == 0)
        {
            note.durationSec = kStep * 3.0;
            note.techniques = only(Technique::chord);
            for (int s = 0; s < 6; ++s)
            {
                note.stringIndex = s;
                note.fret = 3 + (i / 16) % 7 + s % 3;
                track.notes.push_back(note);
            }
            continue;
        }
        note.stringIndex = i % 6;
        note.fret = 5 + (i * 7) % 9;
        note.durationSec = kStep * (1 + i % 3);
        if (i % 5 == 0)
            note.techniques |= Technique::hammerOn;
        if (i % 7 == 0)
            note.techniques |= Technique::vibrato;
        if (i % 11 == 0)
        {
            note.techniques |= Technique::bend;
            note.maxBend = 1.0f;
        }
        track.notes.push_back(note);
    }
    song.tracks.push_back(std::move(track));
    return song;
}

} // namespace toanjam

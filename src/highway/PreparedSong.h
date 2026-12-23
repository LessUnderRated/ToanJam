#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "song/SongTypes.h"

namespace toanjam::highway
{

// Everything the highway needs, worked out once when a song or track is chosen. All lists
// are in time order so that a frame only searches for the start of its window.

struct PreparedNote
{
    double startSec = 0.0;
    double endSec = 0.0; // cut where the string is struck again
    int stringIndex = 0;
    int slot = 0; // palette slot
    int fret = 0; // 0 = open
    std::uint32_t techniques = 0;
    int slideTo = -1; // -1 = no slide
    bool slidePitched = true;
    int firstBend = 0; // into PreparedTrack::bends
    int bendCount = 0;
    int firstBendMark = 0; // into PreparedTrack::bendMarks
    int bendMarkCount = 0;
    float maxBend = 0.0f;    // semitones, 0 when unknown
    int chordId = -1;
    int onset = 0; // into PreparedTrack::onsets
    bool continues = false; // rings on from the previous note, not picked again
    bool cut = false;       // ends early because the string is struck again
    bool ownTrail = true;   // false when its chord shows how long to hold it

    bool has(Technique technique) const { return hasTechnique(techniques, technique); }
};

// Notes struck together.
struct Onset
{
    double timeSec = 0.0;
    double holdEndSec = 0.0; // how long the chord as a whole is held
    int firstNote = 0;
    int noteCount = 0;
    int laneFret = 1; // hand position at this moment
    int laneWidth = 4;
    bool chord = false;
    bool repeat = false;    // same shape as the chord just before it
    bool muted = false;     // every note dead
    bool palmMuted = false; // every note palm muted
    bool palmMuteTag = false; // first of a palm muted run
    std::string name;       // chord name, left empty on repeats
};

// Where a bend arrives at a new height, or has been let down again.
struct BendMark
{
    double timeSec = 0.0;
    float step = 0.0f; // semitones reached; on a release the height it comes down from
    bool release = false;
};

struct BeatLine
{
    double timeSec = 0.0;
    int measure = 0; // as shown, counting from 1
    bool downbeat = false;
};

struct NamedSpan
{
    double startSec = 0.0;
    double endSec = 0.0;
    std::string name;
};

// The stretch of neck the camera has to show, in frets.
struct Framing
{
    float low = 1.0f;
    float high = 5.0f;
};

struct PreparedTrack
{
    int stringCount = 6;
    int fretCount = 24;
    bool percussion = false;
    std::vector<float> gauges; // per string, thousandths of an inch
    std::vector<int> slots;    // palette slot per string
    int firstPushed = 2; // bends push strings from here up towards the thick ones and pull the rest the other way
    std::vector<PreparedNote> notes;
    std::vector<double> latestEnd; // latest endSec among notes[0..i]
    std::vector<BendPoint> bends;
    std::vector<BendMark> bendMarks;
    std::vector<Onset> onsets;
    std::vector<HandPosition> hand; // no gaps
    std::vector<NamedSpan> arpeggios;
    std::vector<Framing> framing; // kFramingRate per second
    Framing range { 1.0f, 12.0f }; // everything the track uses

    static constexpr double kFramingRate = 10.0;

    std::size_t firstNoteEndingAfter(double timeSec) const;
    HandPosition handAt(double timeSec) const;
    Framing framingAt(double timeSec) const;

    // Where a sounding note is on the neck and how far it is bent.
    float fretAt(const PreparedNote& note, double timeSec) const;
    float bendAt(const PreparedNote& note, double timeSec) const;
};

struct PreparedSong
{
    PreparedTrack track;
    std::optional<PreparedTrack> ghost;
    std::vector<BeatLine> beats;
    std::vector<NamedSpan> sections;
};

PreparedTrack prepareTrack(const Track& track);
std::shared_ptr<const PreparedSong> prepareSong(const Song& song, std::size_t trackIndex);

// Percussion is laid out as lanes in place of frets, all on string 0. Lane 0 is the kick,
// drawn like an open string on a row of its own.
const char* drumLaneName(int lane);

template <typename List>
auto firstAtOrAfter(const List& list, double timeSec)
{
    return std::lower_bound(list.begin(), list.end(), timeSec,
                            [](const auto& item, double t) { return item.timeSec < t; });
}

} // namespace toanjam::highway

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace toanjam
{

enum class TrackRole
{
    lead,
    rhythm,
    bass,
    other
};

enum class Technique : std::uint32_t
{
    none = 0,
    bend = 1 << 0,
    hammerOn = 1 << 1,
    pullOff = 1 << 2,
    slide = 1 << 3,
    palmMute = 1 << 4,
    harmonic = 1 << 5,
    vibrato = 1 << 6,
    tap = 1 << 7,
    mute = 1 << 8,
    accent = 1 << 9,
    unpitchedSlide = 1 << 10,
    chord = 1 << 11,
    pinchHarmonic = 1 << 12, // set together with harmonic
    tremoloPicking = 1 << 13,
    slap = 1 << 14,
    pop = 1 << 15,
    letRing = 1 << 16,
    staccato = 1 << 17,
    ghostNote = 1 << 18,
    heavyAccent = 1 << 19,
    trill = 1 << 20,
    fadeIn = 1 << 21,
    fadeOut = 1 << 22,
    tremoloBar = 1 << 23,
    linkNext = 1 << 24, // sustain runs into the next note on the string; no new pick
    legato = 1 << 25
};

constexpr std::uint32_t operator|(Technique a, Technique b)
{
    return static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b);
}

constexpr std::uint32_t operator|(std::uint32_t mask, Technique technique)
{
    return mask | static_cast<std::uint32_t>(technique);
}

constexpr std::uint32_t& operator|=(std::uint32_t& mask, Technique technique)
{
    return mask = mask | technique;
}

inline bool hasTechnique(std::uint32_t mask, Technique technique)
{
    return (mask & static_cast<std::uint32_t>(technique)) != 0;
}

struct BendPoint
{
    double timeSec = 0.0; // absolute song time
    float step = 0.0f;    // semitones
};

struct Note
{
    double timeSec = 0.0;
    double durationSec = 0.0;
    int stringIndex = 0; // 0 = low E
    int fret = 0;
    int velocity = 100;
    std::uint32_t techniques = 0;
    int chordId = -1; // index into Track::chordTemplates
    int leftHandFinger = -1; // 0 = thumb, 1-4 = index..pinky
    int slideTo = -1;
    int slideUnpitchTo = -1;
    float maxBend = 0.0f;
    std::vector<BendPoint> bends;
};

struct TempoEvent
{
    double timeSec = 0.0;
    double bpm = 120.0;
};

struct TimeSignatureEvent
{
    double timeSec = 0.0;
    int numerator = 4;
    int denominator = 4;
};

// One entry per beat, in time order. beatInMeasure 0 is the downbeat.
struct BeatMarker
{
    double timeSec = 0.0;
    int measureIndex = 0;
    int beatInMeasure = 0;
};

struct Section
{
    double startSec = 0.0;
    double endSec = 0.0;
    std::string name;
};

// Where the fretting hand sits: frets [fret, fret + width).
struct HandPosition
{
    double startSec = 0.0;
    double endSec = 0.0;
    int fret = 1;
    int width = 4;
};

struct ChordTemplate
{
    std::string name;
    std::vector<int> frets;   // per string, low to high; -1 = not played
    std::vector<int> fingers; // per string; -1 = unspecified
};

// A chord shape held over a span, whether strummed or arpeggiated.
struct ChordSpan
{
    double startSec = 0.0;
    double endSec = 0.0;
    int chordId = -1;
    bool arpeggio = false;
};

struct Track
{
    std::string name;
    TrackRole role = TrackRole::other;
    std::vector<int> tuningMidi; // low to high string open notes
    int capo = 0;
    int midiProgram = 27;
    bool percussion = false; // Note::fret holds the GM drum key
    std::uint32_t colourArgb = 0xfffdd31b;
    std::vector<Note> notes; // sorted by time, then string
    std::vector<HandPosition> handPositions;
    std::vector<ChordTemplate> chordTemplates;
    std::vector<ChordSpan> chordSpans;
    float volume = 1.0f;
    float pan = 0.0f;
    bool muted = false;
};

struct Song
{
    std::string title;
    std::string artist;
    std::string album;
    std::optional<std::string> backingAudioPath;
    std::vector<TempoEvent> tempoMap;
    std::vector<TimeSignatureEvent> timeSignatures;
    std::vector<BeatMarker> beats;
    std::vector<Section> sections;
    std::vector<Track> tracks;

    double durationSec() const;
    double bpmAt(double timeSec) const;
    TimeSignatureEvent timeSignatureAt(double timeSec) const;
    void rebuildBeatsFromTempoMap(); // for songs with no authored beat grid
    const Track* trackAt(std::size_t index) const;
    Track* trackAt(std::size_t index);
    std::optional<std::size_t> ghostPartnerIndex(std::size_t activeIndex) const;
};

} // namespace toanjam

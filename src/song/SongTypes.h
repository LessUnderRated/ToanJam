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
    chord = 1 << 11
};

inline bool hasTechnique(std::uint32_t mask, Technique technique)
{
    return (mask & static_cast<std::uint32_t>(technique)) != 0;
}

struct BendPoint
{
    double timeSec = 0.0;
    float step = 0.0f;
};

struct Note
{
    double timeSec = 0.0;
    double durationSec = 0.0;
    int stringIndex = 0; // 0 = low E
    int fret = 0;
    int velocity = 100;
    std::uint32_t techniques = 0;
    int chordId = -1;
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

struct Track
{
    std::string name;
    TrackRole role = TrackRole::other;
    std::vector<int> tuningMidi; // low to high string open notes
    int capo = 0;
    std::vector<Note> notes;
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
    std::vector<Track> tracks;

    double durationSec() const;
    double bpmAt(double timeSec) const;
    const Track* trackAt(std::size_t index) const;
    Track* trackAt(std::size_t index);
    std::optional<std::size_t> ghostPartnerIndex(std::size_t activeIndex) const;
};

} // namespace toanjam

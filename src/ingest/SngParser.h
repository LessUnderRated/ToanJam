#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// The Rocksmith 2014 arrangement format, as stored. Only fields we use are kept.
namespace toanjam::ingest
{

constexpr int kRsStrings = 6;

namespace RsMask
{
constexpr std::uint32_t chordFretHandMute = 1u << 3;
constexpr std::uint32_t tremolo = 1u << 4;
constexpr std::uint32_t harmonic = 1u << 5;
constexpr std::uint32_t palmMute = 1u << 6;
constexpr std::uint32_t slap = 1u << 7;
constexpr std::uint32_t pluck = 1u << 8;
constexpr std::uint32_t hammerOn = 1u << 9;
constexpr std::uint32_t pullOff = 1u << 10;
constexpr std::uint32_t tap = 1u << 14;
constexpr std::uint32_t pinchHarmonic = 1u << 15;
constexpr std::uint32_t vibrato = 1u << 16;
constexpr std::uint32_t mute = 1u << 17;
constexpr std::uint32_t accent = 1u << 26;
constexpr std::uint32_t parent = 1u << 27; // sustain links into the next note
constexpr std::uint32_t child = 1u << 28;
} // namespace RsMask

struct RsBeat
{
    float timeSec = 0.0f;
    bool firstOfMeasure = false;
};

struct RsBendPoint
{
    float timeSec = 0.0f; // absolute
    float step = 0.0f;    // semitones
};

struct RsToneChange
{
    float timeSec = 0.0f;
    int slot = 0; // 0-3 for the manifest's tones A-D
};

struct RsPhrase
{
    int maxDifficulty = 0;
};

struct RsChord
{
    std::array<std::int8_t, kRsStrings> frets {};
    std::array<std::int8_t, kRsStrings> fingers {};
    std::string name;
};

// What each string of one chord strum does.
struct RsChordNotes
{
    std::array<std::uint32_t, kRsStrings> masks {};
    std::array<std::vector<RsBendPoint>, kRsStrings> bends;
    std::array<std::int8_t, kRsStrings> slideTo {};
    std::array<std::int8_t, kRsStrings> slideUnpitchTo {};
    std::array<std::int16_t, kRsStrings> vibrato {};
};

struct RsPhraseIteration
{
    int phraseId = 0;
    float startSec = 0.0f;
};

struct RsSection
{
    std::string name;
    float startSec = 0.0f;
    float endSec = 0.0f;
};

struct RsAnchor
{
    float startSec = 0.0f;
    float endSec = 0.0f;
    int fret = 1;
    int width = 4;
};

struct RsHandShape
{
    int chordId = -1;
    float startSec = 0.0f;
    float endSec = 0.0f;
    bool arpeggio = false;
};

// A single note, or a whole chord when chordId is set.
struct RsNote
{
    std::uint32_t mask = 0;
    float timeSec = 0.0f;
    int stringIndex = -1;
    int fret = -1;
    int chordId = -1;
    int chordNotesId = -1;
    int phraseIteration = -1;
    int slideTo = -1;
    int slideUnpitchTo = -1;
    int leftHand = -1;
    int vibrato = 0;
    float sustainSec = 0.0f;
    float maxBend = 0.0f;
    std::vector<RsBendPoint> bends;
};

struct RsLevel
{
    int difficulty = 0;
    std::vector<RsAnchor> anchors;
    std::vector<RsHandShape> handShapes;
    std::vector<RsNote> notes;
};

struct RsSng
{
    std::vector<RsBeat> beats;
    std::vector<RsPhrase> phrases;
    std::vector<RsChord> chords;
    std::vector<RsChordNotes> chordNotes;
    std::vector<RsPhraseIteration> phraseIterations;
    std::vector<RsToneChange> toneChanges;
    std::vector<RsSection> sections;
    std::vector<RsLevel> levels;
    int capo = 0;
    std::vector<int> tuning; // semitones from standard, low to high
    int vocalCount = 0;
};

// Both throw std::runtime_error on damaged or unsupported data.
std::vector<std::uint8_t> unpackSng(std::span<const std::uint8_t> packed); // PC or Mac
RsSng parseSng(std::span<const std::uint8_t> unpacked);

} // namespace toanjam::ingest

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace toanjam::ingest
{

struct RsBeat
{
    float timeSec = 0.0f;
    bool firstOfMeasure = false;
};

struct RsBendPoint
{
    float timeSec = 0.0f;
    float step = 0.0f;
};

struct RsChord
{
    std::int8_t frets[6] {};
};

struct RsNote
{
    std::uint32_t mask = 0;
    float timeSec = 0.0f;
    int stringIndex = 0;
    int fret = 0;
    float sustainSec = 0.0f;
    int chordId = -1;
    int slideTo = -1;
    int slideUnpitchTo = -1;
    float maxBend = 0.0f;
    std::vector<RsBendPoint> bends;
};

struct RsLevel
{
    int difficulty = 0;
    std::vector<RsNote> notes;
};

struct RsPhrase
{
    int maxDifficulty = 0;
};

struct RsPhraseIteration
{
    int phraseId = 0;
    float startTime = 0.0f;
    float endTime = 0.0f;
};

struct RsSng
{
    std::vector<RsBeat> beats;
    std::vector<RsPhrase> phrases;
    std::vector<RsChord> chords;
    std::vector<RsPhraseIteration> phraseIterations;
    std::vector<RsLevel> levels;
    float songLengthSec = 0.0f;
    float firstBeatLengthSec = 0.0f;
    float startTimeSec = 0.0f;
    float firstNoteTimeSec = 0.0f;
    int capo = -1;
    std::vector<int> tuningSemitones;
    int maxDifficulty = 0;
};

RsSng parseSngBytes(const std::vector<std::uint8_t>& packedBytes);
std::vector<std::uint8_t> unpackSng(const std::vector<std::uint8_t>& packedBytes);

} // namespace toanjam::ingest

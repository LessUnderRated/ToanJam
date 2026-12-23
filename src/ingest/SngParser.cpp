#include "ingest/SngParser.h"

#include "ingest/ByteReader.h"
#include "ingest/CryptoWindows.h"
#include "ingest/ZlibInflate.h"

#include <algorithm>
#include <functional>
#include <stdexcept>

namespace toanjam::ingest
{

namespace
{

RsPhrase readPhrase(ByteReader& reader)
{
    RsPhrase phrase;
    reader.skip(3);
    reader.skip(1);
    phrase.maxDifficulty = reader.readI32LE();
    reader.readI32LE();
    reader.skip(32);
    return phrase;
}

RsChord readChord(ByteReader& reader)
{
    RsChord chord;
    reader.skip(4);
    for (int i = 0; i < 6; ++i)
        chord.frets[i] = reader.readI8();
    reader.skip(6);
    reader.skip(24);
    reader.skip(32);
    return chord;
}

void skipChordNotes(ByteReader& reader)
{
    for (int i = 0; i < 6; ++i)
        reader.skip(4);
    for (int i = 0; i < 6; ++i)
    {
        for (int j = 0; j < 32; ++j)
        {
            reader.skip(8);
            reader.skip(4);
        }
        reader.readI32LE();
    }
    reader.skip(6);
    reader.skip(6);
    reader.skip(12);
}

void skipVocal(ByteReader& reader)
{
    reader.skip(4);
    reader.readI32LE();
    reader.skip(4);
    reader.skip(48);
}

void skipSymbolsHeader(ByteReader& reader)
{
    reader.skip(32);
}

void skipSymbolsTexture(ByteReader& reader)
{
    reader.skip(128);
    reader.readI32LE();
    reader.readI32LE();
    reader.readI32LE();
}

void skipSymbolDefinition(ByteReader& reader)
{
    reader.skip(12);
    reader.skip(16);
    reader.skip(16);
}

RsPhraseIteration readPhraseIteration(ByteReader& reader)
{
    RsPhraseIteration iteration;
    iteration.phraseId = reader.readI32LE();
    iteration.startTime = reader.readF32LE();
    iteration.endTime = reader.readF32LE();
    reader.skip(12);
    return iteration;
}

void skipPhraseExtraInfo(ByteReader& reader)
{
    reader.skip(12);
    reader.readI8();
    reader.skip(2);
    reader.skip(1);
}

void skipNewLinkedDifficulty(ByteReader& reader)
{
    reader.readI32LE();
    const auto count = reader.readArrayCount();
    reader.skipArray(4, count);
}

void skipAction(ByteReader& reader)
{
    reader.skip(4);
    reader.skip(256);
}

void skipEvent(ByteReader& reader)
{
    reader.skip(4);
    reader.skip(256);
}

void skipTone(ByteReader& reader)
{
    reader.skip(8);
}

void skipDna(ByteReader& reader)
{
    reader.skip(8);
}

void skipSection(ByteReader& reader)
{
    reader.skip(32);
    reader.readI32LE();
    reader.skip(8);
    reader.readI32LE();
    reader.readI32LE();
    reader.skip(36);
}

void skipAnchor(ByteReader& reader)
{
    reader.skip(16);
    reader.readI8();
    reader.skip(3);
    reader.readI32LE();
    reader.readI32LE();
}

void skipAnchorExtension(ByteReader& reader)
{
    reader.skip(4);
    reader.readI8();
    reader.skip(7);
}

void skipFingerPrint(ByteReader& reader)
{
    reader.readI32LE();
    reader.skip(16);
}

RsNote readNote(ByteReader& reader)
{
    RsNote note;
    note.mask = reader.readU32LE();
    reader.skip(4);
    reader.skip(4);
    note.timeSec = reader.readF32LE();
    note.stringIndex = reader.readI8();
    note.fret = reader.readI8();
    reader.skip(2);
    note.chordId = reader.readI32LE();
    reader.readI32LE();
    reader.readI32LE();
    reader.readI32LE();
    reader.readI16LE();
    reader.readI16LE();
    reader.readI16LE();
    reader.readI16LE();
    reader.readI16LE();
    note.slideTo = reader.readI8();
    note.slideUnpitchTo = reader.readI8();
    reader.skip(5);
    reader.readI16LE();
    note.sustainSec = reader.readF32LE();
    note.maxBend = reader.readF32LE();
    const auto bendCount = reader.readArrayCount();
    for (int i = 0; i < bendCount; ++i)
    {
        RsBendPoint point;
        point.timeSec = reader.readF32LE();
        point.step = reader.readF32LE();
        reader.skip(4);
        if (point.timeSec > 0.0f || point.step != 0.0f)
            note.bends.push_back(point);
    }

    return note;
}

RsLevel readLevel(ByteReader& reader)
{
    RsLevel level;
    level.difficulty = reader.readI32LE();

    const auto anchorCount = reader.readArrayCount();
    for (int i = 0; i < anchorCount; ++i)
        skipAnchor(reader);

    const auto anchorExtCount = reader.readArrayCount();
    for (int i = 0; i < anchorExtCount; ++i)
        skipAnchorExtension(reader);

    const auto handShapeCount = reader.readArrayCount();
    for (int i = 0; i < handShapeCount; ++i)
        skipFingerPrint(reader);

    const auto arpeggioCount = reader.readArrayCount();
    for (int i = 0; i < arpeggioCount; ++i)
        skipFingerPrint(reader);

    const auto noteCount = reader.readArrayCount();
    for (int i = 0; i < noteCount; ++i)
        level.notes.push_back(readNote(reader));

    const auto avgCount = reader.readArrayCount();
    reader.skipArray(4, avgCount);

    const auto exclCount = reader.readArrayCount();
    reader.skipArray(4, exclCount);

    const auto allCount = reader.readArrayCount();
    reader.skipArray(4, allCount);

    return level;
}

void skipArray(ByteReader& reader, const std::function<void(ByteReader&)>& skipFn)
{
    const auto count = reader.readArrayCount();
    for (int i = 0; i < count; ++i)
        skipFn(reader);
}

RsSng readUnpackedSng(const std::vector<std::uint8_t>& bytes)
{
    ByteReader reader(bytes);
    RsSng sng;

    const auto beatCount = reader.readArrayCount();
    for (int i = 0; i < beatCount; ++i)
    {
        RsBeat beat;
        beat.timeSec = reader.readF32LE();
        reader.skip(2);
        reader.skip(2);
        reader.readI32LE();
        reader.readI32LE();
        sng.beats.push_back(beat);
    }

    const auto phraseCount = reader.readArrayCount();
    for (int i = 0; i < phraseCount; ++i)
        sng.phrases.push_back(readPhrase(reader));

    const auto chordCount = reader.readArrayCount();
    for (int i = 0; i < chordCount; ++i)
        sng.chords.push_back(readChord(reader));

    skipArray(reader, skipChordNotes);

    const auto vocalCount = reader.readArrayCount();
    for (int i = 0; i < vocalCount; ++i)
        skipVocal(reader);

    if (vocalCount > 0)
    {
        skipArray(reader, skipSymbolsHeader);
        skipArray(reader, skipSymbolsTexture);
        skipArray(reader, skipSymbolDefinition);
    }

    const auto phraseIterationCount = reader.readArrayCount();
    for (int i = 0; i < phraseIterationCount; ++i)
        sng.phraseIterations.push_back(readPhraseIteration(reader));
    skipArray(reader, skipPhraseExtraInfo);
    skipArray(reader, skipNewLinkedDifficulty);
    skipArray(reader, skipAction);
    skipArray(reader, skipEvent);
    skipArray(reader, skipTone);
    skipArray(reader, skipDna);
    skipArray(reader, skipSection);

    const auto levelCount = reader.readArrayCount();
    for (int i = 0; i < levelCount; ++i)
        sng.levels.push_back(readLevel(reader));

    reader.skip(32);
    sng.firstBeatLengthSec = reader.readF32LE();
    sng.startTimeSec = reader.readF32LE();
    sng.capo = reader.readI8();
    reader.skip(32);
    reader.readI16LE();
    sng.songLengthSec = reader.readF32LE();
    const auto tuningCount = reader.readArrayCount();
    for (int i = 0; i < tuningCount; ++i)
        sng.tuningSemitones.push_back(reader.readI16LE());
    sng.firstNoteTimeSec = reader.readF32LE();
    reader.readF32LE();
    sng.maxDifficulty = reader.readI32LE();

    return sng;
}

} // namespace

std::vector<std::uint8_t> unpackSng(const std::vector<std::uint8_t>& packedBytes)
{
    ByteReader reader(packedBytes);
    if (reader.readU32LE() != 0x4A)
        throw std::runtime_error("Invalid SNG magic");

    reader.readU32LE();
    const auto iv = reader.readBytes(16);
    const auto remaining = packedBytes.data() + reader.position();
    const auto remainingSize = packedBytes.size() - reader.position();
    const auto decrypted = aesCtrDecryptSng({ remaining, remainingSize }, iv, {});

    ByteReader decryptedReader(decrypted);
    decryptedReader.readU32LE();
    return zlibInflate({ decrypted.data() + decryptedReader.position(),
                         decrypted.size() - decryptedReader.position() });
}

RsSng parseSngBytes(const std::vector<std::uint8_t>& packedBytes)
{
    const auto unpacked = unpackSng(packedBytes);
    return readUnpackedSng(unpacked);
}

} // namespace toanjam::ingest

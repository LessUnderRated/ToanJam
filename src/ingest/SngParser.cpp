#include "ingest/SngParser.h"

#include "ingest/ByteReader.h"
#include "ingest/CryptoWindows.h"
#include "ingest/ZlibInflate.h"

#include <algorithm>
#include <stdexcept>

// Layout follows Rocksmith2014.NET (MIT, Copyright (c) 2020 Tapio Malmberg).
namespace toanjam::ingest
{

namespace
{

template <typename Read>
auto readArray(ByteReader& reader, std::size_t elementSize, Read read)
{
    std::vector<decltype(read(reader))> items;
    const auto count = reader.readArrayCount(elementSize);
    items.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        items.push_back(read(reader));
    return items;
}

void skipArray(ByteReader& reader, std::size_t elementSize)
{
    reader.skip(reader.readArrayCount(elementSize) * elementSize);
}

RsBeat readBeat(ByteReader& reader)
{
    RsBeat beat;
    beat.timeSec = reader.readF32LE();
    reader.skip(8); // measure and beat numbers, phrase iteration
    beat.firstOfMeasure = (reader.readU32LE() & 1) != 0;
    return beat;
}

RsPhrase readPhrase(ByteReader& reader)
{
    RsPhrase phrase;
    reader.skip(4); // solo, disparity, ignore, padding
    phrase.maxDifficulty = reader.readI32LE();
    reader.skip(4 + 32); // iteration count, name
    return phrase;
}

RsChord readChord(ByteReader& reader)
{
    RsChord chord;
    reader.skip(4); // arpeggio and no-panel flags
    for (auto& fret : chord.frets)
        fret = reader.readI8();
    for (auto& finger : chord.fingers)
        finger = reader.readI8();
    reader.skip(24); // MIDI notes
    chord.name = reader.readFixedString(32);
    return chord;
}

RsBendPoint readBend(ByteReader& reader)
{
    RsBendPoint point;
    point.timeSec = reader.readF32LE();
    point.step = reader.readF32LE();
    reader.skip(4);
    return point;
}

RsChordNotes readChordNotes(ByteReader& reader)
{
    constexpr std::size_t kBendSlots = 32;
    constexpr std::size_t kBendSize = 12;

    RsChordNotes notes;
    for (auto& mask : notes.masks)
        mask = reader.readU32LE();
    for (auto& bends : notes.bends)
    {
        ByteReader slots(reader.take(kBendSlots * kBendSize));
        const auto used = std::clamp(reader.readI32LE(), 0, static_cast<int>(kBendSlots));
        for (int i = 0; i < used; ++i)
            bends.push_back(readBend(slots));
    }
    for (auto& fret : notes.slideTo)
        fret = reader.readI8();
    for (auto& fret : notes.slideUnpitchTo)
        fret = reader.readI8();
    for (auto& vibrato : notes.vibrato)
        vibrato = reader.readI16LE();
    return notes;
}

RsPhraseIteration readPhraseIteration(ByteReader& reader)
{
    RsPhraseIteration iteration;
    iteration.phraseId = reader.readI32LE();
    iteration.startSec = reader.readF32LE();
    reader.skip(4 + 12); // end time, difficulties
    return iteration;
}

RsSection readSection(ByteReader& reader)
{
    RsSection section;
    section.name = reader.readFixedString(32);
    reader.skip(4); // number
    section.startSec = reader.readF32LE();
    section.endSec = reader.readF32LE();
    reader.skip(8 + 36); // phrase iterations, string mask
    return section;
}

RsAnchor readAnchor(ByteReader& reader)
{
    RsAnchor anchor;
    anchor.startSec = reader.readF32LE();
    anchor.endSec = reader.readF32LE();
    reader.skip(8); // first and last note times
    anchor.fret = reader.readI8();
    reader.skip(3);
    anchor.width = reader.readI32LE();
    reader.skip(4); // phrase iteration
    return anchor;
}

RsHandShape readHandShape(ByteReader& reader)
{
    RsHandShape shape;
    shape.chordId = reader.readI32LE();
    shape.startSec = reader.readF32LE();
    shape.endSec = reader.readF32LE();
    reader.skip(8); // first and last note times
    return shape;
}

RsNote readNote(ByteReader& reader)
{
    RsNote note;
    note.mask = reader.readU32LE();
    reader.skip(8); // flags, hash
    note.timeSec = reader.readF32LE();
    note.stringIndex = reader.readI8();
    note.fret = reader.readI8();
    reader.skip(2); // anchor
    note.chordId = reader.readI32LE();
    note.chordNotesId = reader.readI32LE();
    reader.skip(4); // phrase
    note.phraseIteration = reader.readI32LE();
    reader.skip(10); // hand shapes, neighbouring notes
    note.slideTo = reader.readI8();
    note.slideUnpitchTo = reader.readI8();
    note.leftHand = reader.readI8();
    reader.skip(4); // tap, pick direction, slap, pluck: the mask has all we use
    note.vibrato = reader.readI16LE();
    note.sustainSec = reader.readF32LE();
    note.maxBend = reader.readF32LE();
    note.bends = readArray(reader, 12, readBend);
    return note;
}

RsLevel readLevel(ByteReader& reader)
{
    RsLevel level;
    level.difficulty = reader.readI32LE();
    level.anchors = readArray(reader, 28, readAnchor);
    skipArray(reader, 12); // anchor extensions
    level.handShapes = readArray(reader, 20, readHandShape);
    for (auto& shape : readArray(reader, 20, readHandShape))
    {
        shape.arpeggio = true;
        level.handShapes.push_back(shape);
    }
    level.notes = readArray(reader, 64, readNote);
    skipArray(reader, 4); // note counts per phrase and iteration
    skipArray(reader, 4);
    skipArray(reader, 4);
    return level;
}

bool isZlibStart(std::span<const std::uint8_t> bytes)
{
    return bytes.size() >= 2 && bytes[0] == 0x78 && (bytes[0] * 256 + bytes[1]) % 31 == 0;
}

} // namespace

std::vector<std::uint8_t> unpackSng(std::span<const std::uint8_t> packed)
{
    ByteReader reader(packed);
    if (reader.readU32LE() != 0x4A)
        throw std::runtime_error("Not a Rocksmith 2014 PC or Mac arrangement");
    reader.skip(4); // header flags
    const auto iv = reader.take(16);
    const auto payload = reader.take(reader.remaining());

    // Nothing in the file names its platform; only the right key reveals a zlib stream.
    for (const auto platform : { SngPlatform::pc, SngPlatform::mac })
    {
        const auto plain = cryptSng(payload, iv, platform);
        ByteReader plainReader(plain);
        const auto unpackedSize = plainReader.readU32LE();
        const auto compressed = plainReader.take(plainReader.remaining());
        if (isZlibStart(compressed))
            return zlibInflate(compressed, std::min<std::size_t>(unpackedSize, 1u << 28));
    }
    throw std::runtime_error("Unknown arrangement encryption");
}

RsSng parseSng(std::span<const std::uint8_t> unpacked)
{
    ByteReader reader(unpacked);
    RsSng sng;
    sng.beats = readArray(reader, 16, readBeat);
    sng.phrases = readArray(reader, 44, readPhrase);
    sng.chords = readArray(reader, 72, readChord);
    sng.chordNotes = readArray(reader, 2376, readChordNotes);

    sng.vocalCount = static_cast<int>(reader.readArrayCount(60));
    reader.skip(static_cast<std::size_t>(sng.vocalCount) * 60);
    if (sng.vocalCount > 0)
        return sng; // lyrics only; nothing after this is playable

    sng.phraseIterations = readArray(reader, 24, readPhraseIteration);
    skipArray(reader, 16); // phrase extra info
    for (auto linked = reader.readArrayCount(8); linked > 0; --linked)
    {
        reader.skip(4);
        skipArray(reader, 4);
    }
    skipArray(reader, 260); // actions
    skipArray(reader, 260); // events
    sng.toneChanges = readArray(reader, 8, [](ByteReader& r)
    {
        RsToneChange change;
        change.timeSec = r.readF32LE();
        change.slot = r.readI32LE();
        return change;
    });
    skipArray(reader, 8); // DNA
    sng.sections = readArray(reader, 88, readSection);
    sng.levels = readArray(reader, 36, readLevel);

    reader.skip(32 + 8); // scoring, first beat length, start time
    sng.capo = std::max<int>(0, reader.readI8());
    reader.skip(32 + 2 + 4); // conversion date, part, song length
    sng.tuning = readArray(reader, 2, [](ByteReader& r) { return static_cast<int>(r.readI16LE()); });
    return sng;
}

} // namespace toanjam::ingest

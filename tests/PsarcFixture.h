#pragma once

#include <cstring>
#include <map>

#include <JuceHeader.h>

#include "ingest/CryptoWindows.h"
#include "ingest/SngParser.h"

// Writes small Rocksmith archives for the tests, so none have to be stored in the repository.
namespace toanjam::fixture
{

using Bytes = std::vector<std::uint8_t>;

class ByteWriter
{
public:
    template <typename T>
    ByteWriter& le(T value)
    {
        std::uint8_t raw[sizeof(T)];
        std::memcpy(raw, &value, sizeof(T));
        bytes.insert(bytes.end(), raw, raw + sizeof(T));
        return *this;
    }
    ByteWriter& i32(int value) { return le(static_cast<std::int32_t>(value)); }
    ByteWriter& i16(int value) { return le(static_cast<std::int16_t>(value)); }
    ByteWriter& i8(int value) { return le(static_cast<std::int8_t>(value)); }
    ByteWriter& f32(double value) { return le(static_cast<float>(value)); }
    ByteWriter& zeros(std::size_t count) { bytes.resize(bytes.size() + count); return *this; }
    ByteWriter& text(const std::string& value, std::size_t size)
    {
        const auto start = bytes.size();
        zeros(size);
        std::copy(value.begin(), value.end(), bytes.begin() + static_cast<std::ptrdiff_t>(start));
        return *this;
    }
    ByteWriter& be(std::uint64_t value, int size)
    {
        for (int i = size - 1; i >= 0; --i)
            bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
        return *this;
    }
    ByteWriter& append(const Bytes& other) { bytes.insert(bytes.end(), other.begin(), other.end()); return *this; }

    Bytes bytes;
};

inline Bytes deflate(const Bytes& plain)
{
    juce::MemoryOutputStream out;
    {
        juce::GZIPCompressorOutputStream zip(out, 9);
        zip.write(plain.data(), plain.size());
    }
    const auto* data = static_cast<const std::uint8_t*>(out.getData());
    return Bytes(data, data + out.getDataSize());
}

inline void writeBends(ByteWriter& w, const std::vector<ingest::RsBendPoint>& bends)
{
    for (const auto& bend : bends)
        w.f32(bend.timeSec).f32(bend.step).i32(0);
}

inline Bytes writeSng(const ingest::RsSng& sng)
{
    ByteWriter w;
    w.i32(static_cast<int>(sng.beats.size()));
    for (const auto& beat : sng.beats)
        w.f32(beat.timeSec).i16(0).i16(0).i32(0).i32(beat.firstOfMeasure ? 1 : 0);
    w.i32(static_cast<int>(sng.phrases.size()));
    for (const auto& phrase : sng.phrases)
        w.zeros(4).i32(phrase.maxDifficulty).i32(1).text("phrase", 32);
    w.i32(static_cast<int>(sng.chords.size()));
    for (const auto& chord : sng.chords)
    {
        w.i32(0);
        for (const auto fret : chord.frets)
            w.i8(fret);
        for (const auto finger : chord.fingers)
            w.i8(finger);
        w.zeros(24).text(chord.name, 32);
    }
    w.i32(static_cast<int>(sng.chordNotes.size()));
    for (const auto& notes : sng.chordNotes)
    {
        for (const auto mask : notes.masks)
            w.le(mask);
        for (const auto& bends : notes.bends)
        {
            writeBends(w, bends);
            w.zeros((32 - bends.size()) * 12).i32(static_cast<int>(bends.size()));
        }
        for (const auto fret : notes.slideTo)
            w.i8(fret);
        for (const auto fret : notes.slideUnpitchTo)
            w.i8(fret);
        for (const auto vibrato : notes.vibrato)
            w.i16(vibrato);
    }
    w.i32(sng.vocalCount).zeros(static_cast<std::size_t>(sng.vocalCount) * 60);
    if (sng.vocalCount > 0)
        w.i32(0).i32(0).i32(0);
    w.i32(static_cast<int>(sng.phraseIterations.size()));
    for (const auto& iteration : sng.phraseIterations)
        w.i32(iteration.phraseId).f32(iteration.startSec).f32(0.0).zeros(12);
    w.i32(1).zeros(16);         // phrase extra info
    w.i32(1).i32(0).i32(2).i32(0).i32(1); // linked difficulties
    w.i32(0).i32(1).zeros(260); // actions, events
    w.i32(static_cast<int>(sng.toneChanges.size()));
    for (const auto& change : sng.toneChanges)
        w.f32(change.timeSec).i32(change.slot);
    w.i32(0); // DNA
    w.i32(static_cast<int>(sng.sections.size()));
    for (const auto& section : sng.sections)
        w.text(section.name, 32).i32(1).f32(section.startSec).f32(section.endSec).zeros(8 + 36);
    w.i32(static_cast<int>(sng.levels.size()));
    for (const auto& level : sng.levels)
    {
        w.i32(level.difficulty).i32(static_cast<int>(level.anchors.size()));
        for (const auto& anchor : level.anchors)
            w.f32(anchor.startSec).f32(anchor.endSec).zeros(8).i8(anchor.fret).zeros(3).i32(anchor.width).i32(0);
        w.i32(1).zeros(12); // anchor extensions
        for (const auto arpeggio : { false, true })
        {
            w.i32(static_cast<int>(std::count_if(level.handShapes.begin(), level.handShapes.end(),
                                                 [&](const auto& s) { return s.arpeggio == arpeggio; })));
            for (const auto& shape : level.handShapes)
                if (shape.arpeggio == arpeggio)
                    w.i32(shape.chordId).f32(shape.startSec).f32(shape.endSec).zeros(8);
        }
        w.i32(static_cast<int>(level.notes.size()));
        for (const auto& note : level.notes)
        {
            w.le(note.mask).zeros(8).f32(note.timeSec).i8(note.stringIndex).i8(note.fret).zeros(2);
            w.i32(note.chordId).i32(note.chordNotesId).i32(0).i32(note.phraseIteration).zeros(10);
            w.i8(note.slideTo).i8(note.slideUnpitchTo).i8(note.leftHand).zeros(4).i16(note.vibrato);
            w.f32(note.sustainSec).f32(note.maxBend).i32(static_cast<int>(note.bends.size()));
            writeBends(w, note.bends);
        }
        w.i32(0).i32(0).i32(0);
    }
    w.zeros(32 + 8).i8(sng.capo > 0 ? sng.capo : -1).zeros(32 + 2 + 4);
    w.i32(static_cast<int>(sng.tuning.size()));
    for (const auto offset : sng.tuning)
        w.i16(offset);
    w.zeros(12);
    return w.bytes;
}

inline Bytes packSng(const Bytes& plain, ingest::SngPlatform platform)
{
    Bytes iv(16);
    for (std::size_t i = 0; i < iv.size(); ++i)
        iv[i] = static_cast<std::uint8_t>(250 + i); // the counter has to carry
    ByteWriter payload;
    payload.i32(static_cast<int>(plain.size())).append(deflate(plain));
    ByteWriter w;
    w.i32(0x4A).i32(3).append(iv).append(ingest::cryptSng(payload.bytes, iv, platform));
    return w.bytes;
}

struct ArchiveFile
{
    std::string name;
    Bytes data;
};

// Encryption is decryption's chain run forwards, one block at a time.
inline Bytes encryptToc(const Bytes& plain)
{
    Bytes cipher;
    for (std::size_t start = 0; start < plain.size(); start += 16)
    {
        const auto size = std::min<std::size_t>(16, plain.size() - start);
        auto chain = cipher;
        chain.resize(start + size);
        const auto keystream = ingest::decryptPsarcToc(chain);
        for (std::size_t i = start; i < start + size; ++i)
            cipher.push_back(static_cast<std::uint8_t>(keystream[i] ^ plain[i]));
    }
    return cipher;
}

inline Bytes writePsarc(const std::vector<ArchiveFile>& files, bool encrypted)
{
    constexpr std::size_t kBlock = 65536;
    std::string names;
    for (const auto& file : files)
        names += (names.empty() ? "" : "\n") + file.name;

    std::vector<Bytes> contents { Bytes(names.begin(), names.end()) };
    for (const auto& file : files)
        contents.push_back(file.data);

    ByteWriter entries, sizes, body;
    auto blocks = 0;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> places; // length, offset in the body
    std::vector<int> firstBlocks;
    for (std::size_t f = 0; f < contents.size(); ++f)
    {
        const auto& data = contents[f];
        places.emplace_back(data.size(), body.bytes.size());
        firstBlocks.push_back(blocks);
        for (std::size_t start = 0; start < data.size(); start += kBlock, ++blocks)
        {
            const Bytes plain(data.begin() + static_cast<std::ptrdiff_t>(start),
                              data.begin() + static_cast<std::ptrdiff_t>(std::min(data.size(), start + kBlock)));
            // Every other file is stored plain, like the game's own archives do, and so is anything
            // that would only grow: a block has to fit its 16-bit size.
            auto packed = f % 2 == 0 ? deflate(plain) : plain;
            if (packed.size() >= plain.size())
                packed = plain;
            sizes.be(packed.size() == kBlock ? 0 : packed.size(), 2);
            body.append(packed);
        }
    }

    const auto tocEnd = 32 + contents.size() * 30 + sizes.bytes.size();
    for (std::size_t f = 0; f < contents.size(); ++f)
        entries.zeros(16).be(static_cast<std::uint64_t>(firstBlocks[f]), 4).be(places[f].first, 5).be(tocEnd + places[f].second, 5);
    entries.append(sizes.bytes);

    ByteWriter w;
    w.text("PSAR", 4).be(1, 2).be(4, 2).text("zlib", 4).be(tocEnd, 4).be(30, 4).be(contents.size(), 4).be(kBlock, 4);
    w.be(encrypted ? 4 : 0, 4).append(encrypted ? encryptToc(entries.bytes) : entries.bytes).append(body.bytes);
    return w.bytes;
}

inline Bytes toBytes(const juce::String& text)
{
    const auto utf8 = text.toStdString();
    return Bytes(utf8.begin(), utf8.end());
}

} // namespace toanjam::fixture

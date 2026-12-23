#pragma once

#include <initializer_list>
#include <string>
#include <vector>

#include <JuceHeader.h>

#include "formats/Readers.h"

// Scores and hand-built files shared by the format tests.
namespace toanjam::formats
{

inline Bytes asBytes(const juce::MemoryBlock& block)
{
    return { static_cast<const std::uint8_t*>(block.getData()), block.getSize() };
}

inline Bytes asBytes(const juce::String& text)
{
    return { reinterpret_cast<const std::uint8_t*>(text.toRawUTF8()), text.getNumBytesAsUTF8() };
}

// Assembles a binary file by hand, from the format's description rather than from our reader.
class FileBuilder
{
public:
    FileBuilder& u8(std::initializer_list<int> values)
    {
        for (const auto value : values)
            out_.writeByte(static_cast<char>(value));
        return *this;
    }
    FileBuilder& zeros(std::size_t count)
    {
        out_.writeRepeatedByte(0, count);
        return *this;
    }
    FileBuilder& i16(int value)
    {
        out_.writeShort(static_cast<short>(value));
        return *this;
    }
    FileBuilder& i32(int value)
    {
        out_.writeInt(value);
        return *this;
    }
    FileBuilder& ints(std::initializer_list<int> values)
    {
        for (const auto value : values)
            out_.writeInt(value);
        return *this;
    }
    FileBuilder& i16be(int value)
    {
        out_.writeShortBigEndian(static_cast<short>(value));
        return *this;
    }
    FileBuilder& i32be(int value)
    {
        out_.writeIntBigEndian(value);
        return *this;
    }
    FileBuilder& chars(const std::string& text)
    {
        out_.write(text.data(), text.size());
        return *this;
    }
    // Guitar Pro: a length byte and a field of fixed size.
    FileBuilder& field(const std::string& text, std::size_t size)
    {
        u8({ static_cast<int>(text.size()) });
        chars(text);
        return zeros(size - text.size());
    }
    // Guitar Pro: size plus one, length, text.
    FileBuilder& gpText(const std::string& text)
    {
        i32(static_cast<int>(text.size()) + 1);
        u8({ static_cast<int>(text.size()) });
        return chars(text);
    }
    // Power Tab: a length byte and the text.
    FileBuilder& shortText(const std::string& text)
    {
        u8({ static_cast<int>(text.size()) });
        return chars(text);
    }
    // TuxGuitar: a length byte and UTF-16.
    FileBuilder& tgText(const std::string& text)
    {
        u8({ static_cast<int>(text.size()) });
        for (const auto c : text)
            i16be(c);
        return *this;
    }

    juce::MemoryBlock get() const { return out_.getMemoryBlock(); }

private:
    juce::MemoryOutputStream out_;
};

inline ScoreNote makeNote(int stringIndex, int fret, std::uint32_t techniques = 0)
{
    ScoreNote note;
    note.stringIndex = stringIndex;
    note.fret = fret;
    note.techniques = techniques;
    return note;
}

inline Beat makeBeat(Duration duration, std::vector<ScoreNote> notes = {}, int velocity = 95)
{
    Beat beat;
    beat.duration = duration;
    beat.notes = std::move(notes);
    beat.velocity = velocity;
    return beat;
}

// A score that uses everything Guitar Pro 5 and MusicXML can both express, with values their
// coarser scales can hold exactly.
inline Score makeRichScore()
{
    Score score;
    score.title = "R\xc3\xa9sum\xc3\xa9 & \"quotes\" <tags>";
    score.artist = "The Artist";
    score.album = "The Album";
    score.author = "The Author";
    score.comments = "First line\nSecond line";
    score.initialTempoBpm = 132.0;
    score.measures.resize(8);

    auto& m = score.measures;
    m[0].keySignature = 2;
    m[1].keySignature = -3;
    m[1].minorKey = true;
    m[1].tempoBpm = 90.0;
    m[1].label = "Verse";
    m[1].repeatOpen = true;
    m[2].alternateEndings = m[3].alternateEndings = 0b011;
    m[3].repeatCloseCount = 3;
    m[4].alternateEndings = 0b100;
    m[5].numerator = 6;
    m[5].denominator = 8;
    m[5].tripletFeel = TripletFeel::eighth;
    m[6].numerator = 7;
    m[6].denominator = 8;
    m[6].tripletFeel = TripletFeel::sixteenth;
    m[7].numerator = 3;
    m[7].tempoBpm = 140.0;

    using T = Technique;
    const auto bit = [](T technique) { return static_cast<std::uint32_t>(technique); };

    ScoreTrack lead;
    lead.name = "Lead guitar";
    lead.role = TrackRole::lead;
    lead.capo = 2;
    lead.midiProgram = 29;
    lead.volume = 0.75f;
    lead.pan = -0.5f;
    lead.measures.resize(8);

    auto& first = lead.measures[0].voices[0].beats;
    first.push_back(makeBeat({ 8 }, { makeNote(5, 5, T::accent | T::vibrato), makeNote(4, 5, bit(T::letRing)) }, 111));
    first.back().text = "Gently";
    first.back().chord = ScoreChord { "Am7", { -1, 0, 2, 0, 1, 0 }, { -1, -1, 2, -1, 1, -1 }, 1 };
    first.back().stroke = Stroke::down;
    first.push_back(makeBeat({ 8 }, { makeNote(5, 7, bit(T::hammerOn)) }));
    first.push_back(makeBeat({ 8 }, { makeNote(5, 5, bit(T::pullOff)) }));
    first.push_back(makeBeat({ 8 }, { makeNote(3, 7, T::palmMute | T::staccato) }));
    first.back().stroke = Stroke::pickUp;
    first.push_back(makeBeat({ 8, 1 }, { makeNote(3, 9, bit(T::ghostNote)) }));
    first.push_back(makeBeat({ 16 }, { makeNote(3, 0, bit(T::mute)) }));
    first.back().stroke = Stroke::pickDown;
    first.push_back(makeBeat({ 4 }, { makeNote(2, 7, bit(T::heavyAccent)) }));

    auto& second = lead.measures[1].voices[0].beats;
    auto bent = makeNote(4, 8, bit(T::bend));
    bent.bend = { { 0.0f, 0.0f }, { 0.25f, 2.0f }, { 0.5f, 2.0f }, { 1.0f, 0.0f } };
    second.push_back(makeBeat({ 4 }, { bent }));
    auto prebent = makeNote(4, 8, bit(T::bend));
    prebent.bend = { { 0.0f, 1.0f }, { 1.0f, 0.0f } };
    second.push_back(makeBeat({ 4 }, { prebent }));
    auto dived = makeNote(4, 5, bit(T::tremoloBar));
    dived.tremoloBar = { { 0.0f, 0.0f }, { 0.5f, -3.0f }, { 1.0f, 0.0f } };
    second.push_back(makeBeat({ 4 }, { dived }));
    second.push_back(makeBeat({ 4 }));

    // One harmonic, slide or ornament per beat.
    auto& third = lead.measures[2].voices[0].beats;
    for (const auto type : { HarmonicType::natural, HarmonicType::artificial, HarmonicType::tapped, HarmonicType::pinch })
    {
        auto note = makeNote(1, 12, bit(T::harmonic));
        note.harmonic = type;
        if (type == HarmonicType::pinch)
            note.techniques |= T::pinchHarmonic;
        third.push_back(makeBeat({ 8 }, { note }));
    }
    auto semi = makeNote(1, 5, bit(T::harmonic));
    semi.harmonic = HarmonicType::semi;
    third.push_back(makeBeat({ 8 }, { semi }));
    auto trill = makeNote(1, 5, bit(T::trill));
    trill.trillFret = 7;
    trill.trillDenominator = 16;
    third.push_back(makeBeat({ 8 }, { trill }));
    auto picked = makeNote(1, 5, bit(T::tremoloPicking));
    picked.tremoloPickingDenominator = 16;
    third.push_back(makeBeat({ 8 }, { picked }));
    auto fingered = makeNote(1, 5);
    fingered.leftHandFinger = 1;
    third.push_back(makeBeat({ 8 }, { fingered }));

    auto& fourth = lead.measures[3].voices[0].beats;
    for (const auto type : { SlideType::shift, SlideType::legato, SlideType::intoFromBelow, SlideType::intoFromAbove,
                             SlideType::outDown, SlideType::outUp })
    {
        const auto isPitched = type == SlideType::shift || type == SlideType::legato;
        auto note = makeNote(2, isPitched ? 5 : 7, bit(isPitched ? T::slide : T::unpitchedSlide));
        note.slide = type;
        fourth.push_back(makeBeat({ 8 }, { note }));
    }
    auto graced = makeNote(2, 7);
    graced.grace = GraceNote { 5, 32, false, false, SlideType::legato, false };
    fourth.push_back(makeBeat({ 8 }, { graced }));
    graced.grace = GraceNote { 9, 16, true, true, SlideType::none, true };
    fourth.push_back(makeBeat({ 8 }, { graced }));

    // Tuplets, and a tie across the bar line.
    auto& fifth = lead.measures[4].voices[0].beats;
    for (int i = 0; i < 3; ++i)
        fifth.push_back(makeBeat({ 8, 0, 3, 2 }, { makeNote(0, i) }));
    for (int i = 0; i < 5; ++i)
        fifth.push_back(makeBeat({ 16, 0, 5, 4 }, { makeNote(0, i) }));
    fifth.push_back(makeBeat({ 2 }, { makeNote(0, 3), makeNote(1, 5) }));
    auto& sixth = lead.measures[5].voices[0].beats;
    sixth.push_back(makeBeat({ 4, 1 }, { makeNote(0, 3), makeNote(1, 5) }));
    for (auto& note : sixth.back().notes)
        note.tied = true;
    sixth.push_back(makeBeat({ 4, 1 }, { makeNote(1, 5, bit(T::tap)) }));

    // Two voices.
    lead.measures[6].voices[0].beats = { makeBeat({ 2 }, { makeNote(5, 3) }), makeBeat({ 4, 1 }, { makeNote(5, 5, bit(T::fadeIn)) }) };
    lead.measures[6].voices[1].beats = { makeBeat({ 8 }), makeBeat({ 4 }, { makeNote(0, 3) }, 63), makeBeat({ 2 }, { makeNote(0, 0) }, 63) };

    ScoreTrack rhythm;
    rhythm.name = "Rhythm";
    rhythm.role = TrackRole::rhythm;
    rhythm.tuningMidi = { 35, 40, 45, 50, 55, 59, 64 };
    rhythm.measures.resize(8);
    rhythm.measures[7].voices[0].beats = { makeBeat({ 2, 1 }, { makeNote(0, 0), makeNote(6, 24) }) };

    ScoreTrack bass;
    bass.name = "Bass";
    bass.role = TrackRole::bass;
    bass.tuningMidi = { 28, 33, 38, 43 };
    bass.midiProgram = 33;
    bass.measures.resize(8);
    for (auto& measure : bass.measures)
        measure.clef = Clef::bass;
    bass.measures[0].voices[0].beats = { makeBeat({ 2 }, { makeNote(0, 3, bit(T::slap)) }),
                                         makeBeat({ 2 }, { makeNote(2, 5, bit(T::pop)) }) };

    ScoreTrack drums;
    drums.name = "Drums";
    drums.percussion = true;
    drums.midiProgram = 0;
    drums.tuningMidi.assign(6, 0);
    drums.measures.resize(8);
    for (auto& measure : drums.measures)
        measure.clef = Clef::percussion;
    drums.measures[0].voices[0].beats = { makeBeat({ 4 }, { makeNote(0, 36), makeNote(1, 42) }), makeBeat({ 4 }, { makeNote(0, 38) }),
                                          makeBeat({ 2 }, { makeNote(0, 49), makeNote(1, 36), makeNote(2, 46) }) };

    score.tracks = { lead, rhythm, bass, drums };
    return score;
}

// Everything else a Score can hold, which only the native project keeps.
inline Score makeFullScore()
{
    auto score = makeRichScore();
    auto& lead = score.tracks[0];
    lead.colourArgb = 0xff336699;
    lead.muted = true;
    lead.measures[7].clef = Clef::tenor;
    auto linked = makeNote(3, 5, Technique::linkNext | Technique::legato);
    linked.techniques |= Technique::chord | Technique::fadeOut;
    lead.measures[7].voices[0].beats = { makeBeat({ 4, 2 }, { linked }, 100), makeBeat({ 16 }), makeBeat({ 4, 0, 7, 6 }, { makeNote(3, 5) }) };

    ScoreTrack eight;
    eight.name = "Eight strings";
    eight.tuningMidi = { 30, 35, 40, 45, 50, 55, 59, 64 };
    eight.volume = 0.1f;
    eight.pan = 1.0f / 3.0f;
    eight.measures.resize(8);
    eight.measures[1].voices[1].beats = { makeBeat({ 1 }, { makeNote(7, 24) }) };
    score.tracks.push_back(eight);

    score.measures[7].tempoBpm = 101.123456789012345;
    score.initialTempoBpm = 1.0 / 3.0 + 100.0;
    score.syncPoints = { { 0, 0.1 + 0.2 }, { 1, 1.0e-7 + 4.0, 960 }, { 1, 9.87654321 }, { 7, 1234.5678901234567 } };
    return score;
}

} // namespace toanjam::formats

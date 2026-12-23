#include <JuceHeader.h>

#include <algorithm>

#include "FormatsFixture.h"

namespace toanjam::formats
{

namespace
{
bool has(const ScoreNote& note, Technique technique) { return hasTechnique(note.techniques, technique); }

// ---- Guitar Pro 3 to 5.00 ----

void addChannels(FileBuilder& file)
{
    for (int i = 0; i < 64; ++i)
        file.i32(i == 0 ? 25 : 0).u8({ i == 0 ? 12 : 13, i == 0 ? 4 : 8 }).zeros(6);
}

void addTrackStart(FileBuilder& file, int flags, const std::string& name)
{
    file.u8({ flags }).field(name, 40).ints({ 6, 64, 59, 55, 50, 45, 40, 0, 1, 1, 2, 24, 3 }).u8({ 0xff, 0x80, 0x00, 0 });
}

juce::MemoryBlock makeGp3()
{
    FileBuilder file;
    file.field("FICHIER GUITAR PRO v3.00", 30);
    for (const auto* text : { "Old song", "Sub", "Artist", "Album", "Author", "Someone", "", "" })
        file.gpText(text);
    file.i32(2).gpText("one").gpText("two");
    file.u8({ 1 }).ints({ 100, 1 }); // swing, tempo, key
    addChannels(file);
    file.ints({ 2, 1 });
    file.u8({ 0x03 | 0x04 | 0x20, 4, 4 }).gpText("Intro").zeros(4);
    file.u8({ 0x08, 1 }); // closes a repeat played once more
    addTrackStart(file, 0, "Guitar");

    file.i32(4);
    // Fade in and a downstroke; fifth fret, fff, bent a full tone and hammered into the next note.
    file.u8({ 0x08, 0, 0x50, 4, 0, 0x40, 0x38, 1, 8, 5, 0x03, 1 }).ints({ 100, 2, 0, 0 }).u8({ 0 }).ints({ 60, 100 }).u8({ 0 });
    file.u8({ 0x01, 0, 0x40, 0x20, 1, 7 });    // dotted quarter
    file.u8({ 0x40, 2, 1, 0 });                // eighth rest
    file.u8({ 0x00, 0, 0x40, 0x20, 2, 0 });    // tied quarter
    file.i32(1);
    // A chord in the old layout and a tempo change, over a dead note on the lowest string.
    file.u8({ 0x12, 0xfe, 0 }).gpText("E").ints({ 1, 0, 0, 1, 2, 2, 0 });
    file.u8({ 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff }).i32(140).u8({ 0 });
    file.u8({ 0x02, 0x20, 3, 0 });
    return file.get();
}

juce::MemoryBlock makeGp4()
{
    FileBuilder file;
    file.field("FICHIER GUITAR PRO v4.06", 30);
    for (const auto* text : { "Gp4 song", "", "Artist", "", "", "", "", "" })
        file.gpText(text);
    file.i32(0).u8({ 0 });
    file.ints({ 1, 1, 5 }).chars("la la");
    for (int i = 0; i < 4; ++i)
        file.ints({ 1, 0 });
    file.ints({ 90, 0 }).u8({ 0 });
    addChannels(file);
    file.ints({ 1, 1 });
    file.u8({ 0x43, 4, 4, 0xfe, 1 }); // two flats, minor
    addTrackStart(file, 0, "Guitar");

    file.i32(4);
    // Text, then a tremolo bar dip and an upward pick stroke.
    file.u8({ 0x0c, 0 }).gpText("dip").u8({ 0x00, 0x06, 6 }).ints({ 100, 3, 0, 0 }).u8({ 0 }).ints({ 30, -100 }).u8({ 0 }).ints({ 60, 0 }).u8({ 0, 1 });
    file.u8({ 0x20, 0x28, 1, 3, 0x10, 0x04, 7, 6, 1, 2, 2 }); // grace note that slides, tremolo picking
    // Slides into the note from above, artificial harmonic.
    file.u8({ 0x00, 0, 0x20, 0x28, 1, 9, 0x00, 0x18, 0xfe, 22 });
    // Trill, palm mute, staccato, vibrato, let ring; fingers of both hands.
    file.u8({ 0x00, 0, 0x20, 0xa8, 1, 5, 2, 1, 0x08, 0x63, 8, 2 });
    // A chord diagram in the new layout.
    file.u8({ 0x02, 0, 1, 1 }).zeros(15).field("G/B", 22).zeros(3).ints({ 1, 3, 0, 0, 0, 2, -1, -1 }).zeros(24);
    file.u8({ 3, 0xff, 0xff, 0xff, 1, 0xff, 0xff, 1 });
    file.u8({ 0x00 });
    return file.get();
}

juce::MemoryBlock makeGp500()
{
    FileBuilder file;
    file.field("FICHIER GUITAR PRO v5.00", 30);
    for (const auto* text : { "Five", "", "Artist", "", "Words", "Music", "", "", "" })
        file.gpText(text);
    file.i32(0).i32(1);
    for (int i = 0; i < 5; ++i)
        file.ints({ 1, 0 });
    file.zeros(30);
    for (int i = 0; i < 11; ++i)
        file.gpText("");
    file.i32(120).u8({ 0 }).i32(0);
    addChannels(file);
    for (int i = 0; i < 19; ++i)
        file.i16(-1);
    file.i32(0).ints({ 2, 2 });
    file.u8({ 0x43, 4, 4, 1, 0, 2, 2, 2, 2, 0, 0 });
    file.u8({ 0, 0x1d, 3, 3, 2, 2, 2, 0, 2, 1 }); // three beats, both repeat signs, second ending, swing
    for (const auto* name : { "One", "Two" })
    {
        file.u8({ 0 });
        addTrackStart(file, name[0] == 'T' ? 0x20 : 0x00, name);
        file.zeros(5).i32(12).zeros(35);
    }
    file.zeros(2);

    const auto addEmptyVoice = [&] { file.i32(1).u8({ 0x40, 0, 0, 0 }).i16(0); };
    // First measure, first track: slide out and heavy accent, then a tempo change in 5.00 layout.
    file.i32(2);
    file.u8({ 0x00, 0xff, 0x40, 0x2a, 1, 12, 0, 0x00, 0x08, 0x08 }).i16(0x0800).u8({ 1 });
    file.u8({ 0x10, 0xff, 0xff }).zeros(16).u8({ 0xff, 0xff, 0xff, 0xff, 0xff, 0xff }).gpText("").i32(80).u8({ 0, 0, 0xff });
    file.u8({ 0x40, 0x20, 1, 10, 0 }).i16(0);
    addEmptyVoice();
    file.u8({ 0 });
    for (int i = 0; i < 3; ++i)
    {
        addEmptyVoice();
        addEmptyVoice();
        file.u8({ 0 });
    }
    return file.get();
}

// ---- Power Tab ----

void addObjects(FileBuilder& file, int count, const std::string& className = "CThing")
{
    file.i16(count);
    if (count > 0)
        file.i16(-1).i16(1).i16(static_cast<int>(className.size())).chars(className);
}

juce::MemoryBlock makePowerTab()
{
    const auto addChordId = [](FileBuilder& file) { file.i16(0x1919).u8({ 1 }).i16(0).u8({ 0 }); }; // A minor
    FileBuilder file;
    file.chars("ptab").i16(4).u8({ 0, 1 }).shortText("Ptb song").shortText("Artist");
    file.u8({ 0, 2 }).shortText("Album").i16(1999).u8({ 0, 0 }).shortText("Composer").shortText("Lyricist");
    for (const auto* text : { "", "Tabber", "", "", "", "Play softly", "" })
        file.shortText(text);

    addObjects(file, 1, "CGuitar");
    file.u8({ 0 }).shortText("Lead").u8({ 29, 127, 64, 0, 0, 0, 0, 2 }).shortText("Standard").u8({ 1, 6, 64, 59, 55, 50, 45, 40 });
    addObjects(file, 1, "CChordDiagram");
    addChordId(file);
    file.u8({ 0, 6, 0, 1, 2, 2, 0, 0xfe });
    addObjects(file, 0);
    addObjects(file, 1, "CGuitarIn");
    file.i16(0).u8({ 0, 0, 0, 1 });
    addObjects(file, 1, "CTempoMarker");
    file.i16(0).u8({ 0 }).i32((1 << 27) | (3 << 23) | (1 << 16) | 80).shortText("Slow"); // dotted quarter = 80, swung
    addObjects(file, 1, "CDynamic");
    file.i16(0).u8({ 0, 2, 0xff, 39 });
    addObjects(file, 0);

    addObjects(file, 1, "CSection");
    file.zeros(12).i32(500).u8({ (4 << 5) | 3, 20 }).zeros(3);
    file.u8({ 0, 3 << 5, 0x40 | 9 }).i32((2 << 27) | (2 << 24)).u8({ 3, 'B' }).shortText("Verse"); // 3/4, G minor
    addObjects(file, 0);
    addObjects(file, 1, "CChordText");
    file.u8({ 0 });
    addChordId(file);
    addObjects(file, 0);
    addObjects(file, 1, "CStaff");
    file.u8({ 6 }).zeros(4);
    addObjects(file, 3, "CPosition");
    // Palm muted quarter, bent and hammered into the next note.
    file.u8({ 0 }).i16(0).i32((4 << 24) | 0x2000).u8({ 0 });
    addObjects(file, 1, "CLineData");
    file.u8({ 5 }).i16(0x08).u8({ 1 }).i32(('e' << 24) | (1 << 20) | (4 << 4));
    file.i16(0x8001 - 0x10000).u8({ 1 }).i16(0).i32((4 << 24) | 0x04).u8({ 0 }).i16(0); // rest
    file.i16(0x8001 - 0x10000).u8({ 2 }).i16(0).i32(4 << 24).u8({ 0 });
    addObjects(file, 1, "CLineData");
    file.u8({ 7 }).i16(0).u8({ 0 });
    addObjects(file, 0); // second voice
    addObjects(file, 0); // bar lines
    for (int i = 0; i < 8; ++i)
        addObjects(file, 0); // the bass score
    return file.get();
}

// ---- TuxGuitar ----

juce::MemoryBlock makeTuxGuitar10()
{
    FileBuilder file;
    file.tgText("TuxGuitar File Format - 1.0").tgText("Tux").tgText("Artist").tgText("Album").tgText("Author");
    file.i16be(1).u8({ 0x03, 3, 0, 4 }).i16be(90);
    file.u8({ 1, 0 }).tgText("Track").u8({ 0x02, 0, 1, 27, 127, 64, 0, 0, 0, 0 });
    file.u8({ 0x03 });
    file.u8({ 0x07, 0, 4, 0x04, 5, 1, 0x00, 0x02, 0x00 }); // hammered into the next quarter
    file.u8({ 0x05, 0x00, 7, 1 });
    file.u8({ 0x10 }).tgText("rest");
    file.u8({ 2, 9 }); // bass clef, two flats
    file.u8({ 6, 64, 59, 55, 50, 45, 40, 26, 1, 2, 3 });
    return file.get();
}

juce::MemoryBlock makeTuxGuitar12()
{
    FileBuilder file;
    file.tgText("TuxGuitar File Format - 1.2").tgText("Tux").tgText("Artist").tgText("").tgText("");
    file.tgText("").tgText("").tgText("").tgText("").i32be(2).i16be('h').i16be('i');
    file.i16be(1).u8({ 0x01, 4, 0, 4 });
    file.u8({ 1, 0x02 }).tgText("Track").u8({ 9, 9, 0, 127, 64, 0, 0, 0, 0 });
    file.u8({ 0x00 });
    // Both voices start together: two halves against a whole.
    file.u8({ 0x01 | 0x10 | 0x20 | 0x40 | 0x80, 0x03, 0, 2, 0x00, 36, 1, 0x03, 0, 1, 0x00, 42, 1 });
    file.u8({ 0x10, 0, 2, 0x00, 38, 1 });
    file.u8({ 6, 0, 0, 0, 0, 0, 0, 24, 1, 2, 3 });
    return file.get();
}

// ---- Guitar Pro 6 to 8 ----

const char* const kGpif = R"(<?xml version="1.0" encoding="utf-8"?>
<GPIF><Score><Title><![CDATA[Zipped & <b>]]></Title><Artist>Artist</Artist><Words>W</Words><Music>M</Music></Score>
<MasterTrack><Tracks>0 1</Tracks><Automations>
<Automation><Type>Tempo</Type><Linear>false</Linear><Bar>0</Bar><Position>0</Position><Value>60 4</Value></Automation>
<Automation><Type>SyncPoint</Type><Bar>0</Bar><Position>0</Position><Value><BarIndex>0</BarIndex><BarOccurrence>0</BarOccurrence>
<ModifiedTempo>120</ModifiedTempo><FrameOffset>0</FrameOffset></Value></Automation>
<Automation><Type>SyncPoint</Type><Bar>0</Bar><Position>0.5</Position><Value><BarIndex>0</BarIndex><BarOccurrence>1</BarOccurrence>
<ModifiedTempo>60</ModifiedTempo><FrameOffset>132300</FrameOffset></Value></Automation></Automations></MasterTrack>
<Tracks><Track id="0"><Name>Guitar</Name><Color>1 2 3</Color><PlaybackState>Mute</PlaybackState>
<RSE><ChannelStrip><Parameters>0 0 0 0 0 0 0 0 0 0 0 0.75 0.5 0 0 0</Parameters></ChannelStrip></RSE>
<Sounds><Sound><MIDI><Program>30</Program></MIDI></Sound></Sounds><Staves><Staff><Properties>
<Property name="CapoFret"><Fret>2</Fret></Property><Property name="Tuning"><Pitches>38 45 50 55 59 64</Pitches></Property>
<Property name="DiagramCollection"><Items><Item id="3" name="D5"><Diagram stringCount="6" fretCount="5" baseFret="4">
<Fret string="1" fret="1"/><Fret string="2" fret="3"/></Diagram></Item></Items></Property></Properties></Staff></Staves></Track>
<Track id="1"><Name>Drums</Name><InstrumentSet><Type>drumKit</Type><Elements><Element><Articulations>
<Articulation><OutputMidiNumber>38</OutputMidiNumber></Articulation><Articulation><OutputMidiNumber>46</OutputMidiNumber></Articulation>
</Articulations></Element></Elements></InstrumentSet></Track></Tracks>
<MasterBars><MasterBar><Key><AccidentalCount>-1</AccidentalCount><Mode>Minor</Mode></Key><Time>4/4</Time><Bars>0 1</Bars>
<Repeat start="true" end="true" count="2"/><Section><Letter>A</Letter><Text>Intro</Text></Section></MasterBar>
<MasterBar><Time>4/4</Time><Bars>2 1</Bars></MasterBar></MasterBars>
<Bars><Bar id="0"><Clef>G2</Clef><Voices>0 -1 -1 -1</Voices></Bar><Bar id="1"><Clef>Neutral</Clef><Voices>1 -1 -1 -1</Voices></Bar>
<Bar id="2"><Clef>G2</Clef><SimileMark>Simple</SimileMark><Voices>-1</Voices></Bar></Bars>
<Voices><Voice id="0"><Beats>0 1 2</Beats></Voice><Voice id="1"><Beats>3</Beats></Voice></Voices>
<Beats><Beat id="0"><GraceNotes>OnBeat</GraceNotes><Rhythm ref="2"/><Notes>0</Notes></Beat>
<Beat id="1"><Dynamic>PP</Dynamic><Rhythm ref="0"/><Notes>1</Notes><Chord>3</Chord><FreeText>hi</FreeText><Tremolo>1/4</Tremolo>
<Whammy originValue="0" middleValue="-100" destinationValue="0" middleOffset1="50" middleOffset2="50" destinationOffset="100"/></Beat>
<Beat id="2"><Rhythm ref="1"/><Notes>2</Notes></Beat><Beat id="3"><Rhythm ref="3"/><Notes>3 4 3</Notes></Beat></Beats>
<Notes><Note id="0"><Properties><Property name="String"><String>1</String></Property><Property name="Fret"><Fret>3</Fret></Property></Properties></Note>
<Note id="1"><LetRing/><Accent>8</Accent><Properties><Property name="String"><String>1</String></Property><Property name="Fret"><Fret>5</Fret></Property>
<Property name="HopoOrigin"><Enable/></Property><Property name="Bended"><Enable/></Property>
<Property name="BendOriginValue"><Float>0</Float></Property><Property name="BendMiddleValue"><Float>50</Float></Property>
<Property name="BendMiddleOffset1"><Float>12</Float></Property><Property name="BendMiddleOffset2"><Float>12</Float></Property>
<Property name="BendDestinationValue"><Float>100</Float></Property><Property name="BendDestinationOffset"><Float>50</Float></Property></Properties></Note>
<Note id="2"><Trill>62</Trill><XProperties><XProperty id="688062467"><Int>120</Int></XProperty></XProperties><Properties>
<Property name="String"><String>1</String></Property><Property name="Fret"><Fret>3</Fret></Property><Property name="Midi"><Number>60</Number></Property>
<Property name="Slide"><Flags>8</Flags></Property></Properties></Note>
<Note id="3"><InstrumentArticulation>1</InstrumentArticulation></Note><Note id="4"><InstrumentArticulation>0</InstrumentArticulation></Note></Notes>
<Rhythms><Rhythm id="0"><NoteValue>Half</NoteValue><AugmentationDot count="2"/></Rhythm><Rhythm id="1"><NoteValue>Eighth</NoteValue></Rhythm>
<Rhythm id="2"><NoteValue>32nd</NoteValue></Rhythm><Rhythm id="3"><NoteValue>Whole</NoteValue></Rhythm></Rhythms>
<BackingTrack><Enabled>true</Enabled><Source>Local</Source><AssetId>7</AssetId><FramePadding>-44100</FramePadding></BackingTrack>
<Assets><Asset id="7"><OriginalFilePath>x.mp3</OriginalFilePath><EmbeddedFilePath>Content/Assets/take.mp3</EmbeddedFilePath></Asset></Assets>
</GPIF>)";

juce::MemoryBlock makeZip(const std::vector<std::pair<juce::String, juce::MemoryBlock>>& files, int compression = 0)
{
    juce::ZipFile::Builder builder;
    for (const auto& [path, content] : files)
        builder.addEntry(new juce::MemoryInputStream(content, true), compression, path, juce::Time());
    juce::MemoryOutputStream out;
    builder.writeToStream(out, nullptr);
    return out.getMemoryBlock();
}

juce::MemoryBlock textBlock(const juce::String& text) { return { text.toRawUTF8(), text.getNumBytesAsUTF8() }; }

juce::MemoryBlock makeGp8()
{
    return makeZip({ { "Content/score.gpif", textBlock(kGpif) }, { "Content/Assets/take.mp3", textBlock("not really audio") } });
}

// The sectors of a Guitar Pro 6 container: a header, one file entry, then the file.
juce::MemoryBlock makeSectors(const juce::String& gpif)
{
    constexpr int sector = 0x1000;
    const auto content = textBlock(gpif);
    const auto sectors = static_cast<int>(content.getSize()) / sector + 1;
    FileBuilder file;
    file.zeros(sector).i32(2).chars("score.gpif").zeros(0x8c - 14).i32(static_cast<int>(content.getSize())).i32(0);
    for (int i = 0; i < sectors; ++i)
        file.i32(2 + i);
    file.zeros(static_cast<std::size_t>(sector - 0x94 - 4 * sectors)).chars(content.toString().toStdString());
    file.zeros(static_cast<std::size_t>(sectors * sector) - content.getSize());
    return file.get();
}

juce::MemoryBlock makeGpx()
{
    FileBuilder file;
    const auto sectors = makeSectors(kGpif);
    return file.chars("BCFS").chars({ static_cast<const char*>(sectors.getData()), sectors.getSize() }).get();
}

// Compressed: runs of zeros become back references, everything else is stored in threes.
juce::MemoryBlock makeCompressedGpx()
{
    const auto plain = makeGpx();
    const auto* data = static_cast<const std::uint8_t*>(plain.getData());
    std::vector<std::uint8_t> packed;
    auto bitCount = 0;
    const auto putBit = [&](int bit)
    {
        if (bitCount++ % 8 == 0)
            packed.push_back(0);
        packed.back() = static_cast<std::uint8_t>(packed.back() | bit << (7 - (bitCount - 1) % 8));
    };
    for (std::size_t i = 0; i < plain.getSize();)
    {
        auto run = std::size_t { 0 };
        while (i > 200 && run < 200 && i + run < plain.getSize() && data[i + run] == data[i + run - 200])
            ++run;
        if (run > 4)
        {
            putBit(1);
            for (int b = 3; b >= 0; --b)
                putBit(8 >> b & 1);
            for (int b = 0; b < 8; ++b)
                putBit(200 >> b & 1);
            for (int b = 0; b < 8; ++b)
                putBit(static_cast<int>(run) >> b & 1);
            i += run;
            continue;
        }
        const auto count = std::min<std::size_t>(3, plain.getSize() - i);
        putBit(0);
        putBit(static_cast<int>(count) & 1);
        putBit(static_cast<int>(count) >> 1 & 1);
        for (std::size_t n = 0; n < count; ++n)
            for (int b = 7; b >= 0; --b)
                putBit(data[i + n] >> b & 1);
        i += count;
    }
    FileBuilder file;
    file.chars("BCFZ").i32(static_cast<int>(plain.getSize()));
    return file.chars({ reinterpret_cast<const char*>(packed.data()), packed.size() }).get();
}
} // namespace

class FormatsImportTests final : public juce::UnitTest
{
public:
    FormatsImportTests() : juce::UnitTest("Tab import", "formats") {}

    void runTest() override
    {
        testGuitarPro3();
        testGuitarPro4();
        testGuitarPro500();
        testPowerTab();
        testTuxGuitar();
        testGpif();
        testMeta();
        testDamagedFiles();
        testHostileFiles();
    }

private:
    Score read(const juce::MemoryBlock& file, const juce::String& fileName = {})
    {
        const auto result = importFrom({ asBytes(file), juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(fileName) });
        expect(result.score.has_value(), result.error);
        warnings_ = result.warnings;
        return result.score.value_or(makeEmptyScore());
    }

    void testGuitarPro3()
    {
        beginTest("Guitar Pro 3");
        const auto score = read(makeGp3());
        expectEquals(juce::String(score.title), juce::String("Old song"));
        expectEquals(juce::String(score.author), juce::String("Author"));
        expect(score.comments.starts_with("one\ntwo\nSubtitle: Sub"));
        expectEquals(score.initialTempoBpm, 100.0);
        expectEquals(score.tempoAt(1), 140.0);
        expectEquals(score.measures[0].keySignature, 1);
        expect(score.measures[0].tripletFeel == TripletFeel::eighth);
        expectEquals(juce::String(score.measures[0].label), juce::String("Intro"));
        expect(score.measures[0].repeatOpen);
        expectEquals(score.measures[1].repeatCloseCount, 2);

        const auto& track = score.tracks[0];
        expect(track.tuningMidi == std::vector<int>({ 40, 45, 50, 55, 59, 64 }));
        expectEquals(track.capo, 3);
        expectEquals(track.midiProgram, 25);
        expectEquals(track.volume, 0.75f);
        expectEquals(track.pan, -0.5f);
        expectEquals(static_cast<juce::int64>(track.colourArgb), static_cast<juce::int64>(0xffff8000));

        const auto& beats = track.measures[0].voices[0].beats;
        expectEquals(static_cast<int>(beats.size()), 4);
        const auto& bent = beats[0].notes[0];
        expectEquals(beats[0].velocity, 127);
        expect(beats[0].stroke == Stroke::down);
        expect(bent.stringIndex == 5 && bent.fret == 5 && has(bent, Technique::fadeIn) && !has(bent, Technique::hammerOn));
        expect(bent.bend == std::vector<CurvePoint>({ { 0.0f, 0.0f }, { 1.0f, 2.0f } }));
        expect(beats[1].duration == Duration { 4, 1 } && has(beats[1].notes[0], Technique::hammerOn));
        expect(beats[2].isRest() && beats[2].duration == Duration { 8 });
        expect(beats[3].notes[0].tied && beats[3].notes[0].fret == 7);

        const auto& last = track.measures[1].voices[0].beats[0];
        expect(last.duration == Duration { 1 } && last.notes[0].stringIndex == 0 && has(last.notes[0], Technique::mute));
        expect(last.chord->name == "E" && last.chord->frets == std::vector<int>({ 0, 2, 2, 1, 0, 0 }));
        expect(warnings_.isEmpty(), warnings_.joinIntoString("; "));
    }

    void testGuitarPro4()
    {
        beginTest("Guitar Pro 4");
        const auto score = read(makeGp4());
        expect(juce::String(score.comments).contains("Lyrics: la la"));
        expectEquals(score.measures[0].keySignature, -2);
        expect(score.measures[0].minorKey);
        const auto& beats = score.tracks[0].measures[0].voices[0].beats;
        expectEquals(static_cast<int>(beats.size()), 4);

        const auto& dip = beats[0].notes[0];
        expect(beats[0].text == "dip" && beats[0].stroke == Stroke::pickUp);
        expect(dip.stringIndex == 4 && dip.tremoloBar.size() == 3 && dip.tremoloBar[1] == CurvePoint { 0.5f, -2.0f });
        expect(dip.grace == GraceNote { 7, 32, false, false, SlideType::legato, false });
        expectEquals(dip.tremoloPickingDenominator, 16);
        expect(beats[1].notes[0].slide == SlideType::intoFromAbove && beats[1].notes[0].harmonic == HarmonicType::artificial);
        const auto& trill = beats[2].notes[0];
        expect(trill.trillFret == 8 && trill.trillDenominator == 32 && trill.leftHandFinger == 2);
        expect(has(trill, Technique::palmMute) && has(trill, Technique::staccato) && has(trill, Technique::vibrato) && has(trill, Technique::letRing));
        expect(beats[3].chord->name == "G/B" && beats[3].chord->frets == std::vector<int>({ -1, 2, 0, 0, 0, 3 }));
        expect(beats[3].chord->fingers == std::vector<int>({ -1, 1, -1, -1, -1, 3 }));
        expect(warnings_.joinIntoString(" ").contains("right hand fingering"));
    }

    void testGuitarPro500()
    {
        beginTest("Guitar Pro 5.00, whose layout differs from 5.10");
        const auto score = read(makeGp500());
        expectEquals(juce::String(score.author), juce::String("Words, Music"));
        expectEquals(static_cast<int>(score.tracks.size()), 2);
        expect(!score.tracks[0].muted && score.tracks[1].muted);
        expect(score.tracks[1].measures[0].clef == Clef::bass);
        expectEquals(score.measures[1].numerator, 3);
        expectEquals(score.measures[1].repeatCloseCount, 3);
        expectEquals(static_cast<int>(score.measures[1].alternateEndings), 0b10);
        expect(score.measures[1].repeatOpen && score.measures[1].tripletFeel == TripletFeel::eighth);

        const auto& beats = score.tracks[0].measures[0].voices[0].beats;
        expectEquals(static_cast<int>(beats.size()), 2);
        expect(beats[0].duration == Duration { 2 } && beats[0].notes[0].fret == 12 && beats[0].notes[0].slide == SlideType::outUp);
        expect(has(beats[0].notes[0], Technique::heavyAccent));
        expectEquals(beats[1].notes[0].fret, 10);
        expect(score.tracks[0].measures[0].voices[1].beats.empty());
        expectEquals(score.tempoAt(1), 80.0);
    }

    void testPowerTab()
    {
        beginTest("Power Tab 1.7");
        const auto score = read(makePowerTab());
        expectEquals(juce::String(score.album), juce::String("Album"));
        expectEquals(juce::String(score.author), juce::String("Composer, Lyricist"));
        expect(juce::String(score.comments).contains("Play softly"));
        expectEquals(static_cast<int>(score.measures.size()), 1);
        const auto& header = score.measures[0];
        expect(header.numerator == 3 && header.denominator == 4 && header.keySignature == -2 && header.minorKey);
        expect(header.repeatOpen && header.repeatCloseCount == 3 && header.label == "B: Verse");
        expect(header.tripletFeel == TripletFeel::eighth);
        expectEquals(score.initialTempoBpm, 120.0);

        const auto& track = score.tracks[0];
        expect(track.name == "Lead" && track.capo == 2 && track.midiProgram == 29 && track.volume == 1.0f);
        const auto& beats = track.measures[0].voices[0].beats;
        expectEquals(static_cast<int>(beats.size()), 3);
        const auto& bent = beats[0].notes[0];
        expect(bent.stringIndex == 5 && bent.fret == 5 && has(bent, Technique::palmMute));
        expect(bent.bend == std::vector<CurvePoint>({ { 0.0f, 0.0f }, { 0.5f, 2.0f }, { 1.0f, 0.0f } }));
        expectEquals(beats[0].velocity, 95);
        expect(beats[0].chord->name == "Am" && beats[0].chord->frets == std::vector<int>({ -1, 0, 2, 2, 1, 0 }));
        expect(beats[1].isRest());
        expect(has(beats[2].notes[0], Technique::hammerOn));
        expectEquals(beats[2].velocity, 47); // the dynamic starts here
        expect(warnings_.isEmpty(), warnings_.joinIntoString("; "));
    }

    void testTuxGuitar()
    {
        beginTest("TuxGuitar 1.0");
        const auto old = read(makeTuxGuitar10());
        expect(old.measures[0].numerator == 3 && old.initialTempoBpm == 90.0 && old.measures[0].keySignature == -2);
        const auto& track = old.tracks[0];
        expect(track.muted && track.capo == 2 && track.midiProgram == 27 && track.measures[0].clef == Clef::bass);
        const auto& beats = track.measures[0].voices[0].beats;
        expectEquals(static_cast<int>(beats.size()), 3);
        expect(beats[0].notes[0].stringIndex == 5 && beats[0].notes[0].fret == 5);
        expect(has(beats[1].notes[0], Technique::hammerOn));
        expect(beats[2].isRest() && beats[2].text == "rest" && beats[2].duration == Duration { 4 });

        beginTest("TuxGuitar 1.2, with two voices of drums");
        const auto drums = read(makeTuxGuitar12());
        expectEquals(juce::String(drums.comments), juce::String("hi"));
        const auto& kit = drums.tracks[0];
        expect(kit.percussion && kit.muted && kit.measures[0].clef == Clef::percussion);
        const auto& voices = kit.measures[0].voices;
        expect(voices[0].beats.size() == 2 && voices[1].beats.size() == 1);
        expect(voices[0].beats[0].notes[0].fret == 36 && voices[0].beats[1].notes[0].fret == 38 && voices[1].beats[0].notes[0].fret == 42);
        // Struck together, so they may not share a string.
        expect(voices[0].beats[0].notes[0].stringIndex != voices[1].beats[0].notes[0].stringIndex);
    }

    void testGpif()
    {
        const juce::String fileName = "ToanJam formats test.gp";
        const auto unpacked = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ToanJam").getChildFile("ToanJam formats test");

        beginTest("Guitar Pro 7 and 8");
        const auto score = read(makeGp8(), fileName);
        expectEquals(juce::String(score.title), juce::String("Zipped & <b>"));
        expectEquals(score.initialTempoBpm, 120.0); // half note = 60
        expect(score.measures[0].keySignature == -1 && score.measures[0].minorKey && score.measures[0].label == "A: Intro");
        expect(score.measures[0].repeatOpen && score.measures[0].repeatCloseCount == 2);
        const auto& guitar = score.tracks[0];
        expect(guitar.capo == 2 && guitar.midiProgram == 30 && guitar.muted && guitar.tuningMidi.front() == 38);
        expect(guitar.volume == 0.5f && guitar.pan == 0.5f);

        const auto& beats = guitar.measures[0].voices[0].beats;
        expectEquals(static_cast<int>(beats.size()), 2);
        expect(beats[0].duration == Duration { 2, 2 } && beats[0].velocity == 31 && beats[0].text == "hi");
        const auto& note = beats[0].notes[0];
        expect(note.grace == GraceNote { 3, 32, true, false, SlideType::none, false });
        expect(note.tremoloPickingDenominator == 16 && has(note, Technique::letRing) && has(note, Technique::accent));
        expect(note.bend == std::vector<CurvePoint>({ { 0.0f, 0.0f }, { 0.5f, 2.0f }, { 1.0f, 2.0f } }));
        expect(note.tremoloBar == std::vector<CurvePoint>({ { 0.0f, 0.0f }, { 0.5f, -2.0f }, { 1.0f, 0.0f } }));
        expect(beats[0].chord->frets == std::vector<int>({ -1, 5, 7, -1, -1, -1 }) && beats[0].chord->baseFret == 5);
        const auto& trill = beats[1].notes[0];
        expect(has(trill, Technique::pullOff) && trill.trillFret == 5 && trill.trillDenominator == 16 && trill.slide == SlideType::outUp);
        expect(guitar.measures[1] == guitar.measures[0]); // written as "repeat the last bar"

        beginTest("drum articulations become drum keys on strings of their own");
        const auto& drums = score.tracks[1];
        expect(drums.percussion && drums.tuningMidi.size() >= 6);
        std::vector<int> keys;
        std::vector<int> strings;
        for (const auto& hit : drums.measures[0].voices[0].beats[0].notes)
        {
            keys.push_back(hit.fret);
            strings.push_back(hit.stringIndex);
        }
        expect(keys == std::vector<int>({ 46, 38, 46 }) && strings == std::vector<int>({ 0, 1, 2 }));

        beginTest("embedded audio is unpacked and pinned to the passes of a repeat");
        expect(score.backingAudioPath.has_value());
        const juce::File audio(score.backingAudioPath.value_or("C:/missing"));
        expect(audio.isAChildOf(unpacked) && audio.loadFileAsString() == "not really audio");
        // The second pass is pinned at its middle, one second of padding in. The bar lasts two seconds.
        expectEquals(static_cast<int>(score.syncPoints.size()), 4);
        expect(score.syncPoints[0] == SyncPoint { 0, 1.0, 0 });
        expect(score.syncPoints[1].measureIndex == 0 && score.syncPoints[1].tick == 0);
        expectWithinAbsoluteError(score.syncPoints[1].audioSec, 3.0, 1.0e-9);
        expect(score.syncPoints[2] == SyncPoint { 0, 4.0, 1920 });
        expect(score.syncPoints[3].measureIndex == 1);
        expectWithinAbsoluteError(score.syncPoints[3].audioSec, 6.0, 1.0e-9); // half speed from there on
        const auto timeline = compileScore(score).timeline;
        expectWithinAbsoluteError(timeline[0].startSec, 1.0, 1.0e-6);
        expectWithinAbsoluteError(timeline[1].startSec, 3.0, 1.0e-6);
        expectWithinAbsoluteError(timeline[2].startSec, 6.0, 1.0e-6);
        if (unpacked.isDirectory())
            expect(unpacked.deleteRecursively());

        beginTest("Guitar Pro 6 containers, stored and compressed");
        auto expected = score;
        expected.backingAudioPath.reset();
        expected.syncPoints.clear();
        for (const auto& file : { makeGpx(), makeCompressedGpx() })
        {
            const auto gpx = read(file);
            expect(gpx.tracks == expected.tracks && gpx.measures == expected.measures);
            expect(warnings_.joinIntoString(" ").contains("audio track could not be found"));
        }
    }

    void testMeta()
    {
        beginTest("titles are found without reading the score");
        const auto folder = juce::File::createTempFile("formats");
        expect(folder.createDirectory().wasOk());
        const auto check = [&](const juce::MemoryBlock& content, const juce::String& title, const juce::String& artist)
        {
            const auto file = folder.getChildFile("file.bin");
            expect(file.replaceWithData(content.getData(), content.getSize()));
            const auto meta = readScoreMeta(file);
            expectEquals(meta.title, title);
            expectEquals(meta.artist, artist);
        };
        check(makeGp3(), "Old song", "Artist");
        check(makeGp4(), "Gp4 song", "Artist");
        check(makeGp500(), "Five", "Artist");
        check(makePowerTab(), "Ptb song", "Artist");
        check(makeTuxGuitar10(), "Tux", "Artist");
        check(makeGp8(), "Zipped & <b>", "Artist");
        check(makeGpx(), "Zipped & <b>", "Artist");
        check(makeCompressedGpx(), "Zipped & <b>", "Artist");
        check(makeZip({ { "version.txt", textBlock("TuxGuitar_file_format 2.0") },
                        { "content.xml", textBlock("<TuxGuitarFile><TGVersion/><TGSong><name>T</name><artist/><album>x</album>") } }), "T", "");
        const auto rich = makeRichScore();
        check(makeZip({ { "META-INF/container.xml", textBlock("<container><rootfiles><rootfile full-path=\"a/score.xml\"/></rootfiles></container>") },
                        { "a/score.xml", writeMusicXml(rich) } }, 9), juce::String::fromUTF8(rich.title.c_str()), "The Artist");
        expect(folder.deleteRecursively());

        beginTest("compressed MusicXML");
        const auto mxl = read(makeZip({ { "score.xml", writeMusicXml(rich) } }, 9));
        expectEquals(static_cast<int>(mxl.tracks.size()), 4);
    }

    // What every caller may assume about an imported score.
    static bool isSound(const Score& score)
    {
        if (score.measures.empty() || score.tracks.empty())
            return false;
        for (const auto& header : score.measures)
            if (header.numerator < 1 || header.denominator < 1 || header.ticks() < 1)
                return false;
        for (const auto& track : score.tracks)
        {
            if (track.measures.size() != score.measures.size() || track.tuningMidi.empty())
                return false;
            for (const auto& measure : track.measures)
                for (const auto& voice : measure.voices)
                    for (const auto& beat : voice.beats)
                    {
                        if (beat.duration.ticks() < 1)
                            return false;
                        for (const auto& note : beat.notes)
                            if (note.stringIndex < 0 || note.stringIndex >= static_cast<int>(track.tuningMidi.size()) || note.fret < 0)
                                return false;
                    }
        }
        return true;
    }

    void importDamaged(const juce::MemoryBlock& file, bool alsoWrite)
    {
        const auto result = importFrom({ asBytes(file), {} });
        ++attempts_;
        if (!result.score)
        {
            unsound_ += result.error.isEmpty() ? 1 : 0;
            return;
        }
        ++survivors_;
        unsound_ += isSound(*result.score) ? 0 : 1;
        if (!alsoWrite || result.score->measures.size() > 500)
            return;
        writeMusicXml(*result.score);
        writeMidi(*result.score);
        writeProject(*result.score, {}, {});
        try
        {
            writeGuitarPro5(*result.score);
        }
        catch (const FormatError&)
        {
        }
    }

    void testDamagedFiles()
    {
        const auto rich = makeRichScore();
        const std::vector<std::pair<const char*, juce::MemoryBlock>> samples {
            { "gp3", makeGp3() },
            { "gp4", makeGp4() },
            { "gp5.00", makeGp500() },
            { "gp5.10", writeGuitarPro5(rich) },
            { "ptb", makePowerTab() },
            { "tg 1.0", makeTuxGuitar10() },
            { "tg 1.2", makeTuxGuitar12() },
            { "gp", makeGp8() },
            { "gpx", makeGpx() },
            { "gpx compressed", makeCompressedGpx() },
            { "gpif text", makeZip({ { "Content/score.gpif", textBlock(kGpif) } }) },
            { "mid", writeMidi(rich) },
            { "musicxml", writeMusicXml(rich) },
            { "toanjam", writeProject(rich, {}, {}) },
        };

        beginTest("truncated files fail cleanly");
        attempts_ = unsound_ = survivors_ = 0;
        for (const auto& [format, file] : samples)
        {
            const auto step = std::max<std::size_t>(1, file.getSize() / 300);
            for (std::size_t size = 0; size < file.getSize(); size += step)
                importDamaged({ file.getData(), size }, false);
        }
        expectEquals(unsound_, 0);
        logMessage(juce::String(attempts_) + " truncated files, " + juce::String(survivors_) + " still readable");

        beginTest("files with flipped bytes fail cleanly or give a sound score");
        attempts_ = survivors_ = 0;
        juce::Random random(4242);
        for (const auto& [format, file] : samples)
            for (int i = 0; i < 600; ++i)
            {
                auto damaged = file;
                for (int n = 1 + random.nextInt(6); n > 0; --n)
                    damaged[static_cast<std::size_t>(random.nextInt(static_cast<int>(damaged.getSize())))] = static_cast<char>(random.nextInt(256));
                importDamaged(damaged, i % 10 == 0);
            }
        expectEquals(unsound_, 0);
        logMessage(juce::String(attempts_) + " damaged files, " + juce::String(survivors_) + " still readable");
    }

    void expectRefused(const juce::MemoryBlock& file, const juce::String& what)
    {
        const auto result = importFrom({ asBytes(file), {} });
        expect(!result.score.has_value() && result.error.isNotEmpty(), what);
    }

    void testHostileFiles()
    {
        beginTest("hostile files are refused quickly");
        const auto start = juce::Time::getMillisecondCounter();

        const auto nested = juce::String::repeatedString("<a>", 200000);
        expectRefused(textBlock("<score-partwise>" + nested), "deep XML");
        expectRefused(makeZip({ { "Content/score.gpif", textBlock("<GPIF>" + nested) } }), "deep GPIF");
        expectRefused(textBlock("{\"format\": \"ToanJam project\", \"a\": " + juce::String::repeatedString("[", 200000)), "deep JSON");
        expectRefused(textBlock("<!DOCTYPE score-partwise [<!ENTITY a \"aaaa\"><!ENTITY b \"&a;&a;\">]><score-partwise>&b;</score-partwise>"), "entities");

        juce::MemoryBlock zeros(100u << 20, true);
        expectRefused(makeZip({ { "Content/score.gpif", zeros } }, 9), "zip bomb");
        expectRefused(FileBuilder().chars("BCFZ").i32(0x7fffffff).zeros(64).get(), "gpx claiming gigabytes");
        expectRefused(makeZip({ { "readme.txt", textBlock("hello") } }), "zip without a score");
        expectRefused(FileBuilder().field("FICHIER GUITAR PRO v2.21", 30).zeros(500).get(), "Guitar Pro 2");
        expectRefused({}, "empty file");

        // Counts far beyond the data behind them.
        auto manyMeasures = writeGuitarPro5(makeEmptyScore());
        const auto counts = FileBuilder().ints({ 4, 1 }).get();
        const auto bytes = asBytes(manyMeasures);
        const auto wanted = asBytes(counts);
        const auto at = std::search(bytes.begin() + 1000, bytes.end(), wanted.begin(), wanted.end()) - bytes.begin();
        for (const auto count : { 0x7fffffff, -1, 19999 })
        {
            juce::ByteOrder::swapIfBigEndian(count);
            manyMeasures.copyFrom(&count, static_cast<int>(at), 4);
            expectRefused(manyMeasures, "measure count " + juce::String(count));
        }

        // A few kilobytes that would unfold into millions of beats.
        juce::StringArray ids, bars;
        for (int i = 0; i < 2000; ++i)
        {
            ids.add("0");
            bars.add("<MasterBar><Time>4/4</Time><Bars>0</Bars></MasterBar>");
        }
        expectRefused(makeZip({ { "Content/score.gpif",
                                  textBlock("<GPIF><Tracks><Track id=\"0\"/></Tracks><MasterBars>" + bars.joinIntoString("")
                                            + "</MasterBars><Bars><Bar id=\"0\"><Voices>0</Voices></Bar></Bars><Voices><Voice id=\"0\"><Beats>"
                                            + ids.joinIntoString(" ")
                                            + "</Beats></Voice></Voices><Beats><Beat id=\"0\"><Rhythm ref=\"0\"/></Beat></Beats>"
                                              "<Rhythms><Rhythm id=\"0\"><NoteValue>Quarter</NoteValue></Rhythm></Rhythms></GPIF>") } }), "beats reused");

        // One note, hours away.
        juce::MidiMessageSequence events;
        events.addEvent(juce::MidiMessage::noteOn(1, 60, 0.5f).withTimeStamp(0.0));
        events.addEvent(juce::MidiMessage::noteOff(1, 60).withTimeStamp(200000000.0));
        juce::MidiFile midi;
        midi.setTicksPerQuarterNote(1);
        midi.addTrack(events);
        juce::MemoryOutputStream out;
        midi.writeTo(out);
        expectRefused(out.getMemoryBlock(), "endless MIDI");

        // Legal, but busy enough to trip a careless reader: one long bend in tiny steps, and a pile of notes held at once.
        juce::MidiMessageSequence busy;
        for (int i = 0; i < 100000; ++i)
            busy.addEvent(juce::MidiMessage::noteOn(1, 60, 0.5f).withTimeStamp(0.0));
        for (int i = 0; i < 100000; ++i)
        {
            busy.addEvent(juce::MidiMessage::pitchWheel(1, 8192 + i * 8000 / 100000).withTimeStamp(1.0 + i / 200.0));
            busy.addEvent(juce::MidiMessage::tempoMetaEvent(500000 + i).withTimeStamp(1.0 + i / 200.0));
        }
        busy.addEvent(juce::MidiMessage::noteOff(1, 60).withTimeStamp(600.0));
        busy.sort();
        juce::MidiFile bent;
        bent.setTicksPerQuarterNote(480);
        bent.addTrack(busy);
        juce::MemoryOutputStream bentOut;
        bent.writeTo(bentOut);
        expect(importFrom({ asBytes(bentOut.getMemoryBlock()), {} }).score.has_value());

        expect(juce::Time::getMillisecondCounter() - start < 15000);
    }

    juce::StringArray warnings_;
    int attempts_ = 0;
    int survivors_ = 0;
    int unsound_ = 0;
};

static FormatsImportTests formatsImportTests;

} // namespace toanjam::formats

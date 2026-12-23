#include <JuceHeader.h>

#include <algorithm>
#include <cmath>

#include "FormatsFixture.h"
#include "formats/FretChooser.h"
#include "formats/Rhythm.h"
#include "score/PlayOrder.h"

namespace toanjam::formats
{

namespace
{
// Differences that carry no meaning: the order of notes in a chord and how loud a rest is.
Score canonical(Score score)
{
    for (auto& track : score.tracks)
        for (auto& measure : track.measures)
            for (auto& voice : measure.voices)
                for (auto& beat : voice.beats)
                {
                    std::sort(beat.notes.begin(), beat.notes.end(),
                              [](const ScoreNote& a, const ScoreNote& b) { return a.stringIndex < b.stringIndex; });
                    if (beat.isRest())
                        beat.velocity = Beat().velocity;
                }
    return score;
}

// The first line on which two scores differ when written as projects.
juce::String firstDifference(const Score& expected, const Score& actual)
{
    const auto linesOf = [](const Score& score)
    {
        return juce::StringArray::fromLines(writeProject(score, juce::File(), {}).toString());
    };
    const auto a = linesOf(expected);
    const auto b = linesOf(actual);
    for (int i = 0; i < juce::jmax(a.size(), b.size()); ++i)
        if (a[i] != b[i])
            return "line " + juce::String(i + 1) + ": expected " + a[i].trim() + " but got " + b[i].trim();
    return "only in digits that are not printed";
}

struct SoundingNote
{
    int tick = 0;
    int pitch = 0;
    auto operator<=>(const SoundingNote&) const = default;
};

std::vector<SoundingNote> soundingNotes(const Score& score, const ScoreTrack& track)
{
    std::vector<SoundingNote> notes;
    auto start = 0;
    for (std::size_t m = 0; m < score.measures.size(); ++m)
    {
        for (const auto& voice : track.measures[m].voices)
        {
            auto tick = start;
            for (const auto& beat : voice.beats)
            {
                for (const auto& note : beat.notes)
                    if (!note.tied)
                        notes.push_back({ tick, track.tuningMidi[static_cast<std::size_t>(note.stringIndex)] + track.capo + note.fret });
                tick += beat.duration.ticks();
            }
        }
        start += score.measures[m].ticks();
    }
    std::sort(notes.begin(), notes.end());
    return notes;
}
} // namespace

class FormatsTests final : public juce::UnitTest
{
public:
    FormatsTests() : juce::UnitTest("Tab formats", "formats") {}

    void runTest() override
    {
        testRhythm();
        testFingering();
        testProject();
        testProjectPaths();
        testGuitarPro5();
        testMusicXml();
        testMidi();
        testMidiPerformance();
        testFilesAndMeta();
    }

private:
    void expectSame(const Score& expected, const ImportResult& actual)
    {
        expect(actual.score.has_value(), actual.error);
        if (actual.score && !(*actual.score == expected))
            expect(false, firstDifference(expected, *actual.score));
    }

    void testRhythm()
    {
        beginTest("spans split into durations that add up");
        auto wrong = 0;
        for (const auto grid : { 60, 80 })
            for (int start = 0; start < 3840; start += grid)
                for (int length = grid; start + length <= 3840; length += grid)
                {
                    auto total = 0;
                    for (const auto& duration : durationsFor(start, length))
                        total += duration.ticks();
                    wrong += total == length ? 0 : 1;
                }
        expectEquals(wrong, 0);

        beginTest("durations show the beat");
        expect(durationsFor(0, 1440) == std::vector<Duration> { { 4, 1 } });
        expect(durationsFor(480, 960) == std::vector<Duration> { { 4 } });
        expect(durationsFor(240, 960) == std::vector<Duration>({ { 16 }, { 8 }, { 16 } }));
        expect(durationsFor(0, 640) == std::vector<Duration> { { 4, 0, 3, 2 } });
        expect(durationsFor(320, 640) == std::vector<Duration> { { 4, 0, 3, 2 } });
        expect(durationsFor(800, 280) == std::vector<Duration>({ { 16, 0, 3, 2 }, { 32 } }));

        beginTest("very short notes keep their length");
        expectEquals(makeDuration(128).ticks(), 30);
        expectEquals(makeDuration(256, 1).ticks(), 22);
    }

    void testFingering()
    {
        beginTest("pitches become playable chords");
        const auto standard = ScoreTrack().tuningMidi;
        const std::vector<std::vector<int>> chords { { 40, 47, 52, 56, 59, 64 }, { 43, 50, 55, 59, 62, 67 }, { 57, 60, 64 }, { 88 }, { 20 } };
        const auto fingerings = chooseFingerings(chords, standard);
        for (std::size_t c = 0; c < 4; ++c)
        {
            auto lowest = 99;
            auto highest = 0;
            std::vector<int> strings;
            for (std::size_t n = 0; n < chords[c].size(); ++n)
            {
                const auto& f = fingerings[c][n];
                expect(f.stringIndex >= 0);
                expectEquals(standard[static_cast<std::size_t>(f.stringIndex)] + f.fret, chords[c][n]);
                strings.push_back(f.stringIndex);
                if (f.fret > 0)
                {
                    lowest = std::min(lowest, f.fret);
                    highest = std::max(highest, f.fret);
                }
            }
            std::sort(strings.begin(), strings.end());
            expect(std::adjacent_find(strings.begin(), strings.end()) == strings.end());
            expect(highest - lowest <= 5);
        }
        expectEquals(fingerings[4][0].stringIndex, -1); // below the lowest string

        beginTest("a scale stays in one position");
        std::vector<std::vector<int>> scale;
        for (const auto pitch : { 57, 59, 60, 62, 64, 65, 67, 69 })
            scale.push_back({ pitch });
        auto previous = -1;
        for (const auto& step : chooseFingerings(scale, standard))
        {
            if (previous > 0 && step[0].fret > 0)
                expect(std::abs(step[0].fret - previous) <= 4);
            previous = step[0].fret;
        }
    }

    void testProject()
    {
        const juce::File file("C:/Music/song.toanjam");
        const auto folder = file.getParentDirectory();

        beginTest("a project keeps every field");
        auto score = makeFullScore();
        score.backingAudioPath = folder.getChildFile("audio/take 1.wav").getFullPathName().toStdString();
        expectSame(score, importFrom({ asBytes(writeProject(score, folder, {})), file }));

        beginTest("a project keeps random scores bit for bit");
        juce::Random random(20261223);
        for (int i = 0; i < 40; ++i)
        {
            const auto shuffled = randomScore(random);
            expectSame(shuffled, importFrom({ asBytes(writeProject(shuffled, folder, {})), file }));
        }

        beginTest("a project hands back the caller's own state");
        juce::DynamicObject::Ptr mixer(new juce::DynamicObject());
        mixer->setProperty("master", 0.8);
        mixer->setProperty("loop", juce::Array<juce::var> { 1, 2.5, "x" });
        const auto withExtras = importFrom({ asBytes(writeProject(score, folder, juce::var(mixer.get()))), file });
        expectEquals(juce::JSON::toString(withExtras.extras, true), juce::JSON::toString(juce::var(mixer.get()), true));
        expect(importFrom({ asBytes(writeProject(score, folder, {})), file }).extras.isVoid());

        beginTest("a project tolerates fields it does not know");
        const auto text = writeProject(score, folder, {}).toString();
        const auto edited = text.replaceFirstOccurrenceOf("\"title\"", "\"future\": { \"a\": [1, { \"b\": null }] }, \"title\"")
                                .replace("\"fret\"", "\"glow\": true, \"fret\"");
        expectSame(score, importFrom({ asBytes(edited), file }));
        const auto newer = importFrom({ asBytes(text.replaceFirstOccurrenceOf("\"version\": 1", "\"version\": 99")), file });
        expect(newer.score.has_value() && newer.warnings.joinIntoString(" ").contains("newer version"));

        beginTest("projects are readable and stable");
        expect(text.contains("\"tempo\": 101.12345678901235"));
        expect(text.contains("\"techniques\": [\"accent\", \"vibrato\"]") || text.contains("\"techniques\": [\"vibrato\", \"accent\"]"));
        expect(writeProject(score, folder, {}) == writeProject(*importFrom({ asBytes(text), file }).score, folder, {}));
    }

    static Score randomScore(juce::Random& random)
    {
        const auto pick = [&](int limit) { return random.nextInt(limit); };
        auto score = makeEmptyScore(1 + pick(4));
        score.title = juce::String::toHexString(random.nextInt64()).toStdString() + "\n\t\"\\/\xe2\x82\xac";
        score.initialTempoBpm = 40.0 + random.nextDouble() * 200.0;
        for (auto& header : score.measures)
        {
            header.numerator = 1 + pick(16);
            header.denominator = 1 << pick(7);
            if (random.nextBool())
                header.tempoBpm = 1.0 + random.nextDouble() * 400.0;
            header.keySignature = pick(15) - 7;
            header.alternateEndings = static_cast<std::uint32_t>(random.nextInt());
        }
        score.tracks[0].volume = random.nextFloat();
        score.tracks[0].pan = random.nextFloat() * 2.0f - 1.0f;
        score.tracks[0].colourArgb = static_cast<std::uint32_t>(random.nextInt());
        for (auto& measure : score.tracks[0].measures)
            for (auto& voice : measure.voices)
                for (int b = pick(5); b > 0; --b)
                {
                    auto beat = makeBeat({ 1 << pick(7), pick(3), 1 + pick(12), 1 + pick(12) }, {}, 1 + pick(127));
                    for (int s = 0; s < 6; ++s)
                    {
                        auto note = makeNote(s, pick(25), static_cast<std::uint32_t>(random.nextInt()));
                        note.tied = random.nextBool();
                        note.trillFret = pick(26) - 1;
                        note.slideOutFret = pick(26) - 1;
                        for (int p = pick(4); p > 0; --p)
                            note.bend.push_back({ random.nextFloat(), random.nextFloat() * 12.0f - 6.0f });
                        if (random.nextBool())
                            beat.notes.push_back(std::move(note));
                    }
                    voice.beats.push_back(std::move(beat));
                }
        for (int i = pick(3); i > 0; --i)
            score.syncPoints.push_back({ 0, random.nextDouble() * 1.0e-3, 1 });
        return score;
    }

    void testProjectPaths()
    {
        beginTest("audio beside the project is stored relative, other audio absolute");
        const juce::File file("C:/Music/song.toanjam");
        auto score = makeEmptyScore();
        score.backingAudioPath = "C:\\Music\\stems\\mix.wav";
        const auto moved = juce::File("D:/Elsewhere/song.toanjam");
        const auto inside = writeProject(score, file.getParentDirectory(), {});
        expect(inside.toString().contains("\"backingAudio\": \"stems/mix.wav\""));
        expectEquals(juce::String(*importFrom({ asBytes(inside), moved }).score->backingAudioPath), juce::String("D:\\Elsewhere\\stems\\mix.wav"));

        score.backingAudioPath = "C:\\Other\\mix.wav";
        const auto outside = writeProject(score, file.getParentDirectory(), {});
        expectEquals(juce::String(*importFrom({ asBytes(outside), moved }).score->backingAudioPath), juce::String("C:\\Other\\mix.wav"));
    }

    void testGuitarPro5()
    {
        beginTest("Guitar Pro 5 keeps everything it can express");
        const auto score = makeRichScore();
        const auto result = importFrom({ asBytes(writeGuitarPro5(score)), {} });
        expect(result.score.has_value(), result.error);
        expect(result.warnings.isEmpty(), result.warnings.joinIntoString("; "));
        auto expected = canonical(score);
        auto actual = result;
        if (actual.score)
            actual.score = canonical(*actual.score);
        expectSame(expected, actual);

        beginTest("rhythms Guitar Pro 5 lacks keep their length");
        auto odd = makeEmptyScore(1);
        odd.tracks[0].measures[0].voices[0].beats = { makeBeat({ 4, 2 }, { makeNote(2, 5, static_cast<std::uint32_t>(Technique::letRing)) }),
                                                      makeBeat({ 16 }), makeBeat({ 4, 0, 4, 6 }, { makeNote(2, 7) }) };
        const auto spelled = importFrom({ asBytes(writeGuitarPro5(odd)), {} });
        const auto& beats = spelled.score->tracks[0].measures[0].voices[0].beats;
        expectEquals(static_cast<int>(beats.size()), 4);
        expect(beats[1].notes.size() == 1 && beats[1].notes[0].tied);
        expectEquals(beats[1].notes[0].fret, 5);
        expectEquals(beats[0].duration.ticks() + beats[1].duration.ticks(), Duration { 4, 2 }.ticks());
        expectEquals(beats[3].duration.ticks(), 1440);

        beginTest("a bend split by a tie is split with it");
        auto bent = makeNote(2, 5, static_cast<std::uint32_t>(Technique::bend));
        bent.bend = { { 0.0f, 0.0f }, { 1.0f, 7.0f } };
        odd.tracks[0].measures[0].voices[0].beats = { makeBeat({ 4, 2 }, { bent }) };
        const auto split = importFrom({ asBytes(writeGuitarPro5(odd)), {} });
        const auto& parts = split.score->tracks[0].measures[0].voices[0].beats;
        expectWithinAbsoluteError(parts[0].notes[0].bend.back().semitones, 6.0f, 0.02f);
        expectWithinAbsoluteError(parts[1].notes[0].bend.front().semitones, 6.0f, 0.02f);
        expectWithinAbsoluteError(parts[1].notes[0].bend.back().semitones, 7.0f, 0.02f);

        beginTest("Guitar Pro 5 refuses more than seven strings by name");
        const auto file = juce::File::createTempFile(".gp5");
        const auto refused = exportScore(makeFullScore(), file);
        expect(refused.failed() && refused.getErrorMessage().contains("Eight strings"));
        expect(!file.exists());
    }

    void testMusicXml()
    {
        beginTest("MusicXML keeps everything but colour, mute and role");
        const auto score = makeRichScore();
        const auto xml = writeMusicXml(score);
        auto result = importFrom({ asBytes(xml), {} });
        expect(result.score.has_value(), result.error);
        expect(result.warnings.isEmpty(), result.warnings.joinIntoString("; "));
        if (result.score)
            result.score = canonical(*result.score);
        expectSame(canonical(score), result);

        beginTest("MusicXML names string, fret and sounding pitch");
        const auto text = xml.toString();
        expect(text.contains("<string>1</string>"));
        expect(text.contains("<capo>2</capo>"));
        // The first note: fifth fret of the high E string behind a capo on two.
        expect(text.fromFirstOccurrenceOf("<note ", false, false).upToFirstOccurrenceOf("</pitch>", false, false).contains("<step>B</step>"));

        beginTest("notation without a tab staff gets strings and frets");
        const juce::String plain = R"(<score-partwise><part-list><score-part id="P1"><part-name>Violin</part-name></score-part></part-list>
            <part id="P1"><measure number="1"><attributes><divisions>2</divisions><time><beats>3</beats><beat-type>4</beat-type></time></attributes>
            <note><pitch><step>A</step><octave>4</octave></pitch><duration>2</duration><type>quarter</type></note>
            <note><chord/><pitch><step>C</step><alter>1</alter><octave>5</octave></pitch><duration>2</duration><type>quarter</type></note>
            <note><rest/><duration>1</duration><type>eighth</type></note>
            <note><grace/><pitch><step>D</step><octave>5</octave></pitch><type>16th</type></note>
            <note><pitch><step>E</step><octave>5</octave></pitch><duration>3</duration><tie type="start"/><type>quarter</type><dot/></note>
            </measure><measure number="2">
            <note><pitch><step>E</step><octave>5</octave></pitch><duration>6</duration><tie type="stop"/><type>half</type><dot/></note>
            </measure></part></score-partwise>)";
        const auto violin = importFrom({ asBytes(plain), {} });
        expect(violin.score.has_value(), violin.error);
        expect(violin.warnings.isEmpty(), violin.warnings.joinIntoString("; "));
        const auto& track = violin.score->tracks[0];
        expect(soundingNotes(*violin.score, track) == std::vector<SoundingNote>({ { 0, 69 }, { 0, 73 }, { 1440, 76 } }));
        const auto& main = track.measures[0].voices[0].beats[2].notes[0];
        const auto& tied = track.measures[1].voices[0].beats[0].notes[0];
        expect(main.grace.has_value() && main.grace->fret == main.fret - 2);
        expect(tied.tied && tied.fret == main.fret && tied.stringIndex == main.stringIndex);
        expectEquals(violin.score->measures[0].numerator, 3);
    }

    void testMidi()
    {
        beginTest("MIDI brings back the notes, bars and tempo");
        auto score = makeRichScore();
        for (auto& header : score.measures)
        {
            header.repeatOpen = false;
            header.repeatCloseCount = 0;
            header.alternateEndings = 0;
            header.tripletFeel = TripletFeel::none;
        }
        // Ornaments and harmonics sound at other pitches; leave plain notes, bends and ties.
        auto& lead = score.tracks[0];
        lead.measures[2].voices[0].beats = { makeBeat({ 1 }, { makeNote(1, 5) }) };
        lead.measures[3].voices[0].beats.clear();
        for (int i = 0; i < 8; ++i)
            lead.measures[3].voices[0].beats.push_back(makeBeat({ 8 }, { makeNote(2, i % 3 + 4) }));
        lead.measures[4].voices[0].beats = { makeBeat({ 8, 0, 3, 2 }, { makeNote(0, 0) }), makeBeat({ 8, 0, 3, 2 }, { makeNote(0, 1) }),
                                             makeBeat({ 8, 0, 3, 2 }, { makeNote(0, 2) }), makeBeat({ 4 }),
                                             makeBeat({ 2 }, { makeNote(0, 3), makeNote(1, 5) }) };

        const auto result = importFrom({ asBytes(writeMidi(score)), {} });
        expect(result.score.has_value(), result.error);
        expectEquals(static_cast<int>(result.score->measures.size()), 8);
        expectEquals(static_cast<int>(result.score->tracks.size()), 4);
        for (std::size_t m = 0; m < 8; ++m)
        {
            expectEquals(result.score->measures[m].ticks(), score.measures[m].ticks());
            expectEquals(result.score->measures[m].keySignature, score.measures[m].keySignature);
            expectWithinAbsoluteError(result.score->tempoAt(static_cast<int>(m)), score.tempoAt(static_cast<int>(m)), 0.011);
        }
        expectEquals(juce::String(result.score->measures[1].label), juce::String("Verse"));
        for (std::size_t t = 0; t < 4; ++t)
        {
            expect(soundingNotes(*result.score, result.score->tracks[t]) == soundingNotes(score, score.tracks[t]),
                   "notes of track " + juce::String(static_cast<int>(t) + 1));
            expectEquals(juce::String(result.score->tracks[t].name), juce::String(score.tracks[t].name));
            expectEquals(result.score->tracks[t].midiProgram, score.tracks[t].midiProgram);
        }
        const auto& bentBeat = result.score->tracks[0].measures[1].voices[0].beats[0];
        expect(!bentBeat.notes[0].bend.empty());
        const auto peak = std::max_element(bentBeat.notes[0].bend.begin(), bentBeat.notes[0].bend.end(),
                                           [](const CurvePoint& a, const CurvePoint& b) { return a.semitones < b.semitones; });
        expectWithinAbsoluteError(peak->semitones, 2.0f, 0.01f);
        expect(!result.score->tracks[0].measures[1].voices[0].beats[2].notes[0].tremoloBar.empty());

        beginTest("MIDI writes repeats out");
        const auto repeated = makeRichScore();
        const auto unrolled = importFrom({ asBytes(writeMidi(repeated)), {} });
        expectEquals(static_cast<int>(unrolled.score->measures.size()), static_cast<int>(playOrder(repeated.measures).size()));
    }

    // A human performance: uneven timing, overlapping and clipped notes.
    void testMidiPerformance()
    {
        beginTest("a loose performance becomes readable tab");
        juce::Random random(7);
        juce::MidiMessageSequence events;
        const auto add = [&](int pitch, double start, double length)
        {
            const auto late = random.nextInt(31) - 15;
            events.addEvent(juce::MidiMessage::noteOn(1, pitch, static_cast<juce::uint8>(90)).withTimeStamp(std::max(0.0, start + late)));
            events.addEvent(juce::MidiMessage::noteOff(1, pitch).withTimeStamp(start + length + late));
        };
        for (int i = 0; i < 16; ++i)
            add(52 + i % 5, i * 240.0, i % 2 == 0 ? 190.0 : 260.0); // eighths at 480 to the quarter
        events.sort();
        juce::MidiFile file;
        file.setTicksPerQuarterNote(480);
        file.addTrack(events);
        juce::MemoryOutputStream out;
        file.writeTo(out);

        const auto result = importFrom({ asBytes(out.getMemoryBlock()), {} });
        expect(result.score.has_value(), result.error);
        expectEquals(static_cast<int>(result.score->measures.size()), 2);
        for (const auto& measure : result.score->tracks[0].measures)
        {
            expectEquals(static_cast<int>(measure.voices[0].beats.size()), 8);
            for (const auto& beat : measure.voices[0].beats)
                expect(beat.duration == Duration { 8 } && beat.notes.size() == 1);
        }
    }

    void testFilesAndMeta()
    {
        const auto folder = juce::File::createTempFile("formats");
        expect(folder.createDirectory().wasOk());
        const auto score = makeRichScore();

        beginTest("every writable format round trips through a file and names its song");
        for (const auto& format : scoreFormats())
        {
            if (!format.canWrite)
                continue;
            for (const auto& extension : format.extensions)
            {
                const auto file = folder.getChildFile("song." + extension);
                const auto written = exportScore(score, file);
                expect(written.wasOk(), written.getErrorMessage());
                const auto result = importScore(file);
                expect(result.score.has_value(), extension + ": " + result.error);
                const auto meta = readScoreMeta(file);
                expectEquals(meta.title, juce::String::fromUTF8(score.title.c_str()), extension);
                expectEquals(meta.artist, extension.startsWith("mid") ? juce::String() : juce::String(score.artist), extension);
            }
        }

        beginTest("content decides the format, not the extension");
        const auto misnamed = folder.getChildFile("misnamed.mid");
        expect(folder.getChildFile("song.gp5").copyFileTo(misnamed));
        expectEquals(static_cast<int>(importScore(misnamed).score->tracks.size()), 4);

        beginTest("files that cannot be used say so");
        expect(importScore(folder.getChildFile("missing.gp5")).error.isNotEmpty());
        const auto junk = folder.getChildFile("junk.gp5");
        expect(junk.replaceWithText("not a tab"));
        expect(importScore(junk).error.isNotEmpty() && !importScore(junk).score);
        expect(readScoreMeta(junk).title.isEmpty());
        expect(exportScore(score, folder.getChildFile("song.xyz")).failed());

        beginTest("file choosers get every pattern once");
        expect(scoreFilePatterns(false).contains("*.gpx") && !scoreFilePatterns(true).contains("*.gpx"));
        expect(folder.deleteRecursively());
    }
};

static FormatsTests formatsTests;

} // namespace toanjam::formats

#include <atomic>
#include <thread>

#include <JuceHeader.h>

#include "PsarcFixture.h"
#include "ingest/CdlcLoader.h"
#include "ingest/SngToSong.h"
#include "score/Score.h"

namespace toanjam
{

namespace
{

using namespace ingest;
using fixture::ArchiveFile;

// Two bars of 4/4 at 120, one of 7/8 and one of 3/4, with the last bar cut short by the grid.
std::vector<RsBeat> makeBeats()
{
    std::vector<RsBeat> beats;
    auto time = 1.0f;
    const auto bar = [&](int count, float length)
    {
        for (int i = 0; i < count; ++i, time += length)
            beats.push_back({ time, i == 0 });
    };
    bar(4, 0.5f);
    bar(4, 0.5f);
    bar(7, 0.25f);
    bar(3, 0.5f);
    bar(3, 0.5f);
    bar(1, 0.5f);
    return beats;
}

RsNote single(float time, int stringIndex, int fret, std::uint32_t mask = 0, float sustain = 0.0f)
{
    RsNote note;
    note.timeSec = time;
    note.stringIndex = stringIndex;
    note.fret = fret;
    note.mask = mask;
    note.sustainSec = sustain;
    note.phraseIteration = time < 3.0f ? 0 : 1;
    return note;
}

RsNote chord(float time, int id, int notesId = -1, std::uint32_t mask = 0, float sustain = 0.0f)
{
    auto note = single(time, -1, -1, mask, sustain);
    note.chordId = id;
    note.chordNotesId = notesId;
    return note;
}

RsSng makeGuitar()
{
    RsSng sng;
    sng.beats = makeBeats();
    sng.phrases = { { 0 }, { 1 } };
    sng.phraseIterations = { { 0, 1.0f }, { 1, 3.0f } };
    sng.sections = { { "intro", 1.0f, 3.0f }, { "verse", 3.0f, 5.0f }, { "verse", 5.0f, 8.0f } };
    sng.chords = { { { -1, 0, 2, 2, 2, 0 }, { -1, -1, 1, 2, 3, -1 }, "A" }, { { 5, 7, 7, -1, -1, -1 }, { 1, 3, 4, -1, -1, -1 }, "" } };

    RsChordNotes detail;
    detail.slideTo.fill(-1);
    detail.slideUnpitchTo.fill(-1);
    detail.masks[0] = RsMask::parent;
    detail.slideTo[0] = 7;
    detail.masks[1] = RsMask::vibrato;
    detail.vibrato[1] = 80;
    detail.bends[2] = { { 4.0f, 0.0f }, { 4.2f, 2.0f } };
    sng.chordNotes = { detail };

    RsLevel easy;
    easy.difficulty = 0;
    easy.anchors = { { 1.0f, 3.0f, 2, 4 }, { 3.0f, 9.0f, 9, 4 } };
    easy.handShapes = { { 0, 1.5f, 2.5f, true } };
    easy.notes = { single(1.0f, 0, 3, RsMask::palmMute), single(1.5f, 2, 2), single(2.9996f, 5, 0, RsMask::tremolo, 0.2f),
                   single(3.0f, 0, 12) };

    RsLevel hard;
    hard.difficulty = 1;
    hard.anchors = { { 1.0f, 3.0f, 12, 4 }, { 3.0f, 5.0f, 5, 4 }, { 5.0f, 9.0f, 7, 5 } };
    hard.handShapes = { { 1, 4.0f, 4.4f, false } };
    hard.notes = { single(1.0f, 1, 12), single(3.0f, 3, 7, RsMask::hammerOn), chord(4.0f, 1, 0, RsMask::accent, 0.5f),
                   single(4.5f, 0, 7, RsMask::child, 0.3f), chord(5.0f, 0, -1, RsMask::chordFretHandMute),
                   single(5.25f, 4, 9, RsMask::pinchHarmonic), single(5.5f, 4, 9, RsMask::harmonic),
                   single(5.75f, 3, 9, RsMask::slap), single(6.0f, 3, 9, RsMask::pluck), single(6.25f, 3, 9, RsMask::tap) };
    hard.notes[7].slideUnpitchTo = 4;
    hard.notes[7].sustainSec = 0.2f;
    hard.notes[3].leftHand = 2;
    sng.levels = { easy, hard };
    sng.tuning = { -2, 0, 0, 0, 0, 0 };
    return sng;
}

RsSng makeBass()
{
    auto sng = makeGuitar();
    sng.chords.clear();
    sng.chordNotes.clear();
    sng.phrases = { { 0 } };
    sng.phraseIterations = { { 0, 1.0f } };
    sng.levels.resize(1);
    sng.levels[0].handShapes.clear();
    sng.levels[0].notes = { single(1.0f, 0, 3), single(1.5f, 3, 5) };
    for (auto& note : sng.levels[0].notes)
        note.phraseIteration = -1; // older tools leave this out
    sng.tuning = { -1, -1, -1, -1, 0, 0 };
    return sng;
}

juce::String attributes(const juce::String& arrangement, const juce::String& title, const juce::String& name,
                        const juce::String& extra)
{
    return "{\"Attributes\":{\"ArtistName\":\"Bj\\u00f6rk\",\"SongName\":\"" + title + "\",\"AlbumName\":\"Post\",\"ArrangementName\":\""
        + name + "\",\"ManifestUrn\":\"urn:database:json-db:" + arrangement + "\"" + extra + "}}";
}

void addArrangement(std::vector<ArchiveFile>& files, const juce::String& arrangement, const juce::String& title,
                    const juce::String& name, const juce::String& extra, const RsSng& sng, SngPlatform platform)
{
    const auto folder = juce::String(platform == SngPlatform::mac ? "macos/" : "generic/");
    files.push_back({ ("songs/bin/" + folder + arrangement + ".sng").toStdString(),
                      fixture::packSng(fixture::writeSng(sng), platform) });
    files.push_back({ ("manifests/songs/" + arrangement + ".json").toStdString(),
                      fixture::toBytes("{\"Entries\":{\"1\":" + attributes(arrangement, title, name, extra) + "}}") });
}

std::vector<ArchiveFile> makeSong(const juce::String& key, const juce::String& title, SngPlatform platform)
{
    std::vector<ArchiveFile> files;
    RsSng lyrics;
    lyrics.vocalCount = 2;
    addArrangement(files, key + "_vocals", title, "Vocals", {}, lyrics, platform);
    addArrangement(files, key + "_bass", title, "Bass", ",\"ArrangementProperties\":{\"pathBass\":1,\"bassPick\":1}", makeBass(), platform);
    addArrangement(files, key + "_lead2", title, "Lead", ",\"ArrangementProperties\":{\"pathLead\":1,\"represent\":0,\"bonusArr\":1}",
                   makeGuitar(), platform);
    addArrangement(files, key + "_lead", title, "Lead",
                   ",\"ArrangementProperties\":{\"pathLead\":1,\"represent\":1},\"Tone_Base\":\"b\",\"CentOffset\":-100.0,\"Tones\":["
                   "{\"Name\":\"a\",\"ToneDescriptors\":[\"$[1]CLEAN\"]},{\"Name\":\"b\",\"ToneDescriptors\":[\"$[2]DISTORTION\"]}]",
                   makeGuitar(), platform);
    files.push_back({ ("songs/arr/" + key + "_showlights.xml").toStdString(), fixture::toBytes("<showlights/>") });
    return files;
}

} // namespace

class IngestTests final : public juce::UnitTest
{
public:
    IngestTests() : juce::UnitTest("Rocksmith import", "ingest") {}

    void runTest() override
    {
        const juce::TemporaryFile temp;
        folder_ = temp.getFile();
        folder_.createDirectory();

        testWholeSong();
        testNames();
        testSwappedGuitars();
        testArrangement();
        testPhrases();
        testCapo();
        testBass();
        testPacks();
        testBadFiles();
        testThreads();

        folder_.deleteRecursively();
    }

private:
    juce::File write(const juce::String& fileName, const std::vector<ArchiveFile>& files, bool encrypted = true)
    {
        const auto file = folder_.getChildFile(fileName);
        const auto bytes = fixture::writePsarc(files, encrypted);
        file.replaceWithData(bytes.data(), bytes.size());
        return file;
    }

    // Loads one lead arrangement straight from its chart.
    Song loadLead(const RsSng& sng)
    {
        std::vector<ArchiveFile> files;
        addArrangement(files, "one_lead", "One", "Lead", {}, sng, SngPlatform::pc);
        auto result = loadImportedSong(write("one.psarc", files));
        expectEquals(juce::String(result.error), juce::String());
        return std::move(result.song);
    }

    const Note* find(const Track& track, double time, int stringIndex)
    {
        for (const auto& note : track.notes)
            if (std::abs(note.timeSec - time) < 0.001 && note.stringIndex == stringIndex)
                return &note;
        expect(false, "no note at " + juce::String(time) + " on string " + juce::String(stringIndex));
        static const Note none;
        return &none;
    }

    void testWholeSong()
    {
        for (const auto platform : { SngPlatform::pc, SngPlatform::mac })
        {
            const auto mac = platform == SngPlatform::mac;
            beginTest(mac ? "Mac archive" : "PC archive");
            const auto file = write(mac ? "song_m.psarc" : juce::String::fromUTF8("s\xc3\xb6ng_p.psarc"),
                                    makeSong("bjork", "Army of Me", platform), !mac);
            const auto result = loadImportedSong(file);
            expectEquals(juce::String(result.error), juce::String());
            expect(!result.audioError.empty(), "there is no recording in it");
            const auto& song = result.song;
            expectEquals(juce::String(song.title), juce::String("Army of Me"));
            expectEquals(juce::String(song.artist), juce::String::fromUTF8("Bj\xc3\xb6rk"));
            expectEquals(juce::String(song.album), juce::String("Post"));

            expectEquals(static_cast<int>(song.tracks.size()), 3);
            if (song.tracks.size() != 3)
                return;
            expectEquals(juce::String(song.tracks[0].name), juce::String("Lead"));
            expectEquals(juce::String(song.tracks[1].name), juce::String("Lead (bonus)"));
            expectEquals(juce::String(song.tracks[2].name), juce::String("Bass"));
            expect(song.tracks[0].role == TrackRole::lead && song.tracks[2].role == TrackRole::bass);
            expectEquals(song.tracks[0].midiProgram, 30);
            expectEquals(song.tracks[2].midiProgram, 34);
            // Two semitones down on the low string, and the whole recording one lower.
            expect(song.tracks[0].tuningMidi == std::vector<int> { 37, 44, 49, 54, 58, 63 });

            expectEquals(static_cast<int>(song.beats.size()), 22);
            expectEquals(song.beats[8].measureIndex, 2);
            expectEquals(song.beats[14].beatInMeasure, 6);
            expectEquals(static_cast<int>(song.timeSignatures.size()), 3);
            expectEquals(song.timeSignatures[1].numerator, 7);
            expectEquals(song.timeSignatures[1].denominator, 8);
            expectEquals(song.timeSignatures[2].numerator, 3);
            expectEquals(static_cast<int>(song.tempoMap.size()), 1);
            expectEquals(song.tempoMap[0].bpm, 120.0);

            expectEquals(static_cast<int>(song.sections.size()), 3);
            expectEquals(juce::String(song.sections[0].name), juce::String("Intro"));
            expectEquals(juce::String(song.sections[2].name), juce::String("Verse 2"));
        }
        expectEquals(folder_.getNumberOfChildFiles(juce::File::findFilesAndDirectories), 2, "nothing is written next to the songs");
    }

    void testNames()
    {
        beginTest("parts are named after what they are");
        const juce::String bassTone = "\"Tones\":[{\"Name\":\"b\",\"ToneDescriptors\":[\"$[1]BASS\"]}]";
        const juce::String standard = "\"Tuning\":{\"string0\":0,\"string1\":0,\"string2\":0,\"string3\":0,\"string4\":0,\"string5\":0}";
        const juce::String dropped = "\"Tuning\":{\"string0\":-2,\"string1\":0,\"string2\":0,\"string3\":0,\"string4\":0,\"string5\":0}";
        std::vector<ArchiveFile> files;
        // Filed as a combo part, on the lead path.
        addArrangement(files, "n_lead", "Names", "Combo", ",\"ArrangementProperties\":{\"pathLead\":1,\"represent\":1}," + standard,
                       makeGuitar(), SngPlatform::pc);
        addArrangement(files, "n_lead2", "Names", "Lead", ",\"ArrangementProperties\":{\"pathLead\":1,\"represent\":0}," + dropped,
                       makeGuitar(), SngPlatform::pc);
        // A bass filed under lead, and a manifest with a comma too many.
        addArrangement(files, "n_lead3", "Names", "Lead", ",\"ArrangementProperties\":{\"pathLead\":1,\"bonusArr\":1,}," + bassTone,
                       makeBass(), SngPlatform::pc);
        const auto song = loadImportedSong(write("names.psarc", files)).song;
        expectEquals(static_cast<int>(song.tracks.size()), 3);
        if (song.tracks.size() != 3)
            return;
        expectEquals(juce::String(song.tracks[0].name), juce::String("Lead"));
        expectEquals(juce::String(song.tracks[1].name), juce::String("Lead (alternate, Drop D)"));
        expectEquals(juce::String(song.tracks[2].name), juce::String("Bass (bonus)"));
        expect(song.tracks[2].role == TrackRole::bass);
        expectEquals(static_cast<int>(song.tracks[2].tuningMidi.size()), 4);

        beginTest("the instrument is the tone most notes are played with");
        auto chart = makeGuitar();
        chart.toneChanges = { { chart.levels.back().notes.front().timeSec + 0.1f, 1 } };
        files.clear();
        addArrangement(files, "t_lead", "Tones", "Lead",
                       ",\"Tone_Base\":\"Intro\",\"Tone_A\":\"Intro\",\"Tone_B\":\"Loud\",\"Tones\":["
                       "{\"Name\":\"Intro\",\"ToneDescriptors\":[\"$[1]TREMOLO\"]},{\"Name\":\"loud\",\"ToneDescriptors\":[\"$[2]DISTORTION\"]}]",
                       chart, SngPlatform::pc);
        expectEquals(loadImportedSong(write("tones.psarc", files)).song.tracks.at(0).midiProgram, 30);
    }

    void testSwappedGuitars()
    {
        const auto part = [](TrackRole role, const char* label, int fret, bool chords)
        {
            Track track;
            track.role = role;
            track.name = label;
            track.tuningMidi = { 40, 45, 50, 55, 59, 64 };
            for (int i = 0; i < 60; ++i)
                for (int string = 5; string >= (chords ? 3 : 5); --string)
                {
                    Note note;
                    note.timeSec = i * 0.25;
                    note.stringIndex = chords ? string - 3 : string;
                    note.fret = fret;
                    track.notes.insert(track.notes.begin() + static_cast<std::ptrdiff_t>(i * (chords ? 3 : 1)), note);
                }
            return track;
        };

        beginTest("a melody filed as rhythm becomes the lead");
        Song song;
        song.tracks = { part(TrackRole::lead, "Lead", 2, true), part(TrackRole::rhythm, "Rhythm", 12, false) };
        fixSwappedGuitars(song);
        expectEquals(juce::String(song.tracks[0].name), juce::String("Lead"));
        expect(song.tracks[0].role == TrackRole::lead && song.tracks[1].role == TrackRole::rhythm);
        expectEquals(song.tracks[0].notes.front().fret, 12);

        beginTest("anything less clear stays as it was filed");
        for (const auto& rhythm : { part(TrackRole::rhythm, "Rhythm", 12, true), part(TrackRole::rhythm, "Rhythm", 0, false),
                                    part(TrackRole::rhythm, "Rhythm", 2, true) })
        {
            song.tracks = { part(TrackRole::lead, "Lead", rhythm.notes[0].fret == 0 ? 17 : 2, true), rhythm };
            const auto before = song.tracks[0].notes.front().fret;
            fixSwappedGuitars(song);
            expectEquals(song.tracks[0].notes.front().fret, before);
        }
        song.tracks = { part(TrackRole::lead, "Lead", 2, true), part(TrackRole::lead, "Lead (bonus)", 2, true),
                        part(TrackRole::rhythm, "Rhythm", 12, false) };
        fixSwappedGuitars(song);
        expectEquals(song.tracks[0].notes.front().fret, 2);
    }

    void testArrangement()
    {
        beginTest("notes, chords and techniques");
        const auto song = loadLead(makeGuitar());
        const auto& track = song.tracks[0];

        const auto* slider = find(track, 4.0, 0);
        expectEquals(slider->fret, 5);
        expectEquals(slider->slideTo, 7);
        expect(hasTechnique(slider->techniques, Technique::slide) && hasTechnique(slider->techniques, Technique::linkNext));
        expect(hasTechnique(slider->techniques, Technique::accent) && hasTechnique(slider->techniques, Technique::chord));
        expect(slider->velocity > find(track, 3.0, 3)->velocity);
        expectEquals(slider->leftHandFinger, 1);
        expect(hasTechnique(find(track, 4.0, 1)->techniques, Technique::vibrato));
        expect(!hasTechnique(find(track, 4.0, 1)->techniques, Technique::slide), "each string keeps its own detail");
        const auto* bent = find(track, 4.0, 2);
        expect(hasTechnique(bent->techniques, Technique::bend));
        expectEquals(bent->maxBend, 2.0f);
        expectEquals(static_cast<int>(bent->bends.size()), 2);
        expectWithinAbsoluteError(bent->bends[1].timeSec, 4.2, 1.0e-4);
        expect(hasTechnique(find(track, 4.5, 0)->techniques, Technique::legato));
        expectEquals(find(track, 4.5, 0)->leftHandFinger, 2);

        for (int s = 1; s < 6; ++s)
            expect(hasTechnique(find(track, 5.0, s)->techniques, Technique::mute));
        const auto* pinch = find(track, 5.25, 4);
        expect(hasTechnique(pinch->techniques, Technique::pinchHarmonic) && hasTechnique(pinch->techniques, Technique::harmonic));
        const auto* natural = find(track, 5.5, 4);
        expect(hasTechnique(natural->techniques, Technique::harmonic) && !hasTechnique(natural->techniques, Technique::pinchHarmonic));
        const auto* slapped = find(track, 5.75, 3);
        expect(hasTechnique(slapped->techniques, Technique::slap) && hasTechnique(slapped->techniques, Technique::unpitchedSlide));
        expectEquals(slapped->slideUnpitchTo, 4);
        expect(hasTechnique(find(track, 6.0, 3)->techniques, Technique::pop));
        expect(hasTechnique(find(track, 6.25, 3)->techniques, Technique::tap));
        expect(hasTechnique(find(track, 3.0, 3)->techniques, Technique::hammerOn));

        beginTest("chord shapes, spans and hand positions");
        expectEquals(static_cast<int>(track.chordTemplates.size()), 2);
        expectEquals(juce::String(track.chordTemplates[0].name), juce::String("A"));
        expect(track.chordTemplates[0].frets == std::vector<int> { -1, 0, 2, 2, 2, 0 });
        expect(track.chordTemplates[0].fingers == std::vector<int> { -1, -1, 1, 2, 3, -1 });
        expectEquals(static_cast<int>(track.chordSpans.size()), 2);
        expect(track.chordSpans[0].arpeggio && !track.chordSpans[1].arpeggio);
        expectEquals(track.chordSpans[1].chordId, 1);
        expectEquals(find(track, 1.5, 2)->leftHandFinger, 1, "picked notes borrow the held shape's fingering");

        expectEquals(static_cast<int>(track.handPositions.size()), 3);
        expectEquals(track.handPositions[0].fret, 2);
        expectWithinAbsoluteError(track.handPositions[0].endSec, 3.0, 1.0e-4);
        expectEquals(track.handPositions[2].width, 5);
    }

    void testPhrases()
    {
        beginTest("each phrase plays its own hardest level, edges included");
        const auto song = loadLead(makeGuitar());
        const auto& notes = song.tracks[0].notes;
        // The first phrase only exists at the easy level; its last note is a hair before the edge.
        expectEquals(notes[0].fret, 3);
        expect(hasTechnique(notes[0].techniques, Technique::palmMute));
        expect(hasTechnique(find(song.tracks[0], 2.9996, 5)->techniques, Technique::tremoloPicking));
        expectEquals(static_cast<int>(std::count_if(notes.begin(), notes.end(), [](const Note& n) { return n.timeSec < 3.5; })), 4);
        expectEquals(static_cast<int>(notes.size()), 4 + 3 + 1 + 5 + 5);
        expect(std::is_sorted(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.timeSec < b.timeSec; }));

        beginTest("doubled notes on one string are played once");
        auto doubled = makeGuitar();
        doubled.levels[1].notes.push_back(single(6.2535f, 3, 9));
        expectEquals(static_cast<int>(loadLead(doubled).tracks[0].notes.size()), static_cast<int>(notes.size()));
    }

    void testCapo()
    {
        beginTest("frets count from the capo");
        auto sng = makeGuitar();
        sng.capo = 1;
        const auto track = loadLead(sng).tracks[0];
        expectEquals(track.capo, 1);
        expectEquals(find(track, 1.0, 0)->fret, 2);
        expectEquals(find(track, 2.9996, 5)->fret, 0);
        expectEquals(find(track, 4.0, 0)->slideTo, 6);
        expect(track.chordTemplates[0].frets == std::vector<int> { -1, 0, 1, 1, 1, 0 });
        expectEquals(track.handPositions[0].fret, 1);

        // A note behind the capo proves the chart was already written that way.
        sng.capo = 2;
        expectEquals(find(loadLead(sng).tracks[0], 1.0, 0)->fret, 3);
    }

    void testBass()
    {
        beginTest("basses have their own octave and string count");
        std::vector<ArchiveFile> files;
        const auto pathBass = juce::String(",\"ArrangementProperties\":{\"pathBass\":1}");
        addArrangement(files, "two_bass", "Two", "Bass", pathBass, makeBass(), SngPlatform::pc);
        auto song = loadImportedSong(write("two.psarc", files)).song;
        expect(song.tracks[0].tuningMidi == std::vector<int> { 27, 32, 37, 42 });
        expectEquals(static_cast<int>(song.tracks[0].notes.size()), 2);

        auto five = makeBass();
        five.levels[0].notes.push_back(single(2.0f, 4, 5));
        files.clear();
        addArrangement(files, "two_bass", "Two", "Bass", pathBass, five, SngPlatform::pc);
        song = loadImportedSong(write("two.psarc", files)).song;
        expect(song.tracks[0].tuningMidi == std::vector<int> { 27, 32, 37, 42, 47 });
        expectEquals(static_cast<int>(song.tracks[0].notes.size()), 3);
    }

    void testPacks()
    {
        beginTest("packs list their songs and open any of them");
        auto files = makeSong("first", "First", SngPlatform::pc);
        const auto second = makeSong("second", "Second", SngPlatform::pc);
        files.insert(files.end(), second.begin(), second.end());
        files.push_back({ "manifests/songs/songs.hsan",
                          fixture::toBytes("{\"Entries\":{\"1\":" + attributes("first_lead", "First!", "Lead", {}) + "}}") });
        const auto file = write("pack.psarc", files);

        const auto list = listCdlcSongs(file);
        expectEquals(static_cast<int>(list.songs.size()), 2);
        expectEquals(juce::String(list.songs[0].title), juce::String("First!"), "the index comes first");
        expectEquals(juce::String(list.songs[1].title), juce::String("Second"), "without one, the song's own manifest does");
        const auto loaded = loadImportedSong(file, list.songs[1].key);
        expectEquals(juce::String(loaded.song.title), juce::String("Second"));
        expectEquals(static_cast<int>(loaded.song.tracks.size()), 3);
        expectEquals(juce::String(loadImportedSong(file).song.title), juce::String("First!"));
        expect(!loadImportedSong(file, "third").ok());
        expectEquals(juce::String(readCdlcMeta(file).title), juce::String("First!"));
    }

    void testBadFiles()
    {
        beginTest("damaged and unrelated files are refused with a message");
        const auto good = fixture::writePsarc(makeSong("bad", "Bad", SngPlatform::pc), true);
        const auto file = folder_.getChildFile("bad.psarc");
        for (const auto size : { std::size_t { 0 }, std::size_t { 20 }, std::size_t { 300 }, good.size() / 3 })
        {
            file.replaceWithData(good.data(), size);
            expect(!loadImportedSong(file).ok(), juce::String(static_cast<int>(size)));
            readCdlcMeta(file);
        }
        file.replaceWithText("this is not an archive at all, only text");
        expect(!loadImportedSong(file).ok());
        expect(!loadImportedSong(folder_.getChildFile("missing.psarc")).ok());
        expect(!loadImportedSong(write("lyrics.psarc", { { "gfxassets/art.dds", { 1, 2, 3 } } })).ok());

        juce::Random random(7);
        for (int round = 0; round < 60; ++round)
        {
            auto broken = good;
            for (int i = 0; i <= round / 4; ++i)
                broken[static_cast<std::size_t>(random.nextInt(static_cast<int>(broken.size())))] ^=
                    static_cast<std::uint8_t>(1 + random.nextInt(255));
            file.replaceWithData(broken.data(), broken.size());
            loadImportedSong(file); // any result is fine as long as it returns
        }
    }

    void testThreads()
    {
        beginTest("several songs can load at once");
        const auto file = write("shared.psarc", makeSong("shared", "Shared", SngPlatform::pc));
        std::vector<std::thread> threads;
        std::atomic<int> right { 0 };
        for (int i = 0; i < 4; ++i)
            threads.emplace_back([&] { right += loadImportedSong(file).song.tracks.size() == 3 ? 1 : 0; });
        for (auto& thread : threads)
            thread.join();
        expectEquals(right.load(), 4);
    }

    juce::File folder_;
};

static IngestTests ingestTests;

} // namespace toanjam

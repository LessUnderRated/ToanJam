#include <JuceHeader.h>

#include <set>

#include "editor/CurveEditor.h"
#include "editor/EditorComponent.h"
#include "editor/ScoreClip.h"
#include "editor/TrackPropertiesPanel.h"
#include "scoreview/Rhythm.h"

namespace toanjam
{

namespace
{
ScoreNote makeNote(int string, int fret)
{
    ScoreNote note;
    note.stringIndex = string;
    note.fret = fret;
    return note;
}

Beat makeBeat(int denominator, std::vector<ScoreNote> notes, int dots = 0)
{
    Beat beat;
    beat.duration = { denominator, dots };
    beat.notes = std::move(notes);
    return beat;
}

std::vector<Beat>& beatsOf(Score& score, int measure, int voice = 0)
{
    return score.tracks[0].measures[static_cast<std::size_t>(measure)].voices[static_cast<std::size_t>(voice)].beats;
}

// Four quarters on the G string, frets 1 to 4, in every measure.
Score quarters(int measures)
{
    auto score = makeEmptyScore(measures);
    for (int m = 0; m < measures; ++m)
        for (int fret = 1; fret <= 4; ++fret)
            beatsOf(score, m).push_back(makeBeat(4, { makeNote(3, fret) }));
    return score;
}

edits::BeatRange range(edits::BeatAddress first, edits::BeatAddress last)
{
    return { 0, 0, first, last };
}
} // namespace

class ScoreEditTests final : public juce::UnitTest
{
public:
    ScoreEditTests() : juce::UnitTest("Score edits", "editor") {}

    void runTest() override
    {
        notesAndBeats();
        rhythm();
        ties();
        techniques();
        pitch();
        measures();
        tracks();
        clipboard();
    }

private:
    void notesAndBeats()
    {
        beginTest("a fret replaces, adds to the chord in string order, or appends a beat");
        auto score = makeEmptyScore(1);
        const auto eighth = makeBeat(8, {});
        edits::setFret(score, 0, 0, { 0, 0 }, 3, 5, eighth);
        edits::setFret(score, 0, 0, { 0, 0 }, 1, 7, eighth);
        edits::setFret(score, 0, 0, { 0, 0 }, 3, 6, eighth);
        expectEquals(static_cast<int>(beatsOf(score, 0).size()), 1);
        const auto& chord = beatsOf(score, 0)[0];
        expectEquals(chord.duration.denominator, 8);
        expectEquals(static_cast<int>(chord.notes.size()), 2);
        expectEquals(chord.notes[0].stringIndex, 1);
        expectEquals(chord.notes[1].fret, 6);
        edits::setFret(score, 0, 0, { 0, 3 }, 0, 1, eighth); // not next to the last beat
        expectEquals(static_cast<int>(beatsOf(score, 0).size()), 1);

        beginTest("removing a note leaves a rest, deleting beats closes the gap over bar lines");
        score = quarters(3);
        edits::removeNotes(score, { range({ 0, 1 }, { 0, 1 }), 3 });
        expect(beatsOf(score, 0)[1].isRest());
        expectEquals(static_cast<int>(beatsOf(score, 0).size()), 4);
        edits::deleteBeats(score, range({ 0, 2 }, { 2, 0 }));
        expectEquals(static_cast<int>(beatsOf(score, 0).size()), 2);
        expectEquals(static_cast<int>(beatsOf(score, 1).size()), 0);
        expectEquals(static_cast<int>(beatsOf(score, 2).size()), 3);
    }

    void rhythm()
    {
        beginTest("changing a value leaves its neighbours alone and shows as a wrong length");
        auto score = quarters(1);
        const auto& header = score.measures[0];
        const auto& voice = score.tracks[0].measures[0].voices[0];
        expect(measureFill(voice, header) == MeasureFill::exact);
        edits::setDuration(score, range({ 0, 0 }, { 0, 0 }), 8);
        expect(measureFill(voice, header) == MeasureFill::underfull);
        expectEquals(beatsOf(score, 0)[1].duration.denominator, 4);
        edits::setDuration(score, range({ 0, 0 }, { 0, 0 }), 2);
        expect(measureFill(voice, header) == MeasureFill::overfull);

        beginTest("stepping stops at a whole and a 64th");
        for (int i = 0; i < 9; ++i)
            edits::stepDuration(score, range({ 0, 0 }, { 0, 0 }), true);
        expectEquals(beatsOf(score, 0)[0].duration.denominator, 1);
        for (int i = 0; i < 9; ++i)
            edits::stepDuration(score, range({ 0, 0 }, { 0, 0 }), false);
        expectEquals(beatsOf(score, 0)[0].duration.denominator, 64);

        beginTest("tuplets fill their beats exactly, septuplets included");
        expectEquals(edits::tupletSpaceFor(3), 2);
        expectEquals(edits::tupletSpaceFor(5), 4);
        expectEquals(edits::tupletSpaceFor(7), 4);
        expectEquals(edits::tupletSpaceFor(9), 8);
        score = makeEmptyScore(1);
        for (int i = 0; i < 14; ++i)
            beatsOf(score, 0).push_back(makeBeat(8, { makeNote(2, i) }));
        edits::setTuplet(score, range({ 0, 0 }, { 0, 13 }), 7, 4);
        const auto spans = beatSpans(score.tracks[0].measures[0].voices[0]);
        expectEquals(spans[7].start, 1920);
        expectEquals(spans.back().end(), 3840);
        expect(measureFill(score.tracks[0].measures[0].voices[0], score.measures[0]) == MeasureFill::exact);
    }

    void ties()
    {
        beginTest("a tie copies the pitch before it, across a bar line, and a rest takes the whole chord");
        auto score = quarters(2);
        expect(edits::tie(score, { range({ 1, 0 }, { 1, 0 }), 3 }));
        expect(beatsOf(score, 1)[0].notes[0].tied);
        expectEquals(beatsOf(score, 1)[0].notes[0].fret, 4);

        beatsOf(score, 0)[0].notes = { makeNote(1, 2), makeNote(2, 2) };
        beatsOf(score, 0)[1].notes.clear();
        expect(edits::tie(score, { range({ 0, 1 }, { 0, 1 }), 5 }));
        expectEquals(static_cast<int>(beatsOf(score, 0)[1].notes.size()), 2);
        expect(beatsOf(score, 0)[1].notes[1].tied);

        expect(!edits::tie(score, { range({ 0, 0 }, { 0, 0 }), 1 })); // nothing before the first beat
        edits::untie(score, { range({ 1, 0 }, { 1, 0 }), 3 });
        expect(!beatsOf(score, 1)[0].notes[0].tied);
    }

    void techniques()
    {
        beginTest("fields and technique bits stay in step");
        auto score = quarters(1);
        const edits::NoteTarget all { range({ 0, 0 }, { 0, 3 }) };
        const auto& note = beatsOf(score, 0)[2].notes[0];
        edits::setBend(score, all, { { 0.0f, 0.0f }, { 1.0f, 2.0f } });
        expect(hasTechnique(note.techniques, Technique::bend) && note.bend.size() == 2);
        edits::setBend(score, all, {});
        expect(!hasTechnique(note.techniques, Technique::bend));
        edits::setSlide(score, all, SlideType::outDown);
        expect(hasTechnique(note.techniques, Technique::unpitchedSlide) && !hasTechnique(note.techniques, Technique::slide));
        edits::setSlide(score, all, SlideType::shift);
        expect(!hasTechnique(note.techniques, Technique::unpitchedSlide) && hasTechnique(note.techniques, Technique::slide));
        edits::setHarmonic(score, all, HarmonicType::pinch);
        expect(hasTechnique(note.techniques, Technique::harmonic) && hasTechnique(note.techniques, Technique::pinchHarmonic));
        edits::setTrill(score, all, 2, 32);
        expectEquals(note.trillFret, note.fret + 2);

        beginTest("what cannot sound together replaces each other");
        edits::setTechnique(score, all, Technique::slap, true);
        edits::setTechnique(score, all, Technique::pop, true);
        edits::setTechnique(score, all, Technique::palmMute, true);
        expect(!hasTechnique(note.techniques, Technique::slap));
        expect(hasTechnique(note.techniques, Technique::pop) && hasTechnique(note.techniques, Technique::palmMute));

        beginTest("a hammer becomes a pull-off when the fret goes down");
        score = quarters(1);
        beatsOf(score, 0)[2].notes[0].fret = 0;
        edits::setHammer(score, { range({ 0, 1 }, { 0, 2 }) }, true);
        expect(hasTechnique(beatsOf(score, 0)[1].notes[0].techniques, Technique::hammerOn));
        expect(hasTechnique(beatsOf(score, 0)[2].notes[0].techniques, Technique::pullOff));
        expect(!hasTechnique(beatsOf(score, 0)[2].notes[0].techniques, Technique::hammerOn));
    }

    void pitch()
    {
        beginTest("transposing moves every note or none");
        auto score = quarters(1);
        const edits::NoteTarget all { range({ 0, 0 }, { 0, 3 }) };
        expect(edits::transpose(score, all, 12));
        expectEquals(beatsOf(score, 0)[0].notes[0].fret, 13);
        expect(!edits::transpose(score, all, -14)); // fret 13 fits nowhere below
        expectEquals(beatsOf(score, 0)[3].notes[0].fret, 16);

        beginTest("changing string keeps the pitch, over the major third of the B string too");
        score = makeEmptyScore(1);
        beatsOf(score, 0) = { makeBeat(4, { makeNote(3, 7) }) };
        const edits::NoteTarget one { range({ 0, 0 }, { 0, 0 }), 3 };
        expect(edits::moveToString(score, one, 1));
        expectEquals(beatsOf(score, 0)[0].notes[0].stringIndex, 4);
        expectEquals(beatsOf(score, 0)[0].notes[0].fret, 3);
        expect(!edits::moveToString(score, { range({ 0, 0 }, { 0, 0 }), 4 }, 1)); // would need fret -2

        beginTest("a chord moves strings together, a single note does not land on another");
        beatsOf(score, 0) = { makeBeat(4, { makeNote(0, 7), makeNote(1, 7) }) };
        expect(!edits::moveToString(score, { range({ 0, 0 }, { 0, 0 }), 0 }, 1));
        expect(edits::moveToString(score, { range({ 0, 0 }, { 0, 0 }) }, 1));
        expectEquals(beatsOf(score, 0)[0].notes[0].stringIndex, 1);
        expectEquals(beatsOf(score, 0)[0].notes[1].stringIndex, 2);
        expectEquals(beatsOf(score, 0)[0].notes[1].fret, 2);
    }

    void measures()
    {
        beginTest("inserted measures copy signatures and push sync points along");
        auto score = quarters(4);
        edits::setTimeSignature(score, 1, 3, 7, 8);
        edits::setKeySignature(score, 1, 3, -3, true);
        score.syncPoints = { { 0, 0.0 }, { 2, 5.0 } };
        edits::insertMeasures(score, 2, 2);
        expectEquals(static_cast<int>(score.measures.size()), 6);
        expectEquals(static_cast<int>(score.tracks[0].measures.size()), 6);
        expectEquals(score.measures[3].numerator, 7);
        expectEquals(score.measures[3].keySignature, -3);
        expectEquals(score.syncPoints[1].measureIndex, 4);
        expect(beatsOf(score, 2).empty() && beatsOf(score, 4).size() == 4);

        beginTest("deleting measures keeps the tempo of what follows");
        score = quarters(4);
        score.syncPoints = { { 1, 2.0 }, { 3, 6.0 } };
        edits::setTempo(score, 1, 90.0);
        edits::deleteMeasures(score, 1, 2);
        expectEquals(static_cast<int>(score.measures.size()), 2);
        expectEquals(score.tempoAt(1), 90.0);
        expectEquals(score.tempoAt(0), 120.0);
        expectEquals(static_cast<int>(score.syncPoints.size()), 1);
        expectEquals(score.syncPoints[0].measureIndex, 1);
        edits::setTempo(score, 1, 70.0);
        edits::deleteMeasures(score, 0, 0);
        expectEquals(score.tempoAt(0), 70.0);
        edits::deleteMeasures(score, 0, 0);
        expectEquals(static_cast<int>(score.measures.size()), 1); // never empty
        expect(beatsOf(score, 0).empty());

        beginTest("a signature change runs to the next one");
        score = quarters(5);
        edits::setTimeSignature(score, 3, 4, 3, 4);
        expectEquals(edits::endOfTimeSignature(score, 1), 2);
        expectEquals(edits::endOfTimeSignature(score, 3), 4);
    }

    void tracks()
    {
        beginTest("a seventh string goes underneath and notes keep their pitch");
        auto score = quarters(1);
        auto properties = edits::propertiesOf(score.tracks[0]);
        properties.tuningMidi = { 35, 40, 45, 50, 55, 59, 64 };
        edits::applyProperties(score.tracks[0], properties);
        expectEquals(beatsOf(score, 0)[0].notes[0].stringIndex, 4);

        beginTest("a high bass string goes on top");
        auto bass = quarters(1).tracks[0];
        bass.tuningMidi = { 28, 33, 38, 43 };
        properties = edits::propertiesOf(bass);
        properties.tuningMidi = { 28, 33, 38, 43, 48 };
        edits::applyProperties(bass, properties);
        expectEquals(bass.measures[0].voices[0].beats[0].notes[0].stringIndex, 3);

        beginTest("losing strings drops only the notes on them");
        properties.tuningMidi = { 33, 38, 43, 48 };
        bass.measures[0].voices[0].beats[1].notes = { makeNote(0, 1), makeNote(2, 1) };
        edits::applyProperties(bass, properties);
        expectEquals(static_cast<int>(bass.measures[0].voices[0].beats[1].notes.size()), 1);
        expectEquals(bass.measures[0].voices[0].beats[1].notes[0].stringIndex, 1);

        beginTest("tracks move, clone and never run out");
        score = makeEmptyScore(2);
        edits::addTrack(score, 1, { "B" });
        edits::addTrack(score, 2, { "C" });
        expectEquals(static_cast<int>(score.tracks[2].measures.size()), 2);
        edits::moveTrack(score, 0, 2);
        expectEquals(juce::String(score.tracks[0].name), juce::String("B"));
        expectEquals(juce::String(score.tracks[2].name), juce::String("Guitar"));
        edits::cloneTrack(score, 0);
        expectEquals(juce::String(score.tracks[1].name), juce::String("B copy"));
        for (int i = 0; i < 6; ++i)
            edits::deleteTrack(score, 0);
        expectEquals(static_cast<int>(score.tracks.size()), 1);
    }

    void clipboard()
    {
        beginTest("pasted beats replace exactly the time they cover");
        auto score = quarters(2);
        std::vector<Beat> two { makeBeat(8, { makeNote(0, 9) }), makeBeat(8, { makeNote(0, 10) }) };
        const auto after = edits::pasteBeats(score, 0, 0, { 0, 1 }, two);
        expectEquals(static_cast<int>(beatsOf(score, 0).size()), 5);
        expectEquals(beatsOf(score, 0)[1].notes[0].fret, 9);
        expectEquals(beatsOf(score, 0)[3].notes[0].fret, 3);
        expect(after == edits::BeatAddress { 0, 3 });
        expect(measureFill(score.tracks[0].measures[0].voices[0], score.measures[0]) == MeasureFill::exact);

        beginTest("a paste that ends inside an old beat leaves a rest up to the next one");
        score = quarters(1);
        edits::pasteBeats(score, 0, 0, { 0, 0 }, { makeBeat(8, { makeNote(0, 9) }) });
        expect(beatsOf(score, 0)[1].isRest());
        expectEquals(beatsOf(score, 0)[2].notes[0].fret, 2);

        beginTest("a paste over the bar line is split and tied, adding measures at the end");
        score = quarters(1);
        edits::pasteBeats(score, 0, 0, { 0, 3 }, { makeBeat(2, { makeNote(5, 12) }, 1) });
        expectEquals(static_cast<int>(score.measures.size()), 2);
        expectEquals(beatsOf(score, 0)[3].duration.denominator, 4);
        expect(!beatsOf(score, 0)[3].notes[0].tied);
        expectEquals(beatsOf(score, 1)[0].duration.denominator, 2);
        expect(beatsOf(score, 1)[0].notes[0].tied);
        expect(measureFill(score.tracks[0].measures[1].voices[0], score.measures[1]) == MeasureFill::exact);

        beginTest("whole measures copy as measures, with their headers when all tracks go");
        score = quarters(3);
        score.measures[1].label = "Verse";
        expect(edits::copyBeats(score, range({ 1, 0 }, { 1, 3 })).isMeasures());
        expect(!edits::copyBeats(score, range({ 1, 0 }, { 1, 2 })).isMeasures());
        edits::pasteMeasures(score, 0, 2, edits::copyMeasures(score, 0, 1), false);
        expectEquals(static_cast<int>(score.measures.size()), 4);
        expectEquals(juce::String(score.measures[3].label), juce::String("Verse"));
        edits::pasteMeasures(score, 0, 0, edits::copyMeasures(score, 3, 3), true);
        expectEquals(static_cast<int>(score.measures.size()), 5);
        expectEquals(juce::String(score.measures[0].label), juce::String("Verse"));
    }
};

static ScoreEditTests scoreEditTests;

class EditorControllerTests final : public juce::UnitTest
{
public:
    EditorControllerTests() : juce::UnitTest("Editor controller", "editor") {}

    void runTest() override
    {
        SongDocument document;
        TransportEngine transport;
        EditorController c(document, transport);
        const auto beat = [&](int m, int b) { return edits::beatAt(c.score(), 0, 0, { m, b }); };

        beginTest("two quick digits make one fret and one undo step");
        document.openScore(makeEmptyScore(2));
        c.typeDigit(1, 0.0);
        c.typeDigit(2, 300.0);
        expectEquals(beat(0, 0)->notes[0].fret, 12);
        c.typeDigit(3, 5000.0);
        expectEquals(beat(0, 0)->notes[0].fret, 3);
        document.undo();
        expectEquals(beat(0, 0)->notes[0].fret, 12);
        document.undo();
        expect(beat(0, 0) == nullptr);
        c.typeDigit(3, 9000.0);
        c.typeDigit(9, 9100.0); // 39 is off the neck
        expectEquals(beat(0, 0)->notes[0].fret, 9);

        beginTest("typing along fills a measure, then moves on, and the song grows at the end");
        document.openScore(makeEmptyScore(1));
        c.setDenominator(4);
        for (int i = 0; i < 5; ++i)
        {
            c.typeDigit(i, 10000.0 * (i + 1));
            c.moveByBeat(1, false);
        }
        expectEquals(static_cast<int>(c.score().measures.size()), 2);
        expect(measureFill(c.score().tracks[0].measures[0].voices[0], c.score().measures[0]) == MeasureFill::exact);
        expectEquals(beat(1, 0)->notes[0].fret, 4);
        expectEquals(beat(1, 0)->duration.denominator, 4);

        beginTest("the palette sees what the selection has in common");
        document.openScore(quarters(1));
        c.moveByString(3);
        expectEquals(c.state().notes, 1);
        c.toggleTechnique(Technique::palmMute, "Palm mute");
        expect(c.state().has(Technique::palmMute));
        expectEquals(document.undoName(), juce::String("Palm mute"));
        c.moveByBeat(1, true);
        expectEquals(c.state().beats, 2);
        expect(!c.state().has(Technique::palmMute)); // only one of the two
        c.toggleTechnique(Technique::palmMute, "Palm mute");
        expect(c.state().has(Technique::palmMute));
        c.toggleTechnique(Technique::palmMute, "Palm mute");
        expectEquals(static_cast<int>(beat(0, 0)->notes[0].techniques), 0);

        beginTest("cut and paste beats and measures");
        document.openScore(quarters(3));
        c.moveByBeat(1, true);
        c.cut();
        expectEquals(static_cast<int>(c.score().tracks[0].measures[0].voices[0].beats.size()), 2);
        c.goToMeasure(1);
        c.paste(false);
        expectEquals(beat(1, 1)->notes[0].fret, 2);
        expectEquals(beat(1, 2)->notes[0].fret, 3);
        expectEquals(c.cursor().beat, 2); // behind the pasted beats
        c.selectMeasures(0, 1);
        expect(c.wholeMeasures());
        c.copy();
        c.goToMeasure(2);
        c.paste(true);
        expectEquals(static_cast<int>(c.score().measures.size()), 5);
        expectEquals(c.cursor().measure, 4);

        beginTest("every command has a name of its own, a free id and no reserved or shared key");
        EditorCommands commands(c);
        std::set<juce::CommandID> ids;
        std::vector<juce::KeyPress> keys;
        for (const auto text : { "spacebar", "escape", ",", ".", "[", "]", "ctrl + cursor up", "ctrl + cursor down",
                                 "ctrl + page up", "ctrl + page down", "ctrl + home", "ctrl + end", "ctrl + B", "ctrl + L",
                                 "ctrl + O", "ctrl + Y", "ctrl + Z", "shift + C", "shift + G", "shift + L", "shift + M",
                                 "F3", "F11" })
            keys.push_back(juce::KeyPress::createFromDescription(text));
        for (const auto& command : commands.all())
        {
            expect(command.name.isNotEmpty() && ids.insert(command.id).second, command.name);
            for (const auto& key : command.keys)
            {
                expect(std::find(keys.begin(), keys.end(), key) == keys.end(), command.name + ": " + key.getTextDescription());
                keys.push_back(key);
            }
        }
        expectEquals(static_cast<int>(*ids.begin()), static_cast<int>(kFirstEditorCommand));
        expectEquals(static_cast<int>(*ids.rbegin() - *ids.begin()) + 1, static_cast<int>(ids.size()));

        beginTest("commands stay quiet while the editor is out of sight");
        document.openScore(quarters(1));
        c.moveByString(3);
        commands.available = [] { return false; };
        expect(!commands.run(notePalmMute));
        juce::ApplicationCommandInfo info(notePalmMute);
        commands.getCommandInfo(notePalmMute, info);
        expect((info.flags & juce::ApplicationCommandInfo::isDisabled) != 0);
        commands.available = [] { return true; };
        expect(commands.keyPressed(juce::KeyPress('p')));
        expect(c.state().has(Technique::palmMute));

        beginTest("a random session never breaks the score, and undo unwinds all of it");
        randomSession(document, c, commands);
    }

private:
    void randomSession(SongDocument& document, EditorController& c, EditorCommands& commands)
    {
        auto start = quarters(4);
        beatsOf(start, 1, 1) = { makeBeat(2, { makeNote(0, 3) }), makeBeat(2, { makeNote(1, 3) }) };
        document.openScore(start);
        auto random = getRandom();
        const auto& all = commands.all();
        for (int i = 0; i < 1500; ++i)
        {
            if (random.nextInt(4) == 0)
                c.typeDigit(random.nextInt(10), i * 400.0);
            else
                commands.run(all[static_cast<std::size_t>(random.nextInt(static_cast<int>(all.size())))].id);

            const auto& score = c.score();
            const auto& at = c.cursor();
            const auto sound = !score.tracks.empty() && !score.measures.empty() && at.track < score.tracks.size()
                            && at.measure < static_cast<int>(score.measures.size());
            expect(sound);
            if (!sound)
                return;
            for (const auto& track : score.tracks)
            {
                expectEquals(track.measures.size(), score.measures.size());
                for (const auto& measure : track.measures)
                    for (const auto& voice : measure.voices)
                        for (const auto& beat : voice.beats)
                            for (std::size_t n = 0; n < beat.notes.size(); ++n)
                            {
                                const auto& note = beat.notes[n];
                                if (note.stringIndex < 0 || note.stringIndex >= static_cast<int>(track.tuningMidi.size())
                                    || note.fret < 0 || note.fret > edits::kMaxFret
                                    || (n > 0 && beat.notes[n - 1].stringIndex >= note.stringIndex))
                                    expect(false, "bad note after step " + juce::String(i));
                            }
            }
        }
        while (document.undo()) {}
        expect(document.undoName().isEmpty());
    }
};

static EditorControllerTests editorControllerTests;

class EditorComponentTests final : public juce::UnitTest
{
public:
    EditorComponentTests() : juce::UnitTest("Editor component", "editor") {}

    void runTest() override
    {
        SongDocument document;
        TransportEngine transport;
        auto score = quarters(30);
        edits::cloneTrack(score, 0);
        edits::addTrack(score, 2, { "Bass", 33, false, 0xff3d9bff, Clef::bass, { 28, 33, 38, 43 } });
        document.openScore(score);
        transport.setSong(document.song());
        transport.setDurationSec(document.timeline().back().endSec);

        EditorComponent editor(document, transport);
        editor.commands().available = [] { return true; };
        editor.setVisible(true);
        editor.setSize(1300, 640);
        auto& c = editor.controller();
        auto& canvas = editor.canvas();
        auto now = 1.0;
        const auto settle = [&] { for (int i = 0; i < 90; ++i) editor.updateFrame(now += 1.0 / 60.0); };
        const auto placeOf = [&](int measure, int beat, int string)
        {
            c.moveCursor({ 0, measure, 0, beat, string }, false);
            settle();
            return canvas.cursorArea().getCentre().toFloat();
        };

        beginTest("a click lands on the string and beat it points at");
        const auto target = placeOf(1, 2, 4);
        c.moveCursor({ 0, 0, 0, 0, 0 }, false);
        canvas.mouseDown(mouse(canvas, target, target));
        canvas.mouseUp(mouse(canvas, target, target));
        expect(c.cursor() == SongDocument::Cursor { 0, 1, 0, 2, 4 });
        expect(!c.hasRange());
        expectWithinAbsoluteError(transport.getPositionSec(), 3.0, 1.0e-6); // play starts at the cursor

        beginTest("a drag selects the beats in between, over the bar line");
        const auto end = placeOf(2, 1, 4);
        const auto start = placeOf(1, 2, 4);
        canvas.mouseDown(mouse(canvas, start, start));
        canvas.mouseDrag(mouse(canvas, end, start));
        canvas.mouseUp(mouse(canvas, end, start));
        expect(c.beats().first == edits::BeatAddress { 1, 2 } && c.beats().last == edits::BeatAddress { 2, 1 });
        expectEquals(c.state().beats, 4);

        beginTest("clicking a strip makes that track active");
        const juce::Point<float> strip(200.0f, static_cast<float>(canvas.rowOf(2).getStart() + 10));
        canvas.mouseDown(mouse(canvas, strip, strip));
        expectEquals(static_cast<int>(document.activeTrackIndex()), 2);
        expectEquals(canvas.layout().strings, 4);

        beginTest("keys type frets and run commands");
        c.moveCursor({ 0, 0, 0, 0, 5 }, false);
        expect(editor.keyPressed(juce::KeyPress('7', juce::ModifierKeys(), '7')));
        const auto* first = edits::beatAt(c.score(), 0, 0, { 0, 0 });
        expect(edits::noteAt(*first, 5) != nullptr && edits::noteAt(*first, 5)->fret == 7);
        expect(editor.keyPressed(juce::KeyPress('v')));
        expect(c.state().has(Technique::vibrato));
        expect(!editor.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))); // playback belongs to the app

        beginTest("palette buttons follow the selection and act on it");
        editor.palette().showPage(PaletteComponent::Page::note);
        auto* vibrato = findButton(editor.palette(), "Vibrato");
        auto* mute = findButton(editor.palette(), "Palm mute");
        expect(vibrato != nullptr && mute != nullptr);
        if (vibrato == nullptr || mute == nullptr)
            return;
        expect(vibrato->getToggleState() && !mute->getToggleState());
        mute->onClick();
        expect(mute->getToggleState() && c.state().has(Technique::palmMute));
        c.moveByBeat(1, false);
        expect(!mute->getToggleState());

        beginTest("track properties keep usual tunings when strings are added");
        TrackPropertiesPanel guitar("", "", {});
        guitar.setStringCount(8);
        expect(guitar.properties().tuningMidi == std::vector<int> { 30, 35, 40, 45, 50, 55, 59, 64 });
        guitar.setStringCount(6);
        expect(guitar.properties().tuningMidi == edits::TrackProperties().tuningMidi);
        TrackPropertiesPanel bass("", "", { "Bass", 33, false, 0, Clef::bass, { 28, 33, 38, 43 } });
        bass.setStringCount(6);
        expect(bass.properties().tuningMidi == std::vector<int> { 23, 28, 33, 38, 43, 48 });

        beginTest("a bend can be drawn by hand");
        CurveEditor curve(CurveEditor::Kind::bend, {});
        auto changes = 0;
        curve.onChange = [&](const std::vector<CurvePoint>&) { ++changes; };
        const juce::Point<float> middle(static_cast<float>(curve.getWidth()) * 0.55f, static_cast<float>(curve.getHeight()) * 0.5f);
        curve.mouseDown(mouse(curve, middle, middle));
        expectEquals(static_cast<int>(curve.curve().size()), 3);
        const auto raised = curve.curve()[1].semitones;
        curve.mouseDrag(mouse(curve, middle.translated(0.0f, -60.0f), middle));
        curve.mouseUp(mouse(curve, middle.translated(0.0f, -60.0f), middle));
        expect(curve.curve()[1].semitones > raised);
        expect(std::fmod(curve.curve()[1].semitones, 0.5f) == 0.0f);
        curve.mouseDoubleClick(mouse(curve, middle.translated(0.0f, -60.0f), middle.translated(0.0f, -60.0f)));
        expectEquals(static_cast<int>(curve.curve().size()), 2);
        expect(changes >= 3);
    }

private:
    static juce::MouseEvent mouse(juce::Component& target, juce::Point<float> at, juce::Point<float> down)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
                 juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                 juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                 &target, &target, now, down, now, 1, at != down };
    }

    static PaletteButton* findButton(juce::Component& parent, const juce::String& text)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* button = dynamic_cast<PaletteButton*>(child); button != nullptr && button->getButtonText() == text)
                return button;
            if (auto* found = findButton(*child, text))
                return found;
        }
        return nullptr;
    }
};

static EditorComponentTests editorComponentTests;

} // namespace toanjam

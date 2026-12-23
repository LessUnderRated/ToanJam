#include <map>

#include <JuceHeader.h>

#include "score/PlayOrder.h"
#include "score/Score.h"

namespace toanjam
{

namespace
{

constexpr double kBeat = 0.5; // makeEmptyScore() runs at 120 bpm

ScoreNote fretted(int stringIndex, int fret)
{
    ScoreNote note;
    note.stringIndex = stringIndex;
    note.fret = fret;
    return note;
}

Beat beat(Duration duration, std::vector<ScoreNote> notes = {})
{
    Beat result;
    result.duration = duration;
    result.notes = std::move(notes);
    return result;
}

std::vector<Beat>& beatsOf(Score& score, int measure, int voice = 0)
{
    return score.tracks[0].measures[static_cast<std::size_t>(measure)].voices[static_cast<std::size_t>(voice)].beats;
}

std::vector<Note> play(const Score& score)
{
    return compileScore(score).song.tracks[0].notes;
}

// One bar with these beats.
std::vector<Note> playBar(std::vector<Beat> beats)
{
    auto score = makeEmptyScore(1);
    beatsOf(score, 0) = std::move(beats);
    return play(score);
}

int ticksIn(const Voice& voice)
{
    auto ticks = 0;
    for (const auto& b : voice.beats)
        ticks += b.duration.ticks();
    return ticks;
}

Note timed(double time, int stringIndex, int fret, double duration = 0.08, std::uint32_t techniques = 0)
{
    Note note;
    note.timeSec = time;
    note.durationSec = duration;
    note.stringIndex = stringIndex;
    note.fret = fret;
    note.techniques = techniques;
    return note;
}

} // namespace

class ScoreTests final : public juce::UnitTest
{
public:
    ScoreTests() : juce::UnitTest("Score", "score") {}

    void runTest() override
    {
        testPlayOrder();
        testClock();
        testDurations();
        testStringTechniques();
        testNoteShapes();
        testChords();
        testHandPositions();
        testNotation();
        testNotatedTechniques();
        testSlideOutKeepsItsFret();
        testAnyRhythmSurvives();
    }

private:
    void expectTimes(const std::vector<Note>& notes, const std::vector<double>& times, const juce::String& what = {})
    {
        expectEquals(static_cast<int>(notes.size()), static_cast<int>(times.size()), what);
        for (std::size_t i = 0; i < std::min(notes.size(), times.size()); ++i)
            expectWithinAbsoluteError(notes[i].timeSec, times[i], 1.0e-6, what + " note " + juce::String(static_cast<int>(i)));
    }

    void expectOrder(const std::vector<MeasureHeader>& measures, const std::vector<int>& expected)
    {
        juce::StringArray played, wanted;
        for (const auto m : playOrder(measures))
            played.add(juce::String(m + 1));
        for (const auto m : expected)
            wanted.add(juce::String(m));
        expectEquals(played.joinIntoString(" "), wanted.joinIntoString(" "));
    }

    void testPlayOrder()
    {
        beginTest("repeats and endings");
        const auto measures = [](int count) { return std::vector<MeasureHeader>(static_cast<std::size_t>(count)); };
        auto m = measures(4);
        m[1].repeatOpen = true;
        m[2].repeatCloseCount = 3;
        expectOrder(m, { 1, 2, 3, 2, 3, 2, 3, 4 });

        m = measures(3); // no opening sign: back to the start, then back to after the last repeat
        m[0].repeatCloseCount = 2;
        m[2].repeatCloseCount = 2;
        expectOrder(m, { 1, 1, 2, 3, 2, 3 });

        m = measures(5); // |: A |1. B B' :|2. C | D
        m[0].repeatOpen = true;
        m[1].alternateEndings = 1;
        m[2].repeatCloseCount = 2;
        m[3].alternateEndings = 2;
        expectOrder(m, { 1, 2, 3, 1, 4, 5 });

        m = measures(4); // |: A |1.2. B :|3. C | D
        m[0].repeatOpen = true;
        m[1].alternateEndings = 3;
        m[1].repeatCloseCount = 2;
        m[2].alternateEndings = 4;
        expectOrder(m, { 1, 2, 1, 2, 1, 3, 4 });

        m = measures(4); // every ending closed, counts written per sign
        m[0].repeatOpen = true;
        for (int i = 1; i < 4; ++i)
        {
            m[static_cast<std::size_t>(i)].alternateEndings = 1u << (i - 1);
            m[static_cast<std::size_t>(i)].repeatCloseCount = i < 3 ? 2 : 0;
        }
        expectOrder(m, { 1, 2, 1, 3, 1, 4 });

        m = measures(4); // one repeat inside another
        m[0].repeatOpen = true;
        m[1].repeatOpen = true;
        m[1].repeatCloseCount = 2;
        m[2].repeatCloseCount = 2;
        expectOrder(m, { 1, 2, 2, 3, 1, 2, 2, 3, 4 });

        m = measures(2);
        m[0].repeatOpen = true; // never closed
        expectOrder(m, { 1, 2 });
    }

    void testClock()
    {
        beginTest("timeline is contiguous through tempo and meter changes");
        auto score = makeEmptyScore(4);
        score.measures[1].tempoBpm = 60.0;
        score.measures[2].numerator = 6;
        score.measures[2].denominator = 8;
        score.measures[1].repeatOpen = true;
        score.measures[2].repeatCloseCount = 2;
        score.measures[3].label = "End";
        score.measures[1].label = "Verse";
        auto compiled = compileScore(score);
        const std::vector<double> starts { 0.0, 2.0, 6.0, 9.0, 13.0, 16.0 };
        expectEquals(static_cast<int>(compiled.timeline.size()), 6);
        for (std::size_t i = 0; i < starts.size(); ++i)
        {
            expectWithinAbsoluteError(compiled.timeline[i].startSec, starts[i], 1.0e-9);
            expectEquals(compiled.timeline[i].endSec, i + 1 < starts.size() ? compiled.timeline[i + 1].startSec : 20.0);
        }
        expectEquals(static_cast<int>(compiled.song.beats.size()), 4 + 4 + 6 + 4 + 6 + 4);
        expectWithinAbsoluteError(compiled.song.beats[9].timeSec, 6.5, 1.0e-9);
        expectEquals(compiled.song.bpmAt(1.0), 120.0);
        expectEquals(compiled.song.bpmAt(7.0), 60.0);
        expectEquals(static_cast<int>(compiled.song.sections.size()), 3);
        expectEquals(juce::String(compiled.song.sections[2].name), juce::String("End"));
        expectEquals(compiled.song.sections[0].endSec, 9.0);

        beginTest("sync points stretch between and carry on outside");
        score = makeEmptyScore(6); // two seconds a bar by its tempo
        for (int i = 0; i < 6; ++i)
            beatsOf(score, i) = { beat({ 2 }, { fretted(0, i) }), beat({ 2 }) };
        score.syncPoints = { { 1, 10.0 }, { 3, 16.0 } }; // three seconds a bar here
        compiled = compileScore(score);
        const std::vector<double> synced { 7.0, 10.0, 13.0, 16.0, 19.0, 22.0 };
        expectTimes(compiled.song.tracks[0].notes, synced);
        expectWithinAbsoluteError(compiled.timeline.back().endSec, 25.0, 1.0e-9);

        score.syncPoints = { { 1, 1.0 } }; // one point only shifts, and nothing starts before the recording
        expectWithinAbsoluteError(compileScore(score).timeline[0].startSec, 0.0, 1.0e-9);
        expectWithinAbsoluteError(compileScore(score).timeline[2].startSec, 3.0, 1.0e-9);

        score.syncPoints = { { 0, 0.0 }, { 0, 1.5, 1920 }, { 1, 2.0 } }; // inside a bar
        beatsOf(score, 0) = { beat({ 4 }, { fretted(0, 1) }), beat({ 4 }, { fretted(0, 2) }), beat({ 2 }, { fretted(0, 3) }) };
        const auto notes = play(score);
        expectWithinAbsoluteError(notes[1].timeSec, 0.75, 1.0e-9);
        expectWithinAbsoluteError(notes[2].timeSec, 1.5, 1.0e-9);

        score = makeEmptyScore(2); // points for one measure follow its passes
        score.measures[0].repeatCloseCount = 2;
        score.syncPoints = { { 0, 1.0 }, { 0, 4.0 }, { 1, 8.0 } };
        compiled = compileScore(score);
        expectWithinAbsoluteError(compiled.timeline[1].startSec, 4.0, 1.0e-9);
        expectWithinAbsoluteError(compiled.timeline[2].startSec, 8.0, 1.0e-9);
    }

    void testDurations()
    {
        beginTest("ties, dots and tuplets");
        auto score = makeEmptyScore(2);
        auto tied = fretted(2, 5);
        tied.tied = true;
        beatsOf(score, 0) = { beat({ 2, 1 }), beat({ 4 }, { fretted(2, 5) }) };
        beatsOf(score, 1) = { beat({ 4, 1 }, { tied }), beat({ 8 }, { fretted(2, 7) }), beat({ 2 }) };
        auto notes = play(score);
        expectTimes(notes, { 1.5, 2.75 });
        expectWithinAbsoluteError(notes[0].durationSec, 1.25, 1.0e-9);

        const Duration triplet { 8, 0, 3, 2 };
        expectTimes(playBar({ beat(triplet, { fretted(0, 1) }), beat(triplet, { fretted(0, 2) }), beat(triplet, { fretted(0, 3) }),
                              beat({ 4 }, { fretted(0, 4) }), beat({ 2 }) }),
                    { 0.0, kBeat / 3, kBeat * 2 / 3, kBeat });

        beginTest("a tie only joins what it really follows");
        score = makeEmptyScore(2);
        score.measures[1].repeatCloseCount = 2;
        beatsOf(score, 0) = { beat({ 1 }, { fretted(2, 5) }) };
        beatsOf(score, 1) = { beat({ 2 }, { tied }), beat({ 2 }, { fretted(2, 9) }) };
        score.measures[1].repeatOpen = true;
        expectTimes(play(score), { 0.0, 3.0, 4.0, 5.0 }, "the second pass strikes the tied note");

        beginTest("both voices sound");
        score = makeEmptyScore(1);
        beatsOf(score, 0) = { beat({ 1 }, { fretted(5, 3) }) };
        beatsOf(score, 0, 1) = { beat({ 2 }), beat({ 2 }, { fretted(0, 3) }) };
        expectTimes(play(score), { 0.0, 1.0 });

        beginTest("bars that hold too much stop at the bar line");
        score = makeEmptyScore(2);
        beatsOf(score, 0) = { beat({ 1, 1 }, { fretted(0, 1) }), beat({ 4 }, { fretted(0, 2) }) };
        beatsOf(score, 1) = { beat({ 1 }, { fretted(1, 3) }) };
        notes = play(score);
        expectTimes(notes, { 0.0, 2.0 });
        expectWithinAbsoluteError(notes[0].durationSec, 2.0, 1.0e-9);

        beginTest("triplet feel swings plain pairs only");
        score = makeEmptyScore(1);
        score.measures[0].tripletFeel = TripletFeel::eighth;
        beatsOf(score, 0) = { beat({ 8 }, { fretted(0, 1) }), beat({ 8 }, { fretted(0, 2) }),
                              beat({ 16 }, { fretted(0, 3) }), beat({ 16 }, { fretted(0, 4) }), beat({ 8 }, { fretted(0, 5) }),
                              beat(triplet, { fretted(0, 6) }), beat(triplet, { fretted(0, 7) }), beat(triplet, { fretted(0, 8) }),
                              beat({ 4 }) };
        expectTimes(play(score), { 0.0, kBeat * 2 / 3, kBeat, kBeat * 1.25, kBeat * 1.5, kBeat * 2, kBeat * 7 / 3, kBeat * 8 / 3 });
    }

    void testStringTechniques()
    {
        beginTest("hammer-ons and pull-offs follow the previous note");
        auto hammered = fretted(1, 7), pulled = fretted(1, 5);
        hammered.techniques = pulled.techniques = static_cast<std::uint32_t>(Technique::hammerOn);
        auto notes = playBar({ beat({ 4 }, { fretted(1, 5) }), beat({ 4 }, { hammered }), beat({ 4 }, { pulled }), beat({ 4 }) });
        expect(hasTechnique(notes[1].techniques, Technique::hammerOn) && !hasTechnique(notes[1].techniques, Technique::pullOff));
        expect(hasTechnique(notes[2].techniques, Technique::pullOff) && !hasTechnique(notes[2].techniques, Technique::hammerOn));

        beginTest("slides find their target");
        auto slider = fretted(1, 5);
        slider.slide = SlideType::legato;
        notes = playBar({ beat({ 4 }, { slider }), beat({ 4 }, { fretted(1, 9) }), beat({ 2 }) });
        expectEquals(notes[0].slideTo, 9);
        expect(hasTechnique(notes[0].techniques, Technique::linkNext) && hasTechnique(notes[1].techniques, Technique::legato));
        slider.slide = SlideType::shift;
        notes = playBar({ beat({ 4 }, { slider }), beat({ 4 }, { fretted(1, 9) }), beat({ 2 }) });
        expectEquals(notes[0].slideTo, 9);
        expect(!hasTechnique(notes[0].techniques, Technique::linkNext) && !hasTechnique(notes[1].techniques, Technique::legato));
        slider.slide = SlideType::outUp;
        notes = playBar({ beat({ 1 }, { slider }) });
        expectEquals(notes[0].slideUnpitchTo, 10);
        expect(hasTechnique(notes[0].techniques, Technique::unpitchedSlide));
        slider.slide = SlideType::intoFromBelow;
        notes = playBar({ beat({ 4 }), beat({ 2, 1 }, { slider }) });
        expectEquals(static_cast<int>(notes.size()), 2);
        expect(notes[0].fret < 5 && notes[0].slideTo == 5 && notes[0].timeSec < kBeat);
        expectWithinAbsoluteError(notes[1].timeSec, kBeat, 1.0e-9);

        beginTest("grace notes steal time");
        auto ornamented = fretted(1, 7);
        ornamented.grace = GraceNote {};
        ornamented.grace->fret = 5;
        ornamented.grace->hammer = true;
        notes = playBar({ beat({ 4 }, { fretted(1, 3) }), beat({ 4 }, { ornamented }), beat({ 2 }) });
        expectTimes(notes, { 0.0, kBeat - kBeat / 8, kBeat });
        expectWithinAbsoluteError(notes[0].durationSec, kBeat * 7 / 8, 1.0e-9);
        expect(hasTechnique(notes[2].techniques, Technique::hammerOn));
        ornamented.grace->onBeat = true;
        notes = playBar({ beat({ 4 }, { fretted(1, 3) }), beat({ 4 }, { ornamented }), beat({ 2 }) });
        expectTimes(notes, { 0.0, kBeat, kBeat * 9 / 8 });
        expectWithinAbsoluteError(notes[2].timeSec + notes[2].durationSec, kBeat * 2, 1.0e-9);
        ornamented.grace->onBeat = false;
        expectTimes(playBar({ beat({ 1 }, { ornamented }) }), { 0.0, kBeat / 8 }, "nothing comes before the first note");
    }

    void testNoteShapes()
    {
        beginTest("bends and the bar become absolute curves across ties");
        auto bent = fretted(3, 7), tail = fretted(3, 7);
        bent.bend = { { 0.0f, 0.0f }, { 0.5f, 2.0f }, { 1.0f, 2.0f } };
        tail.tied = true;
        tail.bend = { { 0.0f, 2.0f }, { 1.0f, 0.0f } };
        auto notes = playBar({ beat({ 2 }, { bent }), beat({ 2 }, { tail }) });
        expectEquals(static_cast<int>(notes.size()), 1);
        expectEquals(notes[0].maxBend, 2.0f);
        expectWithinAbsoluteError(notes[0].bends[1].timeSec, 0.5, 1.0e-6);
        expectWithinAbsoluteError(notes[0].bends.back().timeSec, 2.0, 1.0e-6);
        expectEquals(notes[0].bends.back().step, 0.0f);
        auto dive = fretted(3, 7);
        dive.tremoloBar = { { 0.0f, 0.0f }, { 1.0f, -4.0f } };
        notes = playBar({ beat({ 1 }, { dive }) });
        expect(hasTechnique(notes[0].techniques, Technique::tremoloBar) && !hasTechnique(notes[0].techniques, Technique::bend));
        expectEquals(notes[0].bends.back().step, -4.0f);

        beginTest("trills and tremolo");
        auto trilled = fretted(3, 7);
        trilled.trillFret = 9;
        trilled.trillDenominator = 16;
        notes = playBar({ beat({ 4 }, { trilled }), beat({ 2, 1 }) });
        expectTimes(notes, { 0.0, kBeat / 4, kBeat / 2, kBeat * 3 / 4 });
        expectEquals(notes[1].fret, 9);
        expect(hasTechnique(notes[1].techniques, Technique::hammerOn) && hasTechnique(notes[2].techniques, Technique::pullOff));
        auto picked = fretted(3, 7);
        picked.tremoloPickingDenominator = 8;
        expectTimes(playBar({ beat({ 2 }, { picked }), beat({ 2 }) }), { 0.0, 0.25, 0.5, 0.75 });
        picked.tremoloPickingDenominator = 32;
        notes = playBar({ beat({ 2 }, { picked }), beat({ 2 }) });
        expectEquals(static_cast<int>(notes.size()), 1);
        expect(hasTechnique(notes[0].techniques, Technique::tremoloPicking));

        beginTest("ringing, short, dead and loud notes");
        auto ringing = fretted(0, 3);
        ringing.techniques |= Technique::letRing;
        notes = playBar({ beat({ 8 }, { ringing }), beat({ 8 }, { fretted(3, 5) }), beat({ 4 }, { fretted(4, 5) }), beat({ 4 }, { fretted(0, 5) }),
                          beat({ 4 }) });
        expectWithinAbsoluteError(notes[0].durationSec, 1.0, 1.0e-9, "until its string is needed");
        notes = playBar({ beat({ 8 }, { ringing }), beat({ 8 }, { fretted(3, 5) }), beat({ 2, 1 }) });
        expectWithinAbsoluteError(notes[0].durationSec, 0.5, 1.0e-9, "until a rest");
        auto shortNote = fretted(0, 3), dead = fretted(0, 3), loud = fretted(0, 3), quiet = fretted(0, 3);
        shortNote.techniques |= Technique::staccato;
        dead.techniques |= Technique::mute;
        loud.techniques |= Technique::accent;
        quiet.techniques |= Technique::ghostNote;
        notes = playBar({ beat({ 4 }, { shortNote }), beat({ 4 }, { dead }), beat({ 4 }, { loud }), beat({ 4 }, { quiet }) });
        expectWithinAbsoluteError(notes[0].durationSec, kBeat / 2, 1.0e-9);
        expect(notes[1].durationSec < 0.1);
        expectEquals(notes[0].velocity, 95);
        expect(notes[2].velocity > 95 && notes[3].velocity < 95);

        beginTest("harmonics keep their kind");
        auto pinched = fretted(0, 5), natural = fretted(0, 12);
        pinched.harmonic = HarmonicType::pinch;
        natural.harmonic = HarmonicType::natural;
        notes = playBar({ beat({ 2 }, { pinched }), beat({ 2 }, { natural }) });
        expect(hasTechnique(notes[0].techniques, Technique::harmonic) && hasTechnique(notes[0].techniques, Technique::pinchHarmonic));
        expect(hasTechnique(notes[1].techniques, Technique::harmonic) && !hasTechnique(notes[1].techniques, Technique::pinchHarmonic));
    }

    void testChords()
    {
        beginTest("strums spread, shapes and spans are collected");
        auto score = makeEmptyScore(2);
        auto strum = beat({ 2 }, { fretted(0, 3), fretted(1, 2), fretted(2, 0) });
        strum.stroke = Stroke::down;
        strum.chord = ScoreChord { "G", { 3, 2, 0, -1, -1, -1 }, { 3, 2, -1, -1, -1, -1 }, 1 };
        auto again = beat({ 2 }, { fretted(0, 3), fretted(1, 2), fretted(2, 0) });
        again.stroke = Stroke::up;
        beatsOf(score, 0) = { strum, again };
        auto arpeggio = beat({ 4 }, { fretted(0, 3) });
        arpeggio.chord = strum.chord;
        beatsOf(score, 1) = { beat({ 2 }, { fretted(4, 8) }), arpeggio, beat({ 4 }, { fretted(1, 2) }) };
        const auto track = compileScore(score).song.tracks[0];
        const auto& n = track.notes;
        expect(n[0].stringIndex == 0 && n[1].stringIndex == 1 && n[2].stringIndex == 2);
        expect(n[0].timeSec < n[1].timeSec && n[1].timeSec < n[2].timeSec && n[2].timeSec < 0.1);
        expect(n[3].stringIndex == 2 && n[5].stringIndex == 0, "an upstroke meets the high strings first");
        expectEquals(static_cast<int>(track.chordTemplates.size()), 1);
        expectEquals(juce::String(track.chordTemplates[0].name), juce::String("G"));
        expectEquals(n[3].chordId, 0);
        expectEquals(n[5].leftHandFinger, 3);
        expect(hasTechnique(n[0].techniques, Technique::chord));
        expectEquals(static_cast<int>(track.chordSpans.size()), 2);
        expect(!track.chordSpans[0].arpeggio && track.chordSpans[1].arpeggio);
        expectWithinAbsoluteError(track.chordSpans[0].endSec, 2.0, 1.0e-9);
        expectWithinAbsoluteError(track.chordSpans[1].startSec, 3.0, 1.0e-9);
        expectWithinAbsoluteError(track.chordSpans[1].endSec, 4.0, 1.0e-9);
    }

    void expectHandsCover(const Track& track)
    {
        const auto& hands = track.handPositions;
        for (std::size_t i = 1; i < hands.size(); ++i)
            expect(hands[i].startSec == hands[i - 1].endSec);
        for (const auto& note : track.notes)
        {
            if (note.fret <= 0)
                continue;
            const auto hand = std::find_if(hands.rbegin(), hands.rend(), [&](const HandPosition& h) { return h.startSec <= note.timeSec; });
            expect(hand != hands.rend() && note.fret >= hand->fret && note.fret < hand->fret + hand->width,
                   "fret " + juce::String(note.fret) + " at " + juce::String(note.timeSec));
        }
    }

    void testHandPositions()
    {
        beginTest("the hand moves only when it must");
        auto score = makeEmptyScore(2);
        const Duration eighth { 8 };
        for (const auto fret : { 5, 7, 8, 5, 7, 0, 6, 8 })
            beatsOf(score, 0).push_back(beat(eighth, { fretted(2, fret) }));
        for (const auto fret : { 12, 14, 15, 12, 3, 1 })
            beatsOf(score, 1).push_back(beat(eighth, { fretted(3, fret) }));
        beatsOf(score, 1).push_back(beat({ 4 }, { fretted(0, 2), fretted(1, 9) }));
        const auto track = compileScore(score).song.tracks[0];
        expectEquals(static_cast<int>(track.handPositions.size()), 4);
        expectEquals(track.handPositions[0].fret, 5);
        expectEquals(track.handPositions[1].fret, 12);
        expectEquals(track.handPositions[3].width, 8);
        expectHandsCover(track);
    }

    // What must hold for any song: full bars, and every note written once and heard again.
    void expectFaithful(const Song& song, double tolerance, const juce::String& what)
    {
        const auto notated = notateSong(song);
        const auto compiled = compileScore(notated.score);
        expectEquals(static_cast<int>(notated.timeline.size()), static_cast<int>(compiled.timeline.size()), what);
        for (std::size_t i = 0; i < compiled.timeline.size(); ++i)
            expect(notated.timeline[i].startSec == compiled.timeline[i].startSec && notated.timeline[i].endSec == compiled.timeline[i].endSec
                       && (i == 0 || compiled.timeline[i - 1].endSec == compiled.timeline[i].startSec), what);

        for (std::size_t t = 0; t < song.tracks.size(); ++t)
        {
            auto written = 0;
            const auto& measures = notated.score.tracks[t].measures;
            for (std::size_t m = 0; m < measures.size(); ++m)
            {
                expectEquals(ticksIn(measures[m].voices[0]), notated.score.measures[m].ticks(), what + " bar " + juce::String(static_cast<int>(m)));
                for (const auto& b : measures[m].voices[0].beats)
                    for (const auto& n : b.notes)
                        written += (n.tied ? 0 : 1) + (n.grace ? 1 : 0);
            }
            expectEquals(written, static_cast<int>(song.tracks[t].notes.size()), what);

            std::map<int, std::vector<const Note*>> before, after;
            for (const auto& n : song.tracks[t].notes)
                before[n.stringIndex].push_back(&n);
            for (const auto& n : compiled.song.tracks[t].notes)
                after[n.stringIndex].push_back(&n);
            for (const auto& [string, notes] : before)
            {
                expectEquals(static_cast<int>(after[string].size()), static_cast<int>(notes.size()), what);
                for (std::size_t i = 0; i < std::min(notes.size(), after[string].size()); ++i)
                {
                    expectEquals(after[string][i]->fret, notes[i]->fret, what);
                    expectWithinAbsoluteError(after[string][i]->timeSec, notes[i]->timeSec, tolerance, what);
                }
            }
            expectHandsCover(compiled.song.tracks[t]);
        }
    }

    static Song makeSong(std::vector<Note> notes, int bars, double startSec = 1.0, double beatSec = 0.5, int numerator = 4, int denominator = 4)
    {
        Song song;
        song.timeSignatures = { { startSec, numerator, denominator } };
        song.tempoMap = { { startSec, 240.0 / beatSec / denominator } };
        for (int i = 0; i < bars * numerator; ++i)
            song.beats.push_back({ startSec + i * beatSec, i / numerator, i % numerator });
        Track track;
        track.tuningMidi = { 40, 45, 50, 55, 59, 64 };
        track.notes = std::move(notes);
        std::stable_sort(track.notes.begin(), track.notes.end(), [](const Note& a, const Note& b)
        {
            return a.timeSec != b.timeSec ? a.timeSec < b.timeSec : a.stringIndex < b.stringIndex;
        });
        song.tracks.push_back(std::move(track));
        return song;
    }

    juce::String rhythmOf(const Score& score, int measure)
    {
        juce::StringArray words;
        for (const auto& b : score.tracks[0].measures[static_cast<std::size_t>(measure)].voices[0].beats)
            words.add((b.isRest() ? "r" : b.notes[0].tied ? "~" : "") + juce::String(b.duration.denominator)
                      + juce::String::repeatedString(".", b.duration.dots) + (b.duration.tupletNotes > 1 ? "t" : ""));
        return words.joinIntoString(" ");
    }

    void testNotation()
    {
        beginTest("rhythms read the way they are played");
        const auto third = 0.5 / 3.0;
        // Straight, triplets, a lone off-beat, and a chord held over the bar line.
        auto song = makeSong({ timed(1.0, 0, 3), timed(1.25, 1, 5), timed(1.5, 2, 5), timed(1.5 + third, 2, 7), timed(1.5 + 2 * third, 2, 5),
                               timed(2.0, 1, 5), timed(2.125, 1, 7), timed(2.25, 1, 5), timed(2.75, 2, 7, 0.75), timed(2.75, 3, 7, 0.75) }, 2);
        auto score = notateSong(song).score;
        expectEquals(rhythmOf(score, 0), juce::String("8 8 8t 8t 8t 16 16 4 8"));
        expectEquals(rhythmOf(score, 1), juce::String("~4 r4 r2"));
        expectEquals(static_cast<int>(score.tracks[0].measures[0].voices[0].beats.back().notes.size()), 2);
        expectFaithful(song, 1.0e-3, "mixed bar");

        expectEquals(rhythmOf(notateSong(makeSong({ timed(1.0, 0, 3, 2.0) }, 2)).score, 0), juce::String("1"));
        expectEquals(rhythmOf(notateSong(makeSong({ timed(1.0, 0, 3, 2.0) }, 2)).score, 1), juce::String("r1"));
        expectEquals(rhythmOf(notateSong(makeSong({ timed(1.0, 0, 3) }, 1)).score, 0), juce::String("4 r4 r2"));
        song = makeSong({ timed(1.0, 0, 3), timed(1.75, 0, 3), timed(2.25, 0, 5), timed(2.5, 0, 3) }, 2, 1.0, 0.25, 6, 8);
        expectEquals(rhythmOf(notateSong(song).score, 0), juce::String("4. 4 8"));
        expectEquals(rhythmOf(notateSong(song).score, 1), juce::String("4. r4."));

        beginTest("a loose hand still reads as plain eighths");
        juce::Random random(3);
        std::vector<Note> loose;
        for (int i = 0; i < 32; ++i)
            loose.push_back(timed(1.0 + i * 0.25 + random.nextDouble() * 0.03 - 0.015, i % 3, 5));
        song = makeSong(loose, 4);
        score = notateSong(song).score;
        for (int bar = 0; bar < 4; ++bar)
            expectEquals(rhythmOf(score, bar), juce::String("8 8 8 8 8 8 8 8"));
        expectFaithful(song, 0.0151, "loose eighths");

        beginTest("uneven beats stay locked to the recording");
        song = makeSong({}, 0);
        auto time = 2.0;
        for (int i = 0; i < 24; ++i)
        {
            song.beats.push_back({ time, i / 4, i % 4 });
            song.tracks[0].notes.push_back(timed(time, i % 6, 3 + i % 4));
            time += 0.4 + 0.2 * random.nextDouble();
        }
        song.sections = { { 2.0, 5.0, "Intro" }, { song.beats[8].timeSec + 0.02, 9.0, "Verse 1" } };
        expectFaithful(song, 1.0e-3, "drifting tempo");
        auto notated = notateSong(song);
        expectEquals(juce::String(notated.score.measures[0].label), juce::String("Intro"));
        expectEquals(juce::String(notated.score.measures[2].label), juce::String("Verse 1"));
        const auto beats = compileScore(notated.score).song.beats;
        for (std::size_t i = 0; i < song.beats.size(); ++i)
            expectWithinAbsoluteError(beats[i].timeSec, song.beats[i].timeSec, 1.0e-3);

        beginTest("notes outside the beat grid get bars of their own");
        song = makeSong({ timed(0.55, 0, 3), timed(1.0, 0, 5), timed(4.0, 0, 7), timed(9.5, 0, 8) }, 1);
        expectFaithful(song, 0.03, "pickup and tail");
        expectEquals(notateSong(song).score.measures[0].numerator, 1);
        expectFaithful(makeSong({}, 0), 0.0, "an empty song");
    }

    void testNotatedTechniques()
    {
        beginTest("techniques reach their typed fields and come back");
        std::vector<Note> notes { timed(1.0, 2, 7, 1.5, static_cast<std::uint32_t>(Technique::bend)), timed(2.5, 2, 5, 0.5, Technique::slide | Technique::linkNext),
                                  timed(3.0, 2, 9, 0.5, static_cast<std::uint32_t>(Technique::legato)), timed(3.5, 2, 5, 0.4, Technique::harmonic | Technique::pinchHarmonic),
                                  timed(4.0, 1, 5, 0.5, static_cast<std::uint32_t>(Technique::tremoloPicking)), timed(4.5, 1, 7, 0.4, static_cast<std::uint32_t>(Technique::hammerOn)) };
        notes[0].maxBend = 2.0f;
        notes[0].bends = { { 1.0, 0.0f }, { 1.25, 2.0f }, { 2.25, 2.0f }, { 2.5, 0.0f } };
        notes[1].slideTo = 9;
        auto song = makeSong(notes, 2);
        const auto score = notateSong(song).score;
        const auto& bar = score.tracks[0].measures[0].voices[0].beats;
        expect(!bar[0].notes[0].bend.empty());
        const auto compiled = compileScore(score).song.tracks[0].notes;
        expectEquals(static_cast<int>(compiled.size()), 6);
        for (std::size_t i = 0; i < std::min(compiled.size(), notes.size()); ++i)
            expectEquals(static_cast<int>(compiled[i].techniques), static_cast<int>(notes[i].techniques), juce::String(static_cast<int>(i)));
        expectEquals(compiled[1].slideTo, 9);
        const auto peak = std::find_if(compiled[0].bends.begin(), compiled[0].bends.end(), [](const BendPoint& p) { return p.step == 2.0f; });
        expect(peak != compiled[0].bends.end());
        expectWithinAbsoluteError(peak->timeSec, 1.25, 1.0e-3);
        expectWithinAbsoluteError(compiled[0].bends.back().step, 0.0f, 1.0e-3f);

        beginTest("a note held under others rings on");
        song = makeSong({ timed(1.0, 0, 3, 2.0), timed(1.5, 3, 5), timed(2.0, 4, 5), timed(2.5, 3, 5) }, 2);
        const auto held = notateSong(song).score;
        expect(hasTechnique(held.tracks[0].measures[0].voices[0].beats[0].notes[0].techniques, Technique::letRing));
        expectWithinAbsoluteError(compileScore(held).song.tracks[0].notes[0].durationSec, 2.0, 1.0e-6);

        beginTest("a quick slide in is a grace note, a run of 32nds is not");
        auto quick = timed(1.0, 2, 5, 0.06, Technique::slide | Technique::linkNext);
        quick.slideTo = 7;
        song = makeSong({ quick, timed(1.0625, 2, 7, 0.9), timed(2.0, 2, 5) }, 1);
        const auto first = notateSong(song).score.tracks[0].measures[0].voices[0].beats[0];
        expect(first.notes[0].grace.has_value() && first.notes[0].fret == 7);
        expectFaithful(song, 1.0e-3, "grace");
        std::vector<Note> run;
        for (int i = 0; i < 8; ++i)
            run.push_back(timed(1.0 + i * 0.0625, 2, i % 2 == 0 ? 5 : 7, 0.0625, i > 0 ? static_cast<std::uint32_t>(Technique::hammerOn) : 0u));
        song = makeSong(run, 1);
        expectEquals(rhythmOf(notateSong(song).score, 0), juce::String("32 32 32 32 32 32 32 32 r4 r2"));

        beginTest("chord names appear when the chord changes");
        song = makeSong({}, 2);
        song.tracks[0].chordTemplates = { { "Em", { 0, 2, 2, 0, 0, 0 }, { -1, 2, 3, -1, -1, -1 } }, { "", { -1, 0, 2, -1, -1, -1 }, {} } };
        for (int i = 0; i < 8; ++i)
            for (int s = 0; s < 3; ++s)
            {
                const auto id = i < 4 ? 0 : 1;
                auto n = timed(1.0 + i * 0.5, s, song.tracks[0].chordTemplates[static_cast<std::size_t>(id)].frets[static_cast<std::size_t>(s)]);
                n.chordId = id;
                if (n.fret >= 0)
                    song.tracks[0].notes.push_back(n);
            }
        const auto chords = notateSong(song).score.tracks[0].measures;
        expect(chords[0].voices[0].beats[0].chord.has_value() && !chords[0].voices[0].beats[1].chord.has_value());
        expect(!chords[1].voices[0].beats[0].chord.has_value(), "a shape without a name shows none");
    }

    void testSlideOutKeepsItsFret()
    {
        beginTest("a slide that leads nowhere keeps the fret it ends on");
        auto slide = timed(1.0, 2, 7, 0.9);
        slide.slideTo = slide.slideUnpitchTo = 14;
        slide.techniques = Technique::slide | Technique::unpitchedSlide;
        const auto song = makeSong({ slide, timed(2.0, 2, 3, 0.5) }, 2, 1.0, 0.5, 4, 4);
        const auto compiled = compileScore(notateSong(song).score).song.tracks[0].notes;
        expectEquals(static_cast<int>(compiled.size()), 2);
        expectEquals(compiled[0].slideUnpitchTo, 14);
    }

    void testAnyRhythmSurvives()
    {
        beginTest("any rhythm in any meter fills its bars and loses nothing");
        juce::Random random(11);
        const std::pair<int, int> meters[] { { 4, 4 }, { 3, 4 }, { 6, 8 }, { 7, 8 }, { 5, 4 }, { 2, 2 }, { 12, 8 }, { 5, 16 }, { 1, 4 } };
        for (int round = 0; round < 90; ++round)
        {
            const auto [numerator, denominator] = meters[round % 9];
            const auto beatSec = (0.3 + random.nextDouble() * 0.6) * 4.0 / denominator;
            const auto bars = 6;
            const auto end = 1.0 + bars * numerator * beatSec;
            std::vector<Note> notes;
            std::map<int, double> free;
            for (auto time = 1.0; time < end - 0.05; time += 0.02 + random.nextDouble() * random.nextDouble() * 1.2)
                for (int s = random.nextInt(6); s < 6; s += 1 + random.nextInt(5))
                    if (time >= free[s])
                    {
                        const auto length = 0.03 + random.nextDouble() * (round % 3 == 0 ? 2.0 : 0.3);
                        notes.push_back(timed(time, s, random.nextInt(20), length));
                        free[s] = time + 0.05;
                    }
            const auto song = makeSong(notes, bars, 1.0, beatSec, numerator, denominator);
            // Notes may be pushed to neighbouring 32nds, but not further.
            expectFaithful(song, 0.35, "round " + juce::String(round) + " in " + juce::String(numerator) + "/" + juce::String(denominator));
        }
    }
};

static ScoreTests scoreTests;

} // namespace toanjam

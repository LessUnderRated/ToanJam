#include <JuceHeader.h>

#include <algorithm>
#include <set>

#include "modules/NoteEntry.h"

namespace toanjam
{

namespace
{
constexpr int kQuarter = kTicksPerQuarter;

Beat makeBeat(Duration duration, std::vector<StringFret> positions = {})
{
    Beat beat;
    beat.duration = duration;
    for (const auto position : positions)
    {
        ScoreNote note;
        note.stringIndex = position.stringIndex;
        note.fret = position.fret;
        beat.notes.push_back(note);
    }
    return beat;
}

VoiceNote makeVoiceNote(int start, int length, StringFret position)
{
    VoiceNote note { start, start + length, {} };
    note.note.stringIndex = position.stringIndex;
    note.note.fret = position.fret;
    return note;
}

// "4:0/3 8:- 8.:~0/3": note values, then string/fret, - for a rest, ~ for a tie.
juce::String describe(const Voice& voice)
{
    juce::StringArray beats;
    for (const auto& beat : voice.beats)
    {
        juce::String text(beat.duration.denominator);
        text << juce::String::repeatedString(".", beat.duration.dots);
        if (beat.duration.tupletNotes != 1)
            text << "t" << beat.duration.tupletNotes;
        text << ":";
        juce::StringArray notes;
        for (const auto& note : beat.notes)
            notes.add((note.tied ? "~" : "") + juce::String(note.stringIndex) + "/" + juce::String(note.fret));
        beats.add(text + (notes.isEmpty() ? "-" : notes.joinIntoString("+")));
    }
    return beats.joinIntoString(" ");
}

// What any reader of the score relies on.
juce::String whyInvalid(const Voice& voice, const MeasureHeader& header)
{
    if (startTickOf(voice, static_cast<int>(voice.beats.size())) != header.ticks())
        return "voice does not fill the measure: " + describe(voice);
    std::map<int, int> ringing;
    for (const auto& beat : voice.beats)
    {
        const auto& d = beat.duration;
        if (!juce::isPowerOfTwo(d.denominator) || d.denominator > 64 || d.dots > 2)
            return "strange note value: " + describe(voice);
        std::map<int, int> now;
        for (const auto& note : beat.notes)
        {
            if (!now.emplace(note.stringIndex, note.fret).second)
                return "two notes on one string: " + describe(voice);
            const auto it = ringing.find(note.stringIndex);
            if (note.tied && (it == ringing.end() || it->second != note.fret))
                return "tie from nothing: " + describe(voice);
        }
        ringing = now;
    }
    return {};
}
} // namespace

class ModulesTests final : public juce::UnitTest
{
public:
    ModulesTests() : juce::UnitTest("Modules", "modules") {}

    void runTest() override
    {
        testNoteEntry();
        testWriteVoiceAtRandom();
        testTogglesAndCursor();
    }

private:
    void testNoteEntry()
    {
        const MeasureHeader four;
        const auto write = [&](Voice voice, std::vector<VoiceNote> notes, const MeasureHeader& header)
        {
            expect(writeVoice(voice, std::move(notes), header));
            const auto problem = whyInvalid(voice, header);
            expect(problem.isEmpty(), problem);
            return describe(voice);
        };

        beginTest("a note in an empty measure brings the rests that fill it");
        expectEquals(write({}, { makeVoiceNote(0, kQuarter / 2, { 0, 3 }) }, four), juce::String("8:0/3 8:- 4:- 2:-"));
        expectEquals(write({}, { makeVoiceNote(kQuarter * 2, kQuarter, { 5, 12 }) }, four),
                     juce::String("2:- 4:5/12 4:-"));
        expectEquals(write({}, {}, four), juce::String("1:-"));
        MeasureHeader waltz;
        waltz.numerator = 3;
        expectEquals(write({}, {}, waltz), juce::String("2.:-"));
        MeasureHeader sixEight;
        sixEight.numerator = 6;
        sixEight.denominator = 8;
        expectEquals(write({}, { makeVoiceNote(0, kQuarter / 2, { 1, 2 }) }, sixEight), juce::String("8:1/2 4:- 4.:-"));

        beginTest("a triplet stays inside its beat");
        expectEquals(write({}, { makeVoiceNote(0, 320, { 0, 3 }) }, four), juce::String("8t3:0/3 4t3:- 4:- 2:-"));

        beginTest("lengths without a note value become ties");
        expectEquals(write({}, { makeVoiceNote(0, kQuarter + 240, { 2, 5 }) }, four),
                     juce::String("4:2/5 16:~2/5 8.:- 2:-"));

        beginTest("notes that overlap split where one begins or ends");
        expectEquals(write({}, { makeVoiceNote(0, kQuarter * 4, { 0, 0 }), makeVoiceNote(kQuarter, kQuarter, { 3, 2 }) }, four),
                     juce::String("4:0/0 4:~0/0+3/2 2:~0/0"));

        beginTest("untouched beats keep their notation and ornaments");
        Voice voice;
        voice.beats = { makeBeat({ 8, 0, 3, 2 }, { { 0, 1 } }), makeBeat({ 8, 0, 3, 2 }, { { 0, 2 } }),
                        makeBeat({ 8, 0, 3, 2 }, { { 0, 3 } }), makeBeat({ 4 }), makeBeat({ 4 }), makeBeat({ 4 }, { { 1, 5 } }) };
        voice.beats[1].text = "slowly";
        voice.beats[1].notes[0].harmonic = HarmonicType::pinch;
        auto notes = readVoice(voice);
        notes.push_back(makeVoiceNote(kQuarter, kQuarter / 2, { 2, 7 }));
        expect(writeVoice(voice, notes, four));
        expectEquals(describe(voice), juce::String("8t3:0/1 8t3:0/2 8t3:0/3 8:2/7 8:- 4:- 4:1/5"));
        expectEquals(juce::String(voice.beats[1].text), juce::String("slowly"));
        expect(voice.beats[1].notes[0].harmonic == HarmonicType::pinch);

        beginTest("deleting joins the silence it leaves");
        voice = {};
        voice.beats = { makeBeat({ 4 }, { { 0, 1 } }), makeBeat({ 8 }, { { 0, 2 } }), makeBeat({ 8 }, { { 0, 3 } }),
                        makeBeat({ 2 }) };
        expectEquals(write(voice, { makeVoiceNote(0, kQuarter, { 0, 1 }) }, four), juce::String("4:0/1 4:- 2:-"));

        beginTest("uneven tuplets survive an edit elsewhere in the measure");
        voice = {};
        for (int i = 0; i < 7; ++i)
            voice.beats.push_back(makeBeat({ 16, 0, 7, 4 }, { { 0, i } }));
        voice.beats.push_back(makeBeat({ 4 }));
        voice.beats.push_back(makeBeat({ 2 }));
        notes = readVoice(voice);
        notes.push_back(makeVoiceNote(kQuarter, kQuarter / 2, { 2, 7 })); // the tuplet ends one tick early
        expect(writeVoice(voice, notes, four));
        expectEquals(static_cast<int>(voice.beats.size()), 10);
        expect(voice.beats[6].duration == Duration { 16, 0, 7, 4 });
        expect(voice.beats[7].duration == Duration { 8 });

        beginTest("a rhythm nobody can write is refused");
        const auto unchanged = describe(voice);
        notes = readVoice(voice);
        notes.push_back(makeVoiceNote(137, 120, { 3, 7 }));
        expect(!writeVoice(voice, notes, four));
        expectEquals(describe(voice), unchanged);
    }

    void testWriteVoiceAtRandom()
    {
        beginTest("random edits always leave a valid measure holding exactly the notes asked for");
        auto random = getRandom();
        const std::vector<std::pair<int, int>> signatures { { 4, 4 }, { 3, 4 }, { 6, 8 }, { 7, 8 }, { 5, 4 }, { 12, 8 }, { 2, 2 } };
        const std::vector<Duration> grids { { 4 }, { 8 }, { 16 }, { 32 }, { 8, 0, 3, 2 }, { 16, 0, 3, 2 }, { 8, 1 } };
        for (int run = 0; run < 400; ++run)
        {
            MeasureHeader header;
            std::tie(header.numerator, header.denominator) = signatures[static_cast<std::size_t>(random.nextInt(7))];
            Voice voice;
            for (int step = 0; step < 12; ++step)
            {
                auto notes = readVoice(voice);
                const auto grid = grids[static_cast<std::size_t>(random.nextInt(7))].ticks();
                const auto start = random.nextInt(juce::jmax(1, header.ticks() / grid)) * grid;
                const auto end = juce::jmin(header.ticks(), start + grid * (1 + random.nextInt(3)));
                if (!notes.empty() && random.nextInt(3) == 0)
                    notes.erase(notes.begin() + random.nextInt(static_cast<int>(notes.size())));
                else
                    placeNote(notes, makeVoiceNote(start, end - start, { random.nextInt(6), random.nextInt(20) }));

                const auto text = describe(voice);
                if (!writeVoice(voice, notes, header))
                {
                    expectEquals(describe(voice), text);
                    continue;
                }
                const auto problem = whyInvalid(voice, header);
                expect(problem.isEmpty(), problem + " after " + text);

                const auto place = [](const VoiceNote& n) { return std::tuple(n.startTick, n.note.stringIndex, n.endTick, n.note.fret); };
                std::set<std::tuple<int, int, int, int>> wanted;
                std::set<std::tuple<int, int, int, int>> found;
                for (const auto& note : notes)
                    wanted.insert(place(note));
                for (const auto& note : readVoice(voice))
                    found.insert(place(note));
                expect(wanted == found, "notes changed: " + text + " became " + describe(voice));
            }
        }
    }

    void testTogglesAndCursor()
    {
        SongDocument document;
        const auto voiceText = [&](int measure)
        {
            return describe(document.score()->tracks[0].measures[static_cast<std::size_t>(measure)].voices[0]);
        };
        const auto toggle = [&](StringFret position, Duration duration)
        {
            document.edit("Toggle", [&](Score& score) { expect(toggleNote(score, document.cursor(), position, duration)); });
        };

        beginTest("toggling builds and takes apart a chord");
        toggle({ 1, 3 }, { 8 });
        toggle({ 2, 2 }, { 4 }); // the beat exists now, so it keeps its length
        expectEquals(voiceText(0), juce::String("8:1/3+2/2 8:- 4:- 2:-"));
        toggle({ 1, 5 }, { 8 });
        expectEquals(voiceText(0), juce::String("8:1/5+2/2 8:- 4:- 2:-"));
        toggle({ 1, 5 }, { 8 });
        toggle({ 2, 2 }, { 8 });
        expectEquals(voiceText(0), juce::String("8:- 8:- 4:- 2:-"));

        beginTest("stepping visits every beat once in each direction");
        auto cursor = document.cursor();
        std::vector<std::pair<int, int>> forward;
        for (int i = 0; i < 20; ++i)
        {
            forward.emplace_back(cursor.measure, cursor.beat);
            const auto next = steppedCursor(*document.score(), cursor, 1);
            if (next == cursor)
                break;
            cursor = next;
        }
        expectEquals(static_cast<int>(forward.size()), 4 + 3);
        for (auto it = forward.rbegin(); it != forward.rend(); ++it)
        {
            expect(std::pair(cursor.measure, cursor.beat) == *it);
            cursor = steppedCursor(*document.score(), cursor, -1);
        }

        beginTest("pitches land on a sensible string, with capo and tuning");
        ScoreTrack track;
        expect(findPosition(track, 40, {}, 2) == StringFret { 0, 0 });
        expect(findPosition(track, 64, {}, 2) == StringFret { 5, 0 });
        expect(findPosition(track, 64, {}, 12) == StringFret { 2, 14 });
        expect(findPosition(track, 64, { 5 }, 2) == StringFret { 4, 5 });
        expect(!findPosition(track, 39, {}, 2).has_value());
        expect(!findPosition(track, 89, {}, 2).has_value());
        track.capo = 3;
        track.tuningMidi[0] = 38;
        expect(findPosition(track, 41, {}, 2) == StringFret { 0, 0 });
        expectEquals(soundingPitch(track, { 0, 2 }), 43);
        expect(!findPosition(track, 40, {}, 2).has_value());

        beginTest("drums keep their key and take any free string");
        track.percussion = true;
        expect(findPosition(track, 38, { 0 }, 2) == StringFret { 1, 38 });
        expectEquals(soundingPitch(track, { 3, 42 }), 42);

        beginTest("a tie whose start was removed becomes a note");
        Score score = makeEmptyScore(2);
        score.tracks[0].measures[0].voices[0].beats = { makeBeat({ 1 }, { { 0, 3 } }) };
        score.tracks[0].measures[1].voices[0].beats = { makeBeat({ 1 }, { { 0, 3 } }) };
        auto& tied = score.tracks[0].measures[1].voices[0].beats[0].notes[0].tied;
        tied = true;
        dropBrokenTies(score.tracks[0], 0, 0);
        expect(tied);
        expect(toggleNote(score, {}, { 0, 3 }, { 4 }));
        expect(!tied);
    }
};

static ModulesTests modulesTests;

} // namespace toanjam

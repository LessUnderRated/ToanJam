#include <JuceHeader.h>

#include "scoreview/MusicFont.h"
#include "scoreview/Pitch.h"
#include "scoreview/PlaybackMap.h"
#include "scoreview/Rhythm.h"
#include "scoreview/ScorePages.h"
#include "scoreview/ViewerComponent.h"

namespace toanjam
{

namespace
{
ScoreNote note(int string, int fret, std::uint32_t techniques = 0)
{
    ScoreNote result;
    result.stringIndex = string;
    result.fret = fret;
    result.techniques = techniques;
    return result;
}

Beat beat(Duration duration, std::vector<ScoreNote> notes)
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

ScoreNote randomNote(juce::Random& random, int string, bool percussion)
{
    const auto chance = [&](int oneIn) { return random.nextInt(oneIn) == 0; };
    auto result = note(string, percussion ? 35 + random.nextInt(25) : random.nextInt(18));
    if (percussion)
        return result;
    constexpr Technique marks[] { Technique::palmMute, Technique::letRing, Technique::vibrato, Technique::mute, Technique::accent,
                                  Technique::heavyAccent, Technique::staccato, Technique::ghostNote, Technique::hammerOn,
                                  Technique::pullOff, Technique::tap, Technique::slap, Technique::fadeIn, Technique::legato };
    if (chance(3))
        result.techniques |= marks[random.nextInt(14)];
    result.tied = chance(12);
    if (chance(14))
        result.slide = static_cast<SlideType>(1 + random.nextInt(6));
    if (chance(14))
        result.harmonic = static_cast<HarmonicType>(1 + random.nextInt(5));
    if (chance(14))
        result.bend = { { 0.0f, chance(3) ? 2.0f : 0.0f }, { 0.5f, 2.0f }, { 0.7f, 3.0f }, { 1.0f, 0.0f } };
    if (chance(25))
        result.tremoloBar = { { 0.0f, 0.0f }, { 0.5f, -3.0f }, { 1.0f, 1.0f } };
    if (chance(20))
        result.trillFret = result.fret + 2;
    if (chance(20))
        result.tremoloPickingDenominator = 8 << random.nextInt(3);
    if (chance(14))
        result.grace = GraceNote { random.nextInt(15), 32, chance(2), chance(4), SlideType::none, chance(2) };
    return result;
}

// Random, but musical enough to reach every engraving case: odd meters, two voices, tuplets,
// measures too short and too long, all techniques, chords with seconds.
Score randomScore(juce::Random& random, int measureCount, std::vector<int> tuning, bool percussion = false)
{
    auto score = makeEmptyScore(measureCount);
    auto& track = score.tracks[0];
    track.tuningMidi = std::move(tuning);
    track.percussion = percussion;
    const auto strings = static_cast<int>(track.tuningMidi.size());
    const auto chance = [&](int oneIn) { return random.nextInt(oneIn) == 0; };

    constexpr std::pair<int, int> meters[] { { 4, 4 }, { 7, 8 }, { 3, 4 }, { 6, 8 }, { 5, 4 }, { 12, 8 }, { 2, 2 } };
    auto meter = meters[0];
    auto key = 0;
    for (int m = 0; m < measureCount; ++m)
    {
        auto& header = score.measures[static_cast<std::size_t>(m)];
        if (chance(6))
            meter = meters[random.nextInt(7)];
        if (chance(8))
            key = random.nextInt(15) - 7;
        header.numerator = meter.first;
        header.denominator = meter.second;
        header.keySignature = key;
        header.repeatOpen = chance(8);
        header.repeatCloseCount = chance(8) ? 2 + random.nextInt(3) : 0;
        header.alternateEndings = chance(8) ? 1u + static_cast<std::uint32_t>(random.nextInt(7)) : 0u;
        if (chance(8))
            header.label = "Section " + std::to_string(m);
        if (chance(10))
            header.tempoBpm = 60.0 + random.nextInt(120);
        if (chance(10))
            header.tripletFeel = static_cast<TripletFeel>(random.nextInt(3));

        auto& measure = track.measures[static_cast<std::size_t>(m)];
        measure.clef = strings < 6 ? Clef::bass : Clef::treble;
        for (int v = 0; v < (chance(3) ? 2 : 1); ++v)
        {
            if (chance(12))
                continue; // an empty measure
            const auto wanted = header.ticks() + (chance(10) ? 480 : chance(10) ? -480 : 0);
            for (auto filled = 0; filled < wanted;)
            {
                Beat next;
                next.duration.denominator = 2 << random.nextInt(5);
                if (chance(6))
                    next.duration.dots = 1 + random.nextInt(2);
                const auto group = chance(6) ? 3 : 1;
                if (group == 3)
                    next.duration = { 8 << random.nextInt(2), 0, 3, 2 };
                for (int g = 0; g < group; ++g)
                {
                    next.notes.clear();
                    if (!chance(7))
                        for (int s = 0; s < strings; ++s)
                            if (chance(strings) || (s == strings - 1 && next.notes.empty()))
                                next.notes.push_back(randomNote(random, s, percussion));
                    next.velocity = chance(5) ? 31 + 16 * random.nextInt(6) : 95;
                    next.stroke = chance(10) ? static_cast<Stroke>(1 + random.nextInt(4)) : Stroke::none;
                    next.text = chance(14) ? "text" : "";
                    next.chord.reset();
                    if (chance(8))
                        next.chord = ScoreChord { "C#m7b5", {}, {}, 1 };
                    beatsOf(score, m, v).push_back(next);
                    filled += next.duration.ticks();
                }
            }
        }
    }
    return score;
}

juce::String describe(const DrawItem& item)
{
    auto text = "role " + juce::String(static_cast<int>(item.role)) + " at " + item.bounds.toString();
    if (const auto* t = std::get_if<DrawItem::Text>(&item.shape))
        text << " \"" << t->text << "\"";
    return text;
}

int countRole(const ScoreLayout& layout, Role role)
{
    auto count = 0;
    for (const auto& system : layout.systems)
        for (const auto& item : system.items)
            count += item.role == role ? 1 : 0;
    return count;
}

// The accidentals of a layout in reading order.
std::vector<char32_t> accidentals(const ScoreLayout& layout)
{
    std::vector<char32_t> result;
    for (const auto& system : layout.systems)
        for (const auto& item : system.items)
            if (item.role == Role::accidental)
                result.push_back(std::get<DrawItem::Glyph>(item.shape).code);
    return result;
}
} // namespace

class ScoreLayoutTests final : public juce::UnitTest
{
public:
    ScoreLayoutTests() : juce::UnitTest("Score layout", "editor") {}

    void runTest() override
    {
        pitches();
        rhythm();
        accidentalRules();
        invariants();
        pages();
        viewer();
    }

private:
    void pitches()
    {
        beginTest("pitches are spelled for the key");
        const auto spelled = [&](int midi, int key, int letter, int alter)
        {
            const auto pitch = spellPitch(midi, key);
            expect(pitch.letter() == letter && pitch.alter == alter,
                   juce::String(midi) + " in " + juce::String(key) + " gave letter " + juce::String(pitch.letter()) + ", " + juce::String(pitch.alter));
        };
        spelled(60, 0, 0, 0);
        spelled(66, 0, 3, 1);   // F sharp in C
        spelled(70, 0, 6, -1);  // B flat in C
        spelled(66, -5, 4, -1); // G flat in D flat
        spelled(60, 7, 6, 1);   // B sharp in C sharp
        spelled(65, 6, 2, 1);   // E sharp in F sharp
        spelled(59, -6, 0, -1); // C flat in G flat
        expectEquals(spellPitch(60, 0).step, bottomLineStep(Clef::treble) - 2); // middle C, one ledger line below
        expectEquals(spellPitch(60, 7).step, spellPitch(60, 0).step - 1);
        for (int key = -7; key <= 7; ++key)
            for (int midi = 20; midi < 110; ++midi)
            {
                constexpr int semitones[] { 0, 2, 4, 5, 7, 9, 11 };
                const auto pitch = spellPitch(midi, key);
                expectEquals((pitch.step / 7) * 12 + semitones[pitch.letter()] + pitch.alter, midi);
            }

        beginTest("chords are spelled in thirds and fifths");
        const auto chord = [&](std::vector<int> midi, int key, std::vector<std::pair<int, int>> expected)
        {
            const auto lean = chordLean(midi, key);
            for (std::size_t i = 0; i < midi.size(); ++i)
            {
                const auto pitch = spellPitch(midi[i], key, lean);
                expect(pitch.letter() == expected[i].first && pitch.alter == expected[i].second, "note " + juce::String(midi[i]));
            }
        };
        chord({ 66, 70 }, 0, { { 3, 1 }, { 5, 1 } });              // F# A#, not F# Bb
        chord({ 56, 63 }, 0, { { 5, -1 }, { 2, -1 } });            // Ab Eb, not G# Eb
        chord({ 56, 63, 68, 73 }, 0, { { 5, -1 }, { 2, -1 }, { 5, -1 }, { 1, -1 } }); // Absus4 stays flat too
        chord({ 61, 68 }, 0, { { 0, 1 }, { 4, 1 } });              // C# G#
        chord({ 60, 64, 67, 70 }, 0, { { 0, 0 }, { 2, 0 }, { 4, 0 }, { 6, -1 } }); // C7 keeps its B flat
        chord({ 60, 63, 67 }, 0, { { 0, 0 }, { 2, -1 }, { 4, 0 } });

        beginTest("the open low E string is written an octave up");
        ScoreTrack track;
        expectEquals(writtenPitch(track, note(0, 0)), 52);
        track.capo = 2;
        expectEquals(writtenPitch(track, note(0, 0)), 54);
    }

    void rhythm()
    {
        const auto groups = [](Score& score)
        {
            juce::StringArray result;
            for (const auto& group : beamGroups(score.tracks[0].measures[0].voices[0], score.measures[0]))
                result.add(juce::String(group.first) + "-" + juce::String(group.last));
            return result.joinIntoString(" ");
        };
        const auto fill = [](Score& score, int count, Duration duration)
        {
            for (int i = 0; i < count; ++i)
                beatsOf(score, 0).push_back(beat(duration, { note(3, i) }));
        };

        beginTest("beams follow the meter");
        auto score = makeEmptyScore(1);
        fill(score, 8, { 8 });
        expectEquals(groups(score), juce::String("0-3 4-7"));
        score.measures[0].numerator = 7;
        score.measures[0].denominator = 8;
        beatsOf(score, 0).pop_back();
        expectEquals(groups(score), juce::String("0-1 2-3 4-6"));
        score.measures[0].numerator = 6;
        beatsOf(score, 0).pop_back();
        expectEquals(groups(score), juce::String("0-2 3-5"));
        score = makeEmptyScore(1);
        fill(score, 16, { 16 });
        expectEquals(groups(score), juce::String("0-3 4-7 8-11 12-15"));
        beatsOf(score, 0)[1].notes.clear();
        expectEquals(groups(score), juce::String("2-3 4-7 8-11 12-15"));

        beginTest("a tuplet across the beat stays in one piece");
        score = makeEmptyScore(1);
        beatsOf(score, 0).push_back(beat({ 8 }, { note(3, 1) }));
        fill(score, 3, { 8, 0, 3, 2 });
        beatsOf(score, 0).push_back(beat({ 8 }, { note(3, 1) }));
        expectEquals(groups(score), juce::String("1-3"));

        beginTest("tuplet groups close on mixed values");
        score = makeEmptyScore(1);
        beatsOf(score, 0) = { beat({ 4, 0, 3, 2 }, { note(3, 1) }), beat({ 8, 0, 3, 2 }, {}), beat({ 8, 0, 3, 2 }, { note(3, 1) }),
                              beat({ 8, 0, 3, 2 }, { note(3, 1) }), beat({ 8, 0, 3, 2 }, { note(3, 1) }) };
        const auto tuplets = tupletGroups(score.tracks[0].measures[0].voices[0]);
        expectEquals(static_cast<int>(tuplets.size()), 2);
        expect(tuplets[0].last == 1 && tuplets[1].first == 2 && tuplets[1].last == 4);
    }

    void accidentalRules()
    {
        // F sharp is fret 6 on the B string's lower neighbour: string 3 (G) fret 11; F natural fret 10.
        const auto sharp = note(3, 11), natural = note(3, 10);
        const auto layoutOf = [](const Score& score) { return layoutScore(score, 0, {}); };

        beginTest("an accidental lasts to the bar line and no further");
        auto score = makeEmptyScore(2);
        beatsOf(score, 0) = { beat({ 4 }, { sharp }), beat({ 4 }, { sharp }), beat({ 4 }, { natural }), beat({ 4 }, { sharp }) };
        beatsOf(score, 1) = { beat({ 1 }, { sharp }) };
        using Codes = std::vector<char32_t>;
        expect(accidentals(layoutOf(score)) == Codes { glyphs::accidentalSharp, glyphs::accidentalNatural, glyphs::accidentalSharp,
                                                       glyphs::accidentalSharp });

        beginTest("the key signature covers its own notes");
        score.measures[0].keySignature = score.measures[1].keySignature = 2;
        expect(accidentals(layoutOf(score)) == Codes { glyphs::accidentalNatural, glyphs::accidentalSharp });

        beginTest("a tied note repeats no accidental, another octave needs its own");
        score = makeEmptyScore(2);
        beatsOf(score, 0) = { beat({ 2 }, { sharp }), beat({ 2 }, { note(5, 14) }) };
        auto held = note(5, 14);
        held.tied = true;
        beatsOf(score, 1) = { beat({ 1 }, { held }) };
        expect(accidentals(layoutOf(score)) == Codes { glyphs::accidentalSharp, glyphs::accidentalSharp });
    }

    void invariants()
    {
        auto random = getRandom();
        const std::vector<std::vector<int>> tuningList { { 40, 45, 50, 55, 59, 64 }, { 28, 33, 38, 43 }, { 30, 35, 40, 45, 50, 55, 59, 64 },
                                                         { 38, 45, 50, 55, 59, 64 } };
        for (int round = 0; round < 24; ++round)
        {
            beginTest("layout invariants, round " + juce::String(round));
            const auto percussion = round % 6 == 5;
            const auto score = randomScore(random, 30, tuningList[static_cast<std::size_t>(round % 4)], percussion);
            LayoutOptions options;
            options.notation = round % 3 != 1;
            options.tablature = round % 3 != 2;
            options.drumTab = true;
            options.markIrregular = round % 2 == 0;
            options.width = round % 5 == 4 ? 0.0f : 110.0f + static_cast<float>(random.nextInt(80));
            const auto layout = layoutScore(score, 0, options);
            checkPlacement(score, layout);
            checkNotes(score, layout);
            checkOverlaps(layout);
            checkHits(layout);
        }

        beginTest("a track with nothing in it still lays out");
        const auto empty = layoutScore(makeEmptyScore(5), 0, {});
        expectEquals(static_cast<int>(empty.systems.size()), 1);
        expectEquals(static_cast<int>(empty.systems[0].measures.size()), 5);
        expect(layoutScore(makeEmptyScore(1), 7, {}).systems.empty());
    }

    void checkPlacement(const Score& score, const ScoreLayout& layout)
    {
        auto expected = 0;
        auto bottom = -1.0f;
        for (std::size_t s = 0; s < layout.systems.size(); ++s)
        {
            const auto& system = layout.systems[s];
            expect(system.y > bottom && system.height > 0.0f);
            bottom = system.y + system.height;
            if (layout.options.width > 0.0f && s + 1 < layout.systems.size() && layout.width <= layout.options.width + 0.01f)
                expectWithinAbsoluteError(system.width, layout.options.width, 0.2f);

            for (const auto& item : system.items)
            {
                if (item.role == Role::ledger && item.bounds.getWidth() > 6.0f)
                    expect(false, "stray ledger line, " + describe(item));
                if (std::holds_alternative<juce::Path>(item.shape))
                    continue; // the bounds of a curve reach out to its control points
                if (item.bounds.getX() < -1.0f || item.bounds.getRight() > system.width + 1.5f || item.bounds.getY() < -0.1f
                    || item.bounds.getBottom() > system.height + 0.1f)
                    expect(false, "ink outside the system, " + describe(item));
            }

            auto edge = 0.0f;
            for (const auto& measure : system.measures)
            {
                expectEquals(measure.index, expected++);
                expectWithinAbsoluteError(measure.x, edge, 0.01f);
                edge = measure.x + measure.width;
                const auto& content = score.tracks[0].measures[static_cast<std::size_t>(measure.index)];
                for (int v = 0; v < 2; ++v)
                {
                    const auto& slots = measure.voices[v];
                    expectEquals(slots.size(), content.voices[static_cast<std::size_t>(v)].beats.size() + 1);
                    for (std::size_t b = 0; b + 1 < slots.size(); ++b)
                    {
                        expect(slots[b].x > measure.x && slots[b].x < edge, "beat outside its measure");
                        if (b > 0)
                            expect(slots[b].x > slots[b - 1].x && slots[b].tick > slots[b - 1].tick, "beats out of order");
                    }
                }
            }
        }
        expectEquals(expected, static_cast<int>(score.measures.size()));
    }

    void checkNotes(const Score& score, const ScoreLayout& layout)
    {
        auto heads = 0, frets = 0;
        for (const auto& measure : score.tracks[0].measures)
            for (std::size_t v = 0; v < 2; ++v)
                for (const auto& b : measure.voices[v].beats)
                    for (const auto& n : b.notes)
                    {
                        heads += 1 + (n.grace ? 1 : 0) + (hasTechnique(n.techniques, Technique::ghostNote) ? 2 : 0);
                        frets += 1 + (n.grace ? 1 : 0) + (n.trillFret >= 0 ? 1 : 0);
                    }
        if (layout.hasStaff)
            expectEquals(countRole(layout, Role::head), heads);
        if (layout.hasTab)
            expectEquals(countRole(layout, Role::fret), frets);
    }

    // Marks must keep clear of the notes and of each other.
    void checkOverlaps(const ScoreLayout& layout)
    {
        const auto isMark = [](Role role)
        {
            switch (role)
            {
                case Role::measureNumber:
                case Role::label:
                case Role::chordName:
                case Role::text:
                case Role::tempo:
                case Role::technique:
                case Role::ending:
                case Role::dynamics:
                case Role::stroke: return true;
                default: return false;
            }
        };
        const auto isNote = [](Role role)
        {
            return role == Role::head || role == Role::accidental || role == Role::stem || role == Role::fret || role == Role::rest
                || role == Role::flag || role == Role::clef || role == Role::keySignature || role == Role::timeSignature;
        };
        for (const auto& system : layout.systems)
        {
            std::vector<const DrawItem*> marks, notes;
            for (const auto& item : system.items)
            {
                if (isMark(item.role))
                    marks.push_back(&item);
                else if (isNote(item.role) && !std::holds_alternative<juce::Path>(item.shape)) // slanted: the bounds say little
                    notes.push_back(&item);
            }
            const auto clash = [](const DrawItem& a, const DrawItem& b)
            {
                return a.bounds.reduced(0.04f).intersects(b.bounds.reduced(0.04f));
            };
            for (std::size_t i = 0; i < marks.size(); ++i)
            {
                // Pieces of one mark (a wavy line, a boxed label) may touch each other.
                for (std::size_t j = i + 1; j < marks.size(); ++j)
                    if (marks[i]->role != marks[j]->role || marks[i]->role == Role::chordName || marks[i]->role == Role::text)
                        if (clash(*marks[i], *marks[j]))
                            expect(false, describe(*marks[i]) + " over " + describe(*marks[j]));
                if (marks[i]->role != Role::stroke) // brush arrows stand among the numbers
                    for (const auto* n : notes)
                        if (clash(*marks[i], *n))
                            expect(false, describe(*marks[i]) + " over " + describe(*n));
            }
            for (std::size_t i = 0; i < notes.size(); ++i)
                for (std::size_t j = i + 1; j < notes.size(); ++j)
                {
                    const auto pair = [&](Role a, Role b)
                    {
                        return (notes[i]->role == a && notes[j]->role == b) || (notes[i]->role == b && notes[j]->role == a);
                    };
                    if (notes[i]->bounds == notes[j]->bounds && notes[i]->role == notes[j]->role)
                        continue; // both voices on the same note
                    if ((pair(Role::fret, Role::fret) || pair(Role::accidental, Role::accidental) || pair(Role::accidental, Role::head))
                        && clash(*notes[i], *notes[j]))
                        expect(false, describe(*notes[i]) + " over " + describe(*notes[j]));
                }
        }
    }

    void checkHits(const ScoreLayout& layout)
    {
        auto missed = 0;
        for (const auto& system : layout.systems)
            for (const auto& measure : system.measures)
            {
                for (int v = 0; v < 2; ++v)
                    for (int b = 0; b < static_cast<int>(measure.voices[v].size()); ++b)
                    {
                        const auto& slot = measure.voices[v][static_cast<std::size_t>(b)];
                        if (slot.right <= slot.left)
                            continue; // no room after a full measure
                        for (int s = 0; s < layout.strings; ++s)
                        {
                            const auto hit = layout.hitTest(layout.stringArea(measure.index, v, b, s).getCentre(), v);
                            if (!hit || hit->measure != measure.index || hit->beat != b || (layout.hasTab && hit->stringIndex != s))
                                ++missed;
                        }
                        for (const auto& head : slot.heads)
                        {
                            const auto hit = layout.hitTest({ slot.x, system.y + head.y }, v);
                            if (!hit || hit->beat != b || !hit->stringIndex)
                                ++missed;
                        }
                    }
                auto last = measure.x;
                for (int tick = 0; tick <= measure.ticks; tick += 60)
                {
                    const auto x = layout.tickX({ measure.index, tick });
                    if (x < last - 0.001f || x > measure.x + measure.width + 0.001f)
                        ++missed;
                    last = x;
                }
                for (const auto& column : measure.columns)
                    if (std::abs(layout.columnArea({ measure.index, column.tick }).getX() - column.left) > 0.001f)
                        ++missed;
            }
        expectEquals(missed, 0, "clicks that land somewhere else");
    }

    void pages()
    {
        beginTest("pages hold every system inside the margins and export as a PDF");
        auto random = getRandom();
        auto score = randomScore(random, 60, { 40, 45, 50, 55, 59, 64 });
        beatsOf(score, 0).assign(64, beat({ 64 }, { note(5, 12), note(0, 13) })); // wider than a page
        const ScorePages printed(score, 0, {});
        expect(printed.count() > 1);
        const auto page = printed.image(0, 72.0f);
        const juce::Image::BitmapData pixels(page, juce::Image::BitmapData::readOnly);
        auto ink = 0;
        for (int y = 0; y < page.getHeight(); ++y)
            for (int x = 0; x < page.getWidth(); ++x)
            {
                const auto dark = pixels.getPixelColour(x, y).getBrightness() < 0.5f;
                ink += dark ? 1 : 0;
                if (dark && (x < 30 || x > page.getWidth() - 30 || y < 30 || y > page.getHeight() - 30))
                    expect(false, "ink in the margin at " + juce::String(x) + ", " + juce::String(y));
            }
        expect(ink > 2000);

        const juce::TemporaryFile file(".pdf");
        expect(printed.writePdf(file.getFile()));
        juce::MemoryBlock data;
        expect(file.getFile().loadFileAsData(data));
        const auto text = juce::String::createStringFromData(data.getData(), 8);
        expect(text.startsWith("%PDF-1.4"));

        beginTest("one Graphics is asked for per page");
        auto asked = 0;
        juce::Image canvas(juce::Image::RGB, 100, 100, true, juce::SoftwareImageType());
        std::unique_ptr<juce::Graphics> graphics;
        renderScorePages(score, 0, PageSize::letter(), [&](int index) -> juce::Graphics&
        {
            expectEquals(index, asked++);
            graphics = std::make_unique<juce::Graphics>(canvas);
            return *graphics;
        });
        expect(asked > 1);
    }

    static juce::MouseEvent mouse(juce::Component& target, juce::Point<float> at, juce::Point<float> down)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier,
                 juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                 juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                 &target, &target, now, down, now, 1, at != down };
    }

    void viewer()
    {
        SongDocument document;
        TransportEngine transport;
        auto score = makeEmptyScore(60);
        for (int m = 0; m < 60; ++m)
            for (int b = 0; b < 4; ++b)
                beatsOf(score, m).push_back(beat({ 4 }, { note(2, b) }));
        document.openScore(score);
        transport.setSong(document.song());
        transport.setDurationSec(document.timeline().back().endSec);

        ViewerComponent view(document, transport);
        view.setVisible(true);
        view.setSize(1000, 600);
        auto now = 1.0;
        const auto run = [&](int frames) { for (int i = 0; i < frames; ++i) view.updateFrame(now += 1.0 / 60.0); };
        run(2);

        beginTest("a click seeks to the beat under it");
        view.mouseDown(mouse(view, { 500.0f, 200.0f }, { 500.0f, 200.0f }));
        view.mouseUp(mouse(view, { 500.0f, 200.0f }, { 500.0f, 200.0f }));
        const auto sought = transport.getPositionSec();
        expect(sought > 0.0);
        expectWithinAbsoluteError(std::fmod(sought + 1.0e-6, 0.5), 0.0, 1.0e-4); // on a quarter at 120 bpm
        expect(!transport.getLoopRegion().enabled);

        beginTest("a drag loops whole beats, in either direction");
        for (const auto backwards : { false, true })
        {
            const juce::Point<float> a(300.0f, 200.0f), b(700.0f, 200.0f);
            const auto from = backwards ? b : a, to = backwards ? a : b;
            transport.clearLoop();
            view.mouseDown(mouse(view, from, from));
            view.mouseDrag(mouse(view, to, from));
            view.mouseUp(mouse(view, to, from));
            const auto loop = transport.getLoopRegion();
            expect(loop.enabled && loop.startSec < sought && loop.endSec > sought);
        }

        beginTest("a seek far ahead scrolls there smoothly");
        run(400); // let the pause after touching the page pass
        const auto before = view.scrollPosition();
        transport.seek(document.timeline()[50].startSec);
        run(1);
        const auto first = view.scrollPosition();
        run(120);
        const auto settled = view.scrollPosition();
        expect(first >= before && first < settled, "jumped");
        expect(settled > before + 100.0f);
    }
};

static ScoreLayoutTests scoreLayoutTests;

} // namespace toanjam

#include <JuceHeader.h>

#include <algorithm>
#include <array>
#include <optional>
#include <set>

#include "theory/Chords.h"
#include "theory/Scales.h"
#include "theory/Voicings.h"

namespace toanjam::theory
{

namespace
{
const std::vector<int> kGuitar { 40, 45, 50, 55, 59, 64 };
const std::vector<int> kDropD { 38, 45, 50, 55, 59, 64 };
const std::vector<int> kDadgad { 38, 45, 50, 55, 57, 62 };
const std::vector<int> kSevenString { 35, 40, 45, 50, 55, 59, 64 };
const std::vector<int> kEightString { 30, 35, 40, 45, 50, 55, 59, 64 };
const std::vector<int> kBass { 28, 33, 38, 43 };
const std::vector<int> kFiveStringBass { 23, 28, 33, 38, 43 };

juce::String join(const std::vector<int>& frets)
{
    juce::String text;
    for (const auto fret : frets)
        text << (text.isEmpty() ? "" : " ") << (fret < 0 ? juce::String("x") : juce::String(fret));
    return text;
}

const ChordType& chordType(const char* symbol)
{
    return chordLibrary()[static_cast<std::size_t>(chordIndex(symbol))];
}

const ScaleType& scaleType(const char* name)
{
    return scaleLibrary()[static_cast<std::size_t>(scaleIndex(name))];
}

juce::String spelled(const Scale& scale)
{
    juce::String text;
    for (const auto interval : scale.type->intervals)
        text << (text.isEmpty() ? "" : " ") << juce::String((scale.root + interval).text());
    return text;
}

// Written apart from the generator on purpose: what a hand can do, not how shapes are found.
juce::String whyUnplayable(const std::vector<int>& frets, const std::vector<int>& fingers)
{
    std::array<int, 5> fretOf {};
    std::array<int, 5> lowestString {};
    std::array<int, 5> highestString {};
    lowestString.fill(99);
    highestString.fill(-1);
    for (std::size_t s = 0; s < frets.size(); ++s)
    {
        const auto finger = fingers[s];
        if (frets[s] < 0)
        {
            if (finger != -1)
                return "finger on a muted string";
            continue;
        }
        if (frets[s] == 0)
        {
            if (finger != 0)
                return "finger on an open string";
            continue;
        }
        if (finger < 1 || finger > 4)
            return "no finger for a fretted string";
        const auto f = static_cast<std::size_t>(finger);
        if (fretOf[f] != 0 && fretOf[f] != frets[s])
            return "one finger on two frets";
        fretOf[f] = frets[s];
        lowestString[f] = std::min(lowestString[f], static_cast<int>(s));
        highestString[f] = std::max(highestString[f], static_cast<int>(s));
    }

    auto previous = 0;
    auto lowest = 0;
    for (std::size_t f = 1; f <= 4; ++f)
    {
        if (fretOf[f] == 0)
            continue;
        if (fretOf[f] < previous)
            return "crossed fingers";
        previous = fretOf[f];
        lowest = lowest == 0 ? fretOf[f] : lowest;
        for (int s = lowestString[f]; s <= highestString[f]; ++s)
            if (frets[static_cast<std::size_t>(s)] < fretOf[f])
                return "a barre stops a string that should ring open or stay silent";
    }
    if (previous - lowest > (lowest < 5 ? 3 : 4))
        return "stretch too wide";
    return {};
}
} // namespace

class TheoryTests final : public juce::UnitTest
{
public:
    TheoryTests() : juce::UnitTest("Music theory", "theory") {}

    void runTest() override
    {
        testNaming();
        testScales();
        testScalePositions();
        testChords();
        testVoicings();
    }

private:
    void expectText(const std::string& actual, const char* expected)
    {
        expectEquals(juce::String(actual), juce::String(expected));
    }

    void testNaming()
    {
        beginTest("pitch names and middle C");
        expectText(pitchName(60), "C4");
        expectText(pitchName(60, 0, 3), "C3");
        expectText(pitchName(60, 0, 5), "C5");
        expectText(pitchName(40), "E2");
        expectText(pitchName(23), "B0");
        expectText(pitchName(0), "C-1");
        expectText(pitchName(60, NoteName { 6, 1 }), "B#3"); // the octave follows the letter
        expectText(pitchName(59, NoteName { 0, -1 }), "Cb4");

        beginTest("spelling follows the key signature");
        expectText(spellInKey(10, -1).text(), "Bb");
        expectText(spellInKey(6, 1).text(), "F#");
        expectText(spellInKey(6, -5).text(), "Gb");
        expectText(spellInKey(8, 0).text(), "G#");  // leading note of A minor
        expectText(spellInKey(3, 0).text(), "Eb");
        expectText(spellInKey(1, -1).text(), "C#"); // leading note of D minor
        expectText(spellInKey(5, 6).text(), "E#");
        expectText(spellInKey(11, -6).text(), "Cb");
        expectText(spellInKey(0, 7).text(), "B#");
        for (int key = -7; key <= 7; ++key)
        {
            const Scale major(pitchClassOf(key * 7), scaleType("Major"));
            std::set<int> letters;
            for (int pitchClass = 0; pitchClass < 12; ++pitchClass)
            {
                const auto spelling = spellInKey(pitchClass, key);
                expectEquals(spelling.pitchClass(), pitchClass);
                expect(std::abs(spelling.accidental) <= 1, "double accidental in key " + juce::String(key));
                if (major.intervalOf(pitchClass))
                    letters.insert(spelling.letter);
            }
            expectEquals(static_cast<int>(letters.size()), 7, "each letter once in key " + juce::String(key));
        }

        beginTest("intervals");
        for (const auto* text : { "1", "b3", "#4", "bb7", "b9", "#11", "13" })
            expectText(parseFormula(text).front().name(), text);
        expectEquals(parseFormula("#11").front().semitones, 18);
    }

    void testScales()
    {
        beginTest("scale spelling");
        expectEquals(spelled({ 3, scaleType("Major") }), juce::String("Eb F G Ab Bb C D"));
        expectEquals(spelled({ 6, scaleType("Major") }), juce::String("F# G# A# B C# D# E#"));
        expectEquals(spelled({ 9, scaleType("Harmonic minor") }), juce::String("A B C D E F G#"));
        expectEquals(spelled({ 7, scaleType("Altered") }), juce::String("G Ab Bb Cb Db Eb F"));
        expectEquals(spelled({ 1, scaleType("Natural minor") }), juce::String("C# D# E F# G# A B"));
        expectEquals(spelled({ 4, scaleType("Blues") }), juce::String("E G A Bb B D"));

        beginTest("modes are rotations of their parent scale");
        const auto expectModes = [this](const char* parent, std::initializer_list<const char*> modes)
        {
            const auto& steps = scaleType(parent).intervals;
            auto degree = std::size_t { 0 };
            for (const auto* mode : modes)
            {
                std::set<int> rotated;
                for (const auto step : steps)
                    rotated.insert(pitchClassOf(step.semitones - steps[degree].semitones));
                std::set<int> listed;
                for (const auto interval : scaleType(mode).intervals)
                    listed.insert(interval.semitones);
                expect(rotated == listed, mode);
                ++degree;
            }
        };
        expectModes("Major", { "Ionian", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Aeolian", "Locrian" });
        expectModes("Harmonic minor", { "Harmonic minor", "Locrian natural 6", "Ionian augmented", "Dorian #4",
                                        "Phrygian dominant", "Lydian #2", "Super Locrian bb7" });
        expectModes("Melodic minor", { "Melodic minor", "Dorian b2", "Lydian augmented", "Lydian dominant",
                                       "Mixolydian b6", "Locrian natural 2", "Altered" });
        expectModes("Major pentatonic", { "Major pentatonic", "Egyptian" });

        beginTest("the library is well formed");
        std::set<std::string> names;
        for (const auto& type : scaleLibrary())
        {
            expect(names.insert(type.name).second, "duplicate " + type.name);
            expectEquals(type.intervals.front().semitones, 0);
            for (std::size_t i = 1; i < type.intervals.size(); ++i)
                expect(type.intervals[i].semitones > type.intervals[i - 1].semitones, type.name);
            expect(type.intervals.back().semitones < 12, type.name);
        }
    }

    void testScalePositions()
    {
        const auto text = [](const ScalePosition& position)
        {
            juce::String result;
            for (const auto& string : position.frets)
                result << (result.isEmpty() ? "" : " | ") << join(string);
            return result;
        };

        beginTest("pentatonic boxes");
        const auto boxes = scalePositions({ 9, scaleType("Minor pentatonic") }, kGuitar, 24);
        expectEquals(static_cast<int>(boxes.size()), 5);
        expectEquals(text(boxes[0]), juce::String("0 3 | 0 3 | 0 2 | 0 2 | 1 3 | 0 3"));
        expectEquals(text(boxes[2]), juce::String("5 8 | 5 7 | 5 7 | 5 7 | 5 8 | 5 8"));
        expectEquals(text(boxes[3]), juce::String("8 10 | 7 10 | 7 10 | 7 9 | 8 10 | 8 10"));

        beginTest("major scale box");
        const auto major = scalePositions({ 7, scaleType("Major") }, kGuitar, 24);
        expectEquals(text(major[2]), juce::String("3 5 | 2 3 5 | 2 4 5 | 2 4 5 | 3 5 | 2 3 5"));

        beginTest("boxes stay in the scale and under one hand on any neck");
        for (const auto& tuning : { kGuitar, kDropD, kDadgad, kSevenString, kEightString, kBass, kFiveStringBass })
            for (const auto* scaleName : { "Major", "Harmonic minor", "Blues", "Diminished whole-half", "Hirajoshi" })
                for (int root = 0; root < 12; ++root)
                {
                    const Scale scale(root, scaleType(scaleName));
                    for (const auto& position : scalePositions(scale, tuning, 24))
                    {
                        expect(position.highestFret() - position.lowestFret() <= 6);
                        auto previous = 0;
                        for (std::size_t s = 0; s < tuning.size(); ++s)
                            for (const auto fret : position.frets[s])
                            {
                                expect(scale.intervalOf(tuning[s] + fret).has_value());
                                expect(tuning[s] + fret > previous, "each note once, rising");
                                previous = tuning[s] + fret;
                            }
                    }
                }
    }

    void testChords()
    {
        const auto detected = [](std::vector<int> pitches, int key = 0)
        {
            const auto chords = detectChords(pitches, key);
            return chords.empty() ? std::string("-") : chords.front().name();
        };

        beginTest("chord detection");
        expectText(detected({ 48, 52, 55, 60, 64 }), "C");
        expectText(detected({ 45, 52, 57, 60, 64 }), "Am");
        expectText(detected({ 40, 47, 52 }), "E5");
        expectText(detected({ 43, 47, 50, 53 }), "G7");
        expectText(detected({ 42, 45, 50, 57 }), "D/F#");
        expectText(detected({ 45, 48, 52, 55 }), "Am7");
        expectText(detected({ 48, 52, 55, 57 }), "C6"); // same notes, other bass
        expectText(detected({ 47, 50, 53, 57 }), "Bm7b5");
        expectText(detected({ 47, 50, 53, 56 }), "Bdim7");
        expectText(detected({ 40, 50, 56, 62, 67 }), "E7#9"); // no fifth, as usually played
        expectText(detected({ 50, 57, 62, 67 }), "Dsus4");
        expectText(detected({ 46, 50, 53 }, -2), "Bb");
        expectText(detected({ 46, 50, 53 }, 6), "A#");
        expectText(detected({ 60, 61, 62, 63 }), "-");
        expectText(detected({ 60 }), "-");

        beginTest("every library chord is recognised from its own notes in every key");
        for (const auto& type : chordLibrary())
            for (int root = 0; root < 12; ++root)
            {
                std::vector<int> pitches;
                for (const auto interval : type.intervals)
                    pitches.push_back(48 + root + interval.semitones);
                const auto chords = detectChords(pitches);
                const auto found = std::any_of(chords.begin(), chords.end(), [&](const Chord& c)
                { return c.type == &type && c.root.pitchClass() == root && !c.bass; });
                expect(found, "not recognised: " + type.name);
            }
    }

    void testVoicings()
    {
        const auto rankOf = [this](int root, const char* symbol, const char* shape, std::optional<int> bass = {})
        {
            const auto voicings = findVoicings({ root, chordType(symbol), bass }, kGuitar);
            for (std::size_t i = 0; i < voicings.size(); ++i)
                if (join(voicings[i].frets) == shape)
                    return static_cast<int>(i) + 1;
            logMessage(juce::String(symbol) + " list starts " + (voicings.empty() ? "empty" : join(voicings[0].frets)));
            return 1000;
        };

        beginTest("the shapes every guitarist learns come first");
        expectEquals(rankOf(0, "", "x 3 2 0 1 0"), 1);
        expectEquals(rankOf(4, "", "0 2 2 1 0 0"), 1);
        expectEquals(rankOf(4, "m", "0 2 2 0 0 0"), 1);
        expectEquals(rankOf(9, "", "x 0 2 2 2 0"), 1);
        expectEquals(rankOf(9, "m", "x 0 2 2 1 0"), 1);
        expectEquals(rankOf(2, "", "x x 0 2 3 2"), 1);
        expectEquals(rankOf(2, "m", "x x 0 2 3 1"), 1);
        expectLessOrEqual(rankOf(7, "", "3 2 0 0 0 3"), 2);
        expectLessOrEqual(rankOf(5, "", "1 3 3 2 1 1"), 3);
        expectLessOrEqual(rankOf(11, "m", "x 2 4 4 3 2"), 3);
        expectLessOrEqual(rankOf(11, "7", "x 2 1 2 0 2"), 3);
        expectLessOrEqual(rankOf(2, "", "2 0 0 2 3 x", 6), 3);

        beginTest("fingers");
        const auto fingers = [this](std::vector<int> frets)
        {
            const auto shape = fingerShape(frets);
            expect(shape.has_value());
            return shape ? join(shape->fingers) : juce::String();
        };
        expectEquals(fingers({ -1, 3, 2, 0, 1, 0 }), juce::String("x 3 2 0 1 0"));
        expectEquals(fingers({ 1, 3, 3, 2, 1, 1 }), juce::String("1 3 4 2 1 1"));
        expectEquals(fingers({ 0, 2, 2, 1, 0, 0 }), juce::String("0 2 3 1 0 0"));
        expectEquals(fingers({ -1, 2, 4, 4, 3, 2 }), juce::String("x 1 3 4 2 1"));
        expectEquals(fingers({ 3, 5, 5, -1, -1, -1 }), juce::String("1 3 4 x x x"));
        expect(!fingerShape({ 1, 5, 1, 5, 1, 9 }).has_value());
        expect(!fingerShape({ 1, 0, 1, 2, 3, 4 }).has_value(), "no barre over a ringing open string");
        const auto barre = fingerShape({ 1, 3, 3, 2, 1, 1 });
        expect(barre && barre->barres.size() == 1 && barre->barres[0].fromString == 0 && barre->barres[0].toString == 5);

        beginTest("every voicing is playable and says what its name says");
        auto slowestMs = 0.0;
        for (const auto& tuning : { kGuitar, kDropD, kDadgad, kSevenString, kEightString, kBass, kFiveStringBass })
            for (const auto& type : chordLibrary())
                for (int root = 0; root < 12; root += 5)
                {
                    const Chord chord(root, type);
                    const auto start = juce::Time::getMillisecondCounterHiRes();
                    const auto voicings = findVoicings(chord, tuning);
                    slowestMs = juce::jmax(slowestMs, juce::Time::getMillisecondCounterHiRes() - start);
                    if (tuning.size() >= 6)
                        expect(voicings.size() >= 3, "too few shapes for " + chord.name());
                    std::set<std::vector<int>> seen;
                    for (const auto& voicing : voicings)
                    {
                        const auto label = juce::String(chord.name()) + " " + join(voicing.frets) + ": ";
                        const auto problem = whyUnplayable(voicing.frets, voicing.fingers);
                        expect(problem.isEmpty(), label + problem);
                        expect(seen.insert(voicing.frets).second, label + "listed twice");

                        std::set<int> sounding;
                        for (std::size_t s = 0; s < tuning.size(); ++s)
                            if (voicing.frets[s] >= 0)
                                sounding.insert(pitchClassOf(tuning[s] + voicing.frets[s]));
                        for (const auto pitchClass : sounding)
                            expect(chord.intervalOf(pitchClass).has_value(), label + "note outside the chord");
                        for (const auto interval : type.intervals)
                            expect(type.canOmit(interval) || sounding.count(pitchClassOf(root + interval.semitones)) == 1,
                                   label + "missing " + interval.name());
                    }
                }
        logMessage("slowest voicing search " + juce::String(slowestMs, 1) + " ms");
        expectLessThan(slowestMs, 1000.0); // about 80 on the machine this was written on

        beginTest("a slash chord keeps its bass");
        for (const auto& voicing : findVoicings({ 0, chordType(""), 7 }, kGuitar))
        {
            const auto lowest = static_cast<std::size_t>(std::find_if(voicing.frets.begin(), voicing.frets.end(),
                                                                      [](int f) { return f >= 0; }) - voicing.frets.begin());
            expectEquals(pitchClassOf(kGuitar[lowest] + voicing.frets[lowest]), 7);
        }
    }
};

static TheoryTests theoryTests;

} // namespace toanjam::theory

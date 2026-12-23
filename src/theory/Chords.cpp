#include "theory/Chords.h"

#include <algorithm>
#include <array>

namespace toanjam::theory
{

bool ChordType::canOmit(Interval interval) const
{
    const auto has = [this](int degree)
    {
        return std::any_of(intervals.begin(), intervals.end(), [=](Interval i) { return i.degree == degree; });
    };
    if (interval == Interval { 5, 7 })
        return intervals.size() >= 4;
    if (interval == Interval { 9, 14 })
        return has(11) || has(13);
    if (interval == Interval { 11, 17 })
        return has(13);
    if (interval == Interval { 3, 4 })
        return has(11) && has(9) && !has(13);
    return false;
}

const std::vector<ChordType>& chordLibrary()
{
    struct Entry
    {
        const char* symbol;
        const char* name;
        const char* formula;
    };

    static const auto library = []
    {
        static constexpr std::array entries {
            Entry { "", "Major", "1 3 5" },
            Entry { "m", "Minor", "1 b3 5" },
            Entry { "5", "Power chord", "1 5" },
            Entry { "7", "Dominant seventh", "1 3 5 b7" },
            Entry { "maj7", "Major seventh", "1 3 5 7" },
            Entry { "m7", "Minor seventh", "1 b3 5 b7" },
            Entry { "sus2", "Suspended second", "1 2 5" },
            Entry { "sus4", "Suspended fourth", "1 4 5" },
            Entry { "dim", "Diminished", "1 b3 b5" },
            Entry { "aug", "Augmented", "1 3 #5" },
            Entry { "6", "Sixth", "1 3 5 6" },
            Entry { "m6", "Minor sixth", "1 b3 5 6" },
            Entry { "add9", "Added ninth", "1 3 5 9" },
            Entry { "m(add9)", "Minor added ninth", "1 b3 5 9" },
            Entry { "7sus4", "Seventh suspended fourth", "1 4 5 b7" },
            Entry { "m7b5", "Half diminished", "1 b3 b5 b7" },
            Entry { "dim7", "Diminished seventh", "1 b3 b5 bb7" },
            Entry { "m(maj7)", "Minor major seventh", "1 b3 5 7" },
            Entry { "9", "Dominant ninth", "1 3 5 b7 9" },
            Entry { "maj9", "Major ninth", "1 3 5 7 9" },
            Entry { "m9", "Minor ninth", "1 b3 5 b7 9" },
            Entry { "6/9", "Sixth added ninth", "1 3 5 6 9" },
            Entry { "m6/9", "Minor sixth added ninth", "1 b3 5 6 9" },
            Entry { "9sus4", "Ninth suspended fourth", "1 4 5 b7 9" },
            Entry { "7b5", "Seventh flat five", "1 3 b5 b7" },
            Entry { "7#5", "Augmented seventh", "1 3 #5 b7" },
            Entry { "maj7#5", "Major seventh sharp five", "1 3 #5 7" },
            Entry { "7b9", "Seventh flat nine", "1 3 5 b7 b9" },
            Entry { "7#9", "Seventh sharp nine", "1 3 5 b7 #9" },
            Entry { "add11", "Added eleventh", "1 3 5 11" },
            Entry { "maj7#11", "Major seventh sharp eleven", "1 3 5 7 #11" },
            Entry { "7#11", "Seventh sharp eleven", "1 3 5 b7 #11" },
            Entry { "7b13", "Seventh flat thirteen", "1 3 5 b7 b13" },
            Entry { "11", "Eleventh", "1 3 5 b7 9 11" },
            Entry { "m11", "Minor eleventh", "1 b3 5 b7 9 11" },
            Entry { "13", "Thirteenth", "1 3 5 b7 9 13" },
            Entry { "maj13", "Major thirteenth", "1 3 5 7 9 13" },
            Entry { "m13", "Minor thirteenth", "1 b3 5 b7 9 13" } };

        std::vector<ChordType> types;
        for (const auto& entry : entries)
            types.push_back({ entry.symbol, entry.name, parseFormula(entry.formula) });
        return types;
    }();
    return library;
}

int chordIndex(const std::string& symbol)
{
    const auto& library = chordLibrary();
    const auto it = std::find_if(library.begin(), library.end(), [&](const ChordType& t) { return t.symbol == symbol; });
    return it != library.end() ? static_cast<int>(it - library.begin()) : -1;
}

Chord::Chord(int rootPitchClass, const ChordType& chordType, std::optional<int> bassPitchClass)
    : Chord(spellRoot(rootPitchClass, chordType.intervals), chordType, bassPitchClass)
{
}

Chord::Chord(NoteName rootName, const ChordType& chordType, std::optional<int> bassPitchClass)
    : root(rootName), type(&chordType)
{
    if (bassPitchClass && pitchClassOf(*bassPitchClass) != root.pitchClass())
        bass = pitchClassOf(*bassPitchClass);
}

std::string Chord::name() const
{
    auto text = root.text() + type->symbol;
    if (bass)
        text += "/" + spell(*bass).text();
    return text;
}

std::optional<Interval> Chord::intervalOf(int pitchClass) const
{
    const auto distance = pitchClassOf(pitchClass - root.pitchClass());
    for (const auto interval : type->intervals)
        if (interval.semitones % 12 == distance)
            return interval;
    return std::nullopt;
}

NoteName Chord::spell(int pitchClass) const
{
    if (const auto interval = intervalOf(pitchClass))
        return root + *interval;
    return spellInKey(pitchClassOf(pitchClass), root.accidental < 0 ? -3 : 0);
}

std::vector<Chord> detectChords(const std::vector<int>& midiPitches, int keySignature)
{
    std::array<bool, 12> played {};
    auto lowest = 128;
    for (const auto pitch : midiPitches)
    {
        played[static_cast<std::size_t>(pitchClassOf(pitch))] = true;
        lowest = std::min(lowest, pitch);
    }

    struct Match
    {
        Chord chord;
        int cost;
    };
    std::vector<Match> matches;
    const auto& library = chordLibrary();
    for (int root = 0; root < 12; ++root)
    {
        if (!played[static_cast<std::size_t>(root)])
            continue;

        for (std::size_t t = 0; t < library.size(); ++t)
        {
            const auto& type = library[t];
            std::array<bool, 12> explained {};
            auto omitted = 0;
            auto complete = true;
            for (const auto interval : type.intervals)
            {
                const auto pitchClass = static_cast<std::size_t>(pitchClassOf(root + interval.semitones));
                explained[pitchClass] = true;
                if (played[pitchClass])
                    continue;
                ++omitted;
                complete = complete && type.canOmit(interval);
            }
            if (!complete)
                continue;

            auto everythingExplained = true;
            for (std::size_t i = 0; i < played.size(); ++i)
                everythingExplained = everythingExplained && (!played[i] || explained[i]);
            if (!everythingExplained)
                continue;

            // A root in the bass outweighs everything else: C6 and Am7 differ only there.
            const auto rootInBass = pitchClassOf(lowest) == root;
            const auto key = spellInKey(root, keySignature);
            matches.push_back({ Chord(key, type, lowest),
                                (rootInBass ? 0 : 100) + omitted * 40 + static_cast<int>(t) });
        }
    }

    std::stable_sort(matches.begin(), matches.end(), [](const Match& a, const Match& b) { return a.cost < b.cost; });
    std::vector<Chord> result;
    for (auto& match : matches)
        result.push_back(std::move(match.chord));
    return result;
}

} // namespace toanjam::theory

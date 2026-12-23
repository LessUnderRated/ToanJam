#include "theory/Scales.h"

#include <algorithm>
#include <array>

namespace toanjam::theory
{

const std::vector<ScaleType>& scaleLibrary()
{
    struct Entry
    {
        const char* name;
        const char* formula;
    };
    struct Group
    {
        const char* name;
        std::vector<Entry> entries;
    };

    static const auto library = []
    {
        const std::vector<Group> groups {
            { "Common", {
                { "Major", "1 2 3 4 5 6 7" },
                { "Natural minor", "1 2 b3 4 5 b6 b7" },
                { "Major pentatonic", "1 2 3 5 6" },
                { "Minor pentatonic", "1 b3 4 5 b7" },
                { "Blues", "1 b3 4 b5 5 b7" },
                { "Major blues", "1 2 b3 3 5 6" },
                { "Harmonic minor", "1 2 b3 4 5 b6 7" },
                { "Melodic minor", "1 2 b3 4 5 6 7" } } },
            { "Modes", {
                { "Ionian", "1 2 3 4 5 6 7" },
                { "Dorian", "1 2 b3 4 5 6 b7" },
                { "Phrygian", "1 b2 b3 4 5 b6 b7" },
                { "Lydian", "1 2 3 #4 5 6 7" },
                { "Mixolydian", "1 2 3 4 5 6 b7" },
                { "Aeolian", "1 2 b3 4 5 b6 b7" },
                { "Locrian", "1 b2 b3 4 b5 b6 b7" } } },
            { "Harmonic minor modes", {
                { "Locrian natural 6", "1 b2 b3 4 b5 6 b7" },
                { "Ionian augmented", "1 2 3 4 #5 6 7" },
                { "Dorian #4", "1 2 b3 #4 5 6 b7" },
                { "Phrygian dominant", "1 b2 3 4 5 b6 b7" },
                { "Lydian #2", "1 #2 3 #4 5 6 7" },
                { "Super Locrian bb7", "1 b2 b3 b4 b5 b6 bb7" } } },
            { "Melodic minor modes", {
                { "Dorian b2", "1 b2 b3 4 5 6 b7" },
                { "Lydian augmented", "1 2 3 #4 #5 6 7" },
                { "Lydian dominant", "1 2 3 #4 5 6 b7" },
                { "Mixolydian b6", "1 2 3 4 5 b6 b7" },
                { "Locrian natural 2", "1 2 b3 4 b5 b6 b7" },
                { "Altered", "1 b2 b3 b4 b5 b6 b7" } } },
            { "Symmetric", {
                { "Whole tone", "1 2 3 #4 #5 b7" },
                { "Diminished whole-half", "1 2 b3 4 b5 b6 6 7" },
                { "Diminished half-whole", "1 b2 b3 3 #4 5 6 b7" },
                { "Augmented", "1 b3 3 5 #5 7" },
                { "Chromatic", "1 b2 2 b3 3 4 b5 5 b6 6 b7 7" } } },
            { "Bebop", {
                { "Bebop dominant", "1 2 3 4 5 6 b7 7" },
                { "Bebop major", "1 2 3 4 5 #5 6 7" },
                { "Bebop minor", "1 2 b3 3 4 5 6 b7" } } },
            { "World", {
                { "Harmonic major", "1 2 3 4 5 b6 7" },
                { "Double harmonic", "1 b2 3 4 5 b6 7" },
                { "Hungarian minor", "1 2 b3 #4 5 b6 7" },
                { "Neapolitan minor", "1 b2 b3 4 5 b6 7" },
                { "Neapolitan major", "1 b2 b3 4 5 6 7" },
                { "Spanish eight-tone", "1 b2 b3 3 4 b5 b6 b7" },
                { "Enigmatic", "1 b2 3 #4 #5 #6 7" },
                { "Egyptian", "1 2 4 5 b7" },
                { "Hirajoshi", "1 2 b3 5 b6" },
                { "Kumoi", "1 2 b3 5 6" },
                { "In sen", "1 b2 4 5 b7" },
                { "Iwato", "1 b2 4 b5 b7" },
                { "Pelog", "1 b2 b3 5 b6" } } } };

        std::vector<ScaleType> types;
        for (const auto& group : groups)
            for (const auto& entry : group.entries)
                types.push_back({ entry.name, group.name, parseFormula(entry.formula) });
        return types;
    }();
    return library;
}

int scaleIndex(const std::string& name)
{
    const auto& library = scaleLibrary();
    const auto it = std::find_if(library.begin(), library.end(), [&](const ScaleType& t) { return t.name == name; });
    return it != library.end() ? static_cast<int>(it - library.begin()) : -1;
}

Scale::Scale(int rootPitchClass, const ScaleType& scaleType)
    : root(spellRoot(rootPitchClass, scaleType.intervals)), type(&scaleType)
{
}

std::string Scale::name() const
{
    return root.text() + " " + type->name;
}

std::optional<Interval> Scale::intervalOf(int pitchClass) const
{
    const auto distance = pitchClassOf(pitchClass - root.pitchClass());
    for (const auto interval : type->intervals)
        if (interval.semitones == distance)
            return interval;
    return std::nullopt;
}

std::optional<NoteName> Scale::spell(int pitchClass) const
{
    if (const auto interval = intervalOf(pitchClass))
        return root + *interval;
    return std::nullopt;
}

int ScalePosition::lowestFret() const
{
    auto lowest = startFret;
    for (const auto& string : frets)
        if (!string.empty())
            lowest = std::min(lowest, string.front());
    return lowest;
}

int ScalePosition::highestFret() const
{
    auto highest = startFret;
    for (const auto& string : frets)
        if (!string.empty())
            highest = std::max(highest, string.back());
    return highest;
}

std::vector<ScalePosition> scalePositions(const Scale& scale, const std::vector<int>& openPitches, int lastFret)
{
    std::vector<ScalePosition> result;
    if (openPitches.empty())
        return result;

    for (int fret = 0; fret <= 12; ++fret)
    {
        // The open position covers fret 1 as well, so a box from there moves up an octave.
        const auto openBox = !result.empty() && result.front().startFret == 0;
        const auto start = fret == 12 ? 13 : fret;
        if ((fret == 1 && openBox) || (fret == 12 && !openBox) || start > lastFret
            || !scale.intervalOf(openPitches.front() + start))
            continue;

        // Climb the scale, changing string as soon as the next note is under the hand there.
        // The hand may reach one fret back from where the box starts.
        ScalePosition position;
        position.startFret = start;
        position.frets.resize(openPitches.size());
        const auto handFret = std::max(0, start - 1);
        auto pitch = openPitches.front() + start;
        for (std::size_t string = 0; string < openPitches.size(); ++string)
        {
            const auto nextOpen = string + 1 < openPitches.size() ? openPitches[string + 1] : openPitches[string] + 5;
            const auto stringEnd = std::min(openPitches[string] + std::min(lastFret, handFret + 5),
                                            nextOpen + handFret - 1);
            for (; pitch <= stringEnd; ++pitch)
                if (scale.intervalOf(pitch) && pitch >= openPitches[string])
                    position.frets[string].push_back(pitch - openPitches[string]);
            pitch = std::max(pitch, nextOpen + handFret);
        }
        result.push_back(std::move(position));
    }
    return result;
}

} // namespace toanjam::theory

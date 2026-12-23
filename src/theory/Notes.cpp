#include "theory/Notes.h"

#include <array>
#include <cstdlib>
#include <limits>

namespace toanjam::theory
{

namespace
{
constexpr std::array<int, 7> kLetterPitch { 0, 2, 4, 5, 7, 9, 11 };
constexpr std::array<char, 7> kLetterText { 'C', 'D', 'E', 'F', 'G', 'A', 'B' };

int floorMod(int value, int modulus)
{
    const auto remainder = value % modulus;
    return remainder < 0 ? remainder + modulus : remainder;
}

int floorDiv(int value, int divisor)
{
    return (value - floorMod(value, divisor)) / divisor;
}

int naturalSemitones(int degree)
{
    return kLetterPitch[static_cast<std::size_t>((degree - 1) % 7)] + 12 * ((degree - 1) / 7);
}

std::string accidentals(int count)
{
    return std::string(static_cast<std::size_t>(std::abs(count)), count > 0 ? '#' : 'b');
}

NoteName nearestSpelling(int letter, int pitchClass)
{
    auto accidental = floorMod(pitchClass - kLetterPitch[static_cast<std::size_t>(letter)], 12);
    if (accidental > 6)
        accidental -= 12;
    return { letter, accidental };
}
} // namespace

int pitchClassOf(int midi)
{
    return floorMod(midi, 12);
}

std::string Interval::name() const
{
    return accidentals(semitones - naturalSemitones(degree)) + std::to_string(degree);
}

std::vector<Interval> parseFormula(std::string_view formula)
{
    std::vector<Interval> result;
    auto accidental = 0;
    auto degree = 0;
    const auto finish = [&]
    {
        if (degree > 0)
            result.push_back({ degree, naturalSemitones(degree) + accidental });
        accidental = degree = 0;
    };
    for (const auto c : formula)
    {
        if (c == '#')
            ++accidental;
        else if (c == 'b')
            --accidental;
        else if (c >= '0' && c <= '9')
            degree = degree * 10 + (c - '0');
        else
            finish();
    }
    finish();
    return result;
}

int NoteName::pitchClass() const
{
    return floorMod(kLetterPitch[static_cast<std::size_t>(letter)] + accidental, 12);
}

std::string NoteName::text() const
{
    return kLetterText[static_cast<std::size_t>(letter)] + accidentals(accidental);
}

NoteName operator+(NoteName root, Interval interval)
{
    return nearestSpelling((root.letter + interval.degree - 1) % 7, floorMod(root.pitchClass() + interval.semitones, 12));
}

NoteName spellInKey(int pitchClass, int keySignature)
{
    // On the line of fifths (F C G D A E B F# ...) a key's notes are neighbours. Take the
    // twelve from three below its major tonic to eight above: that covers the raised sixth
    // and seventh of the relative minor and the flats borrowed from the parallel one.
    auto fifths = floorMod(pitchClass * 7, 12);
    const auto lowest = keySignature - 3;
    fifths = lowest + floorMod(fifths - lowest, 12);

    // Keys with many accidentals reach double sharps; the plain name reads better there.
    if (fifths > 12)
        fifths -= 12;
    if (fifths < -8)
        fifths += 12;

    const auto letter = floorMod(fifths * 4, 7);
    return nearestSpelling(letter, pitchClass);
}

NoteName spellRoot(int pitchClass, const std::vector<Interval>& formula)
{
    static constexpr std::array<NoteName, 12> usual { {
        { 0, 0 }, { 0, 1 }, { 1, 0 }, { 2, -1 }, { 2, 0 }, { 3, 0 },
        { 3, 1 }, { 4, 0 }, { 5, -1 }, { 5, 0 }, { 6, -1 }, { 6, 0 } } };

    const auto cost = [&formula](NoteName root)
    {
        auto total = std::abs(root.accidental);
        for (const auto interval : formula)
        {
            const auto size = std::abs((root + interval).accidental);
            total += size > 1 ? size * 4 : size;
        }
        return total;
    };

    auto best = usual[static_cast<std::size_t>(floorMod(pitchClass, 12))];
    auto bestCost = cost(best);
    for (int letter = 0; letter < 7; ++letter)
    {
        const auto candidate = nearestSpelling(letter, pitchClass);
        if (std::abs(candidate.accidental) > 1)
            continue;
        if (const auto candidateCost = cost(candidate); candidateCost < bestCost)
        {
            best = candidate;
            bestCost = candidateCost;
        }
    }
    return best;
}

std::string pitchName(int midi, NoteName spelling, int middleCOctave)
{
    return spelling.text() + std::to_string(floorDiv(midi - spelling.accidental, 12) - 5 + middleCOctave);
}

std::string pitchName(int midi, int keySignature, int middleCOctave)
{
    return pitchName(midi, spellInKey(pitchClassOf(midi), keySignature), middleCOctave);
}

std::string drumName(int key)
{
    static constexpr std::array<const char*, kLastDrumKey - kFirstDrumKey + 1> names {
        "Kick 2", "Kick", "Side stick", "Snare", "Clap", "Snare 2", "Low floor tom", "Closed hat",
        "High floor tom", "Pedal hat", "Low tom", "Open hat", "Low-mid tom", "High-mid tom", "Crash",
        "High tom", "Ride", "China", "Ride bell", "Tambourine", "Splash", "Cowbell", "Crash 2",
        "Vibraslap", "Ride 2", "High bongo", "Low bongo", "Mute conga", "High conga", "Low conga",
        "High timbale", "Low timbale", "High agogo", "Low agogo", "Cabasa", "Maracas", "Short whistle",
        "Long whistle", "Short guiro", "Long guiro", "Claves", "High block", "Low block", "Mute cuica",
        "Open cuica", "Mute triangle", "Triangle" };
    if (key < kFirstDrumKey || key > kLastDrumKey)
        return {};
    return names[static_cast<std::size_t>(key - kFirstDrumKey)];
}

} // namespace toanjam::theory

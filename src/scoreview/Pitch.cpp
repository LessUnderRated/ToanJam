#include "scoreview/Pitch.h"

#include <array>
#include <numeric>

namespace toanjam
{

int writtenPitch(const ScoreTrack& track, const ScoreNote& note)
{
    if (track.percussion)
        return note.fret;
    const auto string = static_cast<std::size_t>(juce::jmax(0, note.stringIndex));
    const auto open = string < track.tuningMidi.size() ? track.tuningMidi[string] : 40;
    return open + track.capo + note.fret + 12;
}

namespace
{
// Places on the circle of fifths, C = 0. Twelve neighbours cover every pitch class; without
// a lean they run from the flat third of the key to its sharp fifth, the usual chromatic choices.
int placeInFifths(int midi, int keySignature, int lean)
{
    const auto pitchClass = ((midi % 12) + 12) % 12;
    auto fifths = keySignature - 3 + lean;
    while (((fifths * 7) % 12 + 12) % 12 != pitchClass)
        ++fifths;
    return fifths;
}
} // namespace

int chordLean(const std::vector<int>& midi, int keySignature)
{
    // Chords in thirds sit close together on the circle, so the tightest spelling is the right
    // one. Leaving the usual choice costs something too, by how odd the other name looks
    // (values for C major, from E flat = D sharp round to G sharp = A flat).
    constexpr std::array<float, 12> oddness { 0.6f, 0.6f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.0f, 0.3f, 0.1f };
    auto best = 0;
    auto lowestCost = 1.0e6f;
    for (const auto lean : { 0, 1, -1, 2, -2, 3, -3 })
    {
        auto low = 100, high = -100;
        std::array<float, 12> cost {};
        for (const auto pitch : midi)
        {
            const auto place = placeInFifths(pitch, keySignature, lean);
            const auto usual = static_cast<std::size_t>(placeInFifths(pitch, keySignature, 0) - keySignature + 3);
            cost[usual] = place == placeInFifths(pitch, keySignature, 0) ? 0.0f : oddness[usual];
            low = juce::jmin(low, place);
            high = juce::jmax(high, place);
        }
        const auto total = std::accumulate(cost.begin(), cost.end(), static_cast<float>(high - low));
        if (total < lowestCost - 1.0e-4f)
        {
            lowestCost = total;
            best = lean;
        }
    }
    return midi.size() > 1 ? best : 0;
}

SpelledPitch spellPitch(int midi, int keySignature, int lean)
{
    const auto fifths = placeInFifths(midi, keySignature, lean);
    constexpr std::array<int, 7> letters { 3, 0, 4, 1, 5, 2, 6 }; // F C G D A E B
    const auto shifted = fifths + 1 + 7 * 4;                      // keeps the division positive
    SpelledPitch result;
    result.alter = shifted / 7 - 4;
    const auto natural = midi - result.alter;
    result.step = natural / 12 * 7 + letters[static_cast<std::size_t>(shifted % 7)];
    return result;
}

int keyAlteration(int letter, int keySignature)
{
    constexpr std::array<int, 7> sharpOrder { 1, 3, 5, 0, 2, 4, 6 }; // place of C D E F G A B in F C G D A E B
    const auto place = sharpOrder[static_cast<std::size_t>(letter)];
    if (keySignature > 0)
        return place < keySignature ? 1 : 0;
    return 6 - place < -keySignature ? -1 : 0;
}

juce::String pitchName(int midi)
{
    return juce::MidiMessage::getMidiNoteName(midi, true, true, 4);
}

juce::String tuningText(const ScoreTrack& track)
{
    if (track.percussion)
        return "Drums";
    juce::StringArray names;
    for (const auto midi : track.tuningMidi)
        names.add(juce::MidiMessage::getMidiNoteName(midi, true, false, 4));
    auto text = names.joinIntoString(" ");
    if (track.capo > 0)
        text << ", capo " << track.capo;
    return text;
}

int bottomLineStep(Clef clef)
{
    const auto step = [](int octave, int letter) { return (octave + 1) * 7 + letter; };
    switch (clef)
    {
        case Clef::bass: return step(2, 4);
        case Clef::alto: return step(3, 3);
        case Clef::tenor: return step(3, 1);
        case Clef::treble:
        case Clef::percussion: break;
    }
    return step(4, 2);
}

DrumSymbol drumSymbol(int drumKey)
{
    using Head = DrumSymbol::Head;
    switch (drumKey)
    {
        case 35: return { 0 };
        case 36: return { 1 };
        case 37: return { 5, Head::cross };
        case 38:
        case 40: return { 5 };
        case 39: return { 5, Head::diamond };
        case 41: return { 2 };
        case 43: return { 3 };
        case 45: return { 4 };
        case 47: return { 6 };
        case 48: return { 7 };
        case 50: return { 8 };
        case 42: return { 9, Head::cross };
        case 44: return { -1, Head::cross };
        case 46: return { 9, Head::cross, true };
        case 49: return { 10, Head::cross };
        case 57: return { 11, Head::cross };
        case 52: return { 11, Head::circledCross };
        case 55: return { 12, Head::cross };
        case 51:
        case 59: return { 8, Head::cross };
        case 53: return { 8, Head::diamond };
        case 54: return { 6, Head::cross };
        case 56: return { 7, Head::triangle };
        default: return { 5, Head::diamond };
    }
}

juce::String drumName(int drumKey)
{
    if (const auto* name = juce::MidiMessage::getRhythmInstrumentName(drumKey))
        return name;
    return "Drum " + juce::String(drumKey);
}

} // namespace toanjam

#include "sheet/PlaySheet.h"

#include <algorithm>
#include <map>

#include <JuceHeader.h>

#include "scoreview/Rhythm.h"
#include "theory/Chords.h"

namespace toanjam
{

namespace
{
constexpr double kStrummedShare = 0.6;     // of what is struck in a bar, for a chord chart to do it justice
constexpr double kStrummedSoloShare = 0.9; // the same in a solo
constexpr double kPassingShare = 0.34;     // enough for one bar between two strummed ones

std::vector<const ScoreNote*> struckNotes(const Beat& beat)
{
    std::vector<const ScoreNote*> notes;
    for (const auto& note : beat.notes)
        if (!note.tied)
            notes.push_back(&note);
    return notes;
}

bool isDead(const ScoreNote& note) { return hasTechnique(note.techniques, Technique::mute); }

// Three strings at once, or the two of a power chord. Other pairs belong to melodies.
bool isStrum(const Beat& beat, const ScoreTrack& track)
{
    const auto notes = struckNotes(beat);
    if (notes.size() != 2)
        return notes.size() > 2;
    if (isDead(*notes[0]) && isDead(*notes[1]))
        return true;
    const auto pitch = [&](const ScoreNote& note)
    {
        const auto string = static_cast<std::size_t>(note.stringIndex);
        return note.fret + (string < track.tuningMidi.size() ? track.tuningMidi[string] : 0);
    };
    const auto distance = std::abs(pitch(*notes[0]) - pitch(*notes[1])) % 12;
    const auto plain = notes[0]->bend.empty() && notes[1]->bend.empty();
    return plain && (distance == 0 || distance == 5 || distance == 7);
}

const Voice& mainVoice(const TrackMeasure& measure)
{
    const auto sounds = std::any_of(measure.voices[0].beats.begin(), measure.voices[0].beats.end(),
                                    [](const Beat& beat) { return !beat.isRest(); });
    return measure.voices[sounds ? 0 : 1];
}

struct BarContent
{
    int struck = 0;
    int strums = 0;

    double share() const { return struck > 0 ? static_cast<double>(strums) / struck : 0.0; }
};

BarContent contentOf(const TrackMeasure& measure, const ScoreTrack& track)
{
    BarContent content;
    for (const auto& beat : mainVoice(measure).beats)
        if (!struckNotes(beat).empty())
        {
            ++content.struck;
            content.strums += isStrum(beat, track) ? 1 : 0;
        }
    return content;
}

std::vector<bool> strummedMeasures(const Score& score, const ScoreTrack& track, SheetMode mode)
{
    const auto count = std::min(score.measures.size(), track.measures.size());
    std::vector<bool> strummed(count, mode == SheetMode::chords);
    if (mode != SheetMode::automatic || track.percussion || track.role == TrackRole::bass)
        return strummed;

    std::vector<BarContent> content(count);
    auto solo = false;
    for (std::size_t m = 0; m < count; ++m)
    {
        if (!score.measures[m].label.empty())
            solo = track.role != TrackRole::rhythm && juce::String::fromUTF8(score.measures[m].label.c_str()).containsIgnoreCase("solo");
        content[m] = contentOf(track.measures[m], track);
        strummed[m] = content[m].share() >= (solo ? kStrummedSoloShare : kStrummedShare);
    }

    // Silent bars go with the music around them.
    const auto firstSounding = std::find_if(content.begin(), content.end(), [](const auto& c) { return c.struck > 0; });
    if (firstSounding == content.end())
        return strummed;
    auto current = static_cast<bool>(strummed[static_cast<std::size_t>(firstSounding - content.begin())]);
    for (std::size_t m = 0; m < count; ++m)
        current = strummed[m] = content[m].struck > 0 ? static_cast<bool>(strummed[m]) : current;

    // Changing over for a single bar is harder to read than either.
    const auto before = strummed;
    for (std::size_t m = 1; m + 1 < count; ++m)
        if (before[m - 1] == before[m + 1] && before[m] != before[m - 1])
            strummed[m] = before[m] ? false : content[m].share() >= kPassingShare;
    return strummed;
}

// Names the chords of a track and tells which one each stroke plays.
class ChordNamer
{
public:
    ChordNamer(const ScoreTrack& track, std::vector<SheetChord>& chords) : track_(track), chords_(chords) {}

    int chordFor(const Beat& beat, int keySignature)
    {
        SheetChord chord;
        chord.frets.assign(track_.tuningMidi.size(), -1);
        auto sounding = 0;
        for (const auto& note : beat.notes)
            if (const auto string = static_cast<std::size_t>(note.stringIndex); !isDead(note) && string < chord.frets.size())
            {
                chord.frets[string] = note.fret;
                ++sounding;
            }
        if (beat.chord && !beat.chord->name.empty())
        {
            chord.name = beat.chord->name;
            chord.fingers = beat.chord->fingers;
            if (covers(beat.chord->frets, chord.frets))
                chord.frets = beat.chord->frets;
            if (std::any_of(chord.frets.begin(), chord.frets.end(), [](int fret) { return fret >= 0; }))
                return current_ = indexOf(std::move(chord));
        }
        // A stroke that catches only some strings, or none cleanly, still plays the same chord.
        if (current_ >= 0 && (sounding == 0 || covers(chords_[static_cast<std::size_t>(current_)].frets, chord.frets)))
            return current_;
        if (sounding == 0)
            return -1;

        const auto known = std::find_if(chords_.begin(), chords_.end(), [&](const auto& other) { return other.frets == chord.frets; });
        if (known != chords_.end())
            return current_ = static_cast<int>(known - chords_.begin());
        chord.name = detectName(chord.frets, keySignature);
        return current_ = indexOf(std::move(chord));
    }

private:
    static bool covers(const std::vector<int>& shape, const std::vector<int>& played)
    {
        if (shape.size() != played.size())
            return false;
        for (std::size_t s = 0; s < shape.size(); ++s)
            if (played[s] >= 0 && played[s] != shape[s])
                return false;
        return true;
    }

    // Shapes are named as fretted, which is what a player with a capo reads.
    std::string detectName(const std::vector<int>& frets, int keySignature) const
    {
        std::vector<int> pitches;
        for (std::size_t s = 0; s < frets.size(); ++s)
            if (frets[s] >= 0)
                pitches.push_back(track_.tuningMidi[s] + frets[s]);
        if (const auto names = theory::detectChords(pitches, keySignature); !names.empty())
            return names.front().name();
        return theory::spellInKey(theory::pitchClassOf(*std::min_element(pitches.begin(), pitches.end())), keySignature).text();
    }

    int indexOf(SheetChord chord)
    {
        const auto found = std::find_if(chords_.begin(), chords_.end(),
                                        [&](const auto& other) { return other.name == chord.name && other.frets == chord.frets; });
        if (found != chords_.end())
            return static_cast<int>(found - chords_.begin());
        chords_.push_back(std::move(chord));
        return static_cast<int>(chords_.size()) - 1;
    }

    const ScoreTrack& track_;
    std::vector<SheetChord>& chords_;
    int current_ = -1;
};

// The hand keeps swinging: down on the beat and up in between, twice as fast where there are
// sixteenths. In a shuffle the late stroke is the one in between.
bool goesUp(const SheetStrum& strum, const std::vector<SheetStrum>& bar)
{
    const auto isAt = [](int tick, int part, int parts) { return std::abs(tick % kTicksPerQuarter - kTicksPerQuarter * part / parts) <= 2; };
    const auto beat = strum.tick / kTicksPerQuarter;
    const auto any = [&](auto&& test) { return std::any_of(bar.begin(), bar.end(), test); };
    if (isAt(strum.tick, 0, 1))
        return false;
    if (isAt(strum.tick, 1, 3))
        return true;
    if (isAt(strum.tick, 2, 3)) // down again after the middle one of a triplet
        return !any([&](const auto& other) { return other.tick / kTicksPerQuarter == beat && isAt(other.tick, 1, 3); });
    if (isAt(strum.tick, 1, 2))
        return !any([&](const auto& other) { return isAt(other.tick, 1, 4) || isAt(other.tick, 3, 4); });
    return juce::roundToInt(strum.tick * 4.0 / kTicksPerQuarter) % 2 == 1;
}

SheetBar makeBar(const Score& score, const ScoreTrack& track, int measure, ChordNamer& namer)
{
    SheetBar bar;
    bar.measure = measure;
    const auto& voice = mainVoice(track.measures[static_cast<std::size_t>(measure)]);
    const auto spans = beatSpans(voice);
    std::vector<Stroke> written;
    for (std::size_t i = 0; i < voice.beats.size(); ++i)
    {
        const auto& beat = voice.beats[i];
        const auto notes = struckNotes(beat);
        if (notes.empty())
        {
            bar.ringsOn = bar.ringsOn || (i == 0 && !beat.isRest());
            continue;
        }
        if (notes.size() < 2)
            continue; // passing notes have no place in a chart
        SheetStrum strum;
        strum.tick = spans[i].start;
        strum.chord = namer.chordFor(beat, score.measures[static_cast<std::size_t>(measure)].keySignature);
        const auto all = [&](auto&& test) { return std::all_of(notes.begin(), notes.end(), [&](const auto* note) { return test(*note); }); };
        strum.dead = all(isDead);
        strum.palmMuted = !strum.dead && all([](const auto& note) { return hasTechnique(note.techniques, Technique::palmMute); });
        strum.accented = all([](const auto& note) { return hasTechnique(note.techniques, Technique::accent)
                                                        || hasTechnique(note.techniques, Technique::heavyAccent); });
        bar.strums.push_back(strum);
        written.push_back(beat.stroke);
    }
    for (std::size_t i = 0; i < bar.strums.size(); ++i)
        bar.strums[i].up = written[i] == Stroke::none ? goesUp(bar.strums[i], bar.strums)
                                                      : written[i] == Stroke::up || written[i] == Stroke::pickUp;
    return bar;
}

// One shape for each name: the one that is played most.
std::vector<int> shapesOf(const SheetPart& part, const std::vector<SheetChord>& chords)
{
    std::map<int, int> uses;
    std::vector<int> shapes;
    for (const auto& bar : part.bars)
        for (const auto& strum : bar.strums)
        {
            if (strum.chord < 0)
                continue;
            ++uses[strum.chord];
            const auto& name = chords[static_cast<std::size_t>(strum.chord)].name;
            if (std::none_of(shapes.begin(), shapes.end(), [&](int shape) { return chords[static_cast<std::size_t>(shape)].name == name; }))
                shapes.push_back(strum.chord);
        }
    for (auto& shape : shapes)
        for (const auto& [other, count] : uses)
            if (chords[static_cast<std::size_t>(other)].name == chords[static_cast<std::size_t>(shape)].name && count > uses[shape])
                shape = other;
    return shapes;
}
} // namespace

bool SheetBar::samePattern(const SheetBar& other) const
{
    return ringsOn == other.ringsOn
        && std::equal(strums.begin(), strums.end(), other.strums.begin(), other.strums.end(), [](const auto& a, const auto& b)
           { return a.tick == b.tick && a.chord == b.chord && a.up == b.up && a.dead == b.dead && a.palmMuted == b.palmMuted; });
}

PlaySheet makePlaySheet(const Score& score, std::size_t trackIndex, SheetMode mode)
{
    PlaySheet sheet;
    if (trackIndex >= score.tracks.size())
        return sheet;
    const auto& track = score.tracks[trackIndex];
    if (track.percussion)
        mode = SheetMode::tab;
    const auto strummed = strummedMeasures(score, track, mode);
    ChordNamer namer(track, sheet.chords);
    for (std::size_t m = 0; m < strummed.size(); ++m)
    {
        const auto measure = static_cast<int>(m);
        const auto& label = score.measures[m].label;
        // Each section of a chart starts afresh with its name and its chords.
        if (m == 0 || strummed[m] != strummed[m - 1] || (strummed[m] && !label.empty()))
        {
            SheetPart part;
            part.strummed = strummed[m];
            part.first = measure;
            part.label = part.strummed ? label : std::string();
            sheet.parts.push_back(std::move(part));
        }
        auto& part = sheet.parts.back();
        part.last = measure;
        if (part.strummed)
            part.bars.push_back(makeBar(score, track, measure, namer));
    }
    for (auto& part : sheet.parts)
        part.chords = shapesOf(part, sheet.chords);
    return sheet;
}

} // namespace toanjam

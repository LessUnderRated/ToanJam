#include "formats/ScoreTools.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <map>

#include "formats/Rhythm.h"

namespace toanjam::formats
{

namespace
{
constexpr int kMaxStrings = 16;
constexpr std::uint32_t kHammerBits = Technique::hammerOn | Technique::pullOff;

// Visits the notes of one voice through the whole track, in playing order.
template <typename Visit>
void forEachNote(ScoreTrack& track, std::size_t voice, Visit visit)
{
    for (auto& measure : track.measures)
        for (auto& beat : measure.voices[voice].beats)
            for (auto& note : beat.notes)
                if (note.stringIndex >= 0 && note.stringIndex < kMaxStrings)
                    visit(note, static_cast<std::size_t>(note.stringIndex));
}

float finiteOr(float value, float fallback) { return std::isfinite(value) ? value : fallback; }

float curveLevel(const std::vector<CurvePoint>& curve, float position)
{
    const auto after = std::find_if(curve.begin(), curve.end(), [=](const CurvePoint& p) { return p.position > position; });
    if (after == curve.end())
        return curve.back().semitones;
    if (after == curve.begin())
        return after->semitones;
    const auto& before = *(after - 1);
    return before.semitones
           + (after->semitones - before.semitones) * (position - before.position) / (after->position - before.position);
}

int nearestPowerOfTwo(int value, int highest)
{
    auto result = 1;
    while (result < highest && result * 2 <= value)
        result *= 2;
    return result;
}

void tidyHeader(MeasureHeader& header)
{
    setTimeSignature(header, header.numerator, header.denominator);
    if (header.tempoBpm && !(*header.tempoBpm >= 1.0 && *header.tempoBpm <= 10000.0))
        header.tempoBpm.reset();
    header.keySignature = std::clamp(header.keySignature, -7, 7);
    header.repeatCloseCount = std::clamp(header.repeatCloseCount, 0, 100);
}

void tidyCurve(std::vector<CurvePoint>& curve)
{
    for (auto& point : curve)
    {
        point.position = std::clamp(finiteOr(point.position, 0.0f), 0.0f, 1.0f);
        point.semitones = std::clamp(finiteOr(point.semitones, 0.0f), -48.0f, 48.0f);
    }
    if (curve.size() > 256)
        curve.resize(256);
}

void tidyNote(ScoreNote& note)
{
    note.fret = std::clamp(note.fret, 0, 127);
    tidyCurve(note.bend);
    tidyCurve(note.tremoloBar);
    if (note.grace)
    {
        note.grace->fret = std::clamp(note.grace->fret, 0, 127);
        note.grace->denominator = nearestPowerOfTwo(note.grace->denominator, 64);
    }
    note.trillFret = std::clamp(note.trillFret, -1, 127);
    note.trillDenominator = nearestPowerOfTwo(note.trillDenominator, 128);
    if (note.tremoloPickingDenominator != 0)
        note.tremoloPickingDenominator = nearestPowerOfTwo(std::max(8, note.tremoloPickingDenominator), 64);
    note.leftHandFinger = std::clamp(note.leftHandFinger, -1, 4);
}

// Returns how many notes had no usable string.
int tidyBeat(Beat& beat, int stringCount)
{
    auto& duration = beat.duration;
    duration.denominator = nearestPowerOfTwo(duration.denominator, 64);
    duration.dots = std::clamp(duration.dots, 0, 2);
    duration.tupletNotes = std::clamp(duration.tupletNotes, 1, 64);
    duration.tupletSpace = std::clamp(duration.tupletSpace, 1, 64);
    beat.velocity = std::clamp(beat.velocity, 1, 127);

    std::uint32_t used = 0;
    const auto before = beat.notes.size();
    std::erase_if(beat.notes, [&](const ScoreNote& note)
    {
        if (note.stringIndex < 0 || note.stringIndex >= stringCount)
            return true;
        const auto bit = 1u << note.stringIndex;
        const auto taken = (used & bit) != 0;
        used |= bit;
        return taken;
    });
    for (auto& note : beat.notes)
        tidyNote(note);

    if (beat.chord)
    {
        auto& chord = *beat.chord;
        chord.frets.resize(std::min<std::size_t>(chord.frets.size(), kMaxStrings));
        chord.fingers.resize(std::min<std::size_t>(chord.fingers.size(), kMaxStrings));
        for (auto& fret : chord.frets)
            fret = std::clamp(fret, -1, 127);
        for (auto& finger : chord.fingers)
            finger = std::clamp(finger, -1, 4);
        chord.baseFret = std::clamp(chord.baseFret, 1, 127);
    }
    return static_cast<int>(before - beat.notes.size());
}

// Measure numbers counted from one, with runs shortened: "1, 4-6".
juce::String describeMeasures(const std::vector<int>& indices)
{
    juce::StringArray parts;
    for (std::size_t i = 0; i < indices.size() && parts.size() < 12;)
    {
        auto last = i;
        while (last + 1 < indices.size() && indices[last + 1] == indices[last] + 1)
            ++last;
        auto text = juce::String(indices[i] + 1);
        if (last > i)
            text << "-" << indices[last] + 1;
        parts.add(text);
        i = last + 1;
        if (i < indices.size() && parts.size() == 12)
            parts.add("...");
    }
    return parts.joinIntoString(", ");
}
} // namespace

int velocityOf(int dynamic) { return 15 + 16 * (std::clamp(dynamic, 1, 8) - 1); }
int dynamicOf(int velocity) { return std::clamp((velocity + 9) / 16, 1, 8); }

void flagDetails(ScoreNote& note)
{
    if (!note.bend.empty())
        note.techniques |= Technique::bend;
    if (!note.tremoloBar.empty())
        note.techniques |= Technique::tremoloBar;
    if (note.harmonic != HarmonicType::none)
        note.techniques |= Technique::harmonic;
    if (note.harmonic == HarmonicType::pinch)
        note.techniques |= Technique::pinchHarmonic;
    if (note.slide == SlideType::shift || note.slide == SlideType::legato)
        note.techniques |= Technique::slide;
    else if (note.slide != SlideType::none)
        note.techniques |= Technique::unpitchedSlide;
    if (note.trillFret >= 0)
        note.techniques |= Technique::trill;
    if (note.tremoloPickingDenominator > 0)
        note.techniques |= Technique::tremoloPicking;
}

std::vector<CurvePoint> sliceCurve(const std::vector<CurvePoint>& curve, float from, float to)
{
    if (curve.empty() || to <= from)
        return {};
    std::vector<CurvePoint> slice { { 0.0f, curveLevel(curve, from) } };
    for (const auto& point : curve)
        if (point.position > from && point.position < to)
            slice.push_back({ (point.position - from) / (to - from), point.semitones });
    slice.push_back({ 1.0f, curveLevel(curve, to) });
    if (std::all_of(slice.begin(), slice.end(), [](const CurvePoint& p) { return p.semitones == 0.0f; }))
        slice.clear();
    return slice;
}

void moveHammersToTargets(ScoreTrack& track)
{
    struct Previous
    {
        bool hammers = false;
        int fret = 0;
    };

    for (std::size_t voice = 0; voice < 2; ++voice)
    {
        std::array<Previous, kMaxStrings> previous {};
        forEachNote(track, voice, [&](ScoreNote& note, std::size_t string)
        {
            auto& before = previous[string];
            const auto hammers = (note.techniques & kHammerBits) != 0;
            note.techniques &= ~kHammerBits;
            if (before.hammers && !note.tied)
                note.techniques |= note.fret >= before.fret ? Technique::hammerOn : Technique::pullOff;
            before = { hammers || (note.tied && before.hammers), note.fret };
        });
    }
}

void moveHammersToOrigins(ScoreTrack& track)
{
    for (std::size_t voice = 0; voice < 2; ++voice)
    {
        std::array<ScoreNote*, kMaxStrings> previous {};
        forEachNote(track, voice, [&](ScoreNote& note, std::size_t string)
        {
            const auto hammered = (note.techniques & kHammerBits) != 0;
            note.techniques &= ~kHammerBits;
            if (hammered && previous[string] != nullptr)
                previous[string]->techniques |= Technique::hammerOn;
            previous[string] = &note;
        });
    }
}

void resolveTiedFrets(ScoreTrack& track)
{
    for (std::size_t voice = 0; voice < 2; ++voice)
    {
        std::array<int, kMaxStrings> frets;
        frets.fill(-1);
        forEachNote(track, voice, [&](ScoreNote& note, std::size_t string)
        {
            if (note.tied && frets[string] >= 0)
                note.fret = frets[string];
            frets[string] = note.fret;
        });
    }
}

void extendAlternateEndings(std::vector<MeasureHeader>& measures)
{
    for (std::size_t i = 0; i < measures.size(); ++i)
    {
        if (measures[i].alternateEndings == 0)
            continue;
        for (auto end = i; end < measures.size(); ++end)
        {
            if (end > i && (measures[end].repeatOpen || measures[end].alternateEndings != 0))
                break;
            if (measures[end].repeatCloseCount == 0)
                continue;
            for (auto inside = i + 1; inside <= end; ++inside)
                measures[inside].alternateEndings = measures[i].alternateEndings;
            i = end;
            break;
        }
    }
}

bool startsAlternateEnding(const std::vector<MeasureHeader>& measures, std::size_t index)
{
    const auto endings = measures[index].alternateEndings;
    if (endings == 0)
        return false;
    return index == 0 || measures[index].repeatOpen || measures[index - 1].alternateEndings != endings
        || measures[index - 1].repeatCloseCount > 0;
}

void setTimeSignature(MeasureHeader& header, int numerator, int denominator)
{
    header.numerator = std::clamp(numerator, 1, 64);
    header.denominator = nearestPowerOfTwo(denominator, 64);
}

void setTempo(Score& score, int measureIndex, double bpm)
{
    if (measureIndex < 0 || measureIndex >= static_cast<int>(score.measures.size()) || !(bpm >= 1.0))
        return;
    if (measureIndex == 0)
        score.initialTempoBpm = bpm;
    else if (std::abs(score.tempoAt(measureIndex) - bpm) > 1.0e-6)
        score.measures[static_cast<std::size_t>(measureIndex)].tempoBpm = bpm;
}

TrackRole guessRole(const ScoreTrack& track)
{
    if (track.percussion)
        return TrackRole::other;
    const auto name = juce::String::fromUTF8(track.name.c_str()).toLowerCase();
    if (name.contains("bass") || (track.midiProgram >= 32 && track.midiProgram < 40))
        return TrackRole::bass;
    if (name.contains("lead") || name.contains("solo"))
        return TrackRole::lead;
    if (name.contains("rhythm"))
        return TrackRole::rhythm;
    return TrackRole::other;
}

void makePercussion(ScoreTrack& track)
{
    track.percussion = true;
    for (auto& measure : track.measures)
        for (auto& voice : measure.voices)
            for (auto& beat : voice.beats)
                for (auto& note : beat.notes)
                    if (note.stringIndex >= 0 && note.stringIndex < static_cast<int>(track.tuningMidi.size()))
                        note.fret += track.tuningMidi[static_cast<std::size_t>(note.stringIndex)];

    auto strings = track.tuningMidi.empty() ? std::size_t { 6 } : track.tuningMidi.size();
    std::array<std::array<int, kMaxStrings>, 2> lastKeys {}; // by voice and string
    for (auto& measure : track.measures)
    {
        std::map<int, std::uint32_t> struck; // strings in use, by tick
        for (std::size_t v = 0; v < 2; ++v)
        {
            auto& last = lastKeys[v];
            auto tick = 0;
            for (auto& beat : measure.voices[v].beats)
            {
                auto& used = struck[tick];
                const auto isFree = [&](int string) { return string >= 0 && string < kMaxStrings && (used & (1u << string)) == 0; };
                for (auto& note : beat.notes)
                {
                    auto& string = note.stringIndex;
                    if (!isFree(string) && note.tied)
                        string = static_cast<int>(std::find(last.begin(), last.end(), note.fret) - last.begin());
                    if (!isFree(string))
                        string = std::countr_one(used);
                    if (!isFree(string))
                        continue; // more hands than strings; tidyScore drops it
                    used |= 1u << string;
                    last[static_cast<std::size_t>(string)] = note.fret;
                    strings = std::max(strings, static_cast<std::size_t>(string) + 1);
                }
                tick += beat.duration.ticks();
            }
        }
    }
    track.tuningMidi.assign(strings, 0);
}

void tidyScore(Score& score, Warnings& warnings)
{
    checkScoreSize(static_cast<std::int64_t>(score.measures.size()), static_cast<std::int64_t>(score.tracks.size()));
    if (score.measures.empty() || score.tracks.empty())
    {
        // Only a title, say. Still worth opening, with something to write in.
        warnings.add("The file holds no music");
        const auto blank = makeEmptyScore(static_cast<int>(score.measures.size()));
        score.measures.resize(blank.measures.size());
        if (score.tracks.empty())
            score.tracks = blank.tracks;
    }

    if (!(score.initialTempoBpm >= 1.0 && score.initialTempoBpm <= 10000.0))
        score.initialTempoBpm = 120.0;
    for (auto& header : score.measures)
        tidyHeader(header);

    auto dropped = 0;
    for (auto& track : score.tracks)
    {
        if (track.tuningMidi.empty())
            track.tuningMidi = ScoreTrack().tuningMidi;
        track.tuningMidi.resize(std::min<std::size_t>(track.tuningMidi.size(), kMaxStrings));
        for (auto& pitch : track.tuningMidi)
            pitch = std::clamp(pitch, 0, 127);
        track.capo = std::clamp(track.capo, 0, 36);
        track.midiProgram = std::clamp(track.midiProgram, 0, 127);
        track.volume = std::clamp(finiteOr(track.volume, 1.0f), 0.0f, 4.0f);
        track.pan = std::clamp(finiteOr(track.pan, 0.0f), -1.0f, 1.0f);
        track.measures.resize(score.measures.size());
        for (auto& measure : track.measures)
            for (auto& voice : measure.voices)
                for (auto& beat : voice.beats)
                    dropped += tidyBeat(beat, static_cast<int>(track.tuningMidi.size()));
    }
    if (dropped > 0)
        warnings.add(juce::String(dropped) + (dropped == 1 ? " note had" : " notes had") + " no free string and were dropped");

    std::erase_if(score.syncPoints, [&](const SyncPoint& point)
    {
        return point.measureIndex < 0 || point.measureIndex >= static_cast<int>(score.measures.size())
            || !std::isfinite(point.audioSec);
    });
    for (auto& point : score.syncPoints)
        point.tick = std::clamp(point.tick, 0, score.measures[static_cast<std::size_t>(point.measureIndex)].ticks());
}

void reportUnevenMeasures(const Score& score, Warnings& warnings)
{
    std::vector<int> uneven;
    for (std::size_t i = 0; i < score.measures.size(); ++i)
    {
        const auto expected = score.measures[i].ticks();
        const auto isUneven = [&](const Voice& voice)
        {
            // Tuplets can lose up to a tick each to rounding.
            const auto slack = static_cast<int>(voice.beats.size());
            return !voice.beats.empty() && std::abs(voiceTicks(voice) - expected) > slack;
        };
        if (std::any_of(score.tracks.begin(), score.tracks.end(), [&](const ScoreTrack& track)
            {
                return std::any_of(track.measures[i].voices.begin(), track.measures[i].voices.end(), isUneven);
            }))
            uneven.push_back(static_cast<int>(i));
    }
    if (!uneven.empty())
        warnings.add("Too few or too many beats in measure " + describeMeasures(uneven));
}

} // namespace toanjam::formats

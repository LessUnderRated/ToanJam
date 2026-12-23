#include "audio/SongPlan.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

#include "audio/AudioTypes.h"
#include "audio/synth/GmProgram.h"

namespace toanjam
{

namespace
{
constexpr double kShortNoteSec = 0.1;   // Rocksmith writes unsustained notes this short
constexpr double kNaturalRingSec = 0.3; // and leaves them to ring about this long
constexpr double kLegatoGapSec = 0.05;
constexpr double kStrumSec = 0.003;     // per string

float midiPitch(const Track& track, int stringIndex, int fret)
{
    static constexpr std::array<int, 6> standard { 40, 45, 50, 55, 59, 64 };
    const auto open = track.tuningMidi.empty()
        ? standard[static_cast<std::size_t>(std::clamp(stringIndex, 0, 5))]
        : track.tuningMidi[static_cast<std::size_t>(
              std::clamp(stringIndex, 0, static_cast<int>(track.tuningMidi.size()) - 1))];
    return static_cast<float>(open + track.capo + fret);
}

// Partial that a light touch over the fret leaves ringing, or 0 when it is not a node.
int naturalHarmonic(int fret)
{
    switch (fret)
    {
        case 12: return 2;
        case 7: case 19: return 3;
        case 5: case 24: return 4;
        case 4: case 9: case 16: case 28: return 5;
        case 3: return 6;
        default: return 0;
    }
}

float interpolate(const std::vector<PitchPoint>& points, float offset)
{
    if (points.empty())
        return 0.0f;
    if (offset <= points.front().offsetSec)
        return points.front().semitones;
    for (std::size_t i = 1; i < points.size(); ++i)
    {
        if (offset > points[i].offsetSec)
            continue;
        const auto span = points[i].offsetSec - points[i - 1].offsetSec;
        const auto t = span > 0.0f ? (offset - points[i - 1].offsetSec) / span : 1.0f;
        return points[i - 1].semitones + t * (points[i].semitones - points[i - 1].semitones);
    }
    return points.back().semitones;
}

std::vector<PitchPoint> bendCurve(const Note& note, float length)
{
    std::vector<PitchPoint> curve;
    if (note.bends.empty())
    {
        if (std::abs(note.maxBend) > 0.01f)
            curve = { { 0.0f, 0.0f }, { std::min(0.22f, length * 0.4f), note.maxBend } };
        return curve;
    }

    // A first point on the attack is a pre-bend; later than that the string starts unbent.
    if (note.bends.front().timeSec > note.timeSec + 0.002)
        curve.push_back({ 0.0f, 0.0f });
    for (const auto& point : note.bends)
        curve.push_back({ static_cast<float>(std::max(0.0, point.timeSec - note.timeSec)), point.step });
    return curve;
}

std::vector<PitchPoint> slideCurve(int frets, float length, bool stepped)
{
    const auto count = std::abs(frets);
    const auto slideSec = std::min(length, std::max(0.1f, 0.07f * static_cast<float>(count)));
    const auto start = length - slideSec;
    const auto direction = frets < 0 ? -1.0f : 1.0f;

    std::vector<PitchPoint> curve { { 0.0f, 0.0f }, { start, 0.0f } };
    if (stepped && count <= 10)
    {
        const auto perFret = slideSec / static_cast<float>(count);
        for (int i = 0; i < count; ++i)
        {
            const auto begin = start + perFret * static_cast<float>(i);
            curve.push_back({ begin + perFret * 0.45f, direction * static_cast<float>(i) });
            curve.push_back({ begin + perFret * 0.9f, direction * static_cast<float>(i + 1) });
        }
    }
    else
    {
        curve.push_back({ length, static_cast<float>(frets) });
    }
    return curve;
}

std::vector<PitchPoint> addCurves(const std::vector<PitchPoint>& a, const std::vector<PitchPoint>& b)
{
    if (a.empty() || b.empty())
        return a.empty() ? b : a;

    std::vector<PitchPoint> sum;
    for (const auto* curve : { &a, &b })
        for (const auto& point : *curve)
            sum.push_back({ point.offsetSec, interpolate(a, point.offsetSec) + interpolate(b, point.offsetSec) });
    std::sort(sum.begin(), sum.end(), [](const PitchPoint& x, const PitchPoint& y) { return x.offsetSec < y.offsetSec; });
    return sum;
}

void storeCurve(TrackEvents& plan, NoteEvent& event, const std::vector<PitchPoint>& curve)
{
    event.firstCurvePoint = static_cast<int>(plan.curves.size());
    event.curvePointCount = std::min(static_cast<int>(curve.size()), NoteEvent::maxCurvePoints);
    if (static_cast<int>(curve.size()) <= NoteEvent::maxCurvePoints)
    {
        plan.curves.insert(plan.curves.end(), curve.begin(), curve.end());
        return;
    }
    const auto last = curve.back().offsetSec;
    for (int i = 0; i < NoteEvent::maxCurvePoints; ++i)
    {
        const auto offset = last * static_cast<float>(i) / static_cast<float>(NoteEvent::maxCurvePoints - 1);
        plan.curves.push_back({ offset, interpolate(curve, offset) });
    }
}

double beatLengthAt(const std::vector<BeatMarker>& beats, double timeSec)
{
    if (beats.size() < 2)
        return 0.5;
    const auto next = std::upper_bound(beats.begin(), beats.end(), timeSec,
                                       [](double t, const BeatMarker& beat) { return t < beat.timeSec; });
    const auto index = std::clamp<std::ptrdiff_t>(std::distance(beats.begin(), next), 1,
                                                  static_cast<std::ptrdiff_t>(beats.size()) - 1);
    return std::max(0.05, beats[static_cast<std::size_t>(index)].timeSec
                              - beats[static_cast<std::size_t>(index - 1)].timeSec);
}

float tremoloInterval(const std::vector<BeatMarker>& beats, double timeSec)
{
    auto interval = beatLengthAt(beats, timeSec);
    while (interval > 0.11)
        interval *= 0.5;
    return static_cast<float>(interval);
}

TrackEvents buildTrack(const Track& track, const std::vector<BeatMarker>& beats)
{
    TrackEvents plan;
    plan.midiProgram = std::clamp(track.midiProgram, 0, 127);
    plan.percussion = track.percussion;
    plan.stringCount = std::clamp(static_cast<int>(track.tuningMidi.size()), 1, kMaxStrings);
    plan.notes.reserve(track.notes.size());

    const auto plucked = !track.percussion && isPluckedProgram(plan.midiProgram);
    const auto fretless = plan.midiProgram == 35;

    std::array<std::ptrdiff_t, kMaxStrings> previousOnString;
    previousOnString.fill(-1);

    std::size_t nextOnset = 0;
    int strumPosition = 0;
    for (std::size_t i = 0; i < track.notes.size(); ++i)
    {
        const auto& note = track.notes[i];
        NoteEvent event;
        event.techniques = note.techniques;
        event.velocity = static_cast<float>(std::clamp(note.velocity, 1, 127)) / 127.0f;
        event.stringIndex = std::clamp(note.stringIndex, 0, kMaxStrings - 1);
        plan.stringCount = std::max(plan.stringCount, event.stringIndex + 1);

        const auto sameOnset = i > 0 && note.timeSec - track.notes[i - 1].timeSec < 0.0005;
        strumPosition = sameOnset ? strumPosition + 1 : 0;
        event.startSec = note.timeSec + (plucked ? kStrumSec * strumPosition : 0.0);

        if (track.percussion)
        {
            event.pitch = static_cast<float>(note.fret);
            event.lengthSec = static_cast<float>(note.durationSec);
            plan.notes.push_back(event);
            continue;
        }

        const auto has = [&](Technique technique) { return hasTechnique(note.techniques, technique); };
        event.pitch = midiPitch(track, note.stringIndex, note.fret);
        if (has(Technique::harmonic))
        {
            const auto natural = has(Technique::pinchHarmonic) ? 0 : naturalHarmonic(note.fret);
            event.harmonic = natural > 0 ? natural : has(Technique::pinchHarmonic) ? 4 : 2;
            if (natural > 0)
                event.pitch = midiPitch(track, note.stringIndex, 0);
        }

        auto end = note.timeSec + note.durationSec;
        const auto stopped = has(Technique::staccato) || has(Technique::palmMute) || has(Technique::mute);
        if (plucked && !stopped && note.durationSec < kShortNoteSec)
        {
            nextOnset = std::max(nextOnset, i);
            while (nextOnset < track.notes.size() && track.notes[nextOnset].timeSec < note.timeSec + 0.01)
                ++nextOnset;
            const auto limit = nextOnset < track.notes.size() ? track.notes[nextOnset].timeSec : end + 1.0;
            end = std::max(end, std::min(note.timeSec + kNaturalRingSec, limit));
        }
        event.lengthSec = static_cast<float>(std::max(0.02, end - event.startSec));

        auto& previousIndex = previousOnString[static_cast<std::size_t>(event.stringIndex)];
        if (previousIndex >= 0)
        {
            auto& previous = plan.notes[static_cast<std::size_t>(previousIndex)];
            const auto linked = hasTechnique(previous.techniques, Technique::linkNext);
            const auto unpicked = has(Technique::hammerOn) || has(Technique::pullOff) || has(Technique::legato);
            const auto gap = event.startSec - (previous.startSec + previous.lengthSec);
            if (gap < kLegatoGapSec && (linked || unpicked))
            {
                event.attack = linked ? Attack::carry : Attack::hammer;
                previous.lengthSec = std::max(previous.lengthSec,
                                              static_cast<float>(event.startSec - previous.startSec + 0.01));
            }
        }
        if (has(Technique::tap))
            event.attack = Attack::hammer;
        previousIndex = static_cast<std::ptrdiff_t>(plan.notes.size());

        auto curve = bendCurve(note, event.lengthSec);
        const auto unpitched = has(Technique::unpitchedSlide);
        const auto target = unpitched && note.slideUnpitchTo >= 0 ? note.slideUnpitchTo : note.slideTo;
        if (target >= 0 && target != note.fret)
        {
            const auto slideLength = static_cast<float>(note.durationSec);
            curve = addCurves(curve, slideCurve(target - note.fret, std::max(0.05f, slideLength), plucked && !fretless));
        }
        if (!curve.empty())
            storeCurve(plan, event, curve);
        if (has(Technique::tremoloPicking))
            event.repickSec = tremoloInterval(beats, note.timeSec);

        plan.notes.push_back(event);
    }

    // Strumming can push a chord note past the start of a very close next one.
    std::stable_sort(plan.notes.begin(), plan.notes.end(),
                     [](const NoteEvent& a, const NoteEvent& b) { return a.startSec < b.startSec; });
    return plan;
}
} // namespace

SongPlan buildSongPlan(const Song& song)
{
    SongPlan plan;
    plan.beats = song.beats;
    if (plan.beats.empty())
    {
        Song grid;
        grid.tempoMap = song.tempoMap;
        grid.timeSignatures = song.timeSignatures;
        grid.tracks.resize(1);
        grid.tracks[0].notes.resize(1);
        grid.tracks[0].notes[0].durationSec = song.durationSec();
        grid.rebuildBeatsFromTempoMap();
        plan.beats = std::move(grid.beats);
    }

    plan.durationSec = song.durationSec();
    if (!song.beats.empty())
        plan.durationSec = std::max(plan.durationSec,
                                    plan.beats.back().timeSec + beatLengthAt(plan.beats, plan.beats.back().timeSec));

    const auto trackCount = std::min(song.tracks.size(), static_cast<std::size_t>(kMaxScoreTracks));
    plan.tracks.reserve(trackCount);
    for (std::size_t i = 0; i < trackCount; ++i)
        plan.tracks.push_back(buildTrack(song.tracks[i], plan.beats));
    return plan;
}

SongPlan::BeatGridPoint SongPlan::gridAt(double timeSec) const
{
    BeatGridPoint point;
    if (beats.size() < 2)
        return point;

    const auto next = std::upper_bound(beats.begin(), beats.end(), timeSec + 1.0e-6,
                                       [](double t, const BeatMarker& beat) { return t < beat.timeSec; });
    const auto index = static_cast<std::size_t>(
        std::clamp<std::ptrdiff_t>(std::distance(beats.begin(), next) - 1, 0, static_cast<std::ptrdiff_t>(beats.size()) - 2));
    const auto& beat = beats[index];
    point.beatSec = std::max(0.05, beats[index + 1].timeSec - beat.timeSec);

    const auto beatsIn = [this](std::size_t inside)
    {
        const auto measure = beats[inside].measureIndex;
        return static_cast<int>(std::count_if(beats.begin(), beats.end(),
                                              [measure](const BeatMarker& b) { return b.measureIndex == measure; }));
    };
    point.beatsPerMeasure = beatsIn(index);
    // The song may open with a short pickup bar; count the full one after it.
    if (beat.measureIndex == beats.front().measureIndex && static_cast<std::size_t>(point.beatsPerMeasure) < beats.size())
        point.beatsPerMeasure = std::max(point.beatsPerMeasure, beatsIn(static_cast<std::size_t>(point.beatsPerMeasure)));
    point.beatInMeasure = beat.beatInMeasure + (timeSec - beat.timeSec) / point.beatSec;
    return point;
}

} // namespace toanjam

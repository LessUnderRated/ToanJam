#include "scoreview/TrackPlan.h"

#include <algorithm>

namespace toanjam
{

TrackPlan::TrackPlan(const Score& s, const ScoreTrack& t, const LayoutOptions& o)
    : score(s), track(t), options(o), strings(juce::jlimit(1, 12, static_cast<int>(t.tuningMidi.size())))
{
    staff = options.notation;
    tab = options.tablature && (!track.percussion || options.drumTab || !staff);
    if (!staff && !tab)
        staff = true;

    const auto count = juce::jmin(score.measures.size(), track.measures.size());
    measures.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        measures.push_back(planMeasure(score, track, static_cast<int>(i), options, staff, tab));
    joinNotes(0);
    joinNotes(1);
}

const BeatPlan& TrackPlan::beat(const NoteAnchor& anchor) const
{
    return *measures[static_cast<std::size_t>(anchor.measure)].find(anchor.voice, anchor.beat);
}

const ScoreNote& TrackPlan::note(const NoteAnchor& anchor) const
{
    return beat(anchor).beat->notes[static_cast<std::size_t>(anchor.note)];
}

const HeadPlan& TrackPlan::head(const NoteAnchor& anchor) const
{
    const auto& heads = beat(anchor).heads;
    return *std::find_if(heads.begin(), heads.end(), [&](const HeadPlan& h) { return h.note == anchor.note; });
}

float TrackPlan::x(const NoteAnchor& anchor) const
{
    return measures[static_cast<std::size_t>(anchor.measure)].xOf(beat(anchor));
}

float TrackPlan::endX(const MeasurePlan& measure, const BeatPlan& beat) const
{
    if (const auto* next = measure.find(beat.voice, beat.index + 1))
    {
        const auto& column = measure.columns[next->column];
        return column.x - juce::jmin(column.left, 0.5f);
    }
    return measure.endX - 0.3f;
}

Ink TrackPlan::inkFor(const MeasurePlan& measure, int voice, Ink normal) const
{
    if (measure.irregular)
        return Ink::error;
    return options.activeVoice >= 0 && options.activeVoice != voice && measure.polyphonic ? Ink::dimmed : normal;
}

void TrackPlan::joinNotes(int voice)
{
    struct Place
    {
        int measure, beat;
        const Beat* content;
    };
    std::vector<Place> places;
    for (const auto& measure : measures)
        for (int i = 0; i < measure.beatCount(voice); ++i)
            places.push_back({ measure.index, i, measure.find(voice, i)->beat });

    const auto noteOn = [](const Beat& beat, int string)
    {
        for (std::size_t n = 0; n < beat.notes.size(); ++n)
            if (beat.notes[n].stringIndex == string)
                return static_cast<int>(n);
        return -1;
    };
    const auto anchor = [&](std::size_t place, int note)
    {
        return NoteAnchor { places[place].measure, voice, places[place].beat, note };
    };
    const auto adjacent = [&](std::size_t a, std::size_t b) { return places[b].measure - places[a].measure <= 1; };

    std::optional<SlurRun> run; // the curve still being drawn; it always ends at the beat before `i`
    const auto finishRun = [&]
    {
        if (run)
            slurs.push_back(*run);
        run.reset();
    };

    const Beat silence;
    for (std::size_t i = 0; i < places.size(); ++i)
    {
        const auto joined = i > 0 && adjacent(i - 1, i);
        const auto& before = joined ? *places[i - 1].content : silence;
        const auto& beat = *places[i].content;

        juce::String letter;
        NoteAnchor letterFrom, letterTo;
        std::vector<SlurRun> steps; // slurred pairs from the beat before to this one, low to high
        for (std::size_t n = 0; n < beat.notes.size(); ++n)
        {
            const auto& current = beat.notes[n];
            const auto to = anchor(i, static_cast<int>(n));
            const auto source = noteOn(before, current.stringIndex);
            if (current.tied && source >= 0)
                links.push_back({ NoteLink::Kind::tie, anchor(i - 1, source), to });
            const auto slide = source >= 0 ? before.notes[static_cast<std::size_t>(source)].slide : SlideType::none;
            if (slide == SlideType::shift || slide == SlideType::legato)
                links.push_back({ NoteLink::Kind::slide, anchor(i - 1, source), to });

            const auto hammered = hasTechnique(current.techniques, Technique::hammerOn);
            const auto legato = hammered || hasTechnique(current.techniques, Technique::pullOff);
            if (legato)
            {
                letter = hammered ? "H" : "P";
                letterTo = to;
                letterFrom = source >= 0 ? anchor(i - 1, source) : to;
            }
            if (source >= 0 && (legato || slide == SlideType::legato
                                || hasTechnique(before.notes[static_cast<std::size_t>(source)].techniques, Technique::legato)))
                steps.push_back({ anchor(i - 1, source), to });
        }
        if (letter.isNotEmpty())
            letters.push_back({ letterFrom, letterTo, letter });

        // A legato note whose string falls silent leads to the top note of what follows.
        if (steps.empty() && !beat.notes.empty())
            for (std::size_t n = 0; n < before.notes.size(); ++n)
                if (hasTechnique(before.notes[n].techniques, Technique::legato))
                    steps = { { anchor(i - 1, static_cast<int>(n)), anchor(i, static_cast<int>(beat.notes.size()) - 1) } };

        // Carry on along the string the curve is on; chords slur once, on their highest string.
        const auto next = std::find_if(steps.begin(), steps.end(), [&](const SlurRun& step)
                                       { return run && note(step.from).stringIndex == note(run->to).stringIndex; });
        if (next != steps.end())
        {
            run->to = next->to;
            continue;
        }
        finishRun();
        if (!steps.empty())
            run = steps.back();
    }
    finishRun();
}

} // namespace toanjam

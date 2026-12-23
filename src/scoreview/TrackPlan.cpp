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

    SlurRun run;
    std::size_t runEnd = 0;
    auto running = false;
    const auto extendRun = [&](std::size_t from, int fromNote, std::size_t to, int toNote)
    {
        if (running && runEnd != from && runEnd != to)
        {
            slurs.push_back(run);
            running = false;
        }
        if (!running)
        {
            run.from = anchor(from, fromNote);
            running = true;
        }
        // Chords slur once, between the highest strings involved.
        const auto start = anchor(from, fromNote);
        if (run.from.measure == start.measure && run.from.beat == start.beat
            && note(start).stringIndex > note(run.from).stringIndex)
            run.from = start;
        if (runEnd != to || places[to].content->notes[static_cast<std::size_t>(toNote)].stringIndex
                                > note(run.to).stringIndex)
            run.to = anchor(to, toNote);
        runEnd = to;
    };

    for (std::size_t i = 0; i < places.size(); ++i)
    {
        const auto& beat = *places[i].content;
        juce::String letter;
        NoteAnchor letterFrom, letterTo;
        for (std::size_t n = 0; n < beat.notes.size(); ++n)
        {
            const auto& current = beat.notes[n];
            const auto to = static_cast<int>(n);
            if (current.tied && i > 0 && adjacent(i - 1, i))
                if (const auto from = noteOn(*places[i - 1].content, current.stringIndex); from >= 0)
                    links.push_back({ NoteLink::Kind::tie, anchor(i - 1, from), anchor(i, to) });

            const auto hammered = hasTechnique(current.techniques, Technique::hammerOn);
            if (hammered || hasTechnique(current.techniques, Technique::pullOff))
            {
                letter = hammered ? "H" : "P";
                letterFrom = letterTo = anchor(i, to);
                if (i > 0 && adjacent(i - 1, i))
                    if (const auto from = noteOn(*places[i - 1].content, current.stringIndex); from >= 0)
                    {
                        extendRun(i - 1, from, i, to);
                        letterFrom = anchor(i - 1, from);
                    }
            }
        }
        if (letter.isNotEmpty())
            letters.push_back({ letterFrom, letterTo, letter });

        if (i + 1 >= places.size() || !adjacent(i, i + 1) || places[i + 1].content->isRest())
            continue;
        const auto& next = *places[i + 1].content;
        for (std::size_t n = 0; n < beat.notes.size(); ++n)
        {
            const auto& current = beat.notes[n];
            const auto same = noteOn(next, current.stringIndex);
            const auto slides = current.slide == SlideType::shift || current.slide == SlideType::legato;
            if (slides && same >= 0)
                links.push_back({ NoteLink::Kind::slide, anchor(i, static_cast<int>(n)), anchor(i + 1, same) });
            if (hasTechnique(current.techniques, Technique::legato) || (current.slide == SlideType::legato && same >= 0))
                extendRun(i, static_cast<int>(n), i + 1, juce::jmax(0, same));
        }
    }
    if (running)
        slurs.push_back(run);
}

} // namespace toanjam

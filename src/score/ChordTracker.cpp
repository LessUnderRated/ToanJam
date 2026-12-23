#include "score/ChordTracker.h"

#include <algorithm>

namespace toanjam
{

namespace
{
constexpr double kLongestPauseSec = 1.0; // the same chord after a short rest is still one hold
}

int ChordTracker::addBeat(const Beat& beat, double startSec, double endSec)
{
    if (beat.isRest())
        return -1;

    const auto named = beat.chord && beat.chord->frets.size() == strings_ && matches(beat, beat.chord->frets);
    if (beat.notes.size() < 2)
    {
        if (named)
        {
            hold(shapeId(*beat.chord), startSec, endSec, true);
            openNamed_ = true;
        }
        else if (open_ && openNamed_ && matches(beat, shapes_[static_cast<std::size_t>(spans_.back().chordId)].frets))
        {
            hold(spans_.back().chordId, startSec, endSec, true);
        }
        else
        {
            open_ = false;
        }
        return -1;
    }

    ScoreChord chord;
    if (beat.chord)
        chord = *beat.chord;
    if (!named)
    {
        chord.frets.assign(strings_, -1);
        chord.fingers.assign(strings_, -1);
        for (const auto& note : beat.notes)
        {
            const auto s = static_cast<std::size_t>(note.stringIndex);
            if (note.stringIndex < 0 || s >= strings_)
                continue;
            chord.frets[s] = note.fret;
            chord.fingers[s] = note.leftHandFinger;
        }
    }
    const auto id = shapeId(chord);
    hold(id, startSec, endSec, false);
    openNamed_ = beat.chord.has_value() || openNamed_;
    return id;
}

int ChordTracker::shapeId(const ScoreChord& chord)
{
    if (const auto known = latest_.find(chord.frets); known != latest_.end())
    {
        auto& shape = shapes_[static_cast<std::size_t>(known->second)];
        if (shape.name.empty())
            shape.name = chord.name;
        if (chord.name.empty() || shape.name == chord.name)
            return known->second;
    }

    auto fingers = chord.fingers;
    fingers.resize(strings_, -1);
    shapes_.push_back({ chord.name, chord.frets, std::move(fingers) });
    return latest_[chord.frets] = static_cast<int>(shapes_.size()) - 1;
}

bool ChordTracker::matches(const Beat& beat, const std::vector<int>& frets) const
{
    return std::all_of(beat.notes.begin(), beat.notes.end(), [&](const ScoreNote& note)
    {
        const auto s = static_cast<std::size_t>(note.stringIndex);
        return note.stringIndex >= 0 && s < frets.size() && frets[s] == note.fret;
    });
}

void ChordTracker::hold(int chordId, double startSec, double endSec, bool arpeggio)
{
    if (open_ && spans_.back().chordId == chordId && startSec - spans_.back().endSec < kLongestPauseSec)
    {
        spans_.back().endSec = endSec;
        spans_.back().arpeggio |= arpeggio;
        return;
    }
    spans_.push_back({ startSec, endSec, chordId, arpeggio });
    open_ = true;
    openNamed_ = false;
}

int ChordTracker::fingerOn(int chordId, int stringIndex) const
{
    if (chordId < 0)
        return -1;
    const auto& fingers = shapes_[static_cast<std::size_t>(chordId)].fingers;
    const auto s = static_cast<std::size_t>(stringIndex);
    return stringIndex >= 0 && s < fingers.size() ? fingers[s] : -1;
}

void ChordTracker::moveInto(Track& track)
{
    std::stable_sort(spans_.begin(), spans_.end(),
                     [](const ChordSpan& a, const ChordSpan& b) { return a.startSec < b.startSec; });
    for (std::size_t i = 1; i < spans_.size(); ++i)
        spans_[i - 1].endSec = std::min(spans_[i - 1].endSec, spans_[i].startSec);
    std::erase_if(spans_, [](const ChordSpan& span) { return span.endSec <= span.startSec; });
    track.chordTemplates = std::move(shapes_);
    track.chordSpans = std::move(spans_);
}

} // namespace toanjam

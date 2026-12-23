#include "song/SongTypes.h"

#include <algorithm>

namespace toanjam
{

double Song::durationSec() const
{
    double maxEnd = 0.0;

    for (const auto& track : tracks)
    {
        for (const auto& note : track.notes)
            maxEnd = std::max(maxEnd, note.timeSec + note.durationSec);
    }

    return maxEnd;
}

double Song::bpmAt(double timeSec) const
{
    if (tempoMap.empty())
        return 120.0;

    double bpm = tempoMap.front().bpm;

    for (const auto& event : tempoMap)
    {
        if (event.timeSec <= timeSec)
            bpm = event.bpm;
        else
            break;
    }

    return bpm;
}

TimeSignatureEvent Song::timeSignatureAt(double timeSec) const
{
    TimeSignatureEvent result;
    for (const auto& event : timeSignatures)
    {
        if (event.timeSec > timeSec + 1.0e-6)
            break;
        result = event;
    }
    return result;
}

void Song::rebuildBeatsFromTempoMap()
{
    beats.clear();
    const auto end = durationSec();
    auto time = 0.0;
    for (int measure = 0; time <= end && beats.size() < 200000; ++measure)
    {
        const auto signature = timeSignatureAt(time);
        const auto numerator = std::max(1, signature.numerator);
        for (int beat = 0; beat < numerator; ++beat)
        {
            beats.push_back({ time, measure, beat });
            time += 60.0 / std::clamp(bpmAt(time), 10.0, 1000.0) * 4.0 / std::max(1, signature.denominator);
        }
    }
}

const Track* Song::trackAt(std::size_t index) const
{
    return index < tracks.size() ? &tracks[index] : nullptr;
}

Track* Song::trackAt(std::size_t index)
{
    return index < tracks.size() ? &tracks[index] : nullptr;
}

std::optional<std::size_t> Song::ghostPartnerIndex(std::size_t activeIndex) const
{
    const auto* active = trackAt(activeIndex);
    if (active == nullptr)
        return std::nullopt;

    const auto isGuitar = [](TrackRole role)
    {
        return role != TrackRole::bass;
    };

    TrackRole preferred = TrackRole::other;
    if (active->role == TrackRole::lead)
        preferred = TrackRole::rhythm;
    else if (active->role == TrackRole::rhythm)
        preferred = TrackRole::lead;

    if (preferred != TrackRole::other)
    {
        for (std::size_t i = 0; i < tracks.size(); ++i)
        {
            if (i == activeIndex)
                continue;
            if (tracks[i].role == preferred && !tracks[i].notes.empty())
                return i;
        }
    }

    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        if (i == activeIndex)
            continue;
        if (!isGuitar(tracks[i].role) || tracks[i].notes.empty())
            continue;
        return i;
    }

    return std::nullopt;
}

} // namespace toanjam

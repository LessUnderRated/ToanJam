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

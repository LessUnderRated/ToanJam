#include "highway/SongGuides.h"

#include <algorithm>
#include <cmath>

namespace toanjam::highway
{

namespace
{
constexpr int kHandWidth = 4;

struct FretExtent
{
    int low = 0;
    int high = 0;

    bool empty() const { return high == 0; }
    void add(int fret)
    {
        if (fret <= 0)
            return;
        low = empty() ? fret : std::min(low, fret);
        high = std::max(high, fret);
    }
};

FretExtent extentOf(const PreparedTrack& track, const Onset& onset)
{
    FretExtent extent;
    for (int i = 0; i < onset.noteCount; ++i)
        extent.add(track.notes[static_cast<std::size_t>(onset.firstNote + i)].fret);
    return extent;
}

// Longest runs of notes that one hand position can reach.
std::vector<HandPosition> guessHandPositions(const PreparedTrack& track)
{
    std::vector<HandPosition> positions;
    FretExtent reach;
    for (const auto& onset : track.onsets)
    {
        const auto extent = extentOf(track, onset);
        if (extent.empty())
            continue;
        const auto low = reach.empty() ? extent.low : std::min(reach.low, extent.low);
        const auto high = std::max(reach.high, extent.high);
        if (positions.empty() || high - low >= kHandWidth)
        {
            positions.push_back({ onset.timeSec, 0.0, 1, kHandWidth });
            reach = extent;
        }
        else
        {
            reach = { low, high };
        }
        positions.back().fret = reach.low;
        positions.back().width = std::max(kHandWidth, reach.high - reach.low + 1);
    }
    return positions;
}

void prepareHand(PreparedTrack& out, const Track& track)
{
    if (out.percussion)
    {
        for (auto& onset : out.onsets)
            onset.laneWidth = out.fretCount;
        return;
    }

    for (const auto& position : track.handPositions)
        if (std::isfinite(position.startSec) && position.fret > 0 && position.fret <= out.fretCount)
            out.hand.push_back({ position.startSec, 0.0, position.fret, std::clamp(position.width, 1, 12) });
    std::stable_sort(out.hand.begin(), out.hand.end(),
                     [](const auto& a, const auto& b) { return a.startSec < b.startSec; });
    if (out.hand.empty())
        out.hand = guessHandPositions(out);
    if (out.hand.empty())
        out.hand.push_back({ 0.0, 0.0, 1, kHandWidth });

    for (std::size_t i = 0; i + 1 < out.hand.size(); ++i)
        out.hand[i].endSec = out.hand[i + 1].startSec;
    out.hand.back().endSec = 1.0e9;

    for (auto& onset : out.onsets)
    {
        const auto position = out.handAt(onset.timeSec + 0.01);
        onset.laneFret = position.fret;
        onset.laneWidth = position.width;
    }
}

void prepareArpeggios(PreparedTrack& out, const Track& track)
{
    for (const auto& span : track.chordSpans)
        if (span.arpeggio && span.endSec > span.startSec)
        {
            const auto known = span.chordId >= 0 && static_cast<std::size_t>(span.chordId) < track.chordTemplates.size();
            out.arpeggios.push_back({ span.startSec, span.endSec,
                                      known ? track.chordTemplates[static_cast<std::size_t>(span.chordId)].name : std::string() });
        }
    std::stable_sort(out.arpeggios.begin(), out.arpeggios.end(),
                     [](const auto& a, const auto& b) { return a.startSec < b.startSec; });
}

// Averages over the neighbours on both sides, so the result neither lags nor leads.
void blur(std::vector<Framing>& samples, int radius)
{
    const auto source = samples;
    const auto last = static_cast<int>(source.size()) - 1;
    Framing sum { 0.0f, 0.0f };
    const auto at = [&](int i) -> const Framing& { return source[static_cast<std::size_t>(std::clamp(i, 0, last))]; };
    for (int i = -radius; i <= radius; ++i)
        sum = { sum.low + at(i).low, sum.high + at(i).high };
    const auto scale = 1.0f / static_cast<float>(2 * radius + 1);
    for (int i = 0; i <= last; ++i)
    {
        samples[static_cast<std::size_t>(i)] = { sum.low * scale, sum.high * scale };
        sum = { sum.low + at(i + radius + 1).low - at(i - radius).low,
                sum.high + at(i + radius + 1).high - at(i - radius).high };
    }
}

void prepareFraming(PreparedTrack& out)
{
    if (out.percussion)
    {
        out.range = { 1.0f, static_cast<float>(out.fretCount) };
        out.framing = { out.range };
        return;
    }
    if (out.notes.empty())
        return;

    constexpr auto kRate = PreparedTrack::kFramingRate;
    constexpr int kLookAhead = 26; // samples
    constexpr double kLongestSec = 4.0 * 3600.0;
    const auto end = std::clamp(out.latestEnd.back(), 0.0, kLongestSec);
    std::vector<FretExtent> used(static_cast<std::size_t>(end * kRate) + kLookAhead);
    const auto sampleAt = [&](double t)
    { return std::min(used.size() - 1, static_cast<std::size_t>(std::max(0.0, t) * kRate)); };
    for (const auto& note : out.notes)
    {
        auto& sample = used[sampleAt(note.startSec)];
        sample.add(note.fret);
        const auto& onset = out.onsets[static_cast<std::size_t>(note.onset)];
        if (note.fret > 0)
        {
            sample.add(onset.laneFret);
            sample.add(std::min(out.fretCount, onset.laneFret + onset.laneWidth - 1));
        }
        if (note.slideTo > 0)
            used[sampleAt(note.endSec)].add(note.slideTo);
    }

    // Take in everything played shortly; with nothing coming up, stay where the hand is.
    out.framing.resize(used.size());
    FretExtent everything;
    auto current = Framing { 1.0f, 5.0f };
    for (const auto& extent : used)
        if (!extent.empty())
        {
            current = { static_cast<float>(extent.low), static_cast<float>(extent.high) };
            break;
        }
    for (std::size_t i = 0; i < used.size(); ++i)
    {
        FretExtent ahead;
        for (auto j = i >= 2 ? i - 2 : 0; j < std::min(used.size(), i + kLookAhead); ++j)
        {
            ahead.add(used[j].low);
            ahead.add(used[j].high);
        }
        everything.add(used[i].low);
        everything.add(used[i].high);
        if (!ahead.empty())
            current = { static_cast<float>(ahead.low), static_cast<float>(ahead.high) };
        out.framing[i] = current;
    }
    blur(out.framing, 7);
    blur(out.framing, 7);

    // Low positions are easier to place with the nut in the picture.
    if (!everything.empty())
        out.range = { everything.low <= 4 ? 1.0f : static_cast<float>(everything.low), static_cast<float>(everything.high) };
}
} // namespace

void prepareGuides(PreparedTrack& out, const Track& track)
{
    prepareHand(out, track);
    prepareArpeggios(out, track);
    prepareFraming(out);
}

std::vector<BeatLine> prepareBeats(const Song& song)
{
    const auto* source = &song.beats;
    Song grid;
    if (source->empty())
    {
        grid.tempoMap = song.tempoMap;
        grid.timeSignatures = song.timeSignatures;
        Note last;
        last.timeSec = song.durationSec();
        grid.tracks.resize(1);
        grid.tracks[0].notes = { last };
        grid.rebuildBeatsFromTempoMap();
        source = &grid.beats;
    }

    std::vector<BeatLine> lines;
    lines.reserve(source->size());
    for (const auto& beat : *source)
        if (std::isfinite(beat.timeSec))
            lines.push_back({ beat.timeSec, beat.measureIndex + 1, beat.beatInMeasure == 0 });
    std::stable_sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.timeSec < b.timeSec; });
    return lines;
}

} // namespace toanjam::highway

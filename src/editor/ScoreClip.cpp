#include "editor/ScoreClip.h"

#include <algorithm>

#include "scoreview/Rhythm.h"

namespace toanjam::edits
{

namespace
{
constexpr int kTolerance = 2; // ticks lost to rounding in tuplets

void dropMissingStrings(std::vector<Beat>& beats, const ScoreTrack& track)
{
    for (auto& beat : beats)
        std::erase_if(beat.notes, [&](const ScoreNote& n)
                      { return n.stringIndex >= static_cast<int>(track.tuningMidi.size()); });
}

// Splits a beat after `ticks`; the second part continues the first with ties.
std::pair<std::vector<Beat>, std::vector<Beat>> splitBeat(const Beat& beat, int ticks)
{
    const auto pieces = [&](int length, bool continues)
    {
        std::vector<Beat> parts;
        for (const auto& duration : durationsFor(length))
        {
            auto part = beat;
            part.duration = duration;
            if (continues || !parts.empty())
            {
                part.text.clear();
                part.chord.reset();
                for (auto& note : part.notes)
                {
                    const auto plain = ScoreNote { note.stringIndex, note.fret, true };
                    note = plain;
                }
            }
            parts.push_back(std::move(part));
        }
        return parts;
    };
    return { pieces(ticks, false), pieces(beat.duration.ticks() - ticks, true) };
}
} // namespace

std::vector<Duration> durationsFor(int ticks)
{
    std::vector<Duration> result;
    for (int denominator = 1; denominator <= 64; denominator *= 2)
        for (const auto dots : { 1, 0 })
        {
            const Duration duration { denominator, dots };
            while (duration.ticks() <= ticks && duration.ticks() >= 60)
            {
                result.push_back(duration);
                ticks -= duration.ticks();
            }
        }
    return result;
}

bool coversWholeMeasures(const Score& score, const BeatRange& range)
{
    const auto* last = voiceAt(score, range.track, range.last.measure, range.voice);
    return last != nullptr && range.first.beat == 0 && range.last.beat + 1 >= static_cast<int>(last->beats.size());
}

ScoreClip copyBeats(const Score& score, const BeatRange& range)
{
    if (coversWholeMeasures(score, range))
        return copyMeasures(score, range.first.measure, range.last.measure, range.track);
    ScoreClip clip;
    eachBeat(score, range, [&](const Beat& beat, BeatAddress) { clip.beats.push_back(beat); });
    return clip;
}

ScoreClip copyMeasures(const Score& score, int first, int last, std::optional<std::size_t> onlyTrack)
{
    ScoreClip clip;
    clip.allTracks = !onlyTrack;
    clip.headers.assign(score.measures.begin() + first, score.measures.begin() + last + 1);
    for (std::size_t t = 0; t < score.tracks.size(); ++t)
        if (!onlyTrack || *onlyTrack == t)
            clip.tracks.emplace_back(score.tracks[t].measures.begin() + first, score.tracks[t].measures.begin() + last + 1);
    return clip;
}

BeatAddress pasteBeats(Score& score, std::size_t trackIndex, int voiceIndex, BeatAddress at, const std::vector<Beat>& beats)
{
    if (voiceAt(score, trackIndex, at.measure, voiceIndex) == nullptr)
        return at;
    std::vector<Beat> pending(beats.rbegin(), beats.rend()); // taken from the back
    dropMissingStrings(pending, score.tracks[trackIndex]);

    auto end = at;
    while (!pending.empty())
    {
        if (at.measure >= static_cast<int>(score.measures.size()))
            insertMeasures(score, at.measure, 1);
        auto& voice = *voiceAt(score, trackIndex, at.measure, voiceIndex);
        const auto& header = score.measures[static_cast<std::size_t>(at.measure)];
        const auto length = header.ticks();
        const auto wasShort = measureFill(voice, header) == MeasureFill::underfull;
        const auto spans = beatSpans(voice);
        at.beat = std::clamp(at.beat, 0, static_cast<int>(voice.beats.size()));

        std::vector<Beat> written(voice.beats.begin(), voice.beats.begin() + at.beat);
        const auto now = [&] { return written.empty() ? 0 : beatSpans({ written }).back().end(); };
        while (!pending.empty() && now() < length - kTolerance)
        {
            auto beat = std::move(pending.back());
            pending.pop_back();
            const auto room = length - now();
            if (beat.duration.ticks() > room + kTolerance && beat.duration.tupletNotes == beat.duration.tupletSpace)
            {
                auto [inside, outside] = splitBeat(beat, room);
                std::move(inside.begin(), inside.end(), std::back_inserter(written));
                std::move(outside.rbegin(), outside.rend(), std::back_inserter(pending));
            }
            else
            {
                written.push_back(std::move(beat));
            }
        }
        end = { at.measure, static_cast<int>(written.size()) };

        // Old beats that start later stay where they were; rests bridge the gap up to them.
        const auto resume = now();
        const auto rests = [&](int until)
        {
            for (const auto& duration : durationsFor(until - now()))
            {
                Beat rest;
                rest.duration = duration;
                written.push_back(std::move(rest));
            }
        };
        auto keep = static_cast<std::size_t>(at.beat);
        while (keep < spans.size() && spans[keep].start < resume - kTolerance)
            ++keep;
        if (keep < spans.size())
            rests(spans[keep].start);
        else if (!wasShort)
            rests(length);
        written.insert(written.end(), voice.beats.begin() + static_cast<std::ptrdiff_t>(keep), voice.beats.end());
        voice.beats = std::move(written);
        at = { at.measure + 1, 0 };
    }
    return end;
}

void pasteMeasures(Score& score, std::size_t track, int at, const ScoreClip& clip, bool insert)
{
    const auto count = static_cast<int>(clip.headers.size());
    if (count == 0)
        return;
    if (insert)
        insertMeasures(score, at, count);
    else if (const auto missing = at + count - static_cast<int>(score.measures.size()); missing > 0)
        insertMeasures(score, static_cast<int>(score.measures.size()), missing);

    if (clip.allTracks || insert)
        std::copy(clip.headers.begin(), clip.headers.end(), score.measures.begin() + at);
    for (std::size_t t = 0; t < clip.tracks.size(); ++t)
    {
        const auto target = clip.allTracks ? t : track;
        if (target >= score.tracks.size())
            continue;
        auto measures = clip.tracks[t];
        for (auto& measure : measures)
            for (auto& voice : measure.voices)
                dropMissingStrings(voice.beats, score.tracks[target]);
        std::move(measures.begin(), measures.end(), score.tracks[target].measures.begin() + at);
    }
}

} // namespace toanjam::edits

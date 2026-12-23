#include "modules/NoteEntry.h"

#include <algorithm>
#include <limits>
#include <set>

namespace toanjam
{

namespace
{
// Tuplets such as 7:4 do not divide evenly, so edges this close are the same moment.
constexpr int kSameMoment = 8;
constexpr int kSmallestStep = 10; // every plain, dotted and triplet note value is a multiple of it

struct NoteValue
{
    Duration duration;
    int ticks;
    int cost; // how much a reader would rather see something else
};

const std::vector<NoteValue>& noteValues()
{
    static const auto values = []
    {
        std::vector<NoteValue> result;
        for (int denominator = 1; denominator <= 64; denominator *= 2)
        {
            for (const auto& [duration, cost] : { std::pair { Duration { denominator }, 20 },
                                                  std::pair { Duration { denominator, 1 }, 25 },
                                                  std::pair { Duration { denominator, 0, 3, 2 }, 32 } })
                if (duration.ticks() % kSmallestStep == 0)
                    result.push_back({ duration, duration.ticks(), cost });
        }
        return result;
    }();
    return values;
}

std::optional<Duration> singleValue(int ticks)
{
    for (const auto& value : noteValues())
        if (value.ticks == ticks)
            return value.duration;
    return std::nullopt;
}

// Fewest note values that add up to a length inside one beat, longest first.
bool appendSmallValues(int ticks, bool shortestFirst, std::vector<Duration>& result)
{
    if (ticks % kSmallestStep != 0)
        return false;
    const auto steps = static_cast<std::size_t>(ticks / kSmallestStep);
    constexpr auto unreachable = std::numeric_limits<int>::max();
    std::vector<int> cost(steps + 1, unreachable);
    std::vector<const NoteValue*> last(steps + 1, nullptr);
    cost[0] = 0;
    for (std::size_t i = 1; i <= steps; ++i)
        for (const auto& value : noteValues())
        {
            const auto size = static_cast<std::size_t>(value.ticks / kSmallestStep);
            if (size <= i && cost[i - size] != unreachable && cost[i - size] + value.cost < cost[i])
            {
                cost[i] = cost[i - size] + value.cost;
                last[i] = &value;
            }
        }
    if (cost[steps] == unreachable)
        return false;

    std::vector<const NoteValue*> chosen;
    for (auto i = steps; i > 0; i -= static_cast<std::size_t>(last[i]->ticks / kSmallestStep))
        chosen.push_back(last[i]);
    std::sort(chosen.begin(), chosen.end(), [=](const NoteValue* a, const NoteValue* b)
    { return shortestFirst ? a->ticks < b->ticks : a->ticks > b->ticks; });
    for (const auto* value : chosen)
        result.push_back(value->duration);
    return true;
}

// Note values for [start, end), broken at the beats so the rhythm stays readable.
std::optional<std::vector<Duration>> valuesFor(int start, int end, const MeasureHeader& header, bool rest)
{
    // A tuplet that rounds down ends a tick or two early; count from where it should end.
    start = (start + kSmallestStep / 2) / kSmallestStep * kSmallestStep;
    end = (end + kSmallestStep / 2) / kSmallestStep * kSmallestStep;

    const auto wholeMeasure = start == 0 && end == header.ticks();
    if (!rest || wholeMeasure || end - start < beatTicks(header))
        if (const auto single = singleValue(end - start))
            return std::vector { *single };

    std::vector<Duration> result;
    const auto beat = beatTicks(header);
    auto position = start;
    if (position % beat != 0)
    {
        const auto next = std::min(end, (position / beat + 1) * beat);
        if (!appendSmallValues(next - position, true, result))
            return std::nullopt;
        position = next;
    }
    while (end - position >= beat)
    {
        auto step = beat;
        for (const auto size : { beat * 4, beat * 2 })
            if (size <= end - position && position % size == 0 && singleValue(size))
            {
                step = size;
                break;
            }
        const auto single = singleValue(step);
        if (!single)
            return std::nullopt;
        result.push_back(*single);
        position += step;
    }
    if (end > position && !appendSmallValues(end - position, false, result))
        return std::nullopt;
    return result;
}

ScoreNote continuation(const ScoreNote& note)
{
    ScoreNote result;
    result.stringIndex = note.stringIndex;
    result.fret = note.fret;
    result.tied = true;
    constexpr auto lasting = Technique::vibrato | Technique::letRing | Technique::palmMute;
    result.techniques = note.techniques & lasting;
    return result;
}

Voice* voiceAt(Score& score, const SongDocument::Cursor& cursor)
{
    if (cursor.track >= score.tracks.size() || cursor.measure < 0
        || cursor.measure >= static_cast<int>(score.measures.size()))
        return nullptr;
    auto& track = score.tracks[cursor.track];
    track.measures.resize(score.measures.size());
    return &track.measures[static_cast<std::size_t>(cursor.measure)].voices[static_cast<std::size_t>(cursor.voice)];
}
} // namespace

bool VoiceNote::sameAs(const VoiceNote& other) const
{
    return startTick == other.startTick && endTick == other.endTick && note.stringIndex == other.note.stringIndex
           && note.fret == other.note.fret;
}

theory::Neck neckOf(const ScoreTrack& track)
{
    return { track.tuningMidi, track.capo };
}

int soundingPitch(const ScoreTrack& track, StringFret position)
{
    if (track.percussion || position.stringIndex >= static_cast<int>(track.tuningMidi.size()))
        return position.fret;
    return neckOf(track).pitch(position.stringIndex, position.fret);
}

int beatTicks(const MeasureHeader& header)
{
    const auto unit = kTicksPerQuarter * 4 / std::max(1, header.denominator);
    const auto compound = header.denominator >= 8 && header.numerator > 3 && header.numerator % 3 == 0;
    return compound ? unit * 3 : unit;
}

int startTickOf(const Voice& voice, int beat)
{
    auto tick = 0;
    for (int i = 0; i < beat && i < static_cast<int>(voice.beats.size()); ++i)
        tick += voice.beats[static_cast<std::size_t>(i)].duration.ticks();
    return tick;
}

std::vector<VoiceNote> readVoice(const Voice& voice)
{
    std::vector<VoiceNote> notes;
    auto tick = 0;
    for (const auto& beat : voice.beats)
    {
        const auto end = tick + beat.duration.ticks();
        for (const auto& note : beat.notes)
        {
            const auto open = note.tied ? std::find_if(notes.begin(), notes.end(), [&](const VoiceNote& earlier)
            {
                return earlier.endTick == tick && earlier.note.stringIndex == note.stringIndex
                       && earlier.note.fret == note.fret;
            }) : notes.end();
            if (open != notes.end())
                open->endTick = end;
            else
                notes.push_back({ tick, end, note, beat.velocity });
        }
        tick = end;
    }
    return notes;
}

bool writeVoice(Voice& voice, std::vector<VoiceNote> notes, const MeasureHeader& header)
{
    struct Slot
    {
        int start;
        int end;
        const Beat* beat;
    };
    std::vector<Slot> slots;
    auto tick = 0;
    for (const auto& beat : voice.beats)
    {
        slots.push_back({ tick, tick + beat.duration.ticks(), &beat });
        tick = slots.back().end;
    }
    // Imported measures can be overfull; an edit must not cut music away.
    const auto length = tick > header.ticks() + kSameMoment ? tick : header.ticks();
    const auto before = readVoice(voice);

    const auto settle = [&](int edge)
    {
        for (const auto& slot : slots)
            for (const auto known : { slot.start, slot.end })
                if (std::abs(edge - known) <= kSameMoment)
                    return known;
        return std::clamp(edge, 0, length);
    };
    for (auto& note : notes)
    {
        note.startTick = settle(note.startTick);
        note.endTick = settle(note.endTick);
    }
    std::erase_if(notes, [](const VoiceNote& note) { return note.endTick <= note.startTick; });

    const auto changed = [&](const VoiceNote& note)
    {
        return std::none_of(before.begin(), before.end(), [&](const VoiceNote& old) { return old.sameAs(note); });
    };
    std::set<int> edges { 0, length };
    for (const auto& slot : slots)
    {
        const auto swallowed = std::any_of(notes.begin(), notes.end(), [&](const VoiceNote& note)
        { return note.startTick < slot.start && slot.start < note.endTick && changed(note); });
        if (!swallowed)
            edges.insert(slot.start);
    }
    if (!slots.empty() && slots.back().end < length)
        edges.insert(slots.back().end);
    for (const auto& note : notes)
    {
        edges.insert(note.startTick);
        edges.insert(note.endTick);
    }

    const auto sounds = [&](int from)
    {
        return std::any_of(notes.begin(), notes.end(),
                           [=](const VoiceNote& note) { return note.startTick <= from && from < note.endTick; });
    };
    const auto wasRestAround = [&](int edge)
    {
        const auto rest = [&](auto touches)
        {
            return std::any_of(slots.begin(), slots.end(), [&](const Slot& s) { return touches(s) && s.beat->isRest(); });
        };
        return rest([=](const Slot& s) { return s.end == edge; }) && rest([=](const Slot& s) { return s.start == edge; });
    };
    // Rests left by moved or deleted notes join up; rests somebody wrote stay as written.
    for (auto it = std::next(edges.begin()); it != edges.end() && *it < length;)
    {
        const auto silent = !sounds(*std::prev(it)) && !sounds(*it);
        it = silent && !wasRestAround(*it) ? edges.erase(it) : std::next(it);
    }

    std::vector<Beat> beats;
    for (auto it = edges.begin(); std::next(it) != edges.end(); ++it)
    {
        const auto from = *it;
        const auto to = *std::next(it);
        if (to - from <= kSameMoment)
            continue; // rounding left over at the end of an uneven tuplet

        const auto slot = std::find_if(slots.begin(), slots.end(), [=](const Slot& s) { return s.start == from; });
        const auto* source = slot != slots.end() ? slot->beat : nullptr;
        const auto sameSpan = source != nullptr && slot->end == to;
        const auto values = sameSpan ? std::optional(std::vector { source->duration })
                                     : valuesFor(from, to, header, !sounds(from));
        if (!values)
            return false;

        auto position = from;
        for (const auto& value : *values)
        {
            Beat beat;
            const auto first = position == from;
            if (source != nullptr && first)
                beat = *source;
            beat.duration = value;
            beat.notes.clear();
            for (const auto& note : notes)
            {
                if (note.startTick > position || note.endTick <= position)
                    continue;
                if (source == nullptr && first && note.startTick == position)
                    beat.velocity = note.velocity;

                const auto* written = [&]() -> const ScoreNote*
                {
                    if (!sameSpan || changed(note))
                        return nullptr;
                    for (const auto& old : source->notes)
                        if (old.stringIndex == note.note.stringIndex && old.fret == note.note.fret)
                            return &old;
                    return nullptr;
                }();
                if (written != nullptr)
                {
                    beat.notes.push_back(*written);
                }
                else if (note.startTick < position)
                {
                    beat.notes.push_back(continuation(note.note));
                }
                else
                {
                    beat.notes.push_back(note.note);
                    beat.notes.back().tied = note.note.tied && std::any_of(before.begin(), before.end(), [&](const VoiceNote& old)
                    {
                        return old.startTick == note.startTick && old.note.stringIndex == note.note.stringIndex
                               && old.note.fret == note.note.fret;
                    });
                }
            }
            std::sort(beat.notes.begin(), beat.notes.end(),
                      [](const ScoreNote& a, const ScoreNote& b) { return a.stringIndex < b.stringIndex; });
            position += value.ticks();
            beats.push_back(std::move(beat));
        }
    }
    voice.beats = std::move(beats);
    return true;
}

void placeNote(std::vector<VoiceNote>& notes, const VoiceNote& added)
{
    std::erase_if(notes, [&](const VoiceNote& other)
    {
        return other.note.stringIndex == added.note.stringIndex && other.startTick >= added.startTick
               && other.startTick < added.endTick;
    });
    for (auto& other : notes)
        if (other.note.stringIndex == added.note.stringIndex && other.startTick < added.startTick)
            other.endTick = std::min(other.endTick, added.startTick);
    notes.push_back(added);
}

std::optional<StringFret> findPosition(const ScoreTrack& track, int pitch, const std::vector<int>& busyStrings,
                                       int nearFret)
{
    const auto neck = neckOf(track);
    std::optional<StringFret> best;
    auto bestCost = std::numeric_limits<int>::max();
    for (int s = 0; s < neck.strings(); ++s)
    {
        if (std::find(busyStrings.begin(), busyStrings.end(), s) != busyStrings.end())
            continue;
        if (track.percussion)
            return StringFret { s, pitch };

        const auto fret = pitch - neck.pitch(s, 0);
        if (fret < 0 || fret > neck.lastFret())
            continue;
        // An open string is in reach from the low positions and a leap from the high ones.
        const auto cost = fret == 0 ? (nearFret > 5 ? nearFret : 1) : 2 * std::abs(fret - nearFret);
        if (cost < bestCost)
        {
            best = StringFret { s, fret };
            bestCost = cost;
        }
    }
    return best;
}

int handPosition(const Voice& voice)
{
    std::vector<int> frets;
    for (const auto& beat : voice.beats)
        for (const auto& note : beat.notes)
            if (note.fret > 0)
                frets.push_back(note.fret);
    if (frets.empty())
        return 2;
    const auto middle = frets.begin() + static_cast<std::ptrdiff_t>(frets.size() / 2);
    std::nth_element(frets.begin(), middle, frets.end());
    return *middle;
}

namespace
{
bool insertAtCursor(Voice& voice, const MeasureHeader& header, const SongDocument::Cursor& cursor, const ScoreNote& note,
                    Duration duration)
{
    const auto start = startTickOf(voice, cursor.beat);
    if (start >= header.ticks())
        return false;

    // Fill the silence from here to the next note at most.
    auto notes = readVoice(voice);
    auto end = std::min(start + duration.ticks(), header.ticks());
    for (const auto& other : notes)
        if (other.startTick > start)
            end = std::min(end, other.startTick);
    notes.push_back({ start, end, note });
    return writeVoice(voice, std::move(notes), header);
}
} // namespace

bool toggleNote(Score& score, const SongDocument::Cursor& cursor, StringFret position, Duration duration)
{
    auto* voice = voiceAt(score, cursor);
    if (voice == nullptr)
        return false;

    ScoreNote note;
    note.stringIndex = position.stringIndex;
    note.fret = position.fret;
    if (cursor.beat >= static_cast<int>(voice->beats.size())
        || voice->beats[static_cast<std::size_t>(cursor.beat)].isRest())
        return insertAtCursor(*voice, score.measures[static_cast<std::size_t>(cursor.measure)], cursor, note, duration);

    auto& notes = voice->beats[static_cast<std::size_t>(cursor.beat)].notes;
    auto onString = std::find_if(notes.begin(), notes.end(), [&](const ScoreNote& n)
    { return n.stringIndex == position.stringIndex && n.fret == position.fret; });
    if (onString == notes.end())
        onString = std::find_if(notes.begin(), notes.end(),
                                [&](const ScoreNote& n) { return n.stringIndex == position.stringIndex; });
    if (onString == notes.end())
        notes.insert(std::upper_bound(notes.begin(), notes.end(), note, [](const ScoreNote& a, const ScoreNote& b)
                                      { return a.stringIndex < b.stringIndex; }), note);
    else if (onString->fret == position.fret)
        notes.erase(onString);
    else
        *onString = note;
    dropBrokenTies(score.tracks[cursor.track], cursor.measure, cursor.voice);
    return true;
}

bool togglePitch(Score& score, const SongDocument::Cursor& cursor, int pitch, Duration duration)
{
    const auto* voice = voiceAt(score, cursor);
    if (voice == nullptr)
        return false;

    const auto& track = score.tracks[cursor.track];
    std::vector<int> busy;
    if (cursor.beat < static_cast<int>(voice->beats.size()))
        for (const auto& note : voice->beats[static_cast<std::size_t>(cursor.beat)].notes)
        {
            const StringFret position { note.stringIndex, note.fret };
            if (soundingPitch(track, position) == pitch)
                return toggleNote(score, cursor, position, duration);
            busy.push_back(note.stringIndex);
        }
    const auto position = findPosition(track, pitch, busy, handPosition(*voice));
    return position && toggleNote(score, cursor, *position, duration);
}

void dropBrokenTies(ScoreTrack& track, int measure, int voice)
{
    const auto last = std::min(measure + 1, static_cast<int>(track.measures.size()) - 1);
    const auto v = static_cast<std::size_t>(voice);

    // What each string last played, starting from the measure before.
    std::vector<int> frets(std::max<std::size_t>(track.tuningMidi.size(), 16), -1);
    const auto follow = [&](Voice& notes, bool repair)
    {
        for (auto& beat : notes.beats)
            for (auto& note : beat.notes)
            {
                if (note.stringIndex < 0 || note.stringIndex >= static_cast<int>(frets.size()))
                    continue;
                auto& fret = frets[static_cast<std::size_t>(note.stringIndex)];
                if (repair && note.tied && fret != note.fret)
                    note.tied = false;
                fret = note.fret;
            }
    };
    if (measure > 0)
        follow(track.measures[static_cast<std::size_t>(measure - 1)].voices[v], false);
    for (int m = std::max(0, measure); m <= last; ++m)
        follow(track.measures[static_cast<std::size_t>(m)].voices[v], true);
}

bool editNotes(SongDocument& document, const juce::String& name, const std::function<bool(Score&)>& change,
               const juce::String& mergeId)
{
    auto changed = *document.score();
    if (!change(changed))
        return false;
    document.edit(name, [&](Score& score) { score = std::move(changed); }, mergeId);
    return true;
}

SongDocument::Cursor steppedCursor(const Score& score, SongDocument::Cursor cursor, int direction)
{
    if (cursor.track >= score.tracks.size())
        return cursor;
    const auto& measures = score.tracks[cursor.track].measures;
    const auto beatCount = [&](int measure)
    {
        if (measure < 0 || measure >= static_cast<int>(measures.size()))
            return 1;
        return std::max(1, static_cast<int>(measures[static_cast<std::size_t>(measure)]
                                                .voices[static_cast<std::size_t>(cursor.voice)].beats.size()));
    };

    if (direction > 0)
    {
        if (cursor.beat + 1 < beatCount(cursor.measure))
            ++cursor.beat;
        else if (cursor.measure + 1 < static_cast<int>(score.measures.size()))
        {
            ++cursor.measure;
            cursor.beat = 0;
        }
    }
    else if (cursor.beat > 0)
    {
        --cursor.beat;
    }
    else if (cursor.measure > 0)
    {
        --cursor.measure;
        cursor.beat = beatCount(cursor.measure) - 1;
    }
    return cursor;
}

SongDocument::Cursor cursorAt(const SongDocument& document, double timeSec)
{
    auto cursor = document.cursor();
    const auto score = document.score();
    const auto position = scorePositionAt(*score, document.timeline(), timeSec);
    cursor.measure = position.measureIndex;
    cursor.beat = 0;
    if (cursor.track >= score->tracks.size()
        || cursor.measure >= static_cast<int>(score->tracks[cursor.track].measures.size()))
        return cursor;

    const auto& voice = score->tracks[cursor.track].measures[static_cast<std::size_t>(cursor.measure)]
                            .voices[static_cast<std::size_t>(cursor.voice)];
    auto tick = 0;
    for (std::size_t i = 0; i < voice.beats.size(); ++i)
    {
        if (tick <= position.tick + 1)
            cursor.beat = static_cast<int>(i);
        tick += voice.beats[i].duration.ticks();
    }
    return cursor;
}

} // namespace toanjam

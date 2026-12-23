#include "highway/PreparedSong.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "highway/SceneMath.h"
#include "highway/SongGuides.h"
#include "highway/StringColours.h"

namespace toanjam::highway
{

namespace
{
constexpr int kMaxStrings = 8;
constexpr int kMaxFret = 36;
constexpr int kDrumLanes = 8;
constexpr double kChordWindowSec = 0.008; // notes this close were struck together
constexpr double kRepeatSec = 4.0;        // after a longer pause a chord is drawn in full again

int drumLane(int key)
{
    switch (key)
    {
        case 35: case 36: return 0;
        case 42: case 44: case 46: return 1;
        case 37: case 38: case 39: case 40: return 2;
        case 48: case 50: return 3;
        case 45: case 47: return 4;
        case 41: case 43: return 5;
        case 49: case 52: case 55: case 57: return 6;
        case 51: case 53: case 59: return 7;
        default: return 8;
    }
}

// Usual string gauges by open pitch, interpolated for other tunings.
float gaugeFor(int midi, bool bass)
{
    struct Point { float midi, gauge; };
    static constexpr std::array<Point, 8> guitar { { { 28, 80 }, { 35, 59 }, { 40, 46 }, { 45, 36 },
                                                     { 50, 26 }, { 55, 17 }, { 59, 13 }, { 64, 10 } } };
    static constexpr std::array<Point, 5> bassSet { { { 23, 130 }, { 28, 105 }, { 33, 85 }, { 38, 65 }, { 43, 45 } } };

    const auto pick = [midi](const auto& points)
    {
        const auto pitch = static_cast<float>(midi);
        for (std::size_t i = 1; i < points.size(); ++i)
            if (pitch <= points[i].midi || i + 1 == points.size())
                return std::max(8.0f, lerp(points[i - 1].gauge, points[i].gauge,
                                           std::max(0.0f, (pitch - points[i - 1].midi) / (points[i].midi - points[i - 1].midi))));
        return points[0].gauge;
    };
    return bass ? pick(bassSet) : pick(guitar);
}

void prepareStrings(PreparedTrack& out, const Track& track)
{
    const auto bass = track.role == TrackRole::bass;
    auto count = static_cast<int>(track.tuningMidi.size());
    if (count == 0)
        count = bass ? 4 : 6;
    for (const auto& note : track.notes)
        count = std::max(count, note.stringIndex + 1);
    out.stringCount = std::clamp(count, 1, kMaxStrings);
    out.firstPushed = bass || out.stringCount < 6 ? (out.stringCount + 1) / 2 : out.stringCount - 4;

    for (int s = 0; s < out.stringCount; ++s)
    {
        const auto index = static_cast<std::size_t>(s);
        const auto standard = (bass ? 28 : 40) + 5 * s;
        out.gauges.push_back(gaugeFor(index < track.tuningMidi.size() ? track.tuningMidi[index] : standard, bass));
        out.slots.push_back(stringSlot(s, out.stringCount, bass));
    }
}

void appendBends(PreparedTrack& out, PreparedNote& note, const Note& source)
{
    if (!note.has(Technique::bend) && !note.has(Technique::tremoloBar) && source.bends.empty())
        return;

    note.firstBend = static_cast<int>(out.bends.size());
    for (const auto& point : source.bends)
        if (std::isfinite(point.timeSec) && std::isfinite(point.step))
        {
            out.bends.push_back({ std::clamp(point.timeSec, note.startSec, note.endSec), point.step });
            if (std::abs(point.step) > std::abs(note.maxBend))
                note.maxBend = point.step;
        }

    const auto begin = out.bends.begin() + note.firstBend;
    std::stable_sort(begin, out.bends.end(), [](const auto& a, const auto& b) { return a.timeSec < b.timeSec; });

    if (begin == out.bends.end())
    {
        // Only the technique is known: rise over the first third, then hold.
        if (std::isfinite(source.maxBend))
            note.maxBend = source.maxBend;
        const auto peak = note.maxBend != 0.0f ? note.maxBend : 1.0f;
        const auto length = note.endSec - note.startSec;
        out.bends.push_back({ note.startSec, 0.0f });
        out.bends.push_back({ note.startSec + std::min(0.35, length * 0.35), peak });
    }
    else if (begin->timeSec > note.startSec + 1.0e-3)
    {
        out.bends.insert(begin, BendPoint { note.startSec, 0.0f });
    }
    note.bendCount = static_cast<int>(out.bends.size()) - note.firstBend;

    note.firstBendMark = static_cast<int>(out.bendMarks.size());
    const auto curve = std::vector<BendPoint>(out.bends.begin() + note.firstBend, out.bends.end());
    constexpr float kLeast = 0.2f;
    for (std::size_t i = 0; i < curve.size(); ++i)
    {
        const auto before = i > 0 ? curve[i - 1].step : 0.0f;
        const auto after = i + 1 < curve.size() ? curve[i + 1].step : curve[i].step;
        const auto here = curve[i].step;
        const auto stops = std::abs(after - here) < kLeast || (after > here) != (here > before);
        if (std::abs(here - before) < kLeast || !stops)
            continue;
        const auto down = std::abs(here) < std::abs(before);
        out.bendMarks.push_back({ curve[i].timeSec, down ? before : here, down });
    }
    note.bendMarkCount = static_cast<int>(out.bendMarks.size()) - note.firstBendMark;
}

void prepareNotes(PreparedTrack& out, const Track& track)
{
    std::vector<const Note*> sorted;
    sorted.reserve(track.notes.size());
    for (const auto& note : track.notes)
        if (std::isfinite(note.timeSec) && std::isfinite(note.durationSec) && note.stringIndex >= 0
            && (out.percussion || note.stringIndex < kMaxStrings))
            sorted.push_back(&note);
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto* a, const auto* b)
                     { return a->timeSec != b->timeSec ? a->timeSec < b->timeSec : a->stringIndex < b->stringIndex; });

    // Walking backwards, the next note on each string is already known.
    std::array<const Note*, kMaxStrings> nextOnString {};
    std::vector<double> ends(sorted.size());
    for (auto i = sorted.size(); i-- > 0;)
    {
        const auto& note = *sorted[i];
        ends[i] = note.timeSec + std::max(0.0, note.durationSec);
        if (out.percussion)
        {
            ends[i] = note.timeSec; // drums do not ring
            continue;
        }
        auto*& next = nextOnString[static_cast<std::size_t>(note.stringIndex)];
        if (next != nullptr)
        {
            const auto gap = next->timeSec - note.timeSec;
            const auto joined = hasTechnique(note.techniques, Technique::linkNext);
            ends[i] = std::min(ends[i], next->timeSec - (joined ? 0.0 : std::min(0.03, gap * 0.15)));
        }
        next = &note;
    }

    std::array<int, kMaxStrings> previousOnString;
    previousOnString.fill(-1);
    out.notes.reserve(sorted.size());
    for (std::size_t i = 0; i < sorted.size(); ++i)
    {
        const auto& source = *sorted[i];
        PreparedNote note;
        note.startSec = source.timeSec;
        note.endSec = std::max(source.timeSec, ends[i]);
        note.cut = note.endSec < source.timeSec + source.durationSec - 0.05;
        note.techniques = source.techniques;
        note.chordId = source.chordId;
        if (out.percussion)
        {
            note.fret = drumLane(source.fret);
            note.slot = note.fret % kMaxStrings;
            note.stringIndex = note.fret == 0 ? 1 : 0; // the kick runs below the hands
            out.notes.push_back(note);
            continue;
        }

        note.stringIndex = source.stringIndex;
        note.slot = out.slots[static_cast<std::size_t>(source.stringIndex)];
        note.fret = std::clamp(source.fret, 0, kMaxFret);
        note.slidePitched = !note.has(Technique::unpitchedSlide) && source.slideTo >= 0;
        note.slideTo = std::min(kMaxFret, note.slidePitched || source.slideUnpitchTo < 0 ? source.slideTo : source.slideUnpitchTo);
        if (note.slideTo == note.fret)
            note.slideTo = -1;
        appendBends(out, note, source);

        auto& previous = previousOnString[static_cast<std::size_t>(note.stringIndex)];
        if (previous >= 0)
        {
            const auto& before = out.notes[static_cast<std::size_t>(previous)];
            note.continues = before.has(Technique::linkNext) && note.startSec - before.endSec < 0.05;
        }
        previous = static_cast<int>(out.notes.size());
        out.notes.push_back(note);
    }

    auto latest = -1.0e9;
    out.latestEnd.reserve(out.notes.size());
    for (const auto& note : out.notes)
        out.latestEnd.push_back(latest = std::max(latest, note.endSec));
}

bool sameShape(const PreparedTrack& track, const Onset& a, const Onset& b)
{
    if (a.noteCount != b.noteCount)
        return false;
    for (int i = 0; i < a.noteCount; ++i)
    {
        const auto& x = track.notes[static_cast<std::size_t>(a.firstNote + i)];
        const auto& y = track.notes[static_cast<std::size_t>(b.firstNote + i)];
        if (x.stringIndex != y.stringIndex || x.fret != y.fret)
            return false;
    }
    return true;
}

// The time most strings of a chord are held for. Strings that are held for a different time
// or do something of their own keep a trail to themselves.
void prepareHold(PreparedTrack& out, Onset& onset)
{
    constexpr double kSameSec = 0.12;
    constexpr auto kOwnMotion = Technique::slide | Technique::bend | Technique::vibrato | Technique::tremoloPicking
        | Technique::trill | Technique::linkNext;
    const auto first = out.notes.begin() + onset.firstNote;
    const auto last = first + onset.noteCount;
    auto mostVotes = 0;
    for (auto note = first; note != last; ++note)
    {
        const auto votes = static_cast<int>(std::count_if(first, last, [&](const PreparedNote& other)
                                                          { return std::abs(other.endSec - note->endSec) <= kSameSec; }));
        if (votes > mostVotes || (votes == mostVotes && note->endSec > onset.holdEndSec))
        {
            mostVotes = votes;
            onset.holdEndSec = note->endSec;
        }
    }
    for (auto note = first; note != last; ++note)
        note->ownTrail = (note->techniques & kOwnMotion) != 0 || note->slideTo >= 0
            || (!note->cut && std::abs(note->endSec - onset.holdEndSec) > kSameSec);
}

void prepareOnsets(PreparedTrack& out, const Track& track)
{
    constexpr auto kNeedsFullShape = Technique::slide | Technique::bend | Technique::harmonic | Technique::vibrato
        | Technique::tremoloPicking;

    int lastChord = -1; // with nothing but dead strums since
    std::string lastName;
    auto lastNamedSec = -1.0e9;
    auto lastPalmMute = -1.0e9;
    for (std::size_t i = 0; i < out.notes.size();)
    {
        Onset onset;
        onset.timeSec = out.notes[i].startSec;
        onset.firstNote = static_cast<int>(i);
        onset.muted = onset.palmMuted = true;
        std::uint32_t techniques = 0;
        auto chordId = -1;
        for (; i < out.notes.size() && out.notes[i].startSec - onset.timeSec <= kChordWindowSec; ++i)
        {
            auto& note = out.notes[i];
            note.onset = static_cast<int>(out.onsets.size());
            onset.muted &= note.has(Technique::mute);
            onset.palmMuted &= note.has(Technique::palmMute);
            techniques |= note.techniques;
            chordId = std::max(chordId, note.chordId);
            ++onset.noteCount;
        }

        onset.chord = onset.noteCount > 1 && !out.percussion;
        if (onset.chord)
            prepareHold(out, onset);
        if (onset.chord && !onset.muted)
        {
            const auto* before = lastChord >= 0 ? &out.onsets[static_cast<std::size_t>(lastChord)] : nullptr;
            onset.repeat = before != nullptr && (techniques & kNeedsFullShape) == 0
                && onset.timeSec - before->timeSec < kRepeatSec && sameShape(out, *before, onset);
            lastChord = static_cast<int>(out.onsets.size());
            if (chordId >= 0 && static_cast<std::size_t>(chordId) < track.chordTemplates.size())
            {
                // Other voicings of the same chord do not say its name again.
                const auto& name = track.chordTemplates[static_cast<std::size_t>(chordId)].name;
                if (!onset.repeat && (name != lastName || onset.timeSec - lastNamedSec > kRepeatSec))
                    onset.name = name;
                lastName = name;
                lastNamedSec = onset.timeSec;
            }
        }
        else if (!onset.chord)
        {
            lastChord = -1;
        }

        if (onset.palmMuted)
        {
            onset.palmMuteTag = onset.timeSec - lastPalmMute > 1.5;
            if (onset.palmMuteTag)
                lastPalmMute = onset.timeSec;
        }
        else
        {
            lastPalmMute = -1.0e9;
        }
        out.onsets.push_back(std::move(onset));
    }
}
} // namespace

const char* drumLaneName(int lane)
{
    static constexpr std::array<const char*, kDrumLanes + 1> names { "Kick",  "Hat",   "Snare", "Tom 1", "Tom 2",
                                                                     "Floor", "Crash", "Ride",  "Perc" };
    return lane >= 0 && lane <= kDrumLanes ? names[static_cast<std::size_t>(lane)] : "";
}

std::size_t PreparedTrack::firstNoteEndingAfter(double timeSec) const
{
    return static_cast<std::size_t>(std::upper_bound(latestEnd.begin(), latestEnd.end(), timeSec) - latestEnd.begin());
}

HandPosition PreparedTrack::handAt(double timeSec) const
{
    const auto next = std::upper_bound(hand.begin(), hand.end(), timeSec,
                                       [](double t, const HandPosition& h) { return t < h.startSec; });
    return hand.empty() ? HandPosition {} : next == hand.begin() ? hand.front() : *(next - 1);
}

Framing PreparedTrack::framingAt(double timeSec) const
{
    if (framing.empty())
        return {};
    const auto position = std::clamp(timeSec * kFramingRate, 0.0, static_cast<double>(framing.size() - 1));
    const auto index = static_cast<std::size_t>(position);
    const auto& a = framing[index];
    const auto& b = framing[std::min(index + 1, framing.size() - 1)];
    const auto t = static_cast<float>(position - static_cast<double>(index));
    return { lerp(a.low, b.low, t), lerp(a.high, b.high, t) };
}

float PreparedTrack::fretAt(const PreparedNote& note, double timeSec) const
{
    const auto from = static_cast<float>(note.fret);
    if (note.slideTo < 0 || note.endSec <= note.startSec)
        return from;
    const auto progress = static_cast<float>((timeSec - note.startSec) / (note.endSec - note.startSec));
    return lerp(from, static_cast<float>(note.slideTo),
                note.slidePitched ? smoothstep(0.1f, 0.95f, progress) : smoothstep(0.3f, 1.0f, progress));
}

float PreparedTrack::bendAt(const PreparedNote& note, double timeSec) const
{
    if (note.bendCount == 0)
        return 0.0f;
    const auto begin = bends.begin() + note.firstBend;
    const auto end = begin + note.bendCount;
    const auto next = std::upper_bound(begin, end, timeSec,
                                       [](double t, const BendPoint& p) { return t < p.timeSec; });
    if (next == begin)
        return begin->step;
    const auto& from = *(next - 1);
    if (next == end)
        return from.step;
    return lerp(from.step, next->step, smoothstep(0.0f, 1.0f, static_cast<float>((timeSec - from.timeSec)
                                                                                / (next->timeSec - from.timeSec))));
}

PreparedTrack prepareTrack(const Track& track)
{
    PreparedTrack out;
    out.percussion = track.percussion;
    if (out.percussion)
    {
        out.stringCount = 2;
        out.fretCount = kDrumLanes;
        out.gauges = { 20.0f, 20.0f };
        out.slots = { 7, 7 };
    }
    else
    {
        prepareStrings(out, track);
    }

    prepareNotes(out, track);
    prepareOnsets(out, track);
    if (!out.percussion)
        for (const auto& note : out.notes)
            out.fretCount = std::max({ out.fretCount, note.fret, note.slideTo });
    prepareGuides(out, track);
    return out;
}

std::shared_ptr<const PreparedSong> prepareSong(const Song& song, std::size_t trackIndex)
{
    auto prepared = std::make_shared<PreparedSong>();
    const Track none;
    const auto* track = song.trackAt(trackIndex);
    prepared->track = prepareTrack(track != nullptr ? *track : none);
    if (track != nullptr && !track->percussion)
        if (const auto partner = song.ghostPartnerIndex(trackIndex); partner && !song.tracks[*partner].percussion)
            prepared->ghost = prepareTrack(song.tracks[*partner]);
    prepared->beats = prepareBeats(song);
    for (const auto& section : song.sections)
        if (!section.name.empty())
            prepared->sections.push_back({ section.startSec, section.endSec, section.name });
    return prepared;
}

} // namespace toanjam::highway

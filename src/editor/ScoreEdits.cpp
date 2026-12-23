#include "editor/ScoreEdits.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace toanjam::edits
{

namespace
{
template <typename ScoreType>
auto* findVoice(ScoreType& score, std::size_t track, int measure, int voice)
{
    using VoiceType = std::conditional_t<std::is_const_v<ScoreType>, const Voice, Voice>;
    if (track >= score.tracks.size() || voice < 0 || voice > 1 || measure < 0
        || measure >= static_cast<int>(score.tracks[track].measures.size()))
        return static_cast<VoiceType*>(nullptr);
    return &score.tracks[track].measures[static_cast<std::size_t>(measure)].voices[static_cast<std::size_t>(voice)];
}

template <typename ScoreType, typename Visit>
void visitBeats(ScoreType& score, const BeatRange& range, Visit visit)
{
    for (int m = range.first.measure; m <= range.last.measure; ++m)
    {
        auto* voice = findVoice(score, range.track, m, range.voice);
        if (voice == nullptr)
            continue;
        const auto count = static_cast<int>(voice->beats.size());
        const auto from = m == range.first.measure ? std::max(0, range.first.beat) : 0;
        const auto to = m == range.last.measure ? std::min(count - 1, range.last.beat) : count - 1;
        for (int b = from; b <= to; ++b)
            visit(voice->beats[static_cast<std::size_t>(b)], BeatAddress { m, b });
    }
}

void setBit(std::uint32_t& mask, Technique technique, bool on)
{
    const auto bit = static_cast<std::uint32_t>(technique);
    mask = on ? mask | bit : mask & ~bit;
}

void sortByString(Beat& beat)
{
    std::sort(beat.notes.begin(), beat.notes.end(),
              [](const ScoreNote& a, const ScoreNote& b) { return a.stringIndex < b.stringIndex; });
}

template <typename Same>
int endOfRun(const Score& score, int measure, Same same)
{
    const auto count = static_cast<int>(score.measures.size());
    auto last = measure;
    while (last + 1 < count && same(score.measures[static_cast<std::size_t>(last + 1)],
                                    score.measures[static_cast<std::size_t>(measure)]))
        ++last;
    return last;
}

template <typename Change>
void eachHeader(Score& score, int first, int last, Change change)
{
    for (int m = std::max(0, first); m <= std::min(last, static_cast<int>(score.measures.size()) - 1); ++m)
        change(score.measures[static_cast<std::size_t>(m)]);
}
} // namespace

const Voice* voiceAt(const Score& score, std::size_t track, int measure, int voice)
{
    return findVoice(score, track, measure, voice);
}

Voice* voiceAt(Score& score, std::size_t track, int measure, int voice)
{
    return findVoice(score, track, measure, voice);
}

const Beat* beatAt(const Score& score, std::size_t track, int voice, BeatAddress address)
{
    const auto* v = findVoice(score, track, address.measure, voice);
    if (v == nullptr || address.beat < 0 || address.beat >= static_cast<int>(v->beats.size()))
        return nullptr;
    return &v->beats[static_cast<std::size_t>(address.beat)];
}

Beat* beatAt(Score& score, std::size_t track, int voice, BeatAddress address)
{
    return const_cast<Beat*>(beatAt(std::as_const(score), track, voice, address));
}

const ScoreNote* noteAt(const Beat& beat, int stringIndex)
{
    const auto it = std::find_if(beat.notes.begin(), beat.notes.end(),
                                 [&](const ScoreNote& n) { return n.stringIndex == stringIndex; });
    return it == beat.notes.end() ? nullptr : &*it;
}

ScoreNote* noteAt(Beat& beat, int stringIndex)
{
    return const_cast<ScoreNote*>(noteAt(std::as_const(beat), stringIndex));
}

const Beat* previousBeat(const Score& score, std::size_t track, int voice, BeatAddress address)
{
    if (address.beat > 0)
        return beatAt(score, track, voice, { address.measure, address.beat - 1 });
    const auto* before = voiceAt(score, track, address.measure - 1, voice);
    return before == nullptr || before->beats.empty() ? nullptr : &before->beats.back();
}

void eachBeat(Score& score, const BeatRange& range, const std::function<void(Beat&, BeatAddress)>& visit)
{
    visitBeats(score, range, visit);
}

void eachBeat(const Score& score, const BeatRange& range, const std::function<void(const Beat&, BeatAddress)>& visit)
{
    visitBeats(score, range, visit);
}

void eachNote(Score& score, const NoteTarget& target, const std::function<void(ScoreNote&, Beat&, BeatAddress)>& visit)
{
    visitBeats(score, target.beats, [&](Beat& beat, BeatAddress address)
    {
        for (auto& note : beat.notes)
            if (target.stringIndex == NoteTarget::kAllStrings || note.stringIndex == target.stringIndex)
                visit(note, beat, address);
    });
}

void setFret(Score& score, std::size_t track, int voice, BeatAddress at, int stringIndex, int fret, const Beat& appended)
{
    auto* v = voiceAt(score, track, at.measure, voice);
    if (v == nullptr || at.beat < 0 || at.beat > static_cast<int>(v->beats.size()))
        return;
    if (at.beat == static_cast<int>(v->beats.size()))
    {
        v->beats.push_back(appended);
        v->beats.back().notes.clear();
    }

    auto& beat = v->beats[static_cast<std::size_t>(at.beat)];
    if (auto* existing = noteAt(beat, stringIndex))
    {
        existing->fret = fret;
        existing->tied = false;
        return;
    }
    ScoreNote note;
    note.stringIndex = stringIndex;
    note.fret = fret;
    beat.notes.push_back(std::move(note));
    sortByString(beat);
}

void removeNotes(Score& score, const NoteTarget& target)
{
    visitBeats(score, target.beats, [&](Beat& beat, BeatAddress)
    {
        std::erase_if(beat.notes, [&](const ScoreNote& n)
                      { return target.stringIndex == NoteTarget::kAllStrings || n.stringIndex == target.stringIndex; });
    });
}

void clearBeats(Score& score, const BeatRange& range)
{
    visitBeats(score, range, [](Beat& beat, BeatAddress)
    {
        Beat rest;
        rest.duration = beat.duration;
        rest.velocity = beat.velocity;
        beat = std::move(rest);
    });
}

void deleteBeats(Score& score, const BeatRange& range)
{
    for (int m = range.first.measure; m <= range.last.measure; ++m)
        if (auto* voice = voiceAt(score, range.track, m, range.voice))
        {
            const auto count = static_cast<int>(voice->beats.size());
            const auto from = std::clamp(m == range.first.measure ? range.first.beat : 0, 0, count);
            const auto to = std::clamp(m == range.last.measure ? range.last.beat + 1 : count, from, count);
            voice->beats.erase(voice->beats.begin() + from, voice->beats.begin() + to);
        }
}

void insertBeat(Score& score, std::size_t track, int voice, BeatAddress at, Beat beat)
{
    if (auto* v = voiceAt(score, track, at.measure, voice))
        v->beats.insert(v->beats.begin() + std::clamp(at.beat, 0, static_cast<int>(v->beats.size())), std::move(beat));
}

void setDuration(Score& score, const BeatRange& range, int denominator)
{
    visitBeats(score, range, [&](Beat& beat, BeatAddress) { beat.duration.denominator = denominator; });
}

void stepDuration(Score& score, const BeatRange& range, bool longer)
{
    visitBeats(score, range, [&](Beat& beat, BeatAddress)
    {
        auto& d = beat.duration.denominator;
        d = longer ? std::max(1, d / 2) : std::min(64, d * 2);
    });
}

void setDots(Score& score, const BeatRange& range, int dots)
{
    visitBeats(score, range, [&](Beat& beat, BeatAddress) { beat.duration.dots = dots; });
}

void setTuplet(Score& score, const BeatRange& range, int notes, int space)
{
    visitBeats(score, range, [&](Beat& beat, BeatAddress)
    {
        beat.duration.tupletNotes = notes;
        beat.duration.tupletSpace = space;
    });
}

int tupletSpaceFor(int notes)
{
    auto space = 1;
    while (space * 2 < notes)
        space *= 2;
    return space;
}

bool tie(Score& score, const NoteTarget& target)
{
    auto changed = false;
    visitBeats(score, target.beats, [&](Beat& beat, BeatAddress address)
    {
        const auto* before = previousBeat(score, target.beats.track, target.beats.voice, address);
        if (before == nullptr)
            return;
        // Work on a copy: the previous beat may be the one this visit just changed.
        const auto source = before->notes;
        const auto wasRest = beat.isRest();
        for (const auto& from : source)
        {
            if (target.stringIndex != NoteTarget::kAllStrings && !wasRest && from.stringIndex != target.stringIndex)
                continue;
            auto* note = noteAt(beat, from.stringIndex);
            if (note == nullptr)
            {
                if (!wasRest && target.stringIndex == NoteTarget::kAllStrings)
                    continue;
                ScoreNote held;
                held.stringIndex = from.stringIndex;
                beat.notes.push_back(held);
                note = &beat.notes.back();
            }
            note->fret = from.fret;
            note->tied = true;
            setBit(note->techniques, Technique::hammerOn, false);
            setBit(note->techniques, Technique::pullOff, false);
            changed = true;
        }
        sortByString(beat);
    });
    return changed;
}

void untie(Score& score, const NoteTarget& target)
{
    eachNote(score, target, [](ScoreNote& note, Beat&, BeatAddress) { note.tied = false; });
}

void setTechnique(Score& score, const NoteTarget& target, Technique technique, bool on)
{
    static constexpr std::array<std::array<Technique, 3>, 4> exclusive { {
        { Technique::tap, Technique::slap, Technique::pop },
        { Technique::accent, Technique::heavyAccent, Technique::none },
        { Technique::staccato, Technique::legato, Technique::letRing },
        { Technique::fadeIn, Technique::fadeOut, Technique::none },
    } };
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress)
    {
        if (on)
            for (const auto& group : exclusive)
                if (std::find(group.begin(), group.end(), technique) != group.end())
                    for (const auto other : group)
                        setBit(note.techniques, other, false);
        setBit(note.techniques, technique, on);
    });
}

void setHammer(Score& score, const NoteTarget& target, bool on)
{
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress address)
    {
        const auto* before = previousBeat(score, target.beats.track, target.beats.voice, address);
        const auto* source = before != nullptr ? noteAt(*before, note.stringIndex) : nullptr;
        const auto pull = source != nullptr && source->fret > note.fret;
        setBit(note.techniques, Technique::hammerOn, on && !pull);
        setBit(note.techniques, Technique::pullOff, on && pull);
        if (on)
            note.tied = false;
    });
}

void setBend(Score& score, const NoteTarget& target, const std::vector<CurvePoint>& curve)
{
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress)
    {
        note.bend = curve;
        setBit(note.techniques, Technique::bend, !curve.empty());
    });
}

void setTremoloBar(Score& score, const NoteTarget& target, const std::vector<CurvePoint>& curve)
{
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress)
    {
        note.tremoloBar = curve;
        setBit(note.techniques, Technique::tremoloBar, !curve.empty());
    });
}

void setHarmonic(Score& score, const NoteTarget& target, HarmonicType type)
{
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress)
    {
        note.harmonic = type;
        setBit(note.techniques, Technique::harmonic, type != HarmonicType::none);
        setBit(note.techniques, Technique::pinchHarmonic, type == HarmonicType::pinch);
    });
}

void setSlide(Score& score, const NoteTarget& target, SlideType type)
{
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress)
    {
        note.slide = type;
        note.slideOutFret = -1;
        setBit(note.techniques, Technique::slide, type == SlideType::shift || type == SlideType::legato);
        setBit(note.techniques, Technique::unpitchedSlide,
               type != SlideType::none && type != SlideType::shift && type != SlideType::legato);
    });
}

void setGrace(Score& score, const NoteTarget& target, const std::optional<GraceNote>& grace)
{
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress) { note.grace = grace; });
}

void setTrill(Score& score, const NoteTarget& target, int fretsAbove, int denominator)
{
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress)
    {
        note.trillFret = fretsAbove > 0 ? note.fret + fretsAbove : -1;
        note.trillDenominator = denominator;
        setBit(note.techniques, Technique::trill, fretsAbove > 0);
    });
}

void setTremoloPicking(Score& score, const NoteTarget& target, int denominator)
{
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress)
    {
        note.tremoloPickingDenominator = denominator;
        setBit(note.techniques, Technique::tremoloPicking, denominator > 0);
    });
}

bool transpose(Score& score, const NoteTarget& target, int semitones)
{
    if (target.beats.track >= score.tracks.size() || semitones == 0)
        return false;
    const auto percussion = score.tracks[target.beats.track].percussion;
    auto fits = true, any = false;
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress)
    {
        any = true;
        const auto fret = note.fret + semitones;
        fits = fits && fret >= 0 && fret <= (percussion ? 127 : kMaxFret);
    });
    if (!any || !fits)
        return false;
    eachNote(score, target, [&](ScoreNote& note, Beat&, BeatAddress)
    {
        note.fret += semitones;
        if (note.trillFret >= 0)
            note.trillFret += semitones;
        if (note.slideOutFret >= 0)
            note.slideOutFret = std::clamp(note.slideOutFret + semitones, 0, kMaxFret);
        if (note.grace)
            note.grace->fret = std::clamp(note.grace->fret + semitones, 0, kMaxFret);
    });
    return true;
}

bool moveToString(Score& score, const NoteTarget& target, int step)
{
    if (target.beats.track >= score.tracks.size() || step == 0)
        return false;
    const auto& track = score.tracks[target.beats.track];
    const auto& tuning = track.tuningMidi;
    const auto strings = static_cast<int>(tuning.size());
    const auto selected = [&](const ScoreNote& n)
    {
        return target.stringIndex == NoteTarget::kAllStrings || n.stringIndex == target.stringIndex;
    };
    const auto shift = [&](const ScoreNote& n)
    {
        return track.percussion ? 0 : tuning[static_cast<std::size_t>(n.stringIndex)]
                                          - tuning[static_cast<std::size_t>(n.stringIndex + step)];
    };

    auto fits = true, any = false;
    visitBeats(score, target.beats, [&](Beat& beat, BeatAddress)
    {
        for (const auto& note : beat.notes)
        {
            if (!selected(note))
                continue;
            any = true;
            const auto to = note.stringIndex + step;
            const auto* occupant = noteAt(beat, to);
            fits = fits && note.stringIndex < strings && to >= 0 && to < strings
                && note.fret + shift(note) >= 0 && note.fret + shift(note) <= (track.percussion ? 127 : kMaxFret)
                && (occupant == nullptr || selected(*occupant));
        }
    });
    if (!any || !fits)
        return false;
    visitBeats(score, target.beats, [&](Beat& beat, BeatAddress)
    {
        for (auto& note : beat.notes)
            if (selected(note))
            {
                const auto frets = shift(note);
                note.fret += frets;
                if (note.trillFret >= 0)
                    note.trillFret += frets;
                if (note.slideOutFret >= 0)
                    note.slideOutFret = std::clamp(note.slideOutFret + frets, 0, kMaxFret);
                if (note.grace)
                    note.grace->fret = std::clamp(note.grace->fret + frets, 0, kMaxFret);
                note.stringIndex += step;
            }
        sortByString(beat);
    });
    return true;
}

void insertMeasures(Score& score, int at, int count)
{
    if (count <= 0)
        return;
    at = std::clamp(at, 0, static_cast<int>(score.measures.size()));
    MeasureHeader header;
    if (!score.measures.empty())
    {
        const auto& like = score.measures[static_cast<std::size_t>(std::max(0, at - 1))];
        header.numerator = like.numerator;
        header.denominator = like.denominator;
        header.keySignature = like.keySignature;
        header.minorKey = like.minorKey;
        header.tripletFeel = like.tripletFeel;
    }
    const auto many = static_cast<std::size_t>(count);
    for (auto& track : score.tracks)
    {
        track.measures.resize(score.measures.size());
        TrackMeasure empty;
        if (!track.measures.empty())
            empty.clef = track.measures[static_cast<std::size_t>(std::max(0, at - 1))].clef;
        track.measures.insert(track.measures.begin() + at, many, empty);
    }
    score.measures.insert(score.measures.begin() + at, many, header);
    for (auto& sync : score.syncPoints)
        if (sync.measureIndex >= at)
            sync.measureIndex += count;
}

void deleteMeasures(Score& score, int first, int last)
{
    const auto count = static_cast<int>(score.measures.size());
    first = std::clamp(first, 0, count - 1);
    last = std::clamp(last, first, count - 1);
    if (last - first + 1 >= count) // a score always keeps one measure
    {
        for (std::size_t t = 0; t < score.tracks.size(); ++t)
            clearMeasures(score, t, first, last);
        if (++first > last)
            return;
    }

    // The music after the cut keeps its speed.
    if (last + 1 < count)
    {
        const auto tempo = score.tempoAt(last + 1);
        const auto before = first > 0 ? score.tempoAt(first - 1) : score.initialTempoBpm;
        auto& next = score.measures[static_cast<std::size_t>(last + 1)];
        if (first == 0)
        {
            score.initialTempoBpm = tempo;
            next.tempoBpm.reset();
        }
        else if (std::abs(tempo - before) > 1.0e-6)
        {
            next.tempoBpm = tempo;
        }
    }

    score.measures.erase(score.measures.begin() + first, score.measures.begin() + last + 1);
    for (auto& track : score.tracks)
        track.measures.erase(track.measures.begin() + first,
                             track.measures.begin() + std::min(last + 1, static_cast<int>(track.measures.size())));
    std::erase_if(score.syncPoints, [&](const SyncPoint& s) { return s.measureIndex >= first && s.measureIndex <= last; });
    for (auto& sync : score.syncPoints)
        if (sync.measureIndex > last)
            sync.measureIndex -= last - first + 1;
}

void clearMeasures(Score& score, std::size_t track, int first, int last)
{
    for (int m = first; m <= last; ++m)
        for (int v = 0; v < 2; ++v)
            if (auto* voice = voiceAt(score, track, m, v))
                voice->beats.clear();
}

int endOfTimeSignature(const Score& score, int measure)
{
    return endOfRun(score, measure, [](const MeasureHeader& a, const MeasureHeader& b)
                    { return a.numerator == b.numerator && a.denominator == b.denominator; });
}

int endOfKeySignature(const Score& score, int measure)
{
    return endOfRun(score, measure, [](const MeasureHeader& a, const MeasureHeader& b)
                    { return a.keySignature == b.keySignature && a.minorKey == b.minorKey; });
}

int endOfTripletFeel(const Score& score, int measure)
{
    return endOfRun(score, measure, [](const MeasureHeader& a, const MeasureHeader& b)
                    { return a.tripletFeel == b.tripletFeel; });
}

int endOfClef(const Score& score, std::size_t track, int measure)
{
    const auto& measures = score.tracks[track].measures;
    auto last = measure;
    while (last + 1 < static_cast<int>(measures.size())
           && measures[static_cast<std::size_t>(last + 1)].clef == measures[static_cast<std::size_t>(measure)].clef)
        ++last;
    return last;
}

void setTimeSignature(Score& score, int first, int last, int numerator, int denominator)
{
    eachHeader(score, first, last, [&](MeasureHeader& h) { h.numerator = numerator; h.denominator = denominator; });
}

void setKeySignature(Score& score, int first, int last, int fifths, bool minor)
{
    eachHeader(score, first, last, [&](MeasureHeader& h) { h.keySignature = fifths; h.minorKey = minor; });
}

void setTripletFeel(Score& score, int first, int last, TripletFeel feel)
{
    eachHeader(score, first, last, [&](MeasureHeader& h) { h.tripletFeel = feel; });
}

void setClef(Score& score, std::size_t track, int first, int last, Clef clef)
{
    auto& measures = score.tracks[track].measures;
    for (int m = std::max(0, first); m <= std::min(last, static_cast<int>(measures.size()) - 1); ++m)
        measures[static_cast<std::size_t>(m)].clef = clef;
}

void setTempo(Score& score, int measure, std::optional<double> bpm)
{
    auto& header = score.measures[static_cast<std::size_t>(measure)];
    header.tempoBpm = bpm;
    if (measure == 0 && bpm)
    {
        score.initialTempoBpm = *bpm;
        header.tempoBpm.reset();
    }
}

TrackProperties propertiesOf(const ScoreTrack& track)
{
    return { track.name, track.midiProgram, track.percussion, track.colourArgb,
             track.measures.empty() ? Clef::treble : track.measures.front().clef, track.tuningMidi, track.capo };
}

void applyProperties(ScoreTrack& track, const TrackProperties& properties)
{
    const auto oldCount = static_cast<int>(track.tuningMidi.size());
    const auto newCount = static_cast<int>(properties.tuningMidi.size());
    if (oldCount != newCount)
    {
        // Line the old strings up with the new ones where most of them keep their pitch. A
        // seventh string goes under the low E, a sixth bass string above the G.
        auto offset = newCount - oldCount;
        auto bestMatches = -1;
        const auto low = std::min(0, newCount - oldCount), high = std::max(0, newCount - oldCount);
        for (int candidate = high; candidate >= low; --candidate)
        {
            auto matches = 0;
            for (int s = 0; s < oldCount; ++s)
                if (s + candidate >= 0 && s + candidate < newCount
                    && track.tuningMidi[static_cast<std::size_t>(s)] == properties.tuningMidi[static_cast<std::size_t>(s + candidate)])
                    ++matches;
            if (matches > bestMatches)
            {
                bestMatches = matches;
                offset = candidate;
            }
        }
        for (auto& measure : track.measures)
            for (auto& voice : measure.voices)
                for (auto& beat : voice.beats)
                {
                    for (auto& note : beat.notes)
                        note.stringIndex += offset;
                    std::erase_if(beat.notes, [&](const ScoreNote& n) { return n.stringIndex < 0 || n.stringIndex >= newCount; });
                }
    }

    const auto oldClef = track.measures.empty() ? properties.clef : track.measures.front().clef;
    if (oldClef != properties.clef)
        for (auto& measure : track.measures)
            measure.clef = properties.clef;
    track.name = properties.name;
    track.midiProgram = properties.midiProgram;
    track.percussion = properties.percussion;
    track.colourArgb = properties.colourArgb;
    track.tuningMidi = properties.tuningMidi;
    track.capo = properties.capo;
    if (!properties.percussion && properties.midiProgram >= 32 && properties.midiProgram < 40)
        track.role = TrackRole::bass;
    else if (track.role == TrackRole::bass)
        track.role = TrackRole::other;
}

void addTrack(Score& score, std::size_t at, const TrackProperties& properties)
{
    ScoreTrack track;
    track.measures.resize(score.measures.size());
    applyProperties(track, properties);
    score.tracks.insert(score.tracks.begin() + static_cast<std::ptrdiff_t>(std::min(at, score.tracks.size())), std::move(track));
}

void cloneTrack(Score& score, std::size_t index)
{
    if (index >= score.tracks.size())
        return;
    auto copy = score.tracks[index];
    copy.name += " copy";
    score.tracks.insert(score.tracks.begin() + static_cast<std::ptrdiff_t>(index) + 1, std::move(copy));
}

void deleteTrack(Score& score, std::size_t index)
{
    if (index < score.tracks.size() && score.tracks.size() > 1)
        score.tracks.erase(score.tracks.begin() + static_cast<std::ptrdiff_t>(index));
}

void moveTrack(Score& score, std::size_t from, std::size_t to)
{
    if (from >= score.tracks.size() || to >= score.tracks.size() || from == to)
        return;
    const auto begin = score.tracks.begin();
    const auto a = static_cast<std::ptrdiff_t>(from), b = static_cast<std::ptrdiff_t>(to);
    if (a < b)
        std::rotate(begin + a, begin + a + 1, begin + b + 1);
    else
        std::rotate(begin + b, begin + a, begin + a + 1);
}

} // namespace toanjam::edits

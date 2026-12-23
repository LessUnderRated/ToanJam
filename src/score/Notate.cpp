#include "score/Score.h"

#include "score/BarGrid.h"
#include "score/Dynamics.h"
#include "score/Quantiser.h"
#include "score/RhythmSpeller.h"
#include "score/ScoreClock.h"
#include "score/TempoFit.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace toanjam
{

namespace
{

constexpr double kStruckSec = 0.12;          // shorter notes were hit and not held
constexpr double kSyncToleranceSec = 0.0005; // beats further off an even bar get their own sync point
constexpr double kTempoToleranceSec = 0.02;  // sync points carry the exact time, tempo marks only need to read well
constexpr double kSameMomentSec = 0.002;     // times in the source are rounded
constexpr double kSlideReachSec = 0.75;      // a slide does not lead to a note that comes later than this
constexpr int kSixteenth = kTicksPerQuarter / 4;
constexpr int kDynamicStep = 16;

class TrackNotator
{
public:
    TrackNotator(const Track& source, const std::vector<Bar>& bars)
        : source_(source), bars_(bars), rhythm_(quantise(bars, source.notes))
    {
    }

    ScoreTrack run()
    {
        track_.name = source_.name;
        track_.role = source_.role;
        if (!source_.tuningMidi.empty())
            track_.tuningMidi = source_.tuningMidi;
        track_.capo = source_.capo;
        track_.midiProgram = source_.midiProgram;
        track_.percussion = source_.percussion;
        track_.colourArgb = source_.colourArgb;
        track_.volume = source_.volume;
        track_.pan = source_.pan;
        track_.muted = source_.muted;
        track_.measures.resize(bars_.size());
        if (source_.percussion)
            for (auto& measure : track_.measures)
                measure.clef = Clef::percussion;
        else if (source_.role == TrackRole::bass)
            for (auto& measure : track_.measures)
                measure.clef = Clef::bass;

        findArpeggioStarts();
        writeVoice();
        return std::move(track_);
    }

private:
    const Note& note(std::size_t index) const { return source_.notes[index]; }

    void writeVoice()
    {
        std::map<int, std::vector<std::size_t>> slots; // notes that start together, by tick
        std::vector<std::size_t> graces(source_.notes.size(), source_.notes.size());
        for (std::size_t i = 0; i < source_.notes.size(); ++i)
        {
            const auto& place = rhythm_.placements[i];
            if (place.graceOf >= 0)
                graces[static_cast<std::size_t>(place.graceOf)] = i;
            else
                slots[place.tick].push_back(i);
        }

        auto written = 0;
        const auto songEnd = bars_.back().endTick();
        for (auto slot = slots.begin(); slot != slots.end(); ++slot)
        {
            writeRest(written, slot->first);
            const auto next = std::next(slot) == slots.end() ? songEnd : std::next(slot)->first;
            written = writeNotes(slot->second, graces, slot->first, next);
        }
        writeRest(written, songEnd);
    }

    std::vector<SpelledDuration> spellAcrossBars(int from, int to, bool rest) const
    {
        std::vector<SpelledDuration> all;
        while (from < to)
        {
            const auto& bar = barAt(from);
            const auto end = std::min(to, bar.endTick());
            const auto part = spell(bar, rhythm_.cells, from, end, rest);
            all.insert(all.end(), part.begin(), part.end());
            from = end;
        }
        return all;
    }

    const Bar& barAt(int tick) const
    {
        return *(std::upper_bound(bars_.begin(), bars_.end(), tick, [](int t, const Bar& bar) { return t < bar.startTick; }) - 1);
    }

    std::vector<Beat>& beatsAt(int tick)
    {
        return track_.measures[static_cast<std::size_t>(&barAt(tick) - bars_.data())].voices[0].beats;
    }

    void writeRest(int from, int to)
    {
        for (const auto& part : spellAcrossBars(from, to, true))
            beatsAt(part.tick).push_back({ part.duration });
    }

    int writeNotes(const std::vector<std::size_t>& indices, const std::vector<std::size_t>& graces, int from, int next)
    {
        const auto end = endOf(indices, from, next);
        const auto parts = spellAcrossBars(from, end, false);

        std::vector<double> times; // where each written part begins and ends, for splitting bends
        for (const auto& part : parts)
            times.push_back(timeAt(part.tick));
        times.push_back(timeAt(end));

        for (std::size_t p = 0; p < parts.size(); ++p)
        {
            Beat beat;
            beat.duration = parts[p].duration;
            beat.velocity = dynamicOf(indices);
            if (p == 0)
                beat.chord = chordSymbol(indices);
            for (const auto index : indices)
            {
                const auto last = p + 1 == parts.size();
                auto written = writeNote(note(index), p > 0, last, times[p], times[p + 1], times.front() - note(index).timeSec);
                if (p == 0 && graces[index] < source_.notes.size())
                    written.grace = writeGrace(graces[index], note(index));
                if (last && end == next && ringsPast(note(index), next))
                    written.techniques |= Technique::letRing;
                beat.notes.push_back(std::move(written));
            }
            beatsAt(parts[p].tick).push_back(std::move(beat));
        }
        return end;
    }

    // Tab gives a note the time until the next one unless it clearly stops earlier.
    int endOf(const std::vector<std::size_t>& indices, int from, int next) const
    {
        auto stop = 0.0;
        auto held = false, slides = false;
        for (const auto index : indices)
        {
            const auto& n = note(index);
            stop = std::max(stop, n.timeSec + n.durationSec);
            held |= n.durationSec > kStruckSec && !hasTechnique(n.techniques, Technique::mute);
            slides |= n.slideTo >= 0 || hasTechnique(n.techniques, Technique::linkNext);
        }

        const auto gap = next - from;
        if (!held)
        {
            auto end = next;
            const auto& bar = barAt(from);
            const auto count = bar.isCompound() ? 3 * bar.beatTicks() : bar.beatTicks();
            if (gap > std::max(count, kTicksPerQuarter))
                end = std::min(next, from + count - (from - bar.startTick) % count);
            const auto dead = std::all_of(indices.begin(), indices.end(),
                                          [&](std::size_t i) { return hasTechnique(note(i).techniques, Technique::mute); });
            return dead ? from + spellAcrossBars(from, end, false).front().duration.ticks() : end; // nothing to tie
        }

        const auto& last = cellAt(rhythm_.cells, static_cast<int>(tickAt(bars_, stop)));
        const auto length = tickAt(bars_, stop) - from;
        auto step = last.smallestStep();
        while (step * 2 <= std::min(last.length, kTicksPerQuarter / 2) && length >= step * 4)
            step *= 2;
        const auto offset = static_cast<int>(std::lround((from + length - last.start) / step)) * step;
        auto end = last.start + std::clamp(offset, 0, last.length);
        if (end <= from)
        {
            const auto& cell = cellAt(rhythm_.cells, from);
            end = std::min(from + cell.smallestStep(), cell.end());
        }

        const auto rest = next - end;
        if (rest <= kSixteenth || rest * 3 <= gap || (slides && rest < kTicksPerQuarter))
            return next;
        return end;
    }

    bool ringsPast(const Note& n, int next) const
    {
        return n.durationSec > kStruckSec && tickAt(bars_, n.timeSec + n.durationSec) - next > kSixteenth;
    }

    double timeAt(int tick) const
    {
        const auto& bar = barAt(std::min(tick, bars_.back().endTick() - 1));
        const auto beats = static_cast<double>(tick - bar.startTick) / bar.beatTicks();
        const auto beat = std::min(static_cast<int>(beats), bar.numerator - 1);
        const auto b = static_cast<std::size_t>(beat);
        return bar.beatTimes[b] + (beats - beat) * (bar.beatTimes[b + 1] - bar.beatTimes[b]);
    }

    ScoreNote writeNote(const Note& n, bool tied, bool last, double startSec, double endSec, double shiftSec) const
    {
        constexpr auto kSustained = Technique::vibrato | Technique::palmMute | Technique::tremoloPicking
            | Technique::harmonic | Technique::pinchHarmonic;
        constexpr auto kAtTheEnd = Technique::linkNext | Technique::slide | Technique::unpitchedSlide;

        ScoreNote written;
        written.stringIndex = n.stringIndex;
        written.fret = n.fret;
        written.tied = tied;
        written.techniques = n.techniques & ~(Technique::chord | Technique::bend);
        if (tied)
            written.techniques &= kSustained | kAtTheEnd;
        if (!last)
            written.techniques &= ~kAtTheEnd;

        if (hasTechnique(n.techniques, Technique::pinchHarmonic))
            written.harmonic = HarmonicType::pinch;
        else if (hasTechnique(n.techniques, Technique::harmonic))
            written.harmonic = HarmonicType::natural;
        if (hasTechnique(n.techniques, Technique::tremoloPicking))
            written.tremoloPickingDenominator = 32;
        if (last && n.slideTo >= 0 && n.slideTo != n.fret)
        {
            written.slide = slideOf(n);
            if (written.slide == SlideType::outUp || written.slide == SlideType::outDown)
                written.slideOutFret = n.slideTo;
        }
        if (n.chordId < 0 || source_.chordTemplates.size() <= static_cast<std::size_t>(n.chordId)
            || source_.chordTemplates[static_cast<std::size_t>(n.chordId)].name.empty())
            written.leftHandFinger = n.leftHandFinger; // named chords carry their own fingering

        written.bend = bendBetween(n, startSec - shiftSec, endSec - shiftSec);
        if (!written.bend.empty())
            written.techniques |= Technique::bend;
        return written;
    }

    SlideType slideOf(const Note& n) const
    {
        if (n.slideUnpitchTo < 0)
        {
            const auto next = std::find_if(source_.notes.begin() + (&n - source_.notes.data()) + 1, source_.notes.end(),
                                           [&](const Note& other) { return other.stringIndex == n.stringIndex; });
            if (next != source_.notes.end() && next->fret == n.slideTo
                && next->timeSec - n.timeSec - n.durationSec < kSlideReachSec)
                return hasTechnique(n.techniques, Technique::linkNext) ? SlideType::legato : SlideType::shift;
        }
        return n.slideTo > n.fret ? SlideType::outUp : SlideType::outDown;
    }

    static float bendAt(const Note& n, double timeSec)
    {
        const auto after = std::find_if(n.bends.begin(), n.bends.end(), [&](const BendPoint& p) { return p.timeSec > timeSec + kSameMomentSec; });
        if (after == n.bends.end())
            return n.bends.back().step;
        // A curve that starts late rises from the unbent note, or was bent before the pick.
        if (after == n.bends.begin())
            return after->timeSec - n.timeSec < 0.01 ? after->step : 0.0f;
        const auto& before = *(after - 1);
        const auto part = (timeSec - before.timeSec) / (after->timeSec - before.timeSec);
        return before.step + (after->step - before.step) * static_cast<float>(part);
    }

    // The part of the bend curve that falls in one written note.
    static std::vector<CurvePoint> bendBetween(const Note& n, double startSec, double endSec)
    {
        std::vector<CurvePoint> curve;
        if (n.maxBend <= 0.0f)
            return curve;
        if (n.bends.empty())
            return { { 0.0f, 0.0f }, { 0.5f, n.maxBend }, { 1.0f, n.maxBend } };

        const auto length = std::max(1.0e-6, endSec - startSec);
        curve.push_back({ 0.0f, bendAt(n, startSec) });
        for (const auto& point : n.bends)
            if (point.timeSec > startSec && point.timeSec < endSec)
                curve.push_back({ static_cast<float>((point.timeSec - startSec) / length), point.step });
        curve.push_back({ 1.0f, bendAt(n, endSec) });
        const auto flat = std::all_of(curve.begin(), curve.end(), [](const CurvePoint& p) { return p.semitones == 0.0f; });
        return flat ? std::vector<CurvePoint> {} : curve;
    }

    GraceNote writeGrace(std::size_t index, const Note& main) const
    {
        const auto& n = note(index);
        GraceNote grace;
        grace.fret = n.fret;
        grace.onBeat = rhythm_.placements[index].onBeat;
        grace.dead = hasTechnique(n.techniques, Technique::mute);
        if (n.slideTo >= 0 && n.slideTo == main.fret)
            grace.slide = hasTechnique(n.techniques, Technique::linkNext) ? SlideType::legato : SlideType::shift;
        grace.hammer = hasTechnique(main.techniques, Technique::hammerOn) || hasTechnique(main.techniques, Technique::pullOff);
        return grace;
    }

    // Takes the notes' own accents back out and rounds to a written dynamic.
    int dynamicOf(const std::vector<std::size_t>& indices) const
    {
        auto loudest = 1;
        for (const auto index : indices)
            loudest = std::max(loudest, note(index).velocity + kDefaultDynamic - velocityFor(kDefaultDynamic, note(index).techniques));
        const auto steps = std::clamp(static_cast<int>(std::lround((loudest - 15) / static_cast<double>(kDynamicStep))), 0, 7);
        return 15 + steps * kDynamicStep;
    }

    void findArpeggioStarts()
    {
        for (const auto& span : source_.chordSpans)
        {
            if (!span.arpeggio)
                continue;
            const auto first = std::lower_bound(source_.notes.begin(), source_.notes.end(), span.startSec - 0.001,
                                                [](const Note& n, double t) { return n.timeSec < t; });
            if (first != source_.notes.end() && first->timeSec < span.endSec)
                arpeggios_[static_cast<std::size_t>(first - source_.notes.begin())] = span.chordId;
        }
    }

    // Written when the chord changes, like a player would.
    std::optional<ScoreChord> chordSymbol(const std::vector<std::size_t>& indices)
    {
        auto id = -1;
        for (const auto index : indices)
        {
            id = std::max(id, note(index).chordId);
            if (const auto found = arpeggios_.find(index); found != arpeggios_.end())
                id = found->second;
        }
        if (id < 0 || static_cast<std::size_t>(id) >= source_.chordTemplates.size())
            return std::nullopt;

        const auto& shape = source_.chordTemplates[static_cast<std::size_t>(id)];
        if (id == shownChord_ || shape.name.empty())
            return std::nullopt;
        shownChord_ = id;

        ScoreChord chord;
        chord.name = shape.name;
        chord.frets = shape.frets;
        chord.fingers = shape.fingers;
        auto low = 0, high = 0;
        for (const auto fret : shape.frets)
            if (fret > 0)
            {
                low = low == 0 ? fret : std::min(low, fret);
                high = std::max(high, fret);
            }
        chord.baseFret = high > 4 ? std::max(1, low) : 1;
        return chord;
    }

    const Track& source_;
    const std::vector<Bar>& bars_;
    QuantisedRhythm rhythm_;
    std::map<std::size_t, int> arpeggios_; // first note of an arpeggiated shape, and the shape
    int shownChord_ = -1;
    ScoreTrack track_;
};

// Pins every bar, and each beat that does not fall evenly inside its bar.
void addSyncPoints(Score& score, const std::vector<Bar>& bars)
{
    for (std::size_t m = 0; m < bars.size(); ++m)
    {
        const auto& times = bars[m].beatTimes;
        const auto length = times.back() - times.front();
        const auto lastBar = m + 1 == bars.size();
        auto uneven = lastBar;
        for (std::size_t beat = 0; beat + 1 < times.size(); ++beat)
            uneven |= std::abs(times.front() + length * static_cast<double>(beat) / bars[m].numerator - times[beat]) > kSyncToleranceSec;
        for (std::size_t beat = 0; beat + 1 < times.size() && (beat == 0 || uneven); ++beat)
            score.syncPoints.push_back({ static_cast<int>(m), times[beat], static_cast<int>(beat) * bars[m].beatTicks() });
    }
}

void addTempo(Score& score, const std::vector<Bar>& bars, const Song& song)
{
    auto firstNote = bars.back().beatTimes.front();
    for (const auto& track : song.tracks)
        if (!track.notes.empty())
            firstNote = std::min(firstNote, track.notes.front().timeSec);

    // Beats before the music starts are often placed carelessly; they should not set the opening tempo.
    std::size_t first = 0;
    while (first + 1 < bars.size() && bars[first].beatTimes.back() <= firstNote)
        ++first;

    std::vector<double> quarters, times;
    for (auto m = first; m < bars.size(); ++m)
    {
        quarters.push_back(static_cast<double>(bars[m].startTick) / kTicksPerQuarter);
        times.push_back(bars[m].beatTimes.front());
    }
    quarters.push_back(static_cast<double>(bars.back().endTick()) / kTicksPerQuarter);
    times.push_back(bars.back().beatTimes.back());

    for (const auto& step : fitTempo(quarters, times, kTempoToleranceSec))
    {
        if (step.index == 0)
            score.initialTempoBpm = step.bpm;
        else
            score.measures[first + step.index].tempoBpm = step.bpm;
    }
}

void addLabels(Score& score, const std::vector<Bar>& bars, const std::vector<Section>& sections)
{
    for (const auto& section : sections)
    {
        // Sections start on a bar, give or take a late or early edge.
        const auto nearest = std::min_element(bars.begin(), bars.end(), [&](const Bar& a, const Bar& b)
        {
            return std::abs(a.beatTimes.front() - section.startSec) < std::abs(b.beatTimes.front() - section.startSec);
        });
        auto& label = score.measures[static_cast<std::size_t>(nearest - bars.begin())].label;
        label += (label.empty() ? "" : " / ") + section.name;
    }
}

} // namespace

NotatedSong notateSong(const Song& song)
{
    if (song.beats.empty())
    {
        auto withBeats = song;
        withBeats.rebuildBeatsFromTempoMap();
        return notateSong(withBeats);
    }

    NotatedSong result;
    auto& score = result.score;
    score.title = song.title;
    score.artist = song.artist;
    score.album = song.album;
    score.backingAudioPath = song.backingAudioPath;

    const auto bars = barsOf(song);
    for (const auto& bar : bars)
    {
        MeasureHeader header;
        header.numerator = bar.numerator;
        header.denominator = bar.denominator;
        score.measures.push_back(std::move(header));
    }
    addTempo(score, bars, song);
    addSyncPoints(score, bars);
    addLabels(score, bars, song.sections);
    for (const auto& track : song.tracks)
        score.tracks.push_back(TrackNotator(track, bars).run());

    result.timeline = ScoreClock(score).timeline();
    return result;
}

} // namespace toanjam

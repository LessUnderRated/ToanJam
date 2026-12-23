#include "ingest/SngToSong.h"

#include "score/Dynamics.h"
#include "score/TempoFit.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace toanjam::ingest
{

namespace
{

constexpr double kStruckNoteSec = 0.08;    // notes without a sustain still need some length
constexpr float kBoundarySlackSec = 0.0005f; // times are stored as rounded milliseconds
constexpr double kSameNoteSec = 0.025;        // closer repeats on one string are charting slips
constexpr double kBeatToleranceSec = 0.002;

// The file counts beats per bar but not their note value. Long bars of very short beats are eighths.
int guessDenominator(int beats, double beatSec)
{
    return (beats == 3 || beats >= 5) && beatSec < 0.3 ? 8 : 4;
}

std::string readableSectionName(const std::string& name)
{
    static const std::map<std::string, std::string> names {
        { "ambient", "Ambient" },         { "breakdown", "Breakdown" },   { "bridge", "Bridge" },
        { "buildup", "Build Up" },        { "chorus", "Chorus" },         { "fadein", "Fade In" },
        { "fadeout", "Fade Out" },        { "harmonics", "Harmonics" },   { "head", "Head" },
        { "hook", "Hook" },               { "interlude", "Interlude" },   { "intro", "Intro" },
        { "melody", "Melody" },           { "modbridge", "Mod Bridge" },  { "modchorus", "Mod Chorus" },
        { "modverse", "Mod Verse" },      { "noguitar", "No Guitar" },    { "octave", "Octaves" },
        { "octaves", "Octaves" },         { "outro", "Outro" },           { "postbrdg", "Post-Bridge" },
        { "postchorus", "Post-Chorus" },  { "postvs", "Post-Verse" },     { "prebrdg", "Pre-Bridge" },
        { "prechorus", "Pre-Chorus" },    { "preverse", "Pre-Verse" },    { "riff", "Riff" },
        { "rifff", "Riff" },              { "silence", "Silence" },       { "solo", "Solo" },
        { "tapping", "Tapping" },         { "transition", "Transition" }, { "vamp", "Vamp" },
        { "variation", "Variation" },     { "verse", "Verse" },
    };

    const auto trimmed = juce::String::fromUTF8(name.c_str()).trim();
    if (const auto known = names.find(trimmed.toLowerCase().toStdString()); known != names.end())
        return known->second;
    return (trimmed.substring(0, 1).toUpperCase() + trimmed.substring(1)).toStdString();
}

std::vector<Section> readSections(const RsSng& sng)
{
    std::vector<Section> sections;
    std::map<std::string, int> total;
    for (const auto& source : sng.sections)
    {
        if (!sections.empty())
            sections.back().endSec = source.startSec;
        sections.push_back({ source.startSec, std::max(source.startSec, source.endSec), readableSectionName(source.name) });
        ++total[sections.back().name];
    }

    std::map<std::string, int> seen;
    for (auto& section : sections)
        if (const auto name = section.name; total[name] > 1)
            section.name += " " + std::to_string(++seen[name]);
    return sections;
}

// Rocksmith splits a song into phrases and stores each at several difficulties. Every
// moment belongs to exactly one phrase, and so to one level: that phrase's hardest.
class FullDifficulty
{
public:
    explicit FullDifficulty(const RsSng& sng)
    {
        if (sng.levels.empty())
            return;

        for (const auto& iteration : sng.phraseIterations)
        {
            const auto phrase = static_cast<std::size_t>(iteration.phraseId);
            const auto known = iteration.phraseId >= 0 && phrase < sng.phrases.size();
            spans_.push_back({ iteration.startSec, levelFor(sng, known ? sng.phrases[phrase].maxDifficulty : 0) });
        }
        if (spans_.empty())
            spans_.push_back({ 0.0f, levelFor(sng, std::numeric_limits<int>::max()) });
        spans_.front().start = -std::numeric_limits<float>::infinity();
    }

    template <typename Visit>
    void forEachNote(Visit visit) const
    {
        forEach(&RsLevel::notes, visit, [this](const RsNote& note)
        {
            const auto stored = static_cast<std::size_t>(note.phraseIteration);
            return note.phraseIteration >= 0 && stored < spans_.size() ? stored : spanAt(note.timeSec);
        });
    }

    template <typename Visit>
    void forEachHandShape(Visit visit) const
    {
        forEach(&RsLevel::handShapes, visit, [this](const RsHandShape& shape) { return spanAt(shape.startSec); });
    }

    // Calls visit(anchor, start, end) for the part of each anchor inside its phrases.
    template <typename Visit>
    void forEachAnchor(Visit visit) const
    {
        for (std::size_t i = 0; i < spans_.size(); ++i)
        {
            const auto spanEnd = i + 1 < spans_.size() ? spans_[i + 1].start : std::numeric_limits<float>::infinity();
            for (const auto& anchor : spans_[i].level->anchors)
                if (const auto start = std::max(anchor.startSec, spans_[i].start), end = std::min(anchor.endSec, spanEnd);
                    end - start > kBoundarySlackSec)
                    visit(anchor, start, end);
        }
    }

private:
    template <typename Items, typename Visit, typename SpanOf>
    void forEach(Items items, Visit visit, SpanOf spanOf) const
    {
        for (std::size_t i = 0; i < spans_.size(); ++i)
            for (const auto& item : spans_[i].level->*items)
                if (spanOf(item) == i)
                    visit(item);
    }

    struct Span
    {
        float start = 0.0f;
        const RsLevel* level = nullptr;
    };

    static const RsLevel* levelFor(const RsSng& sng, int difficulty)
    {
        const RsLevel* best = nullptr;
        for (const auto& level : sng.levels)
            if (level.difficulty <= difficulty && (best == nullptr || level.difficulty > best->difficulty))
                best = &level;
        return best != nullptr ? best : &sng.levels.front();
    }

    std::size_t spanAt(float time) const
    {
        const auto after = std::upper_bound(spans_.begin(), spans_.end(), time + kBoundarySlackSec,
                                            [](float t, const Span& span) { return t < span.start; });
        return after == spans_.begin() ? 0 : static_cast<std::size_t>(after - spans_.begin()) - 1;
    }

    std::vector<Span> spans_;
};

std::uint32_t techniquesFrom(std::uint32_t mask)
{
    static constexpr std::pair<std::uint32_t, Technique> table[] {
        { RsMask::hammerOn, Technique::hammerOn },
        { RsMask::pullOff, Technique::pullOff },
        { RsMask::palmMute, Technique::palmMute },
        { RsMask::harmonic, Technique::harmonic },
        { RsMask::pinchHarmonic, Technique::harmonic },
        { RsMask::pinchHarmonic, Technique::pinchHarmonic },
        { RsMask::vibrato, Technique::vibrato },
        { RsMask::tap, Technique::tap },
        { RsMask::mute, Technique::mute },
        { RsMask::chordFretHandMute, Technique::mute },
        { RsMask::accent, Technique::accent },
        { RsMask::tremolo, Technique::tremoloPicking },
        { RsMask::slap, Technique::slap },
        { RsMask::pluck, Technique::pop },
        { RsMask::parent, Technique::linkNext },
        { RsMask::child, Technique::legato },
    };

    std::uint32_t techniques = 0;
    for (const auto& [bit, technique] : table)
        if ((mask & bit) != 0)
            techniques |= technique;
    return techniques;
}

class TrackBuilder
{
public:
    TrackBuilder(const RsSng& sng, const ArrangementInfo& info) : sng_(sng), full_(sng)
    {
        track_.name = info.trackName;
        track_.role = info.role;
        track_.midiProgram = info.midiProgram;
        tonePrograms_ = info.tonePrograms;
        track_.capo = sng.capo;
        fretOffset_ = capoCountsFromNut() ? sng.capo : 0;
        setTuning(info);
    }

    Track build()
    {
        addChordTemplates();
        addChordSpans();
        addHandPositions();
        full_.forEachNote([this](const RsNote& n)
        {
            if (n.chordId >= 0 && static_cast<std::size_t>(n.chordId) < sng_.chords.size())
                addChord(n);
            else if (n.stringIndex >= 0 && n.stringIndex < stringCount() && n.fret >= 0)
                addSingle(n);
        });
        finishNotes();
        chooseInstrument();
        return std::move(track_);
    }

private:
    int stringCount() const { return static_cast<int>(track_.tuningMidi.size()); }

    // Charts write frets behind the capo as they are on the neck, and tab counts them from the
    // capo. A fretted note below the capo shows that the author already counted from it.
    bool capoCountsFromNut() const
    {
        const auto behindCapo = [this](int fret) { return fret > 0 && fret <= sng_.capo; };
        for (const auto& level : sng_.levels)
            for (const auto& note : level.notes)
            {
                if (note.chordId < 0 && behindCapo(note.fret))
                    return false;
                if (note.chordId >= 0 && static_cast<std::size_t>(note.chordId) < sng_.chords.size())
                    for (const auto fret : sng_.chords[static_cast<std::size_t>(note.chordId)].frets)
                        if (behindCapo(fret))
                            return false;
            }
        return true;
    }

    // -1 stays "none" and 0 stays the open string.
    int fromCapo(int fret) const { return fret > 0 ? std::max(0, fret - fretOffset_) : fret; }

    void setTuning(const ArrangementInfo& info)
    {
        static constexpr int kGuitar[] { 40, 45, 50, 55, 59, 64 };
        static constexpr int kBass[] { 28, 33, 38, 43, 47, 52 };

        auto strings = kRsStrings;
        if (info.role == TrackRole::bass)
        {
            strings = 4; // more only if the part really uses them
            for (const auto& level : sng_.levels)
                for (const auto& note : level.notes)
                    strings = std::max(strings, note.stringIndex + 1);
            strings = std::min(strings, kRsStrings);
        }
        for (int i = 0; i < strings; ++i)
        {
            const auto index = static_cast<std::size_t>(i);
            track_.tuningMidi.push_back((info.tunedAsBass ? kBass : kGuitar)[i] + info.pitchShift
                                        + (index < sng_.tuning.size() ? sng_.tuning[index] : 0));
        }
    }

    void addChordTemplates()
    {
        for (const auto& source : sng_.chords)
        {
            ChordTemplate chord;
            chord.name = juce::String::fromUTF8(source.name.c_str()).trim().toStdString();
            for (int i = 0; i < stringCount(); ++i)
            {
                chord.frets.push_back(fromCapo(source.frets[static_cast<std::size_t>(i)]));
                chord.fingers.push_back(source.fingers[static_cast<std::size_t>(i)]);
            }
            track_.chordTemplates.push_back(std::move(chord));
        }
    }

    void addChordSpans()
    {
        full_.forEachHandShape([this](const RsHandShape& s)
        {
            if (s.chordId >= 0 && static_cast<std::size_t>(s.chordId) < sng_.chords.size() && s.endSec > s.startSec)
                track_.chordSpans.push_back({ s.startSec, s.endSec, s.chordId, s.arpeggio });
        });
        std::stable_sort(track_.chordSpans.begin(), track_.chordSpans.end(),
                         [](const ChordSpan& a, const ChordSpan& b) { return a.startSec < b.startSec; });
    }

    void addHandPositions()
    {
        full_.forEachAnchor([this](const RsAnchor& anchor, float start, float end)
        {
            HandPosition position { start, end, std::max(1, fromCapo(anchor.fret)), std::clamp(anchor.width, 1, 24) };
            auto& all = track_.handPositions;
            if (!all.empty() && all.back().fret == position.fret && all.back().width == position.width)
                all.back().endSec = position.endSec;
            else
                all.push_back(position);
        });
    }

    void addSingle(const RsNote& source)
    {
        auto note = makeNote(source, source.stringIndex, source.fret, source.mask, source.slideTo,
                             source.slideUnpitchTo, source.vibrato, source.bends);
        note.leftHandFinger = source.leftHand >= 0 ? source.leftHand : fingerFromShape(note);
        track_.notes.push_back(std::move(note));
    }

    void addChord(const RsNote& source)
    {
        // Chord-wide marks that the strings' own data does not repeat.
        constexpr auto kWholeChord = RsMask::accent | RsMask::palmMute | RsMask::chordFretHandMute;
        const auto& chord = sng_.chords[static_cast<std::size_t>(source.chordId)];
        const auto* strings = source.chordNotesId >= 0 && static_cast<std::size_t>(source.chordNotesId) < sng_.chordNotes.size()
            ? &sng_.chordNotes[static_cast<std::size_t>(source.chordNotesId)]
            : nullptr;

        for (int i = 0; i < stringCount(); ++i)
        {
            const auto s = static_cast<std::size_t>(i);
            if (chord.frets[s] < 0)
                continue;

            auto note = strings != nullptr
                ? makeNote(source, i, chord.frets[s], strings->masks[s] | (source.mask & kWholeChord), strings->slideTo[s],
                           strings->slideUnpitchTo[s], strings->vibrato[s], strings->bends[s])
                : makeNote(source, i, chord.frets[s], source.mask, -1, -1, 0, {});
            note.techniques |= Technique::chord;
            note.chordId = source.chordId;
            note.leftHandFinger = chord.fingers[s];
            track_.notes.push_back(std::move(note));
        }
    }

    Note makeNote(const RsNote& source, int stringIndex, int fret, std::uint32_t mask, int slideTo, int slideUnpitchTo,
                  int vibrato, const std::vector<RsBendPoint>& bends) const
    {
        Note note;
        note.timeSec = source.timeSec;
        note.durationSec = std::max(kStruckNoteSec, static_cast<double>(source.sustainSec));
        note.stringIndex = stringIndex;
        note.fret = fromCapo(fret);
        note.techniques = techniquesFrom(mask);
        note.velocity = velocityFor(kDefaultDynamic, note.techniques);
        if (vibrato > 0)
            note.techniques |= Technique::vibrato;

        if (slideTo >= 0)
        {
            note.slideTo = fromCapo(slideTo);
            note.techniques |= Technique::slide;
        }
        else if (slideUnpitchTo >= 0)
        {
            note.slideUnpitchTo = fromCapo(slideUnpitchTo);
            note.slideTo = note.slideUnpitchTo;
            note.techniques |= Technique::slide | Technique::unpitchedSlide;
        }

        note.maxBend = source.chordId < 0 ? source.maxBend : 0.0f;
        for (const auto& point : bends)
        {
            note.bends.push_back({ point.timeSec, point.step });
            note.maxBend = std::max(note.maxBend, point.step);
        }
        if (note.maxBend > 0.0f)
            note.techniques |= Technique::bend;
        return note;
    }

    int fingerFromShape(const Note& note) const
    {
        const auto after = std::upper_bound(track_.chordSpans.begin(), track_.chordSpans.end(), note.timeSec + kBoundarySlackSec,
                                            [](double t, const ChordSpan& span) { return t < span.startSec; });
        if (after == track_.chordSpans.begin() || (after - 1)->endSec <= note.timeSec)
            return -1;
        const auto& chord = track_.chordTemplates[static_cast<std::size_t>((after - 1)->chordId)];
        const auto s = static_cast<std::size_t>(note.stringIndex);
        return chord.frets[s] == note.fret ? chord.fingers[s] : -1;
    }

    void finishNotes()
    {
        auto& notes = track_.notes;
        std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b)
        {
            return a.timeSec != b.timeSec ? a.timeSec < b.timeSec : a.stringIndex < b.stringIndex;
        });

        // One string plays one note at a time: drop exact repeats and stop sustains at the next note.
        std::vector<Note> kept;
        kept.reserve(notes.size());
        std::vector<int> last(track_.tuningMidi.size(), -1);
        for (auto& note : notes)
        {
            auto& previous = last[static_cast<std::size_t>(note.stringIndex)];
            if (previous >= 0)
            {
                auto& earlier = kept[static_cast<std::size_t>(previous)];
                if (note.timeSec - earlier.timeSec < kSameNoteSec)
                    continue;
                earlier.durationSec = std::min(earlier.durationSec, note.timeSec - earlier.timeSec);
            }
            previous = static_cast<int>(kept.size());
            kept.push_back(std::move(note));
        }
        notes = std::move(kept);
    }

    // A part has one instrument but may switch tones: take the one most of its notes are played with.
    void chooseInstrument()
    {
        std::map<int, int> uses;
        auto change = sng_.toneChanges.begin();
        auto program = track_.midiProgram;
        for (const auto& note : track_.notes)
        {
            for (; change != sng_.toneChanges.end() && change->timeSec <= note.timeSec + kSameNoteSec; ++change)
                if (change->slot >= 0 && change->slot < 4 && tonePrograms_[static_cast<std::size_t>(change->slot)] >= 0)
                    program = tonePrograms_[static_cast<std::size_t>(change->slot)];
            ++uses[program];
        }
        for (const auto& [candidate, count] : uses)
            if (count > uses[track_.midiProgram])
                track_.midiProgram = candidate;
    }

    const RsSng& sng_;
    std::array<int, 4> tonePrograms_ {};
    FullDifficulty full_;
    Track track_;
    int fretOffset_ = 0;
};

} // namespace

void applyTiming(Song& song, const RsSng& sng)
{
    for (const auto& source : sng.beats)
    {
        BeatMarker beat;
        beat.timeSec = source.timeSec;
        if (!song.beats.empty())
        {
            const auto& previous = song.beats.back();
            if (beat.timeSec <= previous.timeSec)
                continue;
            beat.measureIndex = previous.measureIndex + (source.firstOfMeasure ? 1 : 0);
            beat.beatInMeasure = source.firstOfMeasure ? 0 : previous.beatInMeasure + 1;
        }
        song.beats.push_back(beat);
    }

    std::vector<double> quarters, times;
    auto quarter = 0.0;
    for (std::size_t begin = 0; begin < song.beats.size();)
    {
        auto end = begin + 1;
        while (end < song.beats.size() && song.beats[end].beatInMeasure != 0)
            ++end;

        auto numerator = static_cast<int>(end - begin);
        const auto next = std::min(end, song.beats.size() - 1);
        auto denominator = guessDenominator(numerator, (song.beats[next].timeSec - song.beats[begin].timeSec)
                                                           / static_cast<double>(std::max<std::size_t>(1, next - begin)));
        // The grid usually stops partway through the last bar.
        if (end == song.beats.size() && !song.timeSignatures.empty() && numerator < song.timeSignatures.back().numerator)
        {
            numerator = song.timeSignatures.back().numerator;
            denominator = song.timeSignatures.back().denominator;
        }
        if (song.timeSignatures.empty() || song.timeSignatures.back().numerator != numerator
            || song.timeSignatures.back().denominator != denominator)
            song.timeSignatures.push_back({ song.beats[begin].timeSec, numerator, denominator });

        for (; begin < end; ++begin)
        {
            quarters.push_back(quarter);
            times.push_back(song.beats[begin].timeSec);
            quarter += 4.0 / denominator;
        }
    }

    for (const auto& step : fitTempo(quarters, times, kBeatToleranceSec))
        song.tempoMap.push_back({ times[step.index], step.bpm });
    if (song.tempoMap.empty())
        song.tempoMap.push_back({ 0.0, 120.0 });
    if (song.timeSignatures.empty())
        song.timeSignatures.push_back({ 0.0, 4, 4 });

    song.sections = readSections(sng);
}

void fixSwappedGuitars(Song& song)
{
    constexpr auto kHigherBy = 7.0;       // semitones on average
    constexpr auto kMoreSingles = 0.35;   // of everything played
    constexpr std::size_t kEnoughNotes = 50;

    struct Character
    {
        double pitch = 0.0;
        double singles = 0.0; // share of moments with one note instead of a chord
    };
    const auto characterOf = [](const Track& track)
    {
        Character character;
        auto moments = 0, singles = 0;
        for (std::size_t i = 0; i < track.notes.size();)
        {
            auto end = i;
            for (; end < track.notes.size() && track.notes[end].timeSec - track.notes[i].timeSec < kSameNoteSec; ++end)
                character.pitch += track.tuningMidi[static_cast<std::size_t>(track.notes[end].stringIndex)] + track.notes[end].fret;
            ++moments;
            singles += end - i == 1;
            i = end;
        }
        character.pitch /= static_cast<double>(track.notes.size());
        character.singles = static_cast<double>(singles) / moments;
        return character;
    };

    Track* lead = nullptr;
    Track* rhythm = nullptr;
    for (auto& track : song.tracks)
    {
        auto** kind = track.role == TrackRole::lead ? &lead : track.role == TrackRole::rhythm ? &rhythm : nullptr;
        if (kind == nullptr)
            continue;
        if (*kind != nullptr)
            return;
        *kind = &track;
    }
    if (lead == nullptr || rhythm == nullptr || lead->notes.size() < kEnoughNotes || rhythm->notes.size() < kEnoughNotes)
        return;

    const auto filedAsLead = characterOf(*lead), filedAsRhythm = characterOf(*rhythm);
    if (filedAsRhythm.pitch - filedAsLead.pitch < kHigherBy || filedAsRhythm.singles - filedAsLead.singles < kMoreSingles)
        return;
    std::swap(*lead, *rhythm); // keeps the lead first in the list
    std::swap(lead->name, rhythm->name);
    std::swap(lead->role, rhythm->role);
}

Track makeTrack(const RsSng& sng, const ArrangementInfo& info)
{
    return TrackBuilder(sng, info).build();
}

} // namespace toanjam::ingest

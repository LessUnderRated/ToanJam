// Turns a performance into tab: snaps notes to a grid per beat, joins them into beats and
// picks a tuning and fingering.

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <map>

#include "formats/FretChooser.h"
#include "formats/Readers.h"
#include "formats/Rhythm.h"
#include "formats/ScoreTools.h"

namespace toanjam::formats
{

namespace
{
constexpr int kDrumChannel = 10;
constexpr int kBeat = kTicksPerQuarter;

struct PlayedNote
{
    int start = 0;
    int end = 0;
    int pitch = 0;
    int velocity = 0;
    std::vector<CurvePoint> wheel; // pitch wheel movement while it sounds
};

// Notes of one instrument on one MIDI track.
struct Part
{
    juce::String name;
    int program = 0;
    bool isDrums = false;
    float volume = 1.0f;
    float pan = 0.0f;
    std::vector<PlayedNote> notes;
};

struct TimedValue
{
    int tick = 0;
    double value = 0.0;
};

struct Signature
{
    int tick = 0;
    int numerator = 4;
    int denominator = 4;
};

struct Label
{
    int tick = 0;
    std::string text;
};

// Notes that start together.
struct Chord
{
    int start = 0;
    int end = 0;
    std::vector<PlayedNote> notes;
};

class ChannelState
{
public:
    int program = 0;
    double bendRange = 2.0;
    std::vector<TimedValue> wheel; // semitones
    std::map<int, std::deque<std::pair<int, int>>> held; // pitch to start and velocity

    void controller(int number, int value)
    {
        if (number == 101)
            parameter_ = value << 7 | (parameter_ & 0x7f);
        else if (number == 100)
            parameter_ = (parameter_ & 0x3f80) | value;
        else if (number == 6 && parameter_ == 0)
            bendRange = std::clamp(value, 1, 48);
    }

    std::vector<CurvePoint> wheelDuring(int start, int end) const
    {
        const auto isBefore = [](const TimedValue& point, int tick) { return point.tick < tick; };
        const auto first = std::lower_bound(wheel.begin(), wheel.end(), start + 1, isBefore);
        const auto last = std::lower_bound(first, wheel.end(), end, isBefore);
        const auto before = first == wheel.begin() ? 0.0 : (first - 1)->value;
        if (first == last && std::abs(before) < 0.2)
            return {};
        // Wheels send far more steps than a curve needs.
        constexpr std::ptrdiff_t enough = 200;
        const auto stride = std::max<std::ptrdiff_t>(1, (last - first) / enough);
        std::vector<CurvePoint> points { { 0.0f, static_cast<float>(before) } };
        for (std::ptrdiff_t i = 0; i < last - first; i += stride)
            points.push_back({ static_cast<float>(first[i].tick - start) / static_cast<float>(end - start), static_cast<float>(first[i].value) });
        points.push_back({ 1.0f, points.back().semitones });
        return points;
    }

private:
    int parameter_ = 0x3fff;
};

// Keeps the corners of a movement and rounds them to quarter tones.
std::vector<CurvePoint> simplify(const std::vector<CurvePoint>& points)
{
    std::vector<CurvePoint> result { points.front() };
    const std::function<void(std::size_t, std::size_t)> split = [&](std::size_t from, std::size_t to)
    {
        auto worst = 0.25f;
        std::size_t corner = 0;
        for (auto i = from + 1; i < to; ++i)
        {
            const auto span = std::max(1.0e-6f, points[to].position - points[from].position);
            const auto expected = points[from].semitones
                                  + (points[to].semitones - points[from].semitones) * (points[i].position - points[from].position) / span;
            if (const auto error = std::abs(points[i].semitones - expected); error > worst)
            {
                worst = error;
                corner = i;
            }
        }
        if (corner != 0 && result.size() < 64)
        {
            split(from, corner);
            result.push_back(points[corner]);
            split(corner, to);
        }
    };
    split(0, points.size() - 1);
    result.push_back(points.back());
    for (auto& point : result)
        point.semitones = std::round(point.semitones * 2.0f) / 2.0f;
    return result;
}

void applyWheel(const std::vector<CurvePoint>& wheel, ScoreNote& note)
{
    if (wheel.size() < 2)
        return;
    const auto [low, high] = std::minmax_element(wheel.begin(), wheel.end(),
                                                 [](const CurvePoint& a, const CurvePoint& b) { return a.semitones < b.semitones; });
    auto turns = 0;
    for (std::size_t i = 2; i < wheel.size(); ++i)
        if ((wheel[i].semitones - wheel[i - 1].semitones) * (wheel[i - 1].semitones - wheel[i - 2].semitones) < 0.0f)
            ++turns;
    if (high->semitones - low->semitones < 0.9f && turns >= 3)
    {
        note.techniques |= Technique::vibrato;
        return;
    }
    if (high->semitones < 0.3f && low->semitones > -0.3f)
        return;
    auto& curve = low->semitones < -0.3f ? note.tremoloBar : note.bend;
    curve = simplify(wheel);
}

class MidiReader
{
public:
    MidiReader(Bytes bytes, Warnings& warnings)
        : warnings_(warnings)
    {
        juce::MemoryInputStream stream(bytes.data(), bytes.size(), false);
        file_.readFrom(stream, false); // tracks before any damage are still usable
        if (file_.getNumTracks() == 0)
            throw FormatError("The file is damaged or incomplete");
    }

    Score read()
    {
        for (int i = 0; i < file_.getNumTracks(); ++i)
            readTrack(*file_.getTrack(i), i);
        std::erase_if(parts_, [](const Part& part) { return part.notes.empty(); });
        if (parts_.empty())
            throw FormatError("The file holds no notes");
        if (static_cast<int>(parts_.size()) > kMaxTracks)
            throw FormatError("The file is too large");

        const auto byTick = [](const auto& a, const auto& b) { return a.tick < b.tick; };
        std::stable_sort(tempos_.begin(), tempos_.end(), byTick);
        std::stable_sort(signatures_.begin(), signatures_.end(), byTick);
        std::stable_sort(keys_.begin(), keys_.end(), byTick);
        std::stable_sort(labels_.begin(), labels_.end(), byTick);
        layOutMeasures();
        for (auto& part : parts_)
            score_.tracks.push_back(notate(part));
        checkScoreSize(static_cast<std::int64_t>(score_.measures.size()), static_cast<std::int64_t>(score_.tracks.size()));
        if (movedByOctave_ > 0)
            warnings_.add(juce::String(movedByOctave_) + " notes out of reach were moved by octaves");
        return std::move(score_);
    }

private:
    int toTick(double timestamp) const
    {
        const auto format = file_.getTimeFormat();
        auto quarters = 0.0;
        if (format > 0)
        {
            quarters = timestamp / format;
        }
        else
        {
            // Clock time instead of beats; read it at 120 beats per minute.
            const auto framesPerSecond = std::max(1, -(format >> 8));
            quarters = timestamp / std::max(1, framesPerSecond * (format & 0xff)) * 2.0;
        }
        // The whole song has to fit the measures a score may have.
        if (quarters > kMaxMeasures * 4.0)
            throw FormatError("The file is damaged or far too large");
        return juce::roundToInt(quarters * kTicksPerQuarter);
    }

    Part& partFor(int trackIndex, const juce::String& name, int channel, const ChannelState& state)
    {
        const auto isDrums = channel == kDrumChannel;
        const auto key = std::make_pair(trackIndex, isDrums ? -1 : state.program);
        const auto found = partIndex_.find(key);
        if (found != partIndex_.end())
            return parts_[found->second];
        partIndex_[key] = parts_.size();
        Part part;
        part.isDrums = isDrums;
        part.program = isDrums ? 0 : state.program;
        part.name = name;
        part.volume = volumes_[static_cast<std::size_t>(channel)];
        part.pan = pans_[static_cast<std::size_t>(channel)];
        parts_.push_back(std::move(part));
        return parts_.back();
    }

    void readTrack(const juce::MidiMessageSequence& events, int trackIndex)
    {
        juce::String name;
        for (const auto* event : events)
            if (event->message.isTrackNameEvent())
            {
                name = event->message.getTextFromTextMetaEvent().trim();
                break;
            }

        auto hasNotes = false;
        const auto endNote = [&](ChannelState& state, int channel, int pitch, int tick)
        {
            const auto held = state.held.find(pitch);
            if (held == state.held.end() || held->second.empty())
                return;
            const auto [start, velocity] = held->second.front();
            held->second.pop_front();
            if (tick <= start)
                return;
            partFor(trackIndex, name, channel, state).notes.push_back({ start, tick, pitch, velocity, state.wheelDuring(start, tick) });
        };

        std::array<ChannelState, 17> channels;
        auto lastTick = 0;
        for (const auto* event : events)
        {
            const auto& message = event->message;
            const auto tick = toTick(message.getTimeStamp());
            lastTick = std::max(lastTick, tick);
            const auto channel = message.getChannel(); // 0 for meta events
            auto& state = channels[static_cast<std::size_t>(channel)];
            if (message.isNoteOn())
            {
                hasNotes = true;
                state.held[message.getNoteNumber()].push_back({ tick, message.getVelocity() });
            }
            else if (message.isNoteOff())
                endNote(state, channel, message.getNoteNumber(), tick);
            else if (message.isProgramChange())
                state.program = message.getProgramChangeNumber();
            else if (message.isPitchWheel())
                state.wheel.push_back({ tick, (message.getPitchWheelValue() - 8192) / 8192.0 * state.bendRange });
            else if (message.isController())
            {
                state.controller(message.getControllerNumber(), message.getControllerValue());
                const auto value = static_cast<float>(message.getControllerValue());
                if (message.getControllerNumber() == 7)
                    volumes_[static_cast<std::size_t>(channel)] = value / 127.0f;
                else if (message.getControllerNumber() == 10)
                    pans_[static_cast<std::size_t>(channel)] = std::clamp((value - 64.0f) / 63.0f, -1.0f, 1.0f);
            }
            else if (message.isTempoMetaEvent())
                tempos_.push_back({ tick, 60.0 / std::max(1.0e-4, message.getTempoSecondsPerQuarterNote()) });
            else if (message.isTimeSignatureMetaEvent())
            {
                Signature signature { tick };
                message.getTimeSignatureInfo(signature.numerator, signature.denominator);
                signatures_.push_back(signature);
            }
            else if (message.isKeySignatureMetaEvent())
                keys_.push_back({ tick, message.getKeySignatureNumberOfSharpsOrFlats() + (message.isKeySignatureMajorKey() ? 0.0 : 0.5) });
            else if (message.isMetaEvent() && message.getMetaEventType() == 6)
                labels_.push_back({ tick, message.getTextFromTextMetaEvent().trim().toStdString() });
            else if (message.isMetaEvent() && message.getMetaEventType() == 5)
                warnings_.lost("lyrics");
        }
        for (std::size_t channel = 1; channel < channels.size(); ++channel)
            for (const auto& [pitch, starts] : channels[channel].held)
                while (!starts.empty())
                    endNote(channels[channel], static_cast<int>(channel), pitch, lastTick);
        if (trackIndex == 0 && !hasNotes)
            score_.title = name.toStdString();
    }

    void layOutMeasures()
    {
        // Follows the tempo map; ticks have to be asked for in ascending order.
        auto secondsAt = [&, next = std::size_t { 0 }, seconds = 0.0, from = 0, bpm = 120.0](int tick) mutable
        {
            for (; next < tempos_.size() && tempos_[next].tick < tick; ++next)
            {
                seconds += (tempos_[next].tick - from) * 60.0 / (bpm * kTicksPerQuarter);
                from = tempos_[next].tick;
                bpm = tempos_[next].value;
            }
            return seconds + (tick - from) * 60.0 / (bpm * kTicksPerQuarter);
        };
        auto now = 0.0;

        auto end = 1;
        for (const auto& part : parts_)
            for (const auto& note : part.notes)
                end = std::max(end, note.start + 1);

        std::vector<double> tempos;
        std::size_t signature = 0;
        std::size_t key = 0;
        MeasureHeader header;
        for (auto tick = 0; tick < end;)
        {
            if (score_.measures.size() >= static_cast<std::size_t>(kMaxMeasures))
                throw FormatError("The file is damaged or far too large");
            for (; signature < signatures_.size() && signatures_[signature].tick <= tick + kBeat / 16; ++signature)
                setTimeSignature(header, signatures_[signature].numerator, signatures_[signature].denominator);
            for (; key < keys_.size() && keys_[key].tick <= tick + kBeat / 2; ++key)
            {
                header.keySignature = juce::roundToInt(std::floor(keys_[key].value));
                header.minorKey = keys_[key].value != std::floor(keys_[key].value);
            }

            auto measure = header;
            const auto unit = kBeat * 4 / header.denominator;
            // A new time signature starts a measure, so the one before it may be cut short.
            if (signature < signatures_.size())
                if (const auto length = signatures_[signature].tick - tick; length < header.ticks() && length >= unit)
                    measure.numerator = juce::roundToInt(static_cast<double>(length) / unit);

            starts_.push_back(tick);
            const auto quarters = static_cast<double>(measure.ticks()) / kTicksPerQuarter;
            tick += measure.ticks();
            const auto barEnd = secondsAt(tick);
            tempos.push_back(std::round(quarters * 6000.0 / (barEnd - now)) / 100.0);
            now = barEnd;
            score_.measures.push_back(std::move(measure));
        }
        // The average over each measure keeps every bar line where the performance has it.
        for (std::size_t i = 0; i < tempos.size(); ++i)
            setTempo(score_, static_cast<int>(i), tempos[i]);
        for (const auto& label : labels_)
        {
            const auto after = std::upper_bound(starts_.begin(), starts_.end(), label.tick + kBeat / 2);
            auto& text = score_.measures[static_cast<std::size_t>(std::max<std::ptrdiff_t>(0, after - starts_.begin() - 1))].label;
            if (text.empty())
                text = label.text;
        }
    }

    std::size_t measureAt(int tick) const
    {
        return static_cast<std::size_t>(std::upper_bound(starts_.begin(), starts_.end(), tick) - starts_.begin() - 1);
    }

    int beatStart(int tick) const
    {
        const auto start = starts_[measureAt(tick)];
        return start + (tick - start) / kBeat * kBeat;
    }

    // Chooses the grid for every beat with a note in it, coarse ones first.
    std::map<int, int> chooseGrids(const std::vector<PlayedNote>& notes) const
    {
        std::map<int, std::vector<int>> onsets;
        for (const auto& note : notes)
        {
            const auto beat = beatStart(note.start);
            onsets[beat].push_back(note.start - beat);
        }
        std::map<int, int> grids;
        for (const auto& [beat, offsets] : onsets)
        {
            constexpr std::array<std::pair<int, double>, 6> candidates { {
                { kBeat / 4, 0.0 }, { kBeat / 3, 8.0 }, { kBeat / 8, 16.0 }, { kBeat / 6, 18.0 }, { kBeat / 16, 40.0 }, { kBeat / 12, 40.0 } } };
            auto best = 1.0e9;
            for (const auto& [grid, penalty] : candidates)
            {
                auto error = 0.0;
                for (const auto offset : offsets)
                    error += std::abs(offset - juce::roundToInt(static_cast<double>(offset) / grid) * grid);
                if (const auto cost = error / static_cast<double>(offsets.size()) + penalty; cost < best)
                {
                    best = cost;
                    grids[beat] = grid;
                }
            }
        }
        return grids;
    }

    int snap(int tick, const std::map<int, int>& grids) const
    {
        const auto beat = beatStart(tick);
        const auto found = grids.find(beat);
        const auto grid = found == grids.end() ? kBeat / 4 : found->second;
        return beat + juce::roundToInt(static_cast<double>(tick - beat) / grid) * grid;
    }

    std::vector<Chord> makeChords(const Part& part) const
    {
        const auto grids = chooseGrids(part.notes);
        std::map<int, Chord> byStart;
        for (const auto& note : part.notes)
        {
            const auto start = snap(note.start, grids);
            auto& chord = byStart[start];
            chord.start = start;
            const auto isDuplicate = std::any_of(chord.notes.begin(), chord.notes.end(),
                                                 [&](const PlayedNote& other) { return other.pitch == note.pitch; });
            if (!isDuplicate)
                chord.notes.push_back(note);
        }

        std::vector<Chord> chords;
        for (auto& [start, chord] : byStart)
            chords.push_back(std::move(chord));
        const auto songEnd = starts_.back() + score_.measures.back().ticks();
        std::erase_if(chords, [=](const Chord& chord) { return chord.start >= songEnd; });
        for (std::size_t i = 0; i < chords.size(); ++i)
        {
            auto& chord = chords[i];
            const auto next = i + 1 < chords.size() ? chords[i + 1].start : songEnd;
            auto lastEnd = 0;
            for (const auto& note : chord.notes)
                lastEnd = std::max(lastEnd, note.end);
            chord.end = std::min(snap(std::min(lastEnd, songEnd - 1), grids), next);
            if (part.isDrums)
                chord.end = beatStart(chord.start) + kBeat;
            // Short silences before the next note are touch, not rhythm.
            const auto gap = next - chord.end;
            if (chord.end <= chord.start || gap <= kBeat / 4 || gap * 3 < next - chord.start || chord.end > next)
                chord.end = next;
        }
        return chords;
    }

    ScoreTrack notate(Part& part)
    {
        std::stable_sort(part.notes.begin(), part.notes.end(), [](const PlayedNote& a, const PlayedNote& b) { return a.start < b.start; });
        const auto chords = makeChords(part);

        ScoreTrack track;
        track.name = (part.name.isNotEmpty() ? part.name
                      : part.isDrums         ? juce::String("Drums")
                                             : juce::String(juce::MidiMessage::getGMInstrumentName(part.program))).toStdString();
        track.midiProgram = part.program;
        track.percussion = part.isDrums;
        track.volume = part.volume;
        track.pan = part.pan;
        const auto beats = part.isDrums ? drumBeats(chords, track) : tabBeats(chords, track);
        track.role = guessRole(track);

        const auto clef = part.isDrums ? Clef::percussion : track.tuningMidi.back() < 55 ? Clef::bass : Clef::treble;
        track.measures.resize(score_.measures.size());
        for (auto& measure : track.measures)
            measure.clef = clef;
        for (std::size_t i = 0; i < chords.size(); ++i)
            writeBeat(track, beats[i], chords[i].start, chords[i].end);
        for (std::size_t m = 0; m < track.measures.size(); ++m)
            if (auto& voice = track.measures[m].voices[0]; !voice.beats.empty())
                appendRests(voice, voiceTicks(voice), score_.measures[m].ticks() - voiceTicks(voice));
        if (part.isDrums)
            makePercussion(track);
        return track;
    }

    static std::vector<Beat> drumBeats(const std::vector<Chord>& chords, ScoreTrack& track)
    {
        track.tuningMidi.clear();
        std::vector<Beat> beats;
        for (const auto& chord : chords)
        {
            Beat beat;
            beat.velocity = chord.notes.front().velocity;
            for (const auto& played : chord.notes)
            {
                ScoreNote note;
                note.stringIndex = -1; // until makePercussion
                note.fret = played.pitch;
                beat.notes.push_back(std::move(note));
            }
            beats.push_back(std::move(beat));
        }
        return beats;
    }

    std::vector<Beat> tabBeats(const std::vector<Chord>& chords, ScoreTrack& track)
    {
        auto lowest = 127;
        auto highest = 0;
        for (const auto& chord : chords)
            for (const auto& note : chord.notes)
            {
                lowest = std::min(lowest, note.pitch);
                highest = std::max(highest, note.pitch);
            }
        const auto isBass = guessRole(track) == TrackRole::bass;
        track.tuningMidi = chooseTuning(isBass, lowest, highest);

        std::vector<std::vector<int>> pitches;
        for (const auto& chord : chords)
        {
            auto& group = pitches.emplace_back();
            for (const auto& note : chord.notes)
            {
                auto pitch = note.pitch;
                while (pitch < track.tuningMidi.front())
                    pitch += 12;
                while (pitch > track.tuningMidi.back() + 24)
                    pitch -= 12;
                if (pitch != note.pitch)
                    ++movedByOctave_;
                group.push_back(pitch);
            }
        }

        const auto fingerings = chooseFingerings(pitches, track.tuningMidi);
        std::vector<Beat> beats;
        for (std::size_t i = 0; i < chords.size(); ++i)
        {
            const auto& chord = chords[i];
            Beat beat;
            beat.velocity = chord.notes.front().velocity;
            for (std::size_t n = 0; n < chord.notes.size(); ++n)
            {
                if (fingerings[i][n].stringIndex < 0)
                {
                    warnings_.lost("notes in chords too large for the instrument");
                    continue;
                }
                ScoreNote note;
                note.stringIndex = fingerings[i][n].stringIndex;
                note.fret = fingerings[i][n].fret;
                applyWheel(chord.notes[n].wheel, note);
                if (chord.notes[n].end >= chord.end + kBeat / 4)
                    note.techniques |= Technique::letRing;
                flagDetails(note);
                beat.notes.push_back(std::move(note));
            }
            beats.push_back(std::move(beat));
        }
        return beats;
    }

    // Writes a beat as one or more tied symbols, across bar lines where needed.
    void writeBeat(ScoreTrack& track, const Beat& beat, int start, int end) const
    {
        const auto length = static_cast<float>(end - start);
        auto done = 0;
        for (auto from = start; from < end;)
        {
            const auto m = measureAt(from);
            const auto to = std::min(end, starts_[m] + score_.measures[m].ticks());
            const auto offset = from - starts_[m];
            auto& voice = track.measures[m].voices[0];
            appendRests(voice, voiceTicks(voice), offset - voiceTicks(voice));
            for (const auto& duration : durationsFor(offset, to - from))
            {
                const auto next = done + duration.ticks();
                voice.beats.push_back(partOf(beat, duration, static_cast<float>(done) / length, static_cast<float>(next) / length));
                done = next;
            }
            from = to;
        }
    }

    static Beat partOf(const Beat& beat, const Duration& duration, float from, float to)
    {
        auto part = beat;
        part.duration = duration;
        for (auto& note : part.notes)
        {
            note.bend = sliceCurve(note.bend, from, to);
            note.tremoloBar = sliceCurve(note.tremoloBar, from, to);
            if (from > 0.0f)
            {
                note.tied = true;
                note.techniques &= static_cast<std::uint32_t>(Technique::letRing);
            }
            note.techniques &= ~(Technique::bend | Technique::tremoloBar);
            flagDetails(note);
        }
        return part;
    }

    Warnings& warnings_;
    juce::MidiFile file_;
    std::vector<Part> parts_;
    std::map<std::pair<int, int>, std::size_t> partIndex_; // by MIDI track and program
    std::array<float, 17> volumes_ = [] { std::array<float, 17> all; all.fill(100.0f / 127.0f); return all; }();
    std::array<float, 17> pans_ {};
    std::vector<TimedValue> tempos_;
    std::vector<TimedValue> keys_; // half steps mark minor keys
    std::vector<Signature> signatures_;
    std::vector<Label> labels_;
    std::vector<int> starts_; // tick of every measure
    int movedByOctave_ = 0;
    Score score_;
};
} // namespace

bool looksLikeMidi(Bytes bytes)
{
    const auto isHeader = [](Bytes b) { return b.size() >= 4 && b[0] == 'M' && b[1] == 'T' && b[2] == 'h' && b[3] == 'd'; };
    return isHeader(bytes) || (bytes.size() > 24 && bytes[0] == 'R' && bytes[1] == 'I' && isHeader(bytes.subspan(20)));
}

Score readMidi(Bytes bytes, Warnings& warnings) { return MidiReader(bytes, warnings).read(); }

ScoreMeta readMidiMeta(Bytes bytes)
{
    juce::MemoryInputStream stream(bytes.data(), bytes.size(), false);
    juce::MidiFile file;
    file.readFrom(stream, false);
    // By convention the first track names the song, unless it is an instrument itself.
    const auto* first = file.getTrack(0);
    juce::String name;
    if (first != nullptr && file.getNumTracks() > 1)
        for (const auto* event : *first)
        {
            if (event->message.isNoteOn())
                return {};
            if (event->message.isTrackNameEvent() && name.isEmpty())
                name = event->message.getTextFromTextMetaEvent().trim();
        }
    return { name, {} };
}

} // namespace toanjam::formats
